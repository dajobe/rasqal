/* -*- Mode: c; c-basic-offset: 2 -*-
 *
 * rasqal_stored_graph_test.c - Tests of stored results of graph type
 *
 * Copyright (C) 2027, David Beckett http://www.dajobe.org/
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

#include "rasqal.h"
#include "rasqal_internal.h"

/* Query results of graph type store solution rows after executing CONSTRUCT
 * or DESCRIBE but triples after loading a graph. */

#define ROWS "{ VALUES (?s ?o) { (<urn:a> 1) (<urn:a> 2) (<urn:b> 3) } } "
#define CONSTRUCT_QUERY "CONSTRUCT { ?s <urn:p> ?o } WHERE " ROWS
#define DESCRIBE_QUERY "DESCRIBE ?s WHERE " ROWS

static const struct {
  const char* query;
  const char* objects; /* of the triples, which are one character each */
} queries[] = {
  /* DESCRIBE gives no triples */
  { DESCRIBE_QUERY, "" },
  { DESCRIBE_QUERY "ORDER BY ?s", "" },
  { DESCRIBE_QUERY "ORDER BY ?s LIMIT 1 OFFSET 1", "" },
  { DESCRIBE_QUERY "GROUP BY ?s", "" },
  { DESCRIBE_QUERY "GROUP BY ?s ORDER BY ?s", "" },
  { DESCRIBE_QUERY "GROUP BY ?s HAVING (COUNT(?o) > 1) ORDER BY COUNT(?o)",
    "" },
  { "DESCRIBE * WHERE " ROWS "ORDER BY ?s", "" },
  { "DESCRIBE <urn:a> ?s WHERE " ROWS "ORDER BY ?s", "" },

  { CONSTRUCT_QUERY, "123" },
  { CONSTRUCT_QUERY "ORDER BY DESC(?o)", "321" },
  { CONSTRUCT_QUERY "ORDER BY DESC(?o) LIMIT 1 OFFSET 1", "2" },
  { NULL, NULL }
};

#define GRAPH1 "<urn:s> <urn:p> \"x\" . <urn:s> <urn:p> \"y\" ."
#define GRAPH2 "<urn:s> <urn:p> \"z\" ."


static void
count_error(void* user_data, raptor_log_message* message)
{
  if(message->level >= RAPTOR_LOG_LEVEL_ERROR)
    (*(int*)user_data)++;
}


/* Returns non-0 if the remaining triples do not have the expected objects */
static int
check_triples(rasqal_query_results* results, const char* expected)
{
  char got[16];
  size_t count = 0;

  while(count < sizeof(got) - 1) {
    raptor_statement* triple = rasqal_query_results_get_triple(results);

    if(!triple)
      break;
    got[count++] = (triple->object->type == RAPTOR_TERM_TYPE_LITERAL) ?
                   (char)triple->object->value.literal.string[0] : '?';
    if(rasqal_query_results_next_triple(results))
      break;
  }
  got[count] = '\0';

  /* They must also stay at the end */
  if(!strcmp(got, expected) && !rasqal_query_results_get_triple(results) &&
     rasqal_query_results_next_triple(results))
    return 0;
  fprintf(stderr, "Expected objects '%s' got '%s'\n", expected, got);
  return 1;
}


static int
load_graph(rasqal_world* world, rasqal_query_results* results,
           const char* graph)
{
  raptor_world* rworld = rasqal_world_get_raptor(world);
  raptor_iostream* iostr;
  raptor_uri* base;
  int rc = 1;

  base = raptor_new_uri(rworld, (const unsigned char*)"http://example.org/");
  iostr = raptor_new_iostream_from_string(rworld,
                                          RASQAL_GOOD_CAST(void*, graph),
                                          strlen(graph));
  if(base && iostr)
    rc = rasqal_query_results_load_graph_iostream(results, "turtle", iostr,
                                                  base);
  if(iostr)
    raptor_free_iostream(iostr);
  if(base)
    raptor_free_uri(base);
  return rc;
}


static rasqal_query*
new_query(rasqal_world* world, const char* string)
{
  rasqal_query* query = rasqal_new_query(world, "sparql", NULL);

  if(query &&
     rasqal_query_prepare(query, (const unsigned char*)string, NULL)) {
    rasqal_free_query(query);
    query = NULL;
  }
  return query;
}


/* Execute a query, storing its results or not.  Reading the triples must
 * give the same answer either way. */
static int
test_query(rasqal_world* world, const char* string, const char* expected,
           int store, int distinct)
{
  rasqal_query* query = new_query(world, string);
  rasqal_query_results* results = NULL;
  int is_stored;
  int failed = 1;

  if(!query)
    goto tidy;
  rasqal_query_set_store_results(query, store);
  if(distinct)
    rasqal_query_set_distinct(query, 1);

  results = rasqal_query_execute(query);
  if(!results || !rasqal_query_results_is_graph(results) ||
     check_triples(results, expected))
    goto tidy;

  /* ORDER BY stores the rows too */
  is_stored = store || strstr(string, "ORDER BY") != NULL;
  if(is_stored) {
    /* Triples must not be added to the rows */
    if(!load_graph(world, results, GRAPH1)) {
      fputs("Loaded a graph into stored rows\n", stderr);
      goto tidy;
    }
  }

  /* Only stored results can be rewound */
  if((rasqal_query_results_rewind(results) == 0) != is_stored) {
    fputs("Wrong result of rewinding\n", stderr);
    goto tidy;
  }
  failed = is_stored && check_triples(results, expected);

  tidy:
  if(results)
    rasqal_free_query_results(results);
  if(query)
    rasqal_free_query(query);
  if(failed)
    fprintf(stderr, "FAILED (store %d, distinct %d): %s\n", store, distinct,
            string);
  return failed;
}


/* Results that are not from executing a query must use only the triples
 * loaded into them, whichever query they refer to. */
static int
test_loaded_graph(rasqal_world* world, const char* string)
{
  rasqal_query* query = NULL;
  rasqal_query_results* results = NULL;
  rasqal_row* row = NULL;
  int failed = 1;

  if(string) {
    query = new_query(world, string);
    if(!query)
      goto tidy;
  }
  results = rasqal_new_query_results2(world, query,
                                      RASQAL_QUERY_RESULTS_GRAPH);
  if(!results || load_graph(world, results, GRAPH1) ||
     check_triples(results, "xy"))
    goto tidy;

  /* Add to the graph and read it all, then from the middle */
  if(load_graph(world, results, GRAPH2) ||
     rasqal_query_results_rewind(results) || check_triples(results, "xyz") ||
     rasqal_query_results_rewind(results) ||
     !rasqal_query_results_get_triple(results) ||
     rasqal_query_results_next_triple(results) ||
     check_triples(results, "yz"))
    goto tidy;

  /* There are no rows to read, sort or add to */
  row = rasqal_query_results_get_row_by_offset(results, 0);
  if(row || !rasqal_query_results_sort(results)) {
    fputs("Read the triples of a graph as rows\n", stderr);
    goto tidy;
  }
  row = rasqal_new_row_for_size(world, 1);
  if(!row || !rasqal_query_results_add_row(results, row)) {
    row = NULL;
    fputs("Added a row to the triples of a graph\n", stderr);
    goto tidy;
  }

  failed = rasqal_query_results_rewind(results) ||
           check_triples(results, "xyz");

  tidy:
  if(row)
    rasqal_free_row(row);
  if(results)
    rasqal_free_query_results(results);
  if(query)
    rasqal_free_query(query);
  if(failed)
    fprintf(stderr, "FAILED loaded graph with query: %s\n",
            string ? string : "none");
  return failed;
}


/* Run one test, or all of them if the argument is not given.  A single test
 * can be run when another one crashes. */
int
main(int argc, char** argv)
{
  rasqal_world* world = rasqal_new_world();
  int only = argc > 1 ? atoi(argv[1]) : -1;
  int test = 0;
  int errors = 0;
  int failures = 0;
  int i;

  if(!world || rasqal_world_open(world)) {
    fputs("rasqal_world init failed\n", stderr);
    return 1;
  }
  if(!raptor_world_is_parser_name(rasqal_world_get_raptor(world), "turtle")) {
    fputs("No Turtle parser, skipping test\n", stderr);
    rasqal_free_world(world);
    return 0;
  }
  rasqal_world_set_warning_level(world, 0);
  rasqal_world_set_log_handler(world, &errors, count_error);

#define RUN(call) \
  do { \
    if(only < 0 || only == test) \
      failures += call; \
    test++; \
  } while(0)

  for(i = 0; queries[i].query; i++) {
    int store;

    for(store = 0; store < 2; store++) {
      RUN(test_query(world, queries[i].query, queries[i].objects, store, 0));
      RUN(test_query(world, queries[i].query, queries[i].objects, store, 1));
    }
  }

  RUN(test_loaded_graph(world, NULL));
  for(i = 0; queries[i].query; i++)
    RUN(test_loaded_graph(world, queries[i].query));
  RUN(test_loaded_graph(world, CONSTRUCT_QUERY "LIMIT 0"));
  RUN(test_loaded_graph(world, CONSTRUCT_QUERY "OFFSET 9"));

  if(errors) {
    fprintf(stderr, "%d errors were logged\n", errors);
    failures++;
  }
  printf("%d tests, %d failed\n", test, failures);

  rasqal_free_world(world);
  return failures ? 1 : 0;
}
