/* -*- Mode: c; c-basic-offset: 2 -*-
 *
 * rasqal_triples_test.c - Rasqal RDF Query Triple Patterns Tests
 *
 * Copyright (C) 2009, David Beckett http://www.dajobe.org/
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


#define DATA_FILE_NAME (const unsigned char*)"triples.ttl"

#ifdef RASQAL_QUERY_SPARQL
static int
test_stored_ask(rasqal_world *world, raptor_uri *base_uri,
                const char *text, int expected)
{
  rasqal_query *query = rasqal_new_query(world, "sparql", NULL);
  rasqal_query_results *results = NULL;
  int failed = 1;

  if(query && !rasqal_query_prepare(query, (const unsigned char*)text,
                                    base_uri)) {
    rasqal_query_set_store_results(query, 1);
    results = rasqal_query_execute(query);
    if(results)
      failed = rasqal_query_results_get_boolean(results) != expected;
  }
  if(failed)
    fprintf(stderr, "Stored ASK failed for %s\n", text);
  if(results)
    rasqal_free_query_results(results);
  if(query)
    rasqal_free_query(query);
  return failed;
}


/*
DAWG basic/list-4.rql test flattened to show triple patterns not
just collections but triples, bnode renamed to be more readable.
The triple patterns are not reordered so execution should be identical.

The SPARQL query finds all list patterns where:
- :x has a predicate ?p that points to a list
- The list has at least two elements with values ?v and ?w
- The list structure follows RDF collection pattern (rdf:first, rdf:rest)

Expected answer is 2 rows:
1. p = <http://example.org/ns#list2>, v = 11, w = 22 (two element list)
2. p = <http://example.org/ns#list3>, v = 111, w = 222 (first two elements of three element list)  

The query pattern finds lists with at least 2 elements, matching the first pair:
- :x ?p _:node1 . _:node1 rdf:first ?v . _:node1 rdf:rest _:node2 . _:node2 rdf:first ?w

This only matches from the list head (:x ?p _:node1), so only the first consecutive 
pair in each list. list1 has only one element so no match.

Original query:
 SELECT ?p ?v ?w
 { :x ?p (?v ?w) . }
*/
#define QUERY_LANGUAGE "sparql"
#define QUERY_FORMAT " \
PREFIX : <http://example.org/ns#> \
PREFIX rdf: <http://www.w3.org/1999/02/22-rdf-syntax-ns#> \
SELECT ?p ?v ?w \
{ \
   :x ?p _:node1 . \
   _:node1 rdf:first ?v . \
   _:node1 rdf:rest  _:node2 . \
   _:node2 rdf:first ?w . \
} \
"
#else
#ifdef RASQAL_QUERY_RDQL
#define QUERY_LANGUAGE "rdql"
#define QUERY_FORMAT "SELECT ?p, ?v, ?w \
         WHERE \
         (?p, ?v, ?w) USING \
         rdf FOR <http://www.w3.org/1999/02/22-rdf-syntax-ns#>, \
         ex FOR <http://example.org/ns#>"
#else
#define NO_QUERY_LANGUAGE
#endif
#endif

#define EXPECTED_RESULTS_COUNT 2  /* Lists with at least 2 elements, starting from the head */

#ifdef RASQAL_QUERY_SPARQL
/* Join on both blank nodes and rdf:nil. The three lists ending in rdf:nil
 * must each match all three final elements, in their original order. */
static int
test_list_joins(rasqal_world *world, raptor_uri *base_uri)
{
  const unsigned char *text = (const unsigned char*)
    "PREFIX rdf: <http://www.w3.org/1999/02/22-rdf-syntax-ns#> "
    "SELECT ?v ?w FROM <> WHERE {"
    " ?n rdf:rest ?tail . ?n rdf:first ?v ."
    " ?other rdf:rest ?tail . ?other rdf:first ?w }";
  static const int expected[][2] = {
    {1, 1}, {1, 22}, {1, 333}, {11, 11},
    {22, 1}, {22, 22}, {22, 333}, {111, 111}, {222, 222},
    {333, 1}, {333, 22}, {333, 333}
  };
  const size_t rows = sizeof(expected) / sizeof(expected[0]);
  rasqal_query *query = rasqal_new_query(world, QUERY_LANGUAGE, NULL);
  rasqal_query_results *results = NULL;
  size_t row = 0;
  int failed = 1;

  if(!query || rasqal_query_prepare(query, text, base_uri))
    goto done;
  results = rasqal_query_execute(query);
  if(!results)
    goto done;
  while(!rasqal_query_results_finished(results)) {
    int i;
    if(row >= rows)
      goto done;
    for(i = 0; i < 2; i++) {
      rasqal_literal *v = rasqal_query_results_get_binding_value(results, i);
      int error = 0;
      if(!v || rasqal_literal_as_integer(v, &error) != expected[row][i] || error)
        goto done;
    }
    row++;
    rasqal_query_results_next(results);
  }
  failed = row != rows;

  done:
  if(failed)
    fprintf(stderr, "List join failed after %lu rows\n", (unsigned long)row);
  if(results)
    rasqal_free_query_results(results);
  if(query)
    rasqal_free_query(query);
  return failed;
}
#endif


#ifdef NO_QUERY_LANGUAGE
int
main(int argc, char **argv) {
  const char *program = rasqal_basename(argv[0]);
  fprintf(stderr, "%s: No supported query language available, skipping test\n", program);
  return(0);
}
#else

int
main(int argc, char **argv) {
  const char *program = rasqal_basename(argv[0]);
  rasqal_query *query = NULL;
  rasqal_query_results *results = NULL;
  raptor_uri *base_uri = NULL;
  unsigned char *data_dir_string = NULL;
  raptor_uri* data_dir_uri = NULL;

  const char *query_language_name = QUERY_LANGUAGE;
  const unsigned char *query_string = (const unsigned char*)QUERY_FORMAT;
  int count;
  rasqal_world *world;
  raptor_uri *data_file_uri = NULL;
  rasqal_data_graph* dg = NULL;
  int rc = 0;

  if(argc < 2) {
    fprintf(stderr, "USAGE: %s: [DATA-DIRECTORY]\n", program);
    return(1);
  }

  world = rasqal_new_world();
  if(!world || rasqal_world_open(world)) {
    fprintf(stderr, "%s: rasqal_world init failed\n", program);
    return(1);
  }

  data_dir_string = raptor_uri_filename_to_uri_string(argv[1]);
  data_dir_uri = raptor_new_uri(world->raptor_world_ptr, data_dir_string);

  /* Ensure the data directory URI ends with a slash for proper
   * relative URI resolution
   */
  if(data_dir_string[strlen((char*)data_dir_string) - 1] != '/') {
    unsigned char *new_uri_string = RASQAL_MALLOC(unsigned char*, strlen((char*)data_dir_string) + 2);
    sprintf((char*)new_uri_string, "%s/", data_dir_string);
    raptor_free_uri(data_dir_uri);
    data_dir_uri = raptor_new_uri(world->raptor_world_ptr, new_uri_string);
    raptor_free_memory(new_uri_string);
  }
  if(!data_dir_uri) {
    fprintf(stderr, "%s: creating data dir uri from '%s' FAILED\n", program,
            data_dir_string);
    rc = 1;
    goto tidy;
  }

  /* Use the data directory as the base URI for the query */
  base_uri = raptor_uri_copy(data_dir_uri);

  query = rasqal_new_query(world, query_language_name, NULL);
  if(!query) {
    fprintf(stderr, "%s: creating query in language %s FAILED\n", program,
            query_language_name);
    rc = 1;
    goto tidy;
  }

  printf("%s: preparing %s query\n", program, query_language_name);

  if(rasqal_query_prepare(query, query_string, base_uri)) {
    fprintf(stderr, "%s: %s query prepare FAILED\n", program, 
            query_language_name);
    return(1);
  }

#ifdef RAPTOR_V2_AVAILABLE
  data_file_uri = raptor_new_uri_relative_to_base(world->raptor_world_ptr,
                                                  data_dir_uri,
                                                  DATA_FILE_NAME);
#else
  data_file_uri = raptor_new_uri_relative_to_base(data_dir_uri, DATA_FILE_NAME);
#endif
  if(!data_file_uri) {
    fprintf(stderr, "%s: creating data file URI for dir %s FAILED\n", program,
            raptor_uri_as_string(data_dir_uri));
    rc = 1;
    goto tidy;
  }

#ifdef RASQAL_QUERY_SPARQL
  rc |= test_list_joins(world, data_file_uri);
  rc |= test_stored_ask(world, data_file_uri,
      "PREFIX : <http://example.org/ns#> "
      "ASK FROM <> WHERE { :x :list1 ?a . :x :list2 ?b . "
      ":x :list3 ?c . :x :list0 () }", 1);
  rc |= test_stored_ask(world, data_file_uri,
      "PREFIX : <http://example.org/ns#> "
      "ASK FROM <> WHERE { :x :list1 ?a . :x :list2 ?b . "
      ":x :list3 ?c . :x :list1 () }", 0);
  rc |= test_stored_ask(world, data_file_uri,
      "ASK FROM <> WHERE { ?s <http://example.org/ns#list1> ?o }", 1);
  rc |= test_stored_ask(world, data_file_uri,
      "ASK FROM <> WHERE { ?s <urn:missing> ?o }", 0);
  rc |= test_stored_ask(world, data_file_uri,
      "ASK FROM <> WHERE { { ?s <urn:missing> ?o } UNION "
      "{ ?s <http://example.org/ns#list1> ?o } }", 1);
#endif

  dg = rasqal_new_data_graph_from_uri(world,
                                      /* source URI */ data_file_uri,
                                      /* name URI */ NULL,
                                      RASQAL_DATA_GRAPH_BACKGROUND,
                                      NULL, NULL, NULL);
  rasqal_query_add_data_graph(query, dg);

  raptor_free_uri(data_file_uri);
  data_file_uri = NULL;

  printf("%s: executing query\n", program);
  results = rasqal_query_execute(query);
  if(!results) {
    fprintf(stderr, "%s: query execution FAILED\n", program);
    rc = 1;
    goto tidy;
  }

  count = 0;
  while(results && !rasqal_query_results_finished(results)) {
    int i;
    for(i = 0; i < rasqal_query_results_get_bindings_count(results); i++) {
      const unsigned char *name = rasqal_query_results_get_binding_name(results, i);
      rasqal_literal *value = rasqal_query_results_get_binding_value(results, i);

      printf("result %d: variable %s=", count+1, (char*)name);
      rasqal_literal_print(value, stdout);
      putchar('\n');
    }
    rasqal_query_results_next(results);
    count++;
  }
  if(results)
    rasqal_free_query_results(results);
  if(count != EXPECTED_RESULTS_COUNT) {
    fprintf(stderr, "%s: query execution returned %d results, expected %d\n",
            program, count, EXPECTED_RESULTS_COUNT);
    rc = 1;
    goto tidy;
  }

  tidy:
  if(query)
    rasqal_free_query(query);
  if(data_dir_uri)
    raptor_free_uri(data_dir_uri);
  if(data_dir_string)
    raptor_free_memory(data_dir_string);
  if(base_uri)
    raptor_free_uri(base_uri);

  rasqal_free_world(world);

  return rc;
}

#endif
