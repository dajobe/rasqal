/* -*- Mode: c; c-basic-offset: 2 -*-
 *
 * rasqal_query_large_test.c - Rasqal tests for queries with large triple blocks
 *
 * Copyright (C) 2026, David Beckett http://www.dajobe.org/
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
 * Checks that SPARQL triple blocks, object lists and predicate lists
 * larger than the default bison parser stack depth (10000) parse and
 * keep their triples in order.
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


#ifndef RASQAL_QUERY_SPARQL
int
main(int argc, char **argv) {
  const char *program = rasqal_basename(argv[0]);
  fprintf(stderr, "%s: SPARQL query language not available, skipping test\n",
          program);
  return 0;
}
#else

#define QUERY_LANGUAGE "sparql"
#define BASE_URI "http://example.org/"

/* Each item uses two or three parser stack entries with a
 * right-recursive grammar, so this is well past the old limits of
 * about 5000 triples or objects and 4000 predicates.
 */
#define TRIPLES_COUNT 20000

/* Upper bound on the length of one generated item, including the
 * separator
 */
#define TRIPLE_MAX_LEN 80

/* In predicate lists with a trailing '.', use ';;' after every this many
 * pairs
 */
#define DOUBLE_SEMICOLON_EVERY 100


/*
 * BLOCK_TRIPLES: one triple per subject <sN> <p> "N" .
 * BLOCK_OBJECTS: one object list <s> <p> "0", "1", ...
 * BLOCK_PREDICATES: one predicate list <s> <p0> "0"; <p1> "1"; ...
 */
typedef enum {
  BLOCK_TRIPLES,
  BLOCK_OBJECTS,
  BLOCK_PREDICATES
} large_block_style;


typedef enum {
  CHECK_WHERE,
  CHECK_CONSTRUCT,
  CHECK_INSERT,
  CHECK_DELETE_INSERT
} large_check_type;


/*
 * The query is prefix + BLOCK + suffix, or prefix + BLOCK + middle +
 * BLOCK + suffix when middle is not NULL.
 */
typedef struct {
  const char* name;
  large_block_style style;
  const char* prefix;
  const char* middle;
  const char* suffix;
  large_check_type check;
} large_query_test;


static const large_query_test large_query_tests[] = {
  { "SELECT WHERE", BLOCK_TRIPLES,
    "SELECT * WHERE { ", NULL, " }",
    CHECK_WHERE },
  { "CONSTRUCT", BLOCK_TRIPLES,
    "CONSTRUCT { ", " } WHERE { ", " }",
    CHECK_CONSTRUCT },
  { "INSERT DATA", BLOCK_TRIPLES,
    "INSERT DATA { ", NULL, " }",
    CHECK_INSERT },
  { "INSERT DATA GRAPH", BLOCK_TRIPLES,
    "INSERT DATA { GRAPH <http://example.org/g> { ", NULL, " } }",
    CHECK_INSERT },
  { "INSERT WHERE", BLOCK_TRIPLES,
    "INSERT { ", NULL, " } WHERE { ?s ?p ?o }",
    CHECK_INSERT },
  { "WITH DELETE INSERT", BLOCK_TRIPLES,
    "WITH <http://example.org/g> DELETE { ", " } INSERT { ",
    " } WHERE { ?s ?p ?o }",
    CHECK_DELETE_INSERT },
  { "SELECT WHERE object list", BLOCK_OBJECTS,
    "SELECT * WHERE { ", NULL, " }",
    CHECK_WHERE },
  { "CONSTRUCT object list", BLOCK_OBJECTS,
    "CONSTRUCT { ", " } WHERE { ", " }",
    CHECK_CONSTRUCT },
  { "INSERT DATA object list", BLOCK_OBJECTS,
    "INSERT DATA { ", NULL, " }",
    CHECK_INSERT },
  { "SELECT WHERE predicate list", BLOCK_PREDICATES,
    "SELECT * WHERE { ", NULL, " }",
    CHECK_WHERE },
  { "CONSTRUCT predicate list", BLOCK_PREDICATES,
    "CONSTRUCT { ", " } WHERE { ", " }",
    CHECK_CONSTRUCT },
  { "INSERT DATA predicate list", BLOCK_PREDICATES,
    "INSERT DATA { ", NULL, " }",
    CHECK_INSERT }
};

#define LARGE_QUERY_TESTS_COUNT \
  (sizeof(large_query_tests) / sizeof(large_query_tests[0]))


/*
 * make_triples_block:
 * @style: block style
 * @count: number of triples
 * @trailing_dot: non-0 to end the block with a '.'
 *
 * Make a block of @count triples in @style. Item N has subject
 * http://example.org/sN, object "N" or predicate http://example.org/pN
 * for the triples, objects or predicates styles respectively.
 *
 * Return value: new string or NULL on failure
 */
static char*
make_triples_block(large_block_style style, int count, int trailing_dot)
{
  size_t size;
  size_t offset = 0;
  char* block;
  int i;
  int len;

  size = RASQAL_GOOD_CAST(size_t, count) * TRIPLE_MAX_LEN + TRIPLE_MAX_LEN;
  block = RASQAL_MALLOC(char*, size);
  if(!block)
    return NULL;

  if(style != BLOCK_TRIPLES) {
    len = raptor_snprintf(block, size, "<http://example.org/s> %s",
                          (style == BLOCK_OBJECTS) ?
                          "<http://example.org/p> " : "");
    offset = RASQAL_GOOD_CAST(size_t, len);
  }

  for(i = 0; i < count; i++) {
    int last = (i == count - 1);
    const char* separator;

    switch(style) {
      case BLOCK_OBJECTS:
        separator = last ? (trailing_dot ? " ." : "") : ", ";
        len = raptor_snprintf(block + offset, size - offset, "\"%d\"%s",
                              i, separator);
        break;

      case BLOCK_PREDICATES:
        /* the trailing '.' variant also checks repeated ';' */
        if(last)
          separator = trailing_dot ? " ; ." : "";
        else if(trailing_dot && !((i + 1) % DOUBLE_SEMICOLON_EVERY))
          separator = " ;; ";
        else
          separator = " ; ";
        len = raptor_snprintf(block + offset, size - offset,
                              "<http://example.org/p%d> \"%d\"%s",
                              i, i, separator);
        break;

      case BLOCK_TRIPLES:
      default:
        separator = (last && !trailing_dot) ? "" : " . ";
        len = raptor_snprintf(block + offset, size - offset,
                              "<http://example.org/s%d> "
                              "<http://example.org/p> \"%d\"%s",
                              i, i, separator);
        break;
    }

    if(len < 0 || RASQAL_GOOD_CAST(size_t, len) >= size - offset) {
      RASQAL_FREE(char*, block);
      return NULL;
    }
    offset += RASQAL_GOOD_CAST(size_t, len);
  }
  block[offset] = '\0';

  return block;
}


/*
 * make_query_string:
 * @test: test
 * @block: triples block
 *
 * Make the query string for @test with @block inserted
 *
 * Return value: new string or NULL on failure
 */
static unsigned char*
make_query_string(const large_query_test* test, const char* block)
{
  size_t block_len = strlen(block);
  size_t len;
  char* query_string;
  char* p;

  len = strlen(test->prefix) + block_len + strlen(test->suffix);
  if(test->middle)
    len += strlen(test->middle) + block_len;

  query_string = RASQAL_MALLOC(char*, len + 1);
  if(!query_string)
    return NULL;

  p = query_string;
  memcpy(p, test->prefix, strlen(test->prefix));
  p += strlen(test->prefix);
  memcpy(p, block, block_len);
  p += block_len;
  if(test->middle) {
    memcpy(p, test->middle, strlen(test->middle));
    p += strlen(test->middle);
    memcpy(p, block, block_len);
    p += block_len;
  }
  memcpy(p, test->suffix, strlen(test->suffix));
  p += strlen(test->suffix);
  *p = '\0';

  return RASQAL_GOOD_CAST(unsigned char*, query_string);
}


/*
 * check_triples:
 * @program: program name
 * @label: test label for messages
 * @what: name of the triples sequence for messages
 * @style: block style the triples were made from
 * @seq: sequence of #rasqal_triple
 * @count: expected number of triples
 *
 * Check @seq has @count triples and the first and last are in order,
 * using the term of each triple that varies in @style.
 *
 * Return value: non-0 on failure
 */
static int
check_triples(const char* program, const char* label, const char* what,
              large_block_style style, raptor_sequence* seq, int count)
{
  int size;
  int indexes[2];
  int i;
  const char* term_name;
  const char* expected_prefix;

  switch(style) {
    case BLOCK_OBJECTS:
      term_name = "object";
      expected_prefix = "";
      break;

    case BLOCK_PREDICATES:
      term_name = "predicate";
      expected_prefix = BASE_URI "p";
      break;

    case BLOCK_TRIPLES:
    default:
      term_name = "subject";
      expected_prefix = BASE_URI "s";
      break;
  }

  if(!seq) {
    fprintf(stderr, "%s: %s: no %s triples\n", program, label, what);
    return 1;
  }

  size = raptor_sequence_size(seq);
  if(size != count) {
    fprintf(stderr, "%s: %s: got %d %s triples, expected %d\n",
            program, label, size, what, count);
    return 1;
  }

  indexes[0] = 0;
  indexes[1] = count - 1;
  for(i = 0; i < 2; i++) {
    rasqal_triple* t;
    rasqal_literal* term = NULL;
    const unsigned char* value = NULL;
    char expected[64];

    t = (rasqal_triple*)raptor_sequence_get_at(seq, indexes[i]);
    if(t) {
      if(style == BLOCK_OBJECTS)
        term = t->object;
      else if(style == BLOCK_PREDICATES)
        term = t->predicate;
      else
        term = t->subject;
    }
    if(term)
      value = rasqal_literal_as_string(term);

    raptor_snprintf(expected, sizeof(expected), "%s%d", expected_prefix,
                    indexes[i]);

    if(!value || strcmp(RASQAL_GOOD_CAST(const char*, value), expected)) {
      fprintf(stderr, "%s: %s: %s triple %d has %s %s, expected %s\n",
              program, label, what, indexes[i], term_name,
              value ? RASQAL_GOOD_CAST(const char*, value) : "NULL",
              expected);
      return 1;
    }
  }

  return 0;
}


/*
 * run_large_query_test:
 * @world: rasqal world
 * @program: program name
 * @base_uri: base URI
 * @test: test
 * @trailing_dot: non-0 to end each triples block with a '.'
 *
 * Prepare one large query and check its triples
 *
 * Return value: non-0 on failure
 */
static int
run_large_query_test(rasqal_world* world, const char* program,
                     raptor_uri* base_uri, const large_query_test* test,
                     int trailing_dot)
{
  char label[64];
  char* block = NULL;
  unsigned char* query_string = NULL;
  rasqal_query* query = NULL;
  rasqal_update_operation* update;
  int rc = 1;

  raptor_snprintf(label, sizeof(label), "%s (%s trailing '.')", test->name,
                  trailing_dot ? "with" : "without");

  block = make_triples_block(test->style, TRIPLES_COUNT, trailing_dot);
  if(!block) {
    fprintf(stderr, "%s: %s: cannot make triples block\n", program, label);
    goto tidy;
  }

  query_string = make_query_string(test, block);
  if(!query_string) {
    fprintf(stderr, "%s: %s: cannot make query string\n", program, label);
    goto tidy;
  }

  query = rasqal_new_query(world, QUERY_LANGUAGE, NULL);
  if(!query) {
    fprintf(stderr, "%s: %s: creating %s query failed\n", program, label,
            QUERY_LANGUAGE);
    goto tidy;
  }

  if(rasqal_query_prepare(query, query_string, base_uri)) {
    fprintf(stderr, "%s: %s: query prepare failed\n", program, label);
    goto tidy;
  }

  switch(test->check) {
    case CHECK_WHERE:
      if(check_triples(program, label, "WHERE", test->style,
                       rasqal_query_get_triple_sequence(query),
                       TRIPLES_COUNT))
        goto tidy;
      break;

    case CHECK_CONSTRUCT:
      if(check_triples(program, label, "CONSTRUCT", test->style,
                       rasqal_query_get_construct_triples_sequence(query),
                       TRIPLES_COUNT))
        goto tidy;
      if(check_triples(program, label, "WHERE", test->style,
                       rasqal_query_get_triple_sequence(query),
                       TRIPLES_COUNT))
        goto tidy;
      break;

    case CHECK_INSERT:
    case CHECK_DELETE_INSERT:
      update = rasqal_query_get_update_operation(query, 0);
      if(!update) {
        fprintf(stderr, "%s: %s: no update operation\n", program, label);
        goto tidy;
      }
      if(check_triples(program, label, "INSERT", test->style,
                       update->insert_templates, TRIPLES_COUNT))
        goto tidy;
      if(test->check == CHECK_DELETE_INSERT &&
         check_triples(program, label, "DELETE", test->style,
                       update->delete_templates, TRIPLES_COUNT))
        goto tidy;
      break;
  }

  printf("%s: %s: OK\n", program, label);
  rc = 0;

  tidy:
  if(query)
    rasqal_free_query(query);
  if(query_string)
    RASQAL_FREE(char*, query_string);
  if(block)
    RASQAL_FREE(char*, block);

  return rc;
}


int
main(int argc, char **argv) {
  const char *program = rasqal_basename(argv[0]);
  rasqal_world *world;
  raptor_uri *base_uri = NULL;
  unsigned int i;
  int failures = 0;

  world = rasqal_new_world();
  if(!world || rasqal_world_open(world)) {
    fprintf(stderr, "%s: rasqal_world init failed\n", program);
    return 1;
  }

  base_uri = raptor_new_uri(rasqal_world_get_raptor(world),
                            RASQAL_GOOD_CAST(const unsigned char*, BASE_URI));
  if(!base_uri) {
    fprintf(stderr, "%s: cannot create base URI\n", program);
    rasqal_free_world(world);
    return 1;
  }

  for(i = 0; i < LARGE_QUERY_TESTS_COUNT; i++) {
    int trailing_dot;

    for(trailing_dot = 1; trailing_dot >= 0; trailing_dot--)
      failures += run_large_query_test(world, program, base_uri,
                                       &large_query_tests[i], trailing_dot);
  }

  raptor_free_uri(base_uri);
  rasqal_free_world(world);

  if(failures)
    fprintf(stderr, "%s: %d test(s) FAILED\n", program, failures);

  return failures ? 1 : 0;
}

#endif
