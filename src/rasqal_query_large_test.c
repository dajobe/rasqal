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
 * Checks that SPARQL triple blocks larger than the default bison parser
 * stack depth (10000) parse and keep their triples in order.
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

/* Each triple uses two parser stack entries with a right-recursive
 * grammar, so this is well past the old limit of about 5000 triples.
 */
#define TRIPLES_COUNT 20000

/* Upper bound on the length of one generated triple, including the
 * separator
 */
#define TRIPLE_MAX_LEN 80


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
  const char* prefix;
  const char* middle;
  const char* suffix;
  large_check_type check;
} large_query_test;


static const large_query_test large_query_tests[] = {
  { "SELECT WHERE",
    "SELECT * WHERE { ", NULL, " }",
    CHECK_WHERE },
  { "CONSTRUCT",
    "CONSTRUCT { ", " } WHERE { ", " }",
    CHECK_CONSTRUCT },
  { "INSERT DATA",
    "INSERT DATA { ", NULL, " }",
    CHECK_INSERT },
  { "INSERT DATA GRAPH",
    "INSERT DATA { GRAPH <http://example.org/g> { ", NULL, " } }",
    CHECK_INSERT },
  { "INSERT WHERE",
    "INSERT { ", NULL, " } WHERE { ?s ?p ?o }",
    CHECK_INSERT },
  { "WITH DELETE INSERT",
    "WITH <http://example.org/g> DELETE { ", " } INSERT { ",
    " } WHERE { ?s ?p ?o }",
    CHECK_DELETE_INSERT }
};

#define LARGE_QUERY_TESTS_COUNT \
  (sizeof(large_query_tests) / sizeof(large_query_tests[0]))


/*
 * make_triples_block:
 * @count: number of triples
 * @trailing_dot: non-0 to end the block with a '.'
 *
 * Make a block of @count triples with subjects http://example.org/sN
 *
 * Return value: new string or NULL on failure
 */
static char*
make_triples_block(int count, int trailing_dot)
{
  size_t size;
  size_t offset = 0;
  char* block;
  int i;

  size = RASQAL_GOOD_CAST(size_t, count) * TRIPLE_MAX_LEN + 1;
  block = RASQAL_MALLOC(char*, size);
  if(!block)
    return NULL;

  for(i = 0; i < count; i++) {
    int last = (i == count - 1);
    int len;

    len = snprintf(block + offset, size - offset,
                   "<http://example.org/s%d> <http://example.org/p> \"%d\"%s",
                   i, i, (last && !trailing_dot) ? "" : " . ");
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
 * @seq: sequence of #rasqal_triple
 * @count: expected number of triples
 *
 * Check @seq has @count triples and the first and last are in order
 *
 * Return value: non-0 on failure
 */
static int
check_triples(const char* program, const char* label, const char* what,
              raptor_sequence* seq, int count)
{
  int size;
  int indexes[2];
  int i;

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
    const unsigned char* subject;
    char expected[64];

    t = (rasqal_triple*)raptor_sequence_get_at(seq, indexes[i]);
    snprintf(expected, sizeof(expected), BASE_URI "s%d", indexes[i]);
    subject = t ? rasqal_literal_as_string(t->subject) : NULL;
    if(!subject ||
       strcmp(RASQAL_GOOD_CAST(const char*, subject), expected)) {
      fprintf(stderr, "%s: %s: %s triple %d has subject %s, expected %s\n",
              program, label, what, indexes[i],
              subject ? RASQAL_GOOD_CAST(const char*, subject) : "NULL",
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

  snprintf(label, sizeof(label), "%s (%s trailing '.')", test->name,
           trailing_dot ? "with" : "without");

  block = make_triples_block(TRIPLES_COUNT, trailing_dot);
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
      if(check_triples(program, label, "WHERE",
                       rasqal_query_get_triple_sequence(query),
                       TRIPLES_COUNT))
        goto tidy;
      break;

    case CHECK_CONSTRUCT:
      if(check_triples(program, label, "CONSTRUCT",
                       rasqal_query_get_construct_triples_sequence(query),
                       TRIPLES_COUNT))
        goto tidy;
      if(check_triples(program, label, "WHERE",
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
      if(check_triples(program, label, "INSERT", update->insert_templates,
                       TRIPLES_COUNT))
        goto tidy;
      if(test->check == CHECK_DELETE_INSERT &&
         check_triples(program, label, "DELETE", update->delete_templates,
                       TRIPLES_COUNT))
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
