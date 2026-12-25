/* -*- Mode: c; c-basic-offset: 2 -*-
 *
 * rasqal_raptor.c - Rasqal triple store implementation with raptor
 *
 * Copyright (C) 2004-2009, David Beckett http://www.dajobe.org/
 * Copyright (C) 2004-2005, University of Bristol, UK http://www.bristol.ac.uk/
 * 
 * This package is Free Software and part of Redland http://librdf.org/
 * 
 * It is licensed under the following three licenses as alternatives:
 *   1. GNU Lesser General Public License (LGPL) V2.1 or any newer version
 *   2. GNU General Public License (GPL) V2 or any newer version
 *   3. Apache License, V2.0 or any newer version
 * 
 * You may not use this file except in compliance with at least one of
 * the above three licenses.
 * 
 * See LICENSE.html or LICENSE.txt at the top of this package for the
 * complete terms and further detail along with the license texts for
 * the licenses in COPYING.LIB, COPYING and LICENSE-2.0.txt respectively.
 * 
 * 
 */

#ifdef HAVE_CONFIG_H
#include <rasqal_config.h>
#endif

#ifdef WIN32
#include <win32_rasqal_config.h>
#endif

#include <stdio.h>
#include <string.h>
#ifdef HAVE_STDLIB_H
#include <stdlib.h>
#endif
#include <stdarg.h>

#include "rasqal.h"
#include "rasqal_internal.h"


/*
 * Triples are held in source order in an array and named by their
 * 1-based number, so that 0 can mean "none".
 *
 * They are indexed as a side effect of scanning.  Every triple numbered up
 * to indexed_count is on three chains, one for each of its subject,
 * predicate and object.  A lookup walks the chain for one of its terms and
 * only when that runs out does it move the shared indexed_count on, until
 * another triple joins its chain.  So a lookup that ends early indexes no
 * more than it read, no triple is indexed twice and there is no point at
 * which the engine has to guess if building an index will pay off.
 *
 * Chains are in source order so matches are returned in the same order as
 * by a scan.
 */
#define RASQAL_RAPTOR_CHAINS 3

typedef struct {
  rasqal_triple *triple;

  /* next triple on the subject, predicate and object chains.  Chains are
   * circular: the last triple links to the first */
  unsigned int next[RASQAL_RAPTOR_CHAINS];
} rasqal_raptor_triple;

/* A chain of triples whose terms have the same hash; not always equal */
typedef struct {
  /* last triple on the chain or 0 if empty */
  unsigned int tail;
  unsigned int count;
} rasqal_raptor_chain;

typedef struct {
  rasqal_world* world;

  rasqal_raptor_triple *triples;
  unsigned int triples_count;
  /* allocated size of above */
  unsigned int triples_size;

  /* RASQAL_RAPTOR_CHAINS tables of (chains_mask + 1) chains or NULL */
  rasqal_raptor_chain *chains;
  size_t chains_mask;
  /* triples 1..indexed_count are on chains */
  unsigned int indexed_count;
  /* non-0 after the first lookup that could use a chain */
  int looked_up;

  /* index used while reading triples into the two arrays below.
   * This is used to connect a triple to the URI literal of the source
   */
  int source_index;

  /* size of the two arrays below */
  int sources_count;
  
  /* shared pointers into query->data_graph uris */
  raptor_uri* source_uri;

  /* array of URI literals (allocated here) */
  rasqal_literal **source_literals;

  /* genid base for mapping user bnodes */
  unsigned char* mapped_id_base;
  /* length of above string */
  size_t mapped_id_base_len;
  /* non-0 if malloc failed in parsing */
  int oom_error;
} rasqal_raptor_triples_source_user_data;


/* prototypes */
static int rasqal_raptor_init_triples_match(rasqal_triples_match* rtm, rasqal_triples_source *rts, void *user_data, rasqal_triple_meta *m, rasqal_triple *t);
static int rasqal_raptor_triple_present(rasqal_triples_source *rts, void *user_data, rasqal_triple *t);
static void rasqal_raptor_free_triples_source(void *user_data);


rasqal_triple*
raptor_statement_as_rasqal_triple(rasqal_world* world,
                                  const raptor_statement *statement)
{
  rasqal_literal *s, *p, *o;

  s = rasqal_new_literal_from_term(world, statement->subject);
  p = rasqal_new_literal_from_term(world, statement->predicate);
  o = rasqal_new_literal_from_term(world, statement->object);

  if(!s || !p || !o) {
    if(s)
      rasqal_free_literal(s);
    if(p)
      rasqal_free_literal(p);
    if(o)
      rasqal_free_literal(o);
    return NULL;
  }

  return rasqal_new_triple(s, p, o);
}


static void
rasqal_raptor_statement_handler(void *user_data,
                                raptor_statement *statement)
{
  rasqal_raptor_triples_source_user_data* rtsc;
  rasqal_triple *triple;

  rtsc = (rasqal_raptor_triples_source_user_data*)user_data;

  if(rtsc->triples_count == rtsc->triples_size) {
    rasqal_raptor_triple *triples;
    unsigned int size = rtsc->triples_size ? rtsc->triples_size * 2 : 16;

    size_t bytes = size * sizeof(*triples);

    /* Check that neither of the above overflowed */
    if(size <= rtsc->triples_size || bytes / sizeof(*triples) != size) {
      rtsc->oom_error = 1;
      return;
    }

    triples = RASQAL_REALLOC(rasqal_raptor_triple*, rtsc->triples, bytes);
    if(!triples) {
      rtsc->oom_error = 1;
      return;
    }
    rtsc->triples = triples;
    rtsc->triples_size = size;
  }

  triple = raptor_statement_as_rasqal_triple(rtsc->world, statement);
  if(!triple) {
    rtsc->oom_error = 1;
    return;
  }

  /* this origin URI literal is shared amongst the triples and
   * freed only in rasqal_raptor_free_triples_source
   */
  rasqal_triple_set_origin(triple,
                           rtsc->source_literals[rtsc->source_index]);

  rtsc->triples[rtsc->triples_count++].triple = triple;
}


static unsigned char*
rasqal_raptor_get_genid(rasqal_world* world, const unsigned char* base,
                       int counter)
{
  int tmpcounter;
  size_t length;
  unsigned char *buffer;

  RASQAL_ASSERT_OBJECT_POINTER_RETURN_VALUE(world, rasqal_world, NULL);

  /* This is read-only and thread safe */
  if(counter < 0)
    counter= world->genid_counter++;

  length = strlen(RASQAL_GOOD_CAST(const char*, base)) + 2;  /* base + (int) + "\0" */
  tmpcounter = counter;
  while(tmpcounter /= 10)
    length++;

  buffer = RASQAL_MALLOC(unsigned char*, length);
  if(!buffer)
    return NULL;

  sprintf(RASQAL_GOOD_CAST(char*, buffer), "%s%d", base, counter);
  return buffer;
}


static unsigned char*
rasqal_raptor_generate_id_handler(void *user_data,
                                  unsigned char *user_bnodeid) 
{
  rasqal_raptor_triples_source_user_data* rtsc;

  rtsc = (rasqal_raptor_triples_source_user_data*)user_data;

  if(user_bnodeid) {
    unsigned char *mapped_id;
    size_t user_bnodeid_len = strlen(RASQAL_GOOD_CAST(const char*, user_bnodeid));
    
    mapped_id = RASQAL_MALLOC(unsigned char*, 
                              rtsc->mapped_id_base_len + 1 + user_bnodeid_len + 1);
    memcpy(mapped_id, rtsc->mapped_id_base, rtsc->mapped_id_base_len);
    mapped_id[rtsc->mapped_id_base_len] = '_';
    memcpy(mapped_id + rtsc->mapped_id_base_len + 1,
           user_bnodeid, user_bnodeid_len + 1);

    raptor_free_memory(user_bnodeid);
    return mapped_id;
  }
  
  return rasqal_raptor_get_genid(rtsc->world, RASQAL_GOOD_CAST(const unsigned char*, "genid"), -1);
}


static int
rasqal_raptor_support_feature(void *user_data,
                              rasqal_triples_source_feature feature)
{
  switch(feature) {
    case RASQAL_TRIPLES_SOURCE_FEATURE_IOSTREAM_DATA_GRAPH:
      return 1;
      
    default:
    case RASQAL_TRIPLES_SOURCE_FEATURE_NONE:
      return 0;
  }
}


static int
rasqal_raptor_init_triples_source_common(rasqal_world* world,
                                         raptor_sequence* data_graphs,
                                         rasqal_query* rdf_query,
                                         void *factory_user_data,
                                         void *user_data,
                                         rasqal_triples_source *rts,
                                         rasqal_triples_error_handler handler1,
                                         rasqal_triples_error_handler2 handler2,
                                         unsigned int flags)
{
  rasqal_raptor_triples_source_user_data* rtsc;
  raptor_parser *parser;
  int i;
  int rc = 0;

  rtsc = (rasqal_raptor_triples_source_user_data*)user_data;

  /* Max API version this triples source generates */
  rts->version = 2;
  
  rts->init_triples_match = rasqal_raptor_init_triples_match;
  rts->triple_present = rasqal_raptor_triple_present;
  rts->free_triples_source = rasqal_raptor_free_triples_source;
  rts->support_feature = rasqal_raptor_support_feature;

  rtsc->world = world;

  if(data_graphs)
    rtsc->sources_count = raptor_sequence_size(data_graphs);
  else
    /* No data graph - assume there is just a background graph */
    rtsc->sources_count = 0;
  
  if(rtsc->sources_count) {
    rtsc->source_literals = RASQAL_CALLOC(rasqal_literal**,
                                          RASQAL_GOOD_CAST(size_t, rtsc->sources_count),
                                          sizeof(rasqal_literal*));
    if(!rtsc->source_literals)
      return 1;
  } else {
    /* No sources so the work is done */
    return 0;
  }

  for(i = 0; i < rtsc->sources_count; i++) {
    rasqal_data_graph *dg;
    raptor_uri* uri = NULL;
    raptor_uri* name_uri;
    int free_name_uri = 0;
    const char* parser_name;
    raptor_iostream* iostr = NULL;
    
    dg = (rasqal_data_graph*)raptor_sequence_get_at(data_graphs, i);
    uri = dg->uri;
    name_uri = dg->name_uri;
    iostr = dg->iostr;

    rtsc->source_index = i;
    if(uri)
      rtsc->source_uri = raptor_uri_copy(uri);

    if(name_uri)
      rtsc->source_literals[i] = rasqal_new_uri_literal(world,
                                                        raptor_uri_copy(name_uri)
                                                        );
    else if(uri) {
      name_uri = raptor_uri_copy(uri);
      free_name_uri = 1;
    }

    rtsc->mapped_id_base = rasqal_raptor_get_genid(world,
                                                   RASQAL_GOOD_CAST(const unsigned char*, "graphid"),
                                                   i);
    rtsc->mapped_id_base_len = strlen(RASQAL_GOOD_CAST(const char*, rtsc->mapped_id_base));

    parser_name = dg->format_name;
    if(parser_name) {
      if(!raptor_world_is_parser_name(world->raptor_world_ptr, parser_name)) {
        if(rdf_query)
          handler1(rdf_query, /* locator */ NULL,
                   "Invalid data graph parser name ignored");
        else
          handler2(world, /* locator */ NULL,
                   "Invalid data graph parser name ignored");
        parser_name = NULL;
      }
    }
    if(!parser_name)
      parser_name = "guess";
    
    parser = raptor_new_parser(world->raptor_world_ptr, parser_name);
    raptor_parser_set_statement_handler(parser, rtsc, rasqal_raptor_statement_handler);
    raptor_world_set_generate_bnodeid_handler(world->raptor_world_ptr,
                                              rtsc,
                                              rasqal_raptor_generate_id_handler);

    if(flags & 1)
      raptor_parser_set_option(parser, RAPTOR_OPTION_NO_NET, NULL, 1);

    if(iostr) {
      rc = raptor_parser_parse_iostream(parser, iostr, dg->base_uri);
    } else {
      rc = raptor_parser_parse_uri(parser, uri, name_uri);
    }
    
    raptor_free_parser(parser);
    if(rtsc->oom_error)
      rc = 1;
    raptor_free_uri(rtsc->source_uri);

    if(free_name_uri)
      raptor_free_uri(name_uri);

    /* Reset raptor genid handler to default */
    /* FIXME: this should be per-parser not raptor-wide */
    raptor_world_set_generate_bnodeid_handler(world->raptor_world_ptr,
                                              NULL, NULL);

    /* This is freed in rasqal_raptor_free_triples_source() */
    /* rasqal_free_literal(rtsc->source_literal); */
    RASQAL_FREE(char*, rtsc->mapped_id_base);

    if(rc)
      break;
  }

  return rc;
}


static int
rasqal_raptor_init_triples_source2(rasqal_world* world,
                                   raptor_sequence* data_graphs,
                                   void *factory_user_data,
                                   void *user_data,
                                   rasqal_triples_source *rts,
                                   rasqal_triples_error_handler2 handler,
                                   unsigned int flags)
{
  return rasqal_raptor_init_triples_source_common(world,
                                                  data_graphs,
                                                  NULL /* rdf_query */,
                                                  factory_user_data,
                                                  user_data,
                                                  rts,
                                                  NULL /* handler 1 */,
                                                  handler,
                                                  flags);
}


static int
rasqal_raptor_init_triples_source(rasqal_query* rdf_query,
                                  void *factory_user_data,
                                  void *user_data,
                                  rasqal_triples_source *rts,
                                  rasqal_triples_error_handler handler)
{
  unsigned int flags = 0;

  if(rdf_query->features[RASQAL_FEATURE_NO_NET])
    flags |= 1;
  return rasqal_raptor_init_triples_source_common(rdf_query->world,
                                                  rdf_query->data_graphs,
                                                  rdf_query,
                                                  factory_user_data,
                                                  user_data, rts,
                                                  handler,
                                                  NULL /* handler 2 */,
                                                  flags);
}

static int
rasqal_raptor_new_triples_source(rasqal_query* rdf_query,
                                 void *factory_user_data,
                                 void *user_data,
                                 rasqal_triples_source *rts)
{
  return rasqal_raptor_init_triples_source_common(rdf_query->world,
                                                  rdf_query->data_graphs,
                                                  NULL,
                                                  factory_user_data,
                                                  user_data, rts,
                                                  NULL /* handler 1 */,
                                                  rasqal_triples_source_error_handler2,
                                                  0);
}


/**
 * rasqal_raptor_triple_match:
 * @world: rasqal_world object
 * @triple: #rasqal_triple to match against
 * @match: #rasqal_triple with wildcards
 * @parts: parts of the triple to match - XOR of #rasqal_triple_parts bits
 * .
 * 
 * Match a rasqal_triple against a rasqal_triple with NULL
 * signifying wildcard fields in the rasqal_triple.
 * 
 * Return value: non-0 on match
 **/
int
rasqal_raptor_triple_match(rasqal_world* world,
                           rasqal_triple *triple,
                           rasqal_triple *match,
                           unsigned int parts)
{
  int rc = 0;
  
#ifdef RASQAL_DEBUG
  if(rasqal_get_debug_level() >= 2) {
    RASQAL_DEBUG1("\ntriple ");
    rasqal_triple_print(triple, stderr);
    fputs("\nmatch  ", stderr);
    rasqal_triple_print(match, stderr);
    fputs("\n", stderr);
  }
#endif

  if(match->subject && (parts & RASQAL_TRIPLE_SUBJECT)) {
    if(!rasqal_literal_equals_flags(triple->subject, match->subject,
                                    RASQAL_COMPARE_RDF, NULL))
      goto done;
  }

  if(match->predicate && (parts & RASQAL_TRIPLE_PREDICATE)) {
    if(!rasqal_literal_equals_flags(triple->predicate, match->predicate,
                                    RASQAL_COMPARE_RDF, NULL))
      goto done;
  }

  if(match->object && (parts & RASQAL_TRIPLE_OBJECT)) {
    if(!rasqal_literal_equals_flags(triple->object, match->object,
                                    RASQAL_COMPARE_RDF, NULL))
      goto done;
  }

  if(parts & RASQAL_TRIPLE_ORIGIN) {
    /* Binding a graph */
    
    /* If expecting a graph and triple has none then no match */
    if(!triple->origin)
      goto done;
      
    if(match->origin) {
      if(match->origin->type == RASQAL_LITERAL_URI ) {
        raptor_uri* triple_uri = triple->origin->value.uri;
        raptor_uri* match_uri = match->origin->value.uri;
        if(!raptor_uri_equals(triple_uri, match_uri))
          goto done;
      }
    }
    
  } else {
    /* Not binding a graph */
    
    /* If triple has a GRAPH and there is none in the triple pattern, no match */
    if(triple->origin)
      goto done;
  }
  
  rc = 1;
  done:
  
#ifdef RASQAL_DEBUG
  if(rasqal_get_debug_level() >= 2) {
    RASQAL_DEBUG2("result: %s\n", (rc ? "match" : "no match"));
  }
#endif

  return rc;
}


/* Position in the triples matching a pattern */
typedef struct {
  /* current triple or NULL at the end */
  rasqal_triple *triple;
  /* number of the above or 0 before the start */
  unsigned int number;
  /* chain to follow or NULL to scan all triples */
  rasqal_raptor_chain *chain;
  /* which of the chains of a triple @chain is */
  int position;
} rasqal_raptor_cursor;


/* Terms equal by RASQAL_COMPARE_RDF must have equal hashes: these are the
 * same URI, blank node identifier or literal lexical form. */
static size_t
rasqal_raptor_term_hash(rasqal_literal *term)
{
  const unsigned char *string;
  size_t len;
  size_t hash;
  /* half the bits of a word */
  const size_t half = sizeof(size_t) * 4;

  if(term->type == RASQAL_LITERAL_URI)
    string = raptor_uri_as_counted_string(term->value.uri, &len);
  else {
    /* As done by the comparison, since it can alter the lexical form */
    rasqal_literal_string_to_native(term, 0);
    string = term->string;
    len = term->string_len;
  }

  hash = len;
  if(!string)
    return hash;

  /* Hash by word; the terms of most triples are long URIs */
  while(len >= sizeof(size_t)) {
    size_t word;
    memcpy(&word, string, sizeof(word));
    hash = (hash ^ word) * 0x9E3779B1U;
    hash ^= hash >> half;
    string += sizeof(size_t);
    len -= sizeof(size_t);
  }
  while(len--)
    hash = (hash ^ *string++) * 0x01000193U;

  /* Mix high bits into the low bits that choose a chain */
  hash = (hash ^ (hash >> half)) * 0x9E3779B1U;
  return hash ^ (hash >> half);
}


static rasqal_raptor_chain*
rasqal_raptor_get_chain(rasqal_raptor_triples_source_user_data *rtsc,
                        int position, rasqal_literal *term)
{
  size_t bucket = rasqal_raptor_term_hash(term) & rtsc->chains_mask;

  return &rtsc->chains[RASQAL_GOOD_CAST(size_t, position) *
                       (rtsc->chains_mask + 1) + bucket];
}


/* Add the next triple in source order to the end of its chains */
static void
rasqal_raptor_index_next_triple(rasqal_raptor_triples_source_user_data *rtsc)
{
  rasqal_raptor_triple *entry = &rtsc->triples[rtsc->indexed_count++];
  unsigned int number = rtsc->indexed_count;
  rasqal_literal *terms[RASQAL_RAPTOR_CHAINS];
  int i;

  terms[0] = entry->triple->subject;
  terms[1] = entry->triple->predicate;
  terms[2] = entry->triple->object;

  for(i = 0; i < RASQAL_RAPTOR_CHAINS; i++) {
    rasqal_raptor_chain *chain = rasqal_raptor_get_chain(rtsc, i, terms[i]);

    if(chain->tail) {
      rasqal_raptor_triple *last = &rtsc->triples[chain->tail - 1];
      entry->next[i] = last->next[i];
      last->next[i] = number;
    } else
      entry->next[i] = number;

    chain->tail = number;
    chain->count++;
  }
}


/* Move to the next match or to the end */
static void
rasqal_raptor_cursor_next(rasqal_raptor_triples_source_user_data *rtsc,
                          rasqal_raptor_cursor *cursor,
                          rasqal_triple *match, unsigned int parts)
{
  rasqal_raptor_chain *chain = cursor->chain;

  while(1) {
    if(chain) {
      /* At the end of the chain, or it is empty: look for more triples */
      while(cursor->number == chain->tail) {
        if(rtsc->indexed_count == rtsc->triples_count)
          goto end;
        rasqal_raptor_index_next_triple(rtsc);
      }
      /* The last triple links to the first */
      cursor->number = rtsc->triples[(cursor->number ? cursor->number :
                                      chain->tail) - 1].next[cursor->position];
    } else {
      if(cursor->number == rtsc->triples_count)
        goto end;
      cursor->number++;
    }

    cursor->triple = rtsc->triples[cursor->number - 1].triple;
    if(rasqal_raptor_triple_match(rtsc->world, cursor->triple, match, parts))
      return;
  }

  end:
  cursor->triple = NULL;
}


/* Move to the first match or to the end */
static void
rasqal_raptor_cursor_start(rasqal_raptor_triples_source_user_data *rtsc,
                           rasqal_raptor_cursor *cursor,
                           rasqal_triple *match, unsigned int parts)
{
  /* In order of preference when the chains are the same length */
  static const int positions[RASQAL_RAPTOR_CHAINS] = { 0, 2, 1 };
  rasqal_literal *terms[RASQAL_RAPTOR_CHAINS];
  int i;

  cursor->triple = NULL;
  cursor->number = 0;
  cursor->chain = NULL;
  cursor->position = 0;

  terms[0] = match->subject;
  terms[1] = match->predicate;
  terms[2] = match->object;

  if((terms[0] || terms[1] || terms[2]) && rtsc->triples_count) {
    if(!rtsc->looked_up)
      /* A query with one lookup gets nothing from chains */
      rtsc->looked_up = 1;
    else if(!rtsc->chains) {
      size_t size = 16;

      while(size < rtsc->triples_count / 2)
        size *= 2;
      /* On failure this continues with a scan */
      rtsc->chains = RASQAL_CALLOC(rasqal_raptor_chain*,
                                   size * RASQAL_RAPTOR_CHAINS,
                                   sizeof(rasqal_raptor_chain));
      rtsc->chains_mask = size - 1;
    }
  }

  if(rtsc->chains) {
    for(i = 0; i < RASQAL_RAPTOR_CHAINS; i++) {
      int position = positions[i];
      rasqal_raptor_chain *chain;

      if(!terms[position])
        continue;
      chain = rasqal_raptor_get_chain(rtsc, position, terms[position]);
      if(!cursor->chain || chain->count < cursor->chain->count) {
        cursor->chain = chain;
        cursor->position = position;
      }
    }
  }

  rasqal_raptor_cursor_next(rtsc, cursor, match, parts);
}


/* non-0 if present */
static int
rasqal_raptor_triple_present(rasqal_triples_source *rts, void *user_data, 
                             rasqal_triple *t) 
{
  rasqal_raptor_triples_source_user_data* rtsc;
  rasqal_raptor_cursor cursor;
  unsigned int parts = RASQAL_TRIPLE_SPO;
  
  rtsc = (rasqal_raptor_triples_source_user_data*)user_data;

  if(t->origin)
    parts = (rasqal_triple_parts)(parts | RASQAL_TRIPLE_GRAPH);

  rasqal_raptor_cursor_start(rtsc, &cursor, t, parts);

  return cursor.triple != NULL;
}



static void
rasqal_raptor_free_triples_source(void *user_data)
{
  rasqal_raptor_triples_source_user_data* rtsc;
  unsigned int number;
  int i;

  rtsc = (rasqal_raptor_triples_source_user_data*)user_data;
  for(number = 0; number < rtsc->triples_count; number++) {
    rasqal_triple *triple = rtsc->triples[number].triple;
    rasqal_triple_set_origin(triple, NULL); /* shared URI literal */
    rasqal_free_triple(triple);
  }
  if(rtsc->triples)
    RASQAL_FREE(rasqal_raptor_triple*, rtsc->triples);
  if(rtsc->chains)
    RASQAL_FREE(rasqal_raptor_chain*, rtsc->chains);

  for(i = 0; i < rtsc->sources_count; i++) {
    if(rtsc->source_literals[i])
      rasqal_free_literal(rtsc->source_literals[i]);
  }
  if(rtsc->source_literals)
    RASQAL_FREE(raptor_literal_ptr, rtsc->source_literals);
}



static int
rasqal_raptor_register_triples_source_factory(rasqal_triples_source_factory *factory) 
{
  factory->version = 3;
  factory->user_data_size = sizeof(rasqal_raptor_triples_source_user_data);
  /* V1 */
  factory->new_triples_source = rasqal_raptor_new_triples_source;
  /* V2 */
  factory->init_triples_source = rasqal_raptor_init_triples_source;
  /* V3 */
  factory->init_triples_source2 = rasqal_raptor_init_triples_source2;

  return 0;
}


typedef struct {
  rasqal_raptor_cursor cursor;
  rasqal_raptor_triples_source_user_data* source_context;
  rasqal_triple match;

  /* parts of the triple above to match: always (S,P,O) sometimes C */
  rasqal_triple_parts parts;

  unsigned int bind_parts;
} rasqal_raptor_triples_match_context;


static rasqal_triple_parts
rasqal_raptor_bind_match(struct rasqal_triples_match_s* rtm,
                         void *user_data,
                         rasqal_variable* bindings[4],
                         rasqal_triple_parts parts)
{
  rasqal_raptor_triples_match_context* rtmc;
  int error = 0;
  rasqal_triple_parts result = (rasqal_triple_parts)0;
  
  rtmc = (rasqal_raptor_triples_match_context*)rtm->user_data;

#ifdef RASQAL_DEBUG
  if(rasqal_get_debug_level() >= 2) {
    if(rtmc->cursor.triple) {
      RASQAL_DEBUG1("  matched statement ");
      rasqal_triple_print(rtmc->cursor.triple, stderr);
      fputc('\n', stderr);
    } else
      RASQAL_FATAL1("  matched NO statement - BUG\n");
  }
#endif

  /* set variable values from the fields of statement */

  if(bindings[0] && (parts & RASQAL_TRIPLE_SUBJECT)) {
    rasqal_literal *l = rtmc->cursor.triple->subject;
    rasqal_variable_set_value(bindings[0], rasqal_new_literal_from_literal(l));
    result = RASQAL_TRIPLE_SUBJECT;
  }

  if(bindings[1] && (parts & RASQAL_TRIPLE_PREDICATE)) {
    if(bindings[0] == bindings[1]) {
      if(!rasqal_literal_equals_flags(rtmc->cursor.triple->subject,
                                      rtmc->cursor.triple->predicate,
                                      RASQAL_COMPARE_RDF, &error))
        return (rasqal_triple_parts)0;
      if(error)
        return (rasqal_triple_parts)0;
      
      RASQAL_DEBUG1("subject and predicate values match\n");
    } else {
      rasqal_literal *l = rtmc->cursor.triple->predicate;
      rasqal_variable_set_value(bindings[1], rasqal_new_literal_from_literal(l));
      result = (rasqal_triple_parts)(result | RASQAL_TRIPLE_PREDICATE);
    }
  }

  if(bindings[2] && (parts & RASQAL_TRIPLE_OBJECT)) {
    int bind = 1;
    
    if(bindings[0] == bindings[2]) {
      if(!rasqal_literal_equals_flags(rtmc->cursor.triple->subject,
                                      rtmc->cursor.triple->object,
                                      RASQAL_COMPARE_RDF, &error))
        return (rasqal_triple_parts)0;
      if(error)
        return (rasqal_triple_parts)0;

      bind = 0;
      RASQAL_DEBUG1("subject and object values match\n");
    }
    if(bindings[1] == bindings[2] &&
       !(bindings[0] == bindings[1]) /* don't do this check if ?x ?x ?x */
       ) {
      if(!rasqal_literal_equals_flags(rtmc->cursor.triple->predicate,
                                      rtmc->cursor.triple->object,
                                      RASQAL_COMPARE_RDF, &error))
        return (rasqal_triple_parts)0;
      if(error)
        return (rasqal_triple_parts)0;

      bind = 0;
      RASQAL_DEBUG1("predicate and object values match\n");
    }
    
    if(bind) {
      rasqal_literal *l = rtmc->cursor.triple->object;
      rasqal_variable_set_value(bindings[2], rasqal_new_literal_from_literal(l));
      result = (rasqal_triple_parts)(result | RASQAL_TRIPLE_OBJECT);
    }
  }

  if(bindings[3] && (parts & RASQAL_TRIPLE_ORIGIN)) {
    rasqal_literal *l;
    l = rasqal_new_literal_from_literal(rtmc->cursor.triple->origin);
    rasqal_variable_set_value(bindings[3], l);
    result = (rasqal_triple_parts)(result | RASQAL_TRIPLE_ORIGIN);
  }

  return result;
}



static void
rasqal_raptor_next_match(struct rasqal_triples_match_s* rtm, void *user_data)
{
  rasqal_raptor_triples_match_context* rtmc;

  rtmc = (rasqal_raptor_triples_match_context*)rtm->user_data;

#if 0
  if(rtmc->bind_parts & RASQAL_TRIPLE_SUBJECT) {
    rasqal_variable* v = rasqal_literal_as_variable(rtmc->cursor.triple->subject);
    if(v)
      rasqal_variable_set_value(v, NULL);
  }
  if(rtmc->bind_parts & RASQAL_TRIPLE_PREDICATE) {
    rasqal_variable* v = rasqal_literal_as_variable(rtmc->cursor.triple->predicate);
    if(v)
      rasqal_variable_set_value(v, NULL);
  }
  if(rtmc->bind_parts & RASQAL_TRIPLE_OBJECT) {
    rasqal_variable* v = rasqal_literal_as_variable(rtmc->cursor.triple->object);
    if(v)
      rasqal_variable_set_value(v, NULL);
  }
  if(rtmc->bind_parts & RASQAL_TRIPLE_ORIGIN) {
    rasqal_variable* v = rasqal_literal_as_variable(rtmc->cursor.triple->origin);
    if(v)
      rasqal_variable_set_value(v, NULL);
  }
#endif

  /* This can be called again after the end */
  if(!rtmc->cursor.triple)
    return;

  rasqal_raptor_cursor_next(rtmc->source_context, &rtmc->cursor,
                            &rtmc->match, rtmc->parts);

#ifdef RASQAL_DEBUG
  if(rasqal_get_debug_level() >= 2) {
    if(!rtmc->cursor.triple) {
      RASQAL_DEBUG1("triple match ended when matching ");
      rasqal_triple_print(&rtmc->match, stderr);
      fputc('\n', stderr);
    }
  }
#endif
}

static int
rasqal_raptor_is_end(struct rasqal_triples_match_s* rtm, void *user_data)
{
  rasqal_raptor_triples_match_context* rtmc;

  rtmc = (rasqal_raptor_triples_match_context*)rtm->user_data;

  return !rtmc || rtmc->cursor.triple == NULL;
}


static void
rasqal_raptor_finish_triples_match(struct rasqal_triples_match_s* rtm,
                                   void *user_data)
{
  rasqal_raptor_triples_match_context* rtmc;

  rtmc = (rasqal_raptor_triples_match_context*)rtm->user_data;

  if(rtmc->match.subject)
    rasqal_free_literal(rtmc->match.subject);

  if(rtmc->match.predicate)
    rasqal_free_literal(rtmc->match.predicate);

  if(rtmc->match.object)
    rasqal_free_literal(rtmc->match.object);

  if(rtmc->match.origin)
    rasqal_free_literal(rtmc->match.origin);

  RASQAL_FREE(rasqal_raptor_triples_match_context, rtmc);
}


static int
rasqal_raptor_init_triples_match(rasqal_triples_match* rtm,
                                 rasqal_triples_source *rts, void *user_data,
                                 rasqal_triple_meta *m, rasqal_triple *t)
{
  rasqal_raptor_triples_source_user_data* rtsc;
  rasqal_raptor_triples_match_context* rtmc;
  rasqal_variable* var;

  rtsc = (rasqal_raptor_triples_source_user_data*)user_data;

  rtm->bind_match = rasqal_raptor_bind_match;
  rtm->next_match = rasqal_raptor_next_match;
  rtm->is_end = rasqal_raptor_is_end;
  rtm->finish = rasqal_raptor_finish_triples_match;

  rtmc = RASQAL_CALLOC(rasqal_raptor_triples_match_context*, 1, sizeof(*rtmc));
  if(!rtmc)
    return -1;

  rtm->user_data = rtmc;

  rtmc->source_context = rtsc;
  
  /* Parts we bind */
  rtmc->bind_parts = m->parts;

  /* at least one of the triple terms is a variable and we need to
   * do a triplesMatching() over the list of stored raptor_statements
   */

  if((var = rasqal_literal_as_variable(t->subject))) {
    if(rtmc->bind_parts & RASQAL_TRIPLE_SUBJECT)
      /* we bind it so reset it */
      rasqal_variable_set_value(var, NULL);
    else if(var->value)
      rtmc->match.subject = rasqal_new_literal_from_literal(var->value);
  } else
    rtmc->match.subject = rasqal_new_literal_from_literal(t->subject);

  m->bindings[0] = var;
  

  if((var = rasqal_literal_as_variable(t->predicate))) {
    if(rtmc->bind_parts & RASQAL_TRIPLE_PREDICATE)
      /* we bind it so reset it */
      rasqal_variable_set_value(var, NULL);
    else if(var->value)
      rtmc->match.predicate = rasqal_new_literal_from_literal(var->value);
  } else
    rtmc->match.predicate = rasqal_new_literal_from_literal(t->predicate);

  m->bindings[1] = var;
  

  if((var = rasqal_literal_as_variable(t->object))) {
    if(rtmc->bind_parts & RASQAL_TRIPLE_OBJECT)
      /* we bind it so reset it */
      rasqal_variable_set_value(var, NULL);
    else if(var->value)
      rtmc->match.object = rasqal_new_literal_from_literal(var->value);
  } else
    rtmc->match.object = rasqal_new_literal_from_literal(t->object);

  m->bindings[2] = var;
  
  rtmc->parts = RASQAL_TRIPLE_SPO;

  if(t->origin) {
    if((var = rasqal_literal_as_variable(t->origin))) {
    if(rtmc->bind_parts & RASQAL_TRIPLE_ORIGIN)
      /* we bind it so reset it */
      rasqal_variable_set_value(var, NULL);
    else if(var->value)
        rtmc->match.origin = rasqal_new_literal_from_literal(var->value);
    } else
      rtmc->match.origin = rasqal_new_literal_from_literal(t->origin);
    m->bindings[3] = var;
    rtmc->parts = (rasqal_triple_parts)(rtmc->parts | RASQAL_TRIPLE_GRAPH);
  }
  

  rasqal_raptor_cursor_start(rtsc, &rtmc->cursor, &rtmc->match, rtmc->parts);

  return 0;
}


int
rasqal_raptor_init(rasqal_world* world)
{
  rasqal_set_triples_source_factory(world,
                                    rasqal_raptor_register_triples_source_factory,
                                    (void*)NULL);
  return 0;
}
