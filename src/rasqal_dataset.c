/* -*- Mode: c; c-basic-offset: 2 -*-
 *
 * rasqal_dataset.c - Rasqal dataset (set of graphs) class
 *
 * Intended to provide data interface for SPARQL Query 1.1 querying
 * and SPARQL Update 1.1 RDF Graph Management operations.
 *
 * Copyright (C) 2010, David Beckett http://www.dajobe.org/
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
#include <ctype.h>
#ifdef HAVE_STDLIB_H
#include <stdlib.h>
#endif
#include <stdarg.h>

#include "rasqal.h"
#include "rasqal_internal.h"





struct rasqal_dataset_triple_s {
  struct rasqal_dataset_triple_s *next;

  rasqal_triple *triple;
};

typedef struct rasqal_dataset_triple_s rasqal_dataset_triple;


struct rasqal_dataset_s
{
  rasqal_world* world;
  
  rasqal_literal* base_uri_literal;

  rasqal_dataset_triple *head;
  rasqal_dataset_triple *tail;

  /* non-0 if malloc failed in parsing */
  int oom_error;
};


struct rasqal_dataset_term_iterator_s {
  rasqal_dataset* dataset;

  /* triple to match */
  rasqal_triple match;

  /* single triple part wanted returned */
  rasqal_triple_parts want;

  /* parts to match on - XOR of @want */
  unsigned int parts;

  /* current triple */
  rasqal_dataset_triple *cursor;
};


struct rasqal_dataset_triples_iterator_s {
  /* current triple */
  rasqal_dataset_triple *cursor;
};



/*
 * rasqal_new_dataset:
 * @world: rasqal world
 *
 * INTERNAL - Constructor - Create a new dataset
 *
 * Return value: new dataset or NULL on failure
 */
rasqal_dataset*
rasqal_new_dataset(rasqal_world* world)
{
  rasqal_dataset* ds;
  
  if(!world)
    return NULL;

  ds = RASQAL_CALLOC(rasqal_dataset*, 1, sizeof(*ds));
  if(!ds)
    return NULL;
  
  ds->world = world;

  return ds;
}


/*
 * rasqal_free_dataset:
 * @ds: dataset
 *
 * INTERNAL - Destructor - destroy a dataset
 */
void
rasqal_free_dataset(rasqal_dataset* ds) 
{
  rasqal_dataset_triple *cur;

  if(!ds)
    return;

  cur = ds->head;
  while(cur) {
    rasqal_dataset_triple *next = cur->next;

    /* free shared URI literal (if present) */
    rasqal_triple_set_origin(cur->triple, NULL);

    rasqal_free_triple(cur->triple);
    RASQAL_FREE(rasqal_dataset_triple, cur);
    cur = next;
  }

  if(ds->base_uri_literal)
    rasqal_free_literal(ds->base_uri_literal);

  RASQAL_FREE(rasqal_dataset, ds);
}


static void
rasqal_dataset_statement_handler(void *user_data,
                                 raptor_statement *statement)
{
  rasqal_dataset* ds;
  rasqal_dataset_triple *triple;
  
  ds = (rasqal_dataset*)user_data;

  triple = RASQAL_MALLOC(rasqal_dataset_triple*, sizeof(*triple));
  if(!triple) {
    ds->oom_error = 1;
    return;
  }

  triple->next = NULL;
  triple->triple = raptor_statement_as_rasqal_triple(ds->world,
                                                     statement);
  if(!triple->triple) {
    RASQAL_FREE(rasqal_dataset_triple*, triple);
    ds->oom_error = 1;
    return;
  }

  /* this origin URI literal is shared amongst the triples and
   * freed only in rasqal_free_dataset()
   */
  if(ds->base_uri_literal)
    rasqal_triple_set_origin(triple->triple, ds->base_uri_literal);

  if(ds->tail)
    ds->tail->next = triple;
  else
    ds->head = triple;

  ds->tail = triple;
}


/* Raptor can miss the final chunk of a string stream whose length is
 * an exact buffer multiple.  Look ahead after full reads to flag the
 * last data chunk even for file streams.  A separate empty final chunk
 * can cause the Turtle parser to report the same error twice. */
static int
rasqal_parse_rdf_iostream_internal(raptor_parser* parser, raptor_iostream* iostr,
                                   raptor_uri* base_uri, raptor_parser* validator)
{
  unsigned char buffers[2][1024];
  int current = 0;
  int len;
  int validation_failed = 0;
  int rc = raptor_parser_parse_start(parser, base_uri);

  if(rc)
    return rc;
  if(validator)
    validation_failed = raptor_parser_parse_start(validator, base_uri);

  len = raptor_iostream_read_bytes(buffers[current], 1,
                                   sizeof(buffers[0]), iostr);
  if(len < 0)
    return 1;
  while(1) {
    int next = 0;
    if(!raptor_iostream_read_eof(iostr)) {
      next = raptor_iostream_read_bytes(buffers[!current], 1,
                                        sizeof(buffers[0]), iostr);
      if(next < 0)
        return 1;
    }
    rc = raptor_parser_parse_chunk(parser, buffers[current],
                                   RASQAL_GOOD_CAST(size_t, len), !next);
    if(rc)
      return rc;
    if(validator && !validation_failed)
      validation_failed = raptor_parser_parse_chunk(validator, buffers[current],
                                                    RASQAL_GOOD_CAST(size_t, len),
                                                    !next);
    if(!next)
      return validation_failed;
    current = !current;
    len = next;
  }
}


int
rasqal_parse_rdf_iostream(raptor_parser* parser, raptor_iostream* iostr,
                          raptor_uri* base_uri)
{
  return rasqal_parse_rdf_iostream_internal(parser, iostr, base_uri, NULL);
}


#ifndef HAVE_RAPTOR_PARSER_GET_ERROR_COUNT
static void
rasqal_dataset_validation_log_handler(void* user_data, raptor_log_message* message)
{
  rasqal_world* world = (rasqal_world*)user_data;

  if(message->level >= RAPTOR_LOG_LEVEL_ERROR)
    world->validation_errors++;
}


/* Older Raptor versions expose recoverable Turtle errors only through their
 * world log handler.  Validate the same chunks in a private world so the
 * original parser still delivers diagnostics to the application's handler.
 * Freeing a Raptor world can clean up global libxml state, so keep it until
 * Rasqal shutdown. Each read still gets a fresh parser. */
static int
rasqal_dataset_parse_turtle_iostream(rasqal_world* owner, raptor_parser* parser,
                                     raptor_iostream* iostr,
                                     raptor_uri* base_uri)
{
  raptor_world* world = owner->validation_world;
  raptor_parser* validator;
  unsigned long errors = owner->validation_errors;
  int rc = 1;

  if(!world) {
    world = raptor_new_world();
    if(!world)
      return 1;
    raptor_world_set_flag(world, RAPTOR_WORLD_FLAG_LIBXML_GENERIC_ERROR_SAVE, 0);
    raptor_world_set_flag(world, RAPTOR_WORLD_FLAG_LIBXML_STRUCTURED_ERROR_SAVE, 0);
    raptor_world_set_flag(world, RAPTOR_WORLD_FLAG_WWW_SKIP_INIT_FINISH, 1);
    raptor_world_set_log_handler(world, owner,
                                 rasqal_dataset_validation_log_handler);
    owner->validation_world = world;
  }
  validator = raptor_new_parser(world, "turtle");
  if(validator) {
    rc = rasqal_parse_rdf_iostream_internal(parser, iostr, base_uri, validator);
    raptor_free_parser(validator);
  }
  return rc || owner->validation_errors != errors;
}
#endif


/*
 * rasqal_dataset_load_graph_iostream:
 * @ds: dataset
 * @name: rdf graph format name (or NULL to guess)
 * @iostr: iostream to rdf graph from
 * @base_uri: base URI for reading from stream (or NULL)
 *
 * INTERNAL - Load an rdf graph format from an iostream into a dataset
 *
 * It is a failure if the content has a syntax error.  The dataset then
 * holds the triples that were seen before the error.
 *
 * Return value: non-0 on failure
 */
int
rasqal_dataset_load_graph_iostream(rasqal_dataset* ds,
                                   const char* name,
                                   raptor_iostream* iostr,
                                   raptor_uri* base_uri)
{
  raptor_parser* parser;
  int rc;

  if(!ds)
    return 1;

  if(base_uri) {
    if(ds->base_uri_literal)
      rasqal_free_literal(ds->base_uri_literal);

    ds->base_uri_literal = rasqal_new_uri_literal(ds->world,
                                                  raptor_uri_copy(base_uri));
  }

  if(name) {
    if(!raptor_world_is_parser_name(ds->world->raptor_world_ptr, name)) {
      rasqal_log_error_simple(ds->world, RAPTOR_LOG_LEVEL_ERROR,
                              /* locator */ NULL,
                              "Invalid rdf syntax name %s ignored",
                              name);
      name = NULL;
    }
  }

  if(!name)
    name = "guess";

  /* parse iostr with parser and base_uri */
  parser = raptor_new_parser(ds->world->raptor_world_ptr, name);
  if(!parser)
    return 1;

  raptor_parser_set_statement_handler(parser, ds,
                                      rasqal_dataset_statement_handler);

#ifdef HAVE_RAPTOR_PARSER_GET_ERROR_COUNT
  rc = rasqal_parse_rdf_iostream(parser, iostr, base_uri);
  /* Raptor can report a recoverable error and return success. */
  rc = rc || raptor_parser_get_error_count(parser);
#else
  if(!strcmp(name, "turtle"))
    rc = rasqal_dataset_parse_turtle_iostream(ds->world, parser, iostr, base_uri);
  else
    rc = rasqal_parse_rdf_iostream(parser, iostr, base_uri);
#endif

  raptor_free_parser(parser);

  return rc || ds->oom_error;
}


/*
 * rasqal_dataset_load_graph_iostream:
 * @ds: dataset
 * @name: rdf graph format name (or NULL to guess)
 * @uri: URI to read rdf graph from
 * @base_uri: base URI for reading from stream (or NULL)
 *
 * INTERNAL - Load an rdf graph format from a URI into a dataset
 *
 * Return value: non-0 on failure
 */
int
rasqal_dataset_load_graph_uri(rasqal_dataset* ds,
                              const char* name,
                              raptor_uri* uri,
                              raptor_uri* base_uri)
{
  raptor_parser* parser;

  if(!ds)
    return 1;

  if(base_uri) {
    if(ds->base_uri_literal)
      rasqal_free_literal(ds->base_uri_literal);

    ds->base_uri_literal = rasqal_new_uri_literal(ds->world,
                                                  raptor_uri_copy(base_uri));
  }

  if(name) {
    if(!raptor_world_is_parser_name(ds->world->raptor_world_ptr, name)) {
      rasqal_log_error_simple(ds->world, RAPTOR_LOG_LEVEL_ERROR,
                              /* locator */ NULL,
                              "Invalid rdf syntax name %s ignored",
                              name);
      name = NULL;
    }
  }

  if(!name)
    name = "guess";

  /* parse iostr with parser and base_uri */
  parser = raptor_new_parser(ds->world->raptor_world_ptr, name);
  raptor_parser_set_statement_handler(parser, ds,
                                      rasqal_dataset_statement_handler);

  /* parse and store triples */
  raptor_parser_parse_uri(parser, uri, base_uri);

  raptor_free_parser(parser);

  return 0;
}


static rasqal_dataset_term_iterator*
rasqal_dataset_init_match_internal(rasqal_dataset* ds,
                                   rasqal_literal* subject,
                                   rasqal_literal* predicate,
                                   rasqal_literal* object)
{
  rasqal_dataset_term_iterator* iter;

  if(!ds)
    return NULL;
  
  iter = RASQAL_CALLOC(rasqal_dataset_term_iterator*, 1, sizeof(*iter));

  if(!iter)
    return NULL;

  iter->dataset = ds;
  
  iter->match.subject = subject;
  iter->match.predicate = predicate;
  iter->match.object = object;

  iter->cursor = NULL;

  if(!subject)
    iter->want = RASQAL_TRIPLE_SUBJECT;
  else if(!object)
    iter->want = RASQAL_TRIPLE_OBJECT;
  else if (!predicate)
    iter->want = RASQAL_TRIPLE_PREDICATE;
  else
    iter->want = RASQAL_GOOD_CAST(rasqal_triple_parts, 0);

  iter->parts = RASQAL_GOOD_CAST(unsigned int, RASQAL_TRIPLE_SPO) ^ iter->want;

  if(ds->base_uri_literal)
    iter->parts |= RASQAL_TRIPLE_ORIGIN;
  
  if(rasqal_dataset_term_iterator_next(iter)) {
    rasqal_free_dataset_term_iterator(iter);
    return NULL;
  }
  
  return iter;
}


/*
 * rasqal_free_dataset_term_iterator:
 * @iter: iterator
 *
 * INTERNAL - Destructor - destroy a dataset term iterator
 */
void
rasqal_free_dataset_term_iterator(rasqal_dataset_term_iterator* iter)
{
  if(!iter)
    return;
  
  RASQAL_FREE(rasqal_dataset_term_iterator, iter);
}


/*
 * rasqal_dataset_term_iterator_get:
 * @iter: rasqal dataset term iterator
 *
 * INTERNAL - Get the current literal term from the iterator
 *
 * Return value: literal or NULL on failure / iterator is exhausted
 */
rasqal_literal*
rasqal_dataset_term_iterator_get(rasqal_dataset_term_iterator* iter)
{
  if(!iter)
    return NULL;
  
  if(!iter->cursor)
    return NULL;

  if(iter->want == RASQAL_TRIPLE_SUBJECT)
    return iter->cursor->triple->subject;
  else if(iter->want == RASQAL_TRIPLE_PREDICATE)
    return iter->cursor->triple->predicate;
  else
    return iter->cursor->triple->object;
}


/*
 * rasqal_dataset_term_iterator_next:
 * @iter: rasqal dataset term iterator
 *
 * INTERNAL - Move the iterator to the next object
 *
 * Return value: non-0 on error or if the iterator is exhausted
 */
int
rasqal_dataset_term_iterator_next(rasqal_dataset_term_iterator* iter)
{
  if(!iter)
    return 1;
  
  while(1) { 
    if(iter->cursor)
      iter->cursor = iter->cursor->next;
    else
      iter->cursor = iter->dataset->head;
    
    if(!iter->cursor)
      break;

#ifdef RASQAL_DEBUG
    if(rasqal_get_debug_level() >= 3) {
      RASQAL_DEBUG1("Matching against triple: ");
      rasqal_triple_print(iter->cursor->triple, RASQAL_DEBUG_FH);
      fputc('\n', RASQAL_DEBUG_FH);
    }
#endif

    if(rasqal_raptor_triple_match(iter->dataset->world,
                                  iter->cursor->triple, &iter->match,
                                  iter->parts))
      return 0;
  }
  
  return 1;
}




/*
 * rasqal_dataset_get_triples_iterator:
 * @ds: dataset
 * @predicate: literal predicate
 * @object: literal object
 *
 * INTERNAL - Create an iterator to return all triples
 *
 * Return value: iterator or NULL on error or failure
 */
rasqal_dataset_triples_iterator*
rasqal_dataset_get_triples_iterator(rasqal_dataset* ds)
{
  rasqal_dataset_triples_iterator* ti;

  ti = RASQAL_CALLOC(rasqal_dataset_triples_iterator*, 1, sizeof(*ti));
  if(!ti)
    return NULL;

  ti->cursor = ds->head;
  
  return ti;
}


/*
 * rasqal_free_dataset_triples_iterator:
 * @ti: triples iterator
 *
 * INTERNAL - Destructor - destroy a dataset triples iterator
 */
void
rasqal_free_dataset_triples_iterator(rasqal_dataset_triples_iterator* ti)
{
  if(!ti)
    return;
  
  RASQAL_FREE(rasqal_dataset_triples_iterator, ti);
}


/*
 * rasqal_dataset_triples_iterator_get
 * @ti: dataset
 *
 * INTERNAL - Get current triple
 *
 * Return value: triple or NULL on end of list
 */
rasqal_triple*
rasqal_dataset_triples_iterator_get(rasqal_dataset_triples_iterator* ti)
{
  return ti->cursor ? ti->cursor->triple : NULL;
}


/*
 * rasqal_dataset_triples_iterator_next
 * @iter: dataset
 *
 * INTERNAL - Move to next current triple
 *
 * Return value: non-0 if done
 */
int
rasqal_dataset_triples_iterator_next(rasqal_dataset_triples_iterator* ti)
{
  ti->cursor = ti->cursor->next;
  return (ti->cursor == NULL);
}


/*
 * rasqal_dataset_get_sources_iterator:
 * @ds: dataset
 * @predicate: literal predicate
 * @object: literal object
 *
 * INTERNAL - Get the sources / subjects of all triples matching (?, @predicate, @object)
 *
 * Return value: iterator or NULL on error or failure
 */
rasqal_dataset_term_iterator*
rasqal_dataset_get_sources_iterator(rasqal_dataset* ds,
                                    rasqal_literal* predicate,
                                    rasqal_literal* object)
{
  if(!predicate || !object)
    return NULL;
  
  return rasqal_dataset_init_match_internal(ds, NULL, predicate, object);
}


/*
 * rasqal_dataset_get_targets_iterator:
 * @ds: dataset
 * @subject: literal subject
 * @object: literal object
 *
 * INTERNAL - Get the targets / objects of all triples matching (@subject, @predicate, ?)
 *
 * Return value: iterator or NULL on error or failure
 */
rasqal_dataset_term_iterator*
rasqal_dataset_get_targets_iterator(rasqal_dataset* ds,
                                    rasqal_literal* subject,
                                    rasqal_literal* predicate)
{
  if(!subject || !predicate)
    return NULL;
  
  return rasqal_dataset_init_match_internal(ds, subject, predicate, NULL);
}


/*
 * rasqal_dataset_get_source:
 * @ds: dataset
 * @predicate: literal predicate
 * @object: literal object
 *
 * INTERNAL - Get the first source / subject of the triple that matches (?, @predicate, @object)
 *
 * Return value: iterator or NULL on error or failure
 */
rasqal_literal*
rasqal_dataset_get_source(rasqal_dataset* ds,
                          rasqal_literal* predicate,
                          rasqal_literal* object)
{
  rasqal_literal *literal;
  
  rasqal_dataset_term_iterator* iter;
  
  iter = rasqal_dataset_get_sources_iterator(ds, predicate, object);
  if(!iter)
    return NULL;

  literal = rasqal_dataset_term_iterator_get(iter);

  rasqal_free_dataset_term_iterator(iter);
  return literal;
}


/*
 * rasqal_dataset_get_target:
 * @ds: dataset
 * @subject: literal subject
 * @object: literal object
 *
 * INTERNAL - Get the first target / object of the triple that matches (@subject, @predicate, ?)
 *
 * Return value: iterator or NULL on error or failure
 */
rasqal_literal*
rasqal_dataset_get_target(rasqal_dataset* ds,
                          rasqal_literal* subject,
                          rasqal_literal* predicate)
{
  rasqal_literal *literal;
  
  rasqal_dataset_term_iterator* iter;
  
  iter = rasqal_dataset_get_targets_iterator(ds, subject, predicate);
  if(!iter)
    return NULL;

  literal = rasqal_dataset_term_iterator_get(iter);

  rasqal_free_dataset_term_iterator(iter);
  return literal;
}


/*
 * rasqal_dataset_print:
 * @ds: #rasqal_dataset object.
 * @fh: The FILE* handle to print to.
 *
 * INTERNAL - Print a Rasqal dataset in a debug format.
 *
 * The print debug format may change in any release.
 *
 * Return value: non-0 on failure
 **/
int
rasqal_dataset_print(rasqal_dataset* ds, FILE *fh)
{
  rasqal_dataset_triples_iterator* ti;

  ti = rasqal_dataset_get_triples_iterator(ds);
  while(1) {
    rasqal_triple* triple;

    triple = rasqal_dataset_triples_iterator_get(ti);
    if(!triple)
      break;

    fputs("Triple ", fh);
    rasqal_triple_print(triple, fh);
    fputc('\n', fh);

    if(rasqal_dataset_triples_iterator_next(ti))
      break;
  }
  rasqal_free_dataset_triples_iterator(ti);

  return 0;
}
