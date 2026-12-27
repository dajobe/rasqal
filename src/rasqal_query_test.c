/* -*- Mode: c; c-basic-offset: 2 -*-
 *
 * rasqal_query_test.c - Rasqal RDF Query Tests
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
#include <limits.h>
#include <locale.h>
#ifdef HAVE_STDLIB_H
#include <stdlib.h>
#endif
#include <stdarg.h>

#include "rasqal.h"
#include "rasqal_internal.h"

#ifdef RASQAL_QUERY_SPARQL
#define QUERY_LANGUAGE "sparql"
#define QUERY_FORMAT "PREFIX rdf: <http://www.w3.org/1999/02/22-rdf-syntax-ns#> \
         PREFIX foaf: <http://xmlns.com/foaf/0.1/> \
         SELECT $person \
         FROM <%s> \
         WHERE \
         { $person $x foaf:Person }"
#else
#define NO_QUERY_LANGUAGE
#endif

#define EXPECTED_RESULTS_COUNT 1


#ifdef NO_QUERY_LANGUAGE
int
main(int argc, char **argv) {
  const char *program=rasqal_basename(argv[0]);
  fprintf(stderr, "%s: No supported query language available, skipping test\n", program);
  return(0);
}
#else

static rasqal_row*
read_cache_test_row(rasqal_rowsource* rs, void* user_data)
{
  rasqal_row* row;
  /* Tests with user data produce one row. */
  if(!user_data || rs->count)
    return NULL;
  row = rasqal_new_row(rs);
  if(row) {
    row->offset = 3;
    row->group_id = 5;
  }
  return row;
}


static int
test_empty_row_cache(rasqal_world* world)
{
  static const rasqal_rowsource_handler handler = {
    .version = 1, .name = "empty-cache-test", .read_row = read_cache_test_row
  };
  rasqal_rowsource* rs;
  raptor_sequence* rows = NULL;
  rasqal_row* row;
  int failed = 1;

  rs = rasqal_new_rowsource_from_handler(world, NULL, NULL, &handler, NULL, 0);
  if(!rs)
    return 1;
  if(rasqal_rowsource_set_requirements(rs, RASQAL_ROWSOURCE_REQUIRE_SAME_GRAPH_RESET))
    goto tidy;
  rows = rasqal_rowsource_read_all_rows(rs);
  if(!rows || raptor_sequence_size(rows) || !rs->rows_sequence ||
     rs->cache_state != RASQAL_ROWSOURCE_CACHE_COMPLETE)
    goto tidy;
  if(rasqal_rowsource_reset(rs))
    goto tidy;
  row = rasqal_rowsource_read_row(rs);
  if(row) {
    rasqal_free_row(row);
    goto tidy;
  }
  if(rasqal_rowsource_reset(rs))
    goto tidy;
  raptor_free_sequence(rows);
  rows = rasqal_rowsource_read_all_rows(rs);
  failed = !rows || raptor_sequence_size(rows);

  tidy:
  if(rows)
    raptor_free_sequence(rows);
  rasqal_free_rowsource(rs);
  return failed;
}


static int
finish_cache_test(rasqal_rowsource* rs, void* user_data)
{
  int* finished = (int*)user_data;
  *finished = 1;
  return 0;
}


static int
test_cached_row_lifetime(rasqal_world* world)
{
  static const rasqal_rowsource_handler handler = {
    .version = 1, .name = "cache-test", .finish = finish_cache_test,
    .read_row = read_cache_test_row
  };
  int finished = 0;
  int failed = 1;
  rasqal_rowsource* rs;
  raptor_sequence* rows = NULL;
  rasqal_row* row;

  rs = rasqal_new_rowsource_from_handler(world, NULL, &finished, &handler,
                                         NULL, 0);
  if(!rs)
    return 1;
  if(rasqal_rowsource_set_requirements(rs, RASQAL_ROWSOURCE_REQUIRE_SAME_GRAPH_RESET))
    goto tidy;
  rows = rasqal_rowsource_read_all_rows(rs);
  if(!rows || raptor_sequence_size(rows) != 1)
    goto tidy;
  row = (rasqal_row*)raptor_sequence_get_at(rows, 0);
  row->group_id = 9;
  if(rasqal_rowsource_reset(rs))
    goto tidy;
  row = rasqal_rowsource_read_row(rs);
  if(row) {
    raptor_free_sequence(rows);
    rows = NULL;
    rasqal_free_rowsource(rs);
    rs = NULL;
    /* Only the replayed row should still own the rowsource. */
    failed = finished || !row->rowsource || row->offset != 3 || row->group_id != 5;
    rasqal_free_row(row);
  }

  tidy:
  if(rows)
    raptor_free_sequence(rows);
  rasqal_free_rowsource(rs);
  return failed || !finished;
}


static void
test_row_free_handler(void* data)
{
  rasqal_free_row((rasqal_row*)data);
}


/* A missing second row forces a copy failure after retaining the first. */
static raptor_sequence*
read_incomplete_sequence(rasqal_rowsource* rs, void* user_data)
{
  raptor_sequence* rows;
  rasqal_row* row;

  rows = raptor_new_sequence(test_row_free_handler, NULL);
  if(!rows)
    return NULL;
  row = rasqal_new_row_for_size(rs->world, 0);
  if(!row || raptor_sequence_push(rows, row) ||
     raptor_sequence_push(rows, NULL)) {
    raptor_free_sequence(rows);
    return NULL;
  }
  return rows;
}


static int
test_cache_copy_failure(rasqal_world* world, int with_query)
{
  static const rasqal_rowsource_handler handler = {
    .version = 1, .name = "incomplete", .read_all_rows = read_incomplete_sequence
  };
  rasqal_query* query = NULL;
  rasqal_rowsource* rs;
  raptor_sequence* rows = NULL;
  int failed = 1;

  if(with_query) {
    query = rasqal_new_query(world, "sparql", NULL);
    if(!query)
      return 1;
  }
  rs = rasqal_new_rowsource_from_handler(world, query, NULL, &handler, NULL, 0);
  if(!rs)
    goto tidy;
  if(rasqal_rowsource_set_requirements(rs, RASQAL_ROWSOURCE_REQUIRE_SAME_GRAPH_RESET))
    goto tidy;
  rows = rasqal_rowsource_read_all_rows(rs);
  if(rows || !rs->failed || (query && !query->failed) || rs->rows_sequence ||
     rs->cache_state == RASQAL_ROWSOURCE_CACHE_COMPLETE ||
     !rasqal_rowsource_reset(rs))
    goto tidy;
  rows = rasqal_rowsource_read_all_rows(rs);
  failed = rows != NULL;

  tidy:
  if(rows)
    raptor_free_sequence(rows);
  if(rs)
    rasqal_free_rowsource(rs);
  if(query)
    rasqal_free_query(query);
  return failed;
}


typedef struct {
  int reads;
  int fail_second;
} one_pass_input;


static rasqal_row*
read_one_pass_row(rasqal_rowsource* rs, void* user_data)
{
  one_pass_input* input = (one_pass_input*)user_data;
  rasqal_row* row;

  input->reads++;
  if(input->reads == 2 && input->fail_second) {
    rs->query->failed = 1;
    return NULL;
  }
  if(input->reads > 2)
    return NULL;
  row = rasqal_new_row(rs);
  if(row)
    row->offset = input->reads;
  return row;
}


static int
test_slice_limit(rasqal_world* world)
{
  static const rasqal_rowsource_handler handler = {
    .version = 1, .name = "one-pass", .read_row = read_one_pass_row
  };
  one_pass_input input = { 0, 1 };
  rasqal_query* query = rasqal_new_query(world, "sparql", NULL);
  rasqal_rowsource* rs;
  int failed = 1;

  if(!query)
    return 1;
  rs = rasqal_new_rowsource_from_handler(world, query, &input, &handler, NULL, 0);
  rs = rasqal_new_slice_rowsource(world, query, rs, 1, 0);
  if(rs) {
    rasqal_row* row = rasqal_rowsource_read_row(rs);
    if(row) {
      rasqal_free_row(row);
      row = rasqal_rowsource_read_row(rs);
      failed = row || input.reads != 1 || query->failed;
      if(row)
        rasqal_free_row(row);
    }
    rasqal_free_rowsource(rs);
  }
  rasqal_free_query(query);
  return failed;
}


static int
test_partial_row_cache(rasqal_world* world, int cache, int fail_second)
{
  static const rasqal_rowsource_handler handler = {
    .version = 1, .name = "one-pass", .read_row = read_one_pass_row
  };
  one_pass_input input = { 0, fail_second };
  rasqal_query* query = rasqal_new_query(world, "sparql", NULL);
  rasqal_rowsource* rs;
  rasqal_row* row = NULL;
  int rc;
  int failed = 1;
  int i;

  if(!query)
    return 1;
  rs = rasqal_new_rowsource_from_handler(world, query, &input, &handler, NULL, 0);
  if(!rs)
    goto tidy;
  if(cache && rasqal_rowsource_set_requirements(rs, RASQAL_ROWSOURCE_REQUIRE_SAME_GRAPH_RESET))
    goto tidy;

  /* JOIN resets its right input before reading even the first row. */
  if(rasqal_rowsource_reset(rs) || input.reads)
    goto tidy;
  row = rasqal_rowsource_read_row(rs);
  if(!row || row->offset != 1 || input.reads != 1)
    goto tidy;
  rasqal_free_row(row);
  row = NULL;

  /* Stop early as LIMIT would, then rewind for the next left row. */
  rc = rasqal_rowsource_reset(rs);
  if(!cache) {
    failed = !rc || input.reads != 1;
    goto tidy;
  }
  if(fail_second) {
    failed = !rc || !query->failed || input.reads != 2 || rs->rows_sequence ||
             rs->cache_state == RASQAL_ROWSOURCE_CACHE_COMPLETE;
    goto tidy;
  }
  if(rc || input.reads != 3 || rs->cache_state != RASQAL_ROWSOURCE_CACHE_COMPLETE)
    goto tidy;
  for(i = 1; i <= 2; i++) {
    row = rasqal_rowsource_read_row(rs);
    if(!row || row->offset != i)
      goto tidy;
    rasqal_free_row(row);
    row = NULL;
  }
  row = rasqal_rowsource_read_row(rs);
  failed = row || rasqal_rowsource_reset(rs) || input.reads != 3;

  tidy:
  if(row)
    rasqal_free_row(row);
  if(rs)
    rasqal_free_rowsource(rs);
  rasqal_free_query(query);
  return failed;
}


static int
test_rowsource_cache_state(rasqal_world* world)
{
  rasqal_query* query = rasqal_new_query(world, "sparql", NULL);
  rasqal_rowsource* rs;
  raptor_sequence* rows = NULL;
  int failed = 1;

  if(!query)
    return 1;
  rs = rasqal_new_sort_rowsource(world, query,
                                rasqal_new_empty_rowsource(world, query),
                                NULL, 0);
  if(!rs)
    goto tidy;

  /* Neither the replay policy nor a graph rewind requires a sort cache. */
  if(rs->cache_state != RASQAL_ROWSOURCE_CACHE_DISABLED ||
     rasqal_rowsource_set_requirements(rs, RASQAL_ROWSOURCE_REQUIRE_DIFFERENT_GRAPH_RESET) ||
     rasqal_rowsource_set_origin(rs, NULL) ||
     rs->cache_state != RASQAL_ROWSOURCE_CACHE_DISABLED)
    goto tidy;
  if(rasqal_rowsource_set_requirements(rs, RASQAL_ROWSOURCE_REQUIRE_SAME_GRAPH_RESET) ||
     rs->cache_state != RASQAL_ROWSOURCE_CACHE_COLLECTING)
    goto tidy;

  rows = rasqal_rowsource_read_all_rows(rs);
  if(!rows || raptor_sequence_size(rows) != 1 ||
     rs->cache_state != RASQAL_ROWSOURCE_CACHE_COMPLETE)
    goto tidy;

  /* Repeated requests and rewinds preserve a complete result. */
  if(rasqal_rowsource_set_requirements(rs, RASQAL_ROWSOURCE_REQUIRE_SAME_GRAPH_RESET) ||
     rasqal_rowsource_set_requirements(rs, RASQAL_ROWSOURCE_REQUIRE_DIFFERENT_GRAPH_RESET) ||
     rasqal_rowsource_reset(rs) ||
     rs->cache_state != RASQAL_ROWSOURCE_CACHE_COMPLETE)
    goto tidy;

  /* Setting the origin invalidates the result but keeps the request. */
  if(rasqal_rowsource_set_origin(rs, NULL) ||
     rs->cache_state != RASQAL_ROWSOURCE_CACHE_COLLECTING ||
     rasqal_rowsource_reset(rs) || rs->rows_sequence)
    goto tidy;
  raptor_free_sequence(rows);
  rows = rasqal_rowsource_read_all_rows(rs);
  failed = !rows || raptor_sequence_size(rows) != 1 ||
           rs->cache_state != RASQAL_ROWSOURCE_CACHE_COMPLETE;

  tidy:
  if(rows)
    raptor_free_sequence(rows);
  if(rs)
    rasqal_free_rowsource(rs);
  rasqal_free_query(query);
  return failed;
}


static int
check_expression_binding(rasqal_world* world, const char* text, int rows)
{
  rasqal_query* query = rasqal_new_query(world, "sparql", NULL);
  rasqal_query_results* results = NULL;
  rasqal_literal* value;
  int n;
  int rc = 1;

  if(!query)
    return 1;
  if(rasqal_query_prepare(query, (const unsigned char*)text, NULL))
    goto tidy;
  /* Replace the caller's original value before building any rowsources. */
  for(n = 6; n <= 7; n++) {
    value = rasqal_new_integer_literal(world, RASQAL_LITERAL_INTEGER, n);
    if(!value)
      goto tidy;
    if(rasqal_query_set_variable2(query, RASQAL_VARIABLE_TYPE_NORMAL,
                                  (const unsigned char*)"x", value)) {
      rasqal_free_literal(value);
      goto tidy;
    }
  }
  for(n = 0; n < 2; n++) {
    int i;
    results = rasqal_query_execute(query);
    if(!results)
      goto tidy;
    for(i = 0; i < rows; i++) {
      if(rasqal_query_results_finished(results))
        goto tidy;
      value = rasqal_query_results_get_binding_value(results, 0);
      if(!value || !rasqal_literal_as_string(value) ||
         strcmp((const char*)rasqal_literal_as_string(value), "7"))
        goto tidy;
      rasqal_query_results_next(results);
    }
    if(!rasqal_query_results_finished(results))
      goto tidy;
    rasqal_free_query_results(results);
    results = NULL;
  }
  rc = 0;

  tidy:
  if(rc)
    fprintf(stderr, "Unexpected result for caller binding ?x = 7 in %s\n", text);
  if(results)
    rasqal_free_query_results(results);
  rasqal_free_query(query);
  return rc;
}


static int
test_expression_binding(rasqal_world* world)
{
  int failures = 0;

  failures += check_expression_binding(world,
      "SELECT ?y { FILTER(BOUND(?x)) BIND(COALESCE(?x, 0) AS ?y) }", 1);

  /* The private VALUES column writes to the same query variable that
   * the caller supplied, but only ?a is exported to the outer query. */
  failures += check_expression_binding(world,
      "SELECT ?y { { SELECT ?a { VALUES (?a ?x) { (1 8) (2 9) } } } "
      "FILTER(?x = 7) BIND(?x AS ?y) }", 2);
  failures += check_expression_binding(world,
      "SELECT ?y { { SELECT ?a { VALUES (?a ?x) { (1 8) (2 9) } } } "
      "OPTIONAL { VALUES ?y { 7 } FILTER(?x = ?y) } }", 2);
  failures += check_expression_binding(world,
      "SELECT (?x AS ?y) { { SELECT ?a { VALUES (?a ?x) "
      "{ (1 8) (2 9) } } } }", 2);
  return failures;
}


typedef struct {
  const char* expected;
  int found;
} service_endpoint_error;


static void
find_service_endpoint_error(void* user_data, raptor_log_message* message)
{
  service_endpoint_error* error = (service_endpoint_error*)user_data;

  if(strstr(message->text, error->expected))
    error->found = 1;
}


/* Network access is denied so that no request is made.  The error shows
 * which endpoint, if any, SERVICE ?e was given. */
static int
check_service_endpoint_binding(rasqal_world* world, rasqal_literal* value,
                               const char* expected)
{
  static const unsigned char text[] =
    "SELECT ?o { SERVICE ?e { <urn:s> <urn:p> ?o } }";
  rasqal_query* query = rasqal_new_query(world, "sparql", NULL);
  rasqal_query_results* results = NULL;
  service_endpoint_error error = { NULL, 0 };
  int rc = 1;

  if(!query)
    goto tidy;
  if(rasqal_query_set_feature(query, RASQAL_FEATURE_NO_NET, 1) ||
     rasqal_query_prepare(query, text, NULL))
    goto tidy;
  if(value && rasqal_query_set_variable2(query, RASQAL_VARIABLE_TYPE_NORMAL,
                                         (const unsigned char*)"e", value))
    goto tidy;
  value = NULL; /* now owned by query */

  error.expected = expected;
  rasqal_world_set_log_handler(world, &error, find_service_endpoint_error);
  results = rasqal_query_execute(query);
  if(results)
    /* the endpoint is resolved when the first row is read */
    rasqal_query_results_finished(results);
  rasqal_world_set_log_handler(world, NULL, NULL);
  rc = !error.found;

  tidy:
  if(rc)
    fprintf(stderr, "SERVICE ?e did not fail with \"%s\"\n", expected);
  if(results)
    rasqal_free_query_results(results);
  if(query)
    rasqal_free_query(query);
  if(value)
    rasqal_free_literal(value);
  return rc;
}


/* The last solution of an execution leaves a value in ?e.  Planning the
 * query again must not take that as an endpoint set by the caller. */
static int
check_service_endpoint_reexecution(rasqal_world* world)
{
  static const unsigned char text[] =
    "SELECT ?e ?o { VALUES ?e { <urn:e1> <urn:e2> } "
    "SERVICE SILENT ?e { <urn:s> <urn:p> ?o } }";
  rasqal_query* query = rasqal_new_query(world, "sparql", NULL);
  rasqal_query_results* results = NULL;
  rasqal_algebra_node* node = NULL;
  int count = 0;
  int rc = 1;

  if(!query)
    return 1;
  if(rasqal_query_set_feature(query, RASQAL_FEATURE_NO_NET, 1) ||
     rasqal_query_prepare(query, text, NULL))
    goto tidy;

  results = rasqal_query_execute(query);
  if(!results)
    goto tidy;
  while(!rasqal_query_results_finished(results)) {
    count++;
    rasqal_query_results_next(results);
  }
  rasqal_free_query_results(results);

  node = rasqal_algebra_query_to_algebra(query);
  rc = count != 2 || !node || node->op != RASQAL_ALGEBRA_OPERATOR_JOIN ||
       node->node2->op != RASQAL_ALGEBRA_OPERATOR_SERVICE ||
       node->node2->service_uri || !node->node2->var;

  tidy:
  if(rc)
    fprintf(stderr, "SERVICE ?e was not planned as a variable endpoint\n");
  if(node)
    rasqal_free_algebra_node(node);
  rasqal_free_query(query);
  return rc;
}


static int
test_service_endpoint_binding(rasqal_world* world)
{
  int failures = 0;

  failures += check_service_endpoint_reexecution(world);
  failures += check_service_endpoint_binding(world,
      rasqal_new_uri_literal(world,
          raptor_new_uri(world->raptor_world_ptr,
                         (const unsigned char*)"http://127.0.0.1:9/sparql")),
      "Network access denied for SERVICE");
  failures += check_service_endpoint_binding(world,
      rasqal_new_integer_literal(world, RASQAL_LITERAL_INTEGER, 7),
      "variable ?e is bound to '7' which is not an IRI");
  failures += check_service_endpoint_binding(world, NULL,
      "variable ?e is not bound");
  return failures;
}


static int
test_filter_graph_origin(rasqal_world* world)
{
  rasqal_query* query = rasqal_new_query(world, "sparql", NULL);
  rasqal_rowsource* filter = NULL;
  rasqal_expression* expr;
  rasqal_literal* origin = NULL;
  rasqal_row* row;
  int rc = 1;

  if(!query)
    return 1;
  if(rasqal_query_prepare(query, (const unsigned char*)"SELECT * WHERE {}", NULL))
    goto tidy;
  origin = rasqal_new_uri_literal(world,
      raptor_new_uri(world->raptor_world_ptr, (const unsigned char*)"urn:graph"));
  if(!origin)
    goto tidy;
  expr = rasqal_new_literal_expression(world, rasqal_new_boolean_literal(world, 1));
  filter = rasqal_new_filter_rowsource(world, query,
      rasqal_new_empty_rowsource(world, query), expr, NULL);
  if(!filter)
    goto tidy;
  rasqal_free_expression(expr);
  rasqal_rowsource_set_origin(filter, origin);
  row = rasqal_rowsource_read_row(filter);
  if(row) {
    rasqal_free_row(row);
    rc = query->eval_context->graph_origin != NULL;
  }

  tidy:
  if(filter)
    rasqal_free_rowsource(filter);
  if(origin)
    rasqal_free_literal(origin);
  rasqal_free_query(query);
  return rc;
}


static int
test_group_concat(rasqal_world* world)
{
  static const unsigned char text[] =
    "SELECT (GROUP_CONCAT(?o; SEPARATOR='::') AS ?multi) "
    "(GROUP_CONCAT(?o; SEPARATOR='') AS ?empty) "
    "(GROUP_CONCAT(?o) AS ?default) WHERE { VALUES (?k ?o) { "
    "(1 ''@en) (1 ''@en) (2 'b'@en) (2 'b'@fr) "
    "(3 'c'@fr) (3 'c'@fr) (4 'd') (4 'd'@fr) "
    "} } GROUP BY ?k ORDER BY ?k";
  static const char* const expected[][4] = {
    { "::", "", " ", "en" },
    { "b::b", "bb", "b b", NULL },
    { "c::c", "cc", "c c", "fr" },
    { "d::d", "dd", "d d", NULL }
  };
  rasqal_query* query = rasqal_new_query(world, "sparql11", NULL);
  rasqal_query_results* results = NULL;
  int row, col;
  int rc = 1;

  if(!query)
    return 1;
  if(rasqal_query_prepare(query, text, NULL))
    goto tidy;
  results = rasqal_query_execute(query);
  if(!results)
    goto tidy;
  for(row = 0; row < 4; row++) {
    const char* language = expected[row][3];
    if(rasqal_query_results_finished(results))
      goto tidy;
    for(col = 0; col < 3; col++) {
      rasqal_literal* value = rasqal_query_results_get_binding_value(results, col);
      if(!value || !value->string ||
         strcmp((const char*)value->string, expected[row][col]) ||
         (language ? (!value->language || strcmp(value->language, language)) :
                     value->language != NULL)) {
        fprintf(stderr, "Unexpected GROUP_CONCAT row %d column %d\n", row, col);
        goto tidy;
      }
    }
    rasqal_query_results_next(results);
  }
  rc = !rasqal_query_results_finished(results);

  tidy:
  if(results)
    rasqal_free_query_results(results);
  rasqal_free_query(query);
  return rc;
}


/* A cast of an expression to an XSD datatype */
#define XSD_CAST(type, arg) \
  "<http://www.w3.org/2001/XMLSchema#" type ">(" arg ")"
/* A literal of an XSD datatype */
#define XSD_TYPED(string, type) \
  "'" string "'^^<http://www.w3.org/2001/XMLSchema#" type ">"


static int
test_expression_value(rasqal_world* world, const char* expression,
                      const char* expected)
{
  const char* value = NULL;
  char text[512];
  rasqal_query* query = rasqal_new_query(world, "sparql11", NULL);
  rasqal_query_results* results = NULL;
  int failed;

  if(!query)
    return 1;
  /* A comment may end at the end of the query */
  raptor_snprintf(text, sizeof(text), "SELECT (%s AS ?x) {} # comment",
                  expression);
  if(!rasqal_query_prepare(query, (const unsigned char*)text, NULL))
    results = rasqal_query_execute(query);
  if(results && !rasqal_query_results_finished(results)) {
    rasqal_literal* l = rasqal_query_results_get_binding_value(results, 0);
    if(l)
      value = (const char*)rasqal_literal_as_string(l);
  }
  failed = !results || (expected ? (!value || strcmp(value, expected)) :
                        value != NULL);
  if(failed)
    fprintf(stderr, "%s: expected %s but got %s\n", text,
            expected ? expected : "no value",
            !results ? "an error" : value ? value : "no value");
  if(results)
    rasqal_free_query_results(results);
  rasqal_free_query(query);
  return failed;
}


static int
test_decimal_cast_locale(rasqal_world* world)
{
  const char* previous = setlocale(LC_NUMERIC, NULL);
  char* saved;
  int failures = 0;

  if(!previous)
    return 1;
  saved = RASQAL_MALLOC(char*, strlen(previous) + 1);
  if(!saved)
    return 1;
  strcpy(saved, previous);

  /* Exercise a comma decimal separator when the locale is installed. */
  if(setlocale(LC_NUMERIC, "de_DE.UTF-8") ||
     setlocale(LC_NUMERIC, "German_Germany.1252")) {
    failures += test_expression_value(world,
      XSD_CAST("decimal", XSD_TYPED("2", "double")), "2.0");
    failures += test_expression_value(world,
      XSD_CAST("decimal", XSD_TYPED("2.5", "double")) " = 2.5", "true");
    failures += test_expression_value(world,
      XSD_CAST("decimal", XSD_TYPED("2.5", "double")) " = 2.7", "false");
  }
  if(!setlocale(LC_NUMERIC, saved))
    failures++;
  RASQAL_FREE(char*, saved);
  return failures;
}


/*
 * Check the values of expressions. Run this with a memory checker to see
 * that expressions which fail free their arguments once.
 */
static int
test_expression_values(rasqal_world* world)
{
  static const struct {
    const char* expression;
    /* NULL if the expression fails, so there is no value */
    const char* value;
  } tests[] = {
    { "STRSTARTS('abc', 'a')", "true" },
    { "STRSTARTS('abc', 1/0)", NULL },
    { "STRENDS('abc', 1/0)", NULL },
    { "CONTAINS('abc', 1/0)", NULL },
    { "CONTAINS(1/0, 'abc')", NULL },
    { "IF(1.5, 'yes', 'no')", "yes" },
    { "IF(0.1, 'yes', 'no')", "yes" },
    { "IF(-0.5, 'yes', 'no')", "yes" },
    { "IF(0.0, 'yes', 'no')", "no" },
    { "!0.0", "true" },
    { "!1.5", "false" },
    { "1.5 && true", "true" },
    { "0.0 || false", "false" },
    { "true && true", "true" },
    { "true && false", "false" },
    { "true && 1/0", NULL },
    { "false && true", "false" },
    { "false && false", "false" },
    { "false && 1/0", "false" },
    { "1/0 && true", NULL },
    { "1/0 && false", "false" },
    { "1/0 && 1/0", NULL },
    { "true || true", "true" },
    { "true || false", "true" },
    { "true || 1/0", "true" },
    { "false || true", "true" },
    { "false || false", "false" },
    { "false || 1/0", NULL },
    { "1/0 || true", "true" },
    { "1/0 || false", NULL },
    { "1/0 || 1/0", NULL },
    { "!(1/0 && true)", NULL },
    { "SUBSTR('12345', 2)", "2345" },
    { "SUBSTR('12345', 2, 3)", "234" },
    { "SUBSTR('12345', 4, 9)", "45" },
    { "SUBSTR('12345', 5)", "5" },
    { "SUBSTR('12345', 6)", "" },
    { "SUBSTR('12345', 9, 2)", "" },
    { "SUBSTR('', 1)", "" },
    { "SUBSTR('12345', 2, 0)", "" },
    { "SUBSTR('12345', 2, -1)", "" },
    { "SUBSTR('12345', 0)", "12345" },
    { "SUBSTR('12345', 0, 3)", "12" },
    { "SUBSTR('12345', 0, 1)", "" },
    { "SUBSTR('12345', -2, 5)", "12" },
    { "SUBSTR('12345', -2147483647, 5)", "" },
    { "LANG(SUBSTR('abc'@en, 9))", "en" },
    { "?u = 1", NULL },
    { "!(?u = 1)", NULL },
    { "1 != ?u", NULL },
    { "!(?u < 1)", NULL },
    { "!(?u >= 1)", NULL },
    { "!STRSTARTS(?u, 'a')", NULL },
    { "!CONTAINS('a', ?u)", NULL },
    { "!REGEX(?u, 'a')", NULL },
    { "!REGEX('a', ?u)", NULL },
    { "!sameTerm(?u, 1)", NULL },
    { "!(?u IN (1))", NULL },
    { "?u NOT IN (1)", NULL },
    { "COALESCE(?u = 1, 'error')", "error" },
    { "REGEX('a', 'A', 'i')", "true" },
    { "1 IN (2, 1)", "true" },
    { "1 NOT IN (2, 3)", "true" },
    { "<http://www.w3.org/2001/XMLSchema#integer>(1.5)", "1" },
    { "<http://www.w3.org/2001/XMLSchema#integer>(-1.5)", "-1" },
    { "<http://www.w3.org/2001/XMLSchema#integer>(-0.5)", "0" },
    { "<http://www.w3.org/2001/XMLSchema#integer>(.5)", "0" },
    { "<http://www.w3.org/2001/XMLSchema#integer>(007.9)", "7" },
    { "<http://www.w3.org/2001/XMLSchema#integer>(1.5e0)", "1" },
    { "<http://www.w3.org/2001/XMLSchema#integer>(-1.99e0)", "-1" },
    { "<http://www.w3.org/2001/XMLSchema#integer>(-0.5e0)", "0" },
    { "<http://www.w3.org/2001/XMLSchema#integer>(1e3)", "1000" },
    { "<http://www.w3.org/2001/XMLSchema#integer>(1e11)", "100000000000" },
    { "<http://www.w3.org/2001/XMLSchema#integer>(99999999999.5)",
      "99999999999" },
    { "<http://www.w3.org/2001/XMLSchema#integer>(<http://www.w3.org/2001/XMLSchema#double>('NaN'))",
      NULL },
    { "<http://www.w3.org/2001/XMLSchema#integer>(<http://www.w3.org/2001/XMLSchema#double>('INF'))",
      NULL },
    { "<http://www.w3.org/2001/XMLSchema#integer>('1.5')", NULL },
    { "'x'^^<urn:d> = 'x'^^<urn:d>", "true" },
    { "'x'^^<urn:d> = 'y'^^<urn:d>", NULL },
    { "'x'^^<urn:d> = 'yy'^^<urn:d>", NULL },
    { "'x'^^<urn:d> != 'yy'^^<urn:d>", NULL },
    { "sameTerm('x'^^<urn:d>, 'y'^^<urn:d>)", "false" },
    { "sameTerm('x'^^<urn:d>, 'yy'^^<urn:d>)", "false" },
    { "'x'^^<urn:d> IN ('yy'^^<urn:d>, 'x'^^<urn:d>)", "true" },
    { "'x'^^<urn:d> NOT IN ('yy'^^<urn:d>, 'x'^^<urn:d>)", "false" },
    { "'x'^^<urn:d> IN ('yy'^^<urn:d>)", NULL },
    { "1 IN (1/0, 1)", "true" },
    { "1 IN (1/0, 2)", NULL },
    { "1 NOT IN (1/0, 1)", "false" },
    { "1 NOT IN (2, ?u)", NULL },
    { "IF(1e-16, 'yes', 'no')", "yes" },
    { "IF(-1e-300, 'yes', 'no')", "yes" },
    { "!1e-20", "false" },
    { "IF(0e0, 'yes', 'no')", "no" },
    { "IF(-0e0, 'yes', 'no')", "no" },
    { "IF(<http://www.w3.org/2001/XMLSchema#double>('NaN'), 'yes', 'no')",
      "no" },
    { "SUBSTR('12345', 1.5, 2.6)", "234" },
    { "SUBSTR('12345', 0.5, 1)", "1" },
    { "SUBSTR('12345', 1.4)", "12345" },
    { "SUBSTR('12345', 2, 2147483648)", "2345" },
    { "SUBSTR('12345', 1, 1e300)", "12345" },
    { "SUBSTR('12345', 99999999999)", "" },
    { "SUBSTR('12345', -99999999999)", "12345" },
    { "SUBSTR('12345', -42, <http://www.w3.org/2001/XMLSchema#double>('INF'))",
      "12345" },
    { "SUBSTR('12345', <http://www.w3.org/2001/XMLSchema#double>('NaN'))",
      "" },
    { "SUBSTR('12345', 1, <http://www.w3.org/2001/XMLSchema#double>('NaN'))",
      "" },
    { "SUBSTR('12345', 'x')", NULL },
    { "SUBSTR(12345, 2)", NULL },
    { "SUBSTR(true, 9)", NULL },
    { "SUBSTR(NOW(), 99)", NULL },
    { "SUBSTR(<urn:x>, 2)", NULL },
    { "SUBSTR('abc'^^<urn:d>, 2)", NULL },
    { "SUBSTR('x'^^<http://www.w3.org/2001/XMLSchema#integer>, 1)", NULL },
    { "SUBSTR(STR(12345), 2)", "2345" },
    { "SUBSTR('abc'^^<http://www.w3.org/2001/XMLSchema#string>, 2)", "bc" },
    { "STRLEN('')", "0" },
    { "STRLEN('caf\xc3\xa9')", "4" },
    { "REGEX('a', <urn:x>)", NULL },
    { "REGEX('a', 'A', <urn:x>)", NULL },
    { "REGEX('1', 1)", NULL },
    { "REGEX(1, '1')", NULL },
    { "REPLACE('abc', <urn:x>, 'z')", NULL },
    { "REPLACE('abc', 'B', 'z', <urn:x>)", NULL },
    { "REPLACE('abc', 'B', 'z', 'i')", "azc" },
    /* #175: a boolean is not a number */
    { "true+0", NULL },
    { "0+true", NULL },
    { "true+true", NULL },
    { "true-1", NULL },
    { "1.5-false", NULL },
    { "true*2", NULL },
    { "2e0*true", NULL },
    { "true/1", NULL },
    { "1/true", NULL },
    { "-true", NULL },
    { "ABS(true)", NULL },
    { "isNumeric(true)", "false" },
    { "isNumeric(1)", "true" },
    { "isNumeric(1.5)", "true" },
    { "isNumeric(1e0)", "true" },
    { "isNumeric('5'^^<http://www.w3.org/2001/XMLSchema#byte>)", "true" },
    { "true = true", "true" },
    { "false < true", "true" },
    { "IF(true, 'yes', 'no')", "yes" },
    /* Casts by value and with a range (issue 176) */
    { XSD_CAST("byte", "'-128'"), "-128" },
    { XSD_CAST("byte", "'-129'"), NULL },
    { XSD_CAST("byte", "'127'"), "127" },
    { XSD_CAST("byte", "'128'"), NULL },
    { XSD_CAST("short", "'-32768'"), "-32768" },
    { XSD_CAST("short", "'-32769'"), NULL },
    { XSD_CAST("short", "'32767'"), "32767" },
    { XSD_CAST("short", "'32768'"), NULL },
    { XSD_CAST("int", "'-2147483648'"), "-2147483648" },
    { XSD_CAST("int", "'-2147483649'"), NULL },
    { XSD_CAST("int", "'2147483647'"), "2147483647" },
    { XSD_CAST("int", "'2147483648'"), NULL },
    { XSD_CAST("long", "'-9223372036854775808'"), "-9223372036854775808" },
    { XSD_CAST("long", "'-9223372036854775809'"), NULL },
    { XSD_CAST("long", "'9223372036854775807'"), "9223372036854775807" },
    { XSD_CAST("long", "'9223372036854775808'"), NULL },
    { XSD_CAST("unsignedByte", "'0'"), "0" },
    { XSD_CAST("unsignedByte", "'-1'"), NULL },
    { XSD_CAST("unsignedByte", "'255'"), "255" },
    { XSD_CAST("unsignedByte", "'256'"), NULL },
    { XSD_CAST("unsignedShort", "'0'"), "0" },
    { XSD_CAST("unsignedShort", "'-1'"), NULL },
    { XSD_CAST("unsignedShort", "'65535'"), "65535" },
    { XSD_CAST("unsignedShort", "'65536'"), NULL },
    { XSD_CAST("unsignedInt", "'0'"), "0" },
    { XSD_CAST("unsignedInt", "'-1'"), NULL },
    { XSD_CAST("unsignedInt", "'4294967295'"), "4294967295" },
    { XSD_CAST("unsignedInt", "'4294967296'"), NULL },
    { XSD_CAST("unsignedLong", "'0'"), "0" },
    { XSD_CAST("unsignedLong", "'-1'"), NULL },
    { XSD_CAST("unsignedLong", "'18446744073709551615'"),
      "18446744073709551615" },
    { XSD_CAST("unsignedLong", "'18446744073709551616'"), NULL },
    { XSD_CAST("nonNegativeInteger", "'0'"), "0" },
    { XSD_CAST("nonNegativeInteger", "'-1'"), NULL },
    { XSD_CAST("nonNegativeInteger", "'99999999999999999999'"),
      "99999999999999999999" },
    { XSD_CAST("positiveInteger", "'1'"), "1" },
    { XSD_CAST("positiveInteger", "'0'"), NULL },
    { XSD_CAST("positiveInteger", "'99999999999999999999'"),
      "99999999999999999999" },
    { XSD_CAST("nonPositiveInteger", "'-99999999999999999999'"),
      "-99999999999999999999" },
    { XSD_CAST("nonPositiveInteger", "'0'"), "0" },
    { XSD_CAST("nonPositiveInteger", "'1'"), NULL },
    { XSD_CAST("negativeInteger", "'-99999999999999999999'"),
      "-99999999999999999999" },
    { XSD_CAST("negativeInteger", "'-1'"), "-1" },
    { XSD_CAST("negativeInteger", "'0'"), NULL },
    { XSD_CAST("byte", "300"), NULL },
    { XSD_CAST("byte", "300.5"), NULL },
    { XSD_CAST("byte", "127.9"), "127" },
    { XSD_CAST("byte", "3e2"), NULL },
    { XSD_CAST("byte", "'-0'"), "-0" },
    { XSD_CAST("byte", "'0000127'"), "0000127" },
    { XSD_CAST("byte", "'x'"), NULL },
    { XSD_CAST("byte", "'1.5'"), NULL },
    { XSD_CAST("unsignedInt", "-1"), NULL },
    { XSD_CAST("unsignedInt", "-0.5"), "0" },
    { XSD_CAST("positiveInteger", "'-0'"), NULL },
    { XSD_CAST("byte", XSD_CAST("int", "300")), NULL },
    { XSD_CAST("byte", XSD_TYPED("300", "byte")), NULL },
    { XSD_CAST("byte", XSD_TYPED("99999999999", "byte")), NULL },
    { XSD_CAST("byte", "true"), "1" },
    { XSD_CAST("negativeInteger", "true"), NULL },
    { XSD_CAST("positiveInteger", "false"), NULL },
    { XSD_CAST("decimal", "1.5e0"), "1.5" },
    { XSD_CAST("decimal", "-1.5e0"), "-1.5" },
    { XSD_CAST("decimal", "0.1e0"), "0.1" },
    { XSD_CAST("decimal", XSD_TYPED("12345678.0009765625", "double")),
      "12345678.0009765625" },
    { XSD_CAST("decimal", XSD_TYPED("12345678.0009765625", "double"))
      " = 12345678.0009765625", "true" },
    { XSD_CAST("decimal", "1e3"), "1000.0" },
    { XSD_CAST("decimal", "1.25e-7"), "0.000000125" },
    { XSD_CAST("decimal", "0e0"), "0.0" },
    { XSD_CAST("decimal", "-0e0"), "0.0" },
    { XSD_CAST("decimal", "true"), "1.0" },
    { XSD_CAST("decimal", "false"), "0.0" },
    { XSD_CAST("decimal", XSD_CAST("float", "2.5")), "2.5" },
    { XSD_CAST("decimal", XSD_TYPED("16777217E0", "float")), "16777216.0" },
    { XSD_CAST("double", XSD_TYPED("16777217", "float")) " = 16777216e0",
      "true" },
    { XSD_CAST("decimal", XSD_TYPED("16777216", "float") " + "
                             XSD_TYPED("1", "float")), "16777216.0" },
    { XSD_CAST("decimal", XSD_TYPED("NaN", "double")), NULL },
    { XSD_CAST("decimal", XSD_TYPED("INF", "double")), NULL },
    { XSD_CAST("decimal", XSD_TYPED("-INF", "double")), NULL },
    { XSD_CAST("integer", XSD_TYPED("NaN", "double")), NULL },
    { XSD_CAST("integer", XSD_TYPED("INF", "double")), NULL },
    { XSD_CAST("integer", XSD_TYPED("-INF", "double")), NULL },
    { XSD_CAST("boolean", "1.5"), "true" },
    { XSD_CAST("boolean", "0.0"), "false" },
    { XSD_CAST("boolean", "0.1"), "true" },
    { XSD_CAST("boolean", "0.00000000000000001"), "true" },
    { XSD_CAST("boolean", "-0.00000000000000001"), "true" },
    { XSD_CAST("boolean", "5"), "true" },
    { XSD_CAST("boolean", "-1"), "true" },
    { XSD_CAST("boolean", "0"), "false" },
    { XSD_CAST("boolean", "99999999999"), "true" },
    { XSD_CAST("boolean", "1.5e0"), "true" },
    { XSD_CAST("boolean", "0e0"), "false" },
    { XSD_CAST("boolean", "'5'"), NULL },
    { XSD_CAST("boolean", "'1'"), "true" },
    { XSD_CAST("boolean", XSD_TYPED("NaN", "double")), "false" },
    { XSD_CAST("boolean", XSD_TYPED("INF", "double")), "true" },
    { XSD_CAST("boolean", XSD_TYPED("1E-50", "float")), "false" },
    { XSD_CAST("boolean", XSD_TYPED("1E-40", "float")), "true" },
    { XSD_CAST("integer", "true"), "1" },
    { XSD_CAST("integer", "false"), "0" },
    { XSD_CAST("double", "true"), "1.0E0" },
    { XSD_CAST("double", "false"), "0.0E0" },
    { XSD_CAST("float", "true"), "1.0E0" },
    { XSD_CAST("float", "false"), "0.0E0" },
    /* Values of an unknown datatype have no known order (issue 180) */
    { "'1'^^<urn:d> < '2'^^<urn:d>", NULL },
    { "'b'^^<urn:d> < 'a'^^<urn:d>", NULL },
    { "'1'^^<urn:d> > '2'^^<urn:d>", NULL },
    { "'1'^^<urn:d> <= '2'^^<urn:d>", NULL },
    { "'1'^^<urn:d> >= '2'^^<urn:d>", NULL },
    { "'1'^^<urn:d> <= '1'^^<urn:d>", NULL },
    { "'1'^^<urn:d> >= '1'^^<urn:d>", NULL },
    { "'1'^^<urn:d> < '1'^^<urn:d>", NULL },
    { "'1'^^<urn:d> = '1'^^<urn:d>", "true" },
    { XSD_TYPED("a", "integer") " < " XSD_TYPED("b", "integer"), NULL },
    { "'a' < 'b'", "true" },
    /* Ill-typed booleans and numbers are false (issue 180) */
    { "IF(" XSD_TYPED("abc", "boolean") ", 'T', 'F')", "F" },
    { "IF(" XSD_TYPED("abc", "integer") ", 'T', 'F')", "F" },
    { "IF(" XSD_TYPED("abc", "decimal") ", 'T', 'F')", "F" },
    { "IF(" XSD_TYPED("abc", "double") ", 'T', 'F')", "F" },
    { "IF(" XSD_TYPED(".5", "double") ", 'T', 'F')", "T" },
    { "IF(" XSD_TYPED("-.5E1", "double") ", 'T', 'F')", "T" },
    { "IF(" XSD_TYPED("1.", "double") ", 'T', 'F')", "T" },
    { "IF(" XSD_TYPED(".E1", "double") ", 'T', 'F')", "F" },
    { "IF(" XSD_TYPED(".0", "double") ", 'T', 'F')", "F" },
    { "IF(" XSD_TYPED("abc", "float") ", 'T', 'F')", "F" },
    { "IF(" XSD_TYPED("abc", "byte") ", 'T', 'F')", "F" },
    { "IF(" XSD_TYPED("128", "byte") ", 'T', 'F')", "F" },
    { "IF(" XSD_TYPED("127", "byte") ", 'T', 'F')", "T" },
    { "isNumeric(" XSD_TYPED("-129", "byte") ")", "false" },
    { "isNumeric(" XSD_TYPED("-128", "byte") ")", "true" },
    { "isNumeric(" XSD_TYPED("18446744073709551616", "unsignedLong") ")",
      "false" },
    { "isNumeric(" XSD_TYPED("18446744073709551615", "unsignedLong") ")",
      "true" },
    { "STR(" XSD_TYPED("128", "byte") ")", "128" },
    { "IF(" XSD_TYPED("", "integer") ", 'T', 'F')", "F" },
    { "!" XSD_TYPED("abc", "integer"), "true" },
    { "!" XSD_TYPED("TRUE", "boolean"), "true" },
    { XSD_TYPED("abc", "integer") " || true", "true" },
    { XSD_TYPED("abc", "integer") " || false", "false" },
    { XSD_TYPED("abc", "integer") " && true", "false" },
    { "IF(" XSD_TYPED("abc", "dateTime") ", 'T', 'F')", NULL },
    { "IF(" XSD_TYPED("abc", "date") ", 'T', 'F')", NULL },
    { "IF('abc'^^<urn:d>, 'T', 'F')", NULL },
    /* The epoch is 0 seconds, not a failure (issue 180) */
    { "TO_UNIXTIME(" XSD_TYPED("1970-01-01T00:00:00Z", "dateTime") ")", "0" },
    { "TO_UNIXTIME(" XSD_TYPED("1970-01-01T00:00:01Z", "dateTime") ")", "1" },
    { "TO_UNIXTIME(" XSD_TYPED("1969-12-31T23:59:59Z", "dateTime") ")", "-1" },
    { "TO_UNIXTIME(FROM_UNIXTIME(0))", "0" },
    { "STR(FROM_UNIXTIME(-1))", "1969-12-31T23:59:59Z" },
    { "TO_UNIXTIME(FROM_UNIXTIME(-1))", "-1" },
    { "TO_UNIXTIME(" XSD_TYPED("1970-01-01T00:59:59+01:00", "dateTime") ")",
      "-1" },
    /* FROM_UNIXTIME removes any fraction and rejects other values */
    { "TO_UNIXTIME(FROM_UNIXTIME(1.9))", "1" },
    { "TO_UNIXTIME(FROM_UNIXTIME(-1.9))", "-1" },
    { "TO_UNIXTIME(FROM_UNIXTIME(-.5))", "0" },
    { "TO_UNIXTIME(FROM_UNIXTIME(1.9e0))", "1" },
    { "TO_UNIXTIME(FROM_UNIXTIME('12'))", "12" },
    { "FROM_UNIXTIME('abc')", NULL },
    { "FROM_UNIXTIME(" XSD_TYPED("NaN", "double") ")", NULL },
    { "FROM_UNIXTIME(" XSD_TYPED("INF", "double") ")", NULL },
    { "FROM_UNIXTIME(1e19)", NULL },
    { "FROM_UNIXTIME(-1e19)", NULL },
    { "FROM_UNIXTIME(9223372036854775807)", NULL },
    { "FROM_UNIXTIME(9223372036854775808)", NULL },
    { "FROM_UNIXTIME(-9223372036854775808)", NULL },
    { "FROM_UNIXTIME(-9223372036854775809)", NULL },
    { "TO_UNIXTIME('1970-01-01T00:00:00Z')", NULL },
    /* Integer addition must preserve its datatype when crossing INT_MAX. */
    { "DATATYPE(2147483647 + 1)", "http://www.w3.org/2001/XMLSchema#integer" },
    { "DATATYPE(2147483647 + 1.0)", "http://www.w3.org/2001/XMLSchema#decimal" },
    { "9007199254740992 + 1", "9007199254740993" },
    /* string functions take only string literals (#177) */
    { "UCASE(12345)", NULL },
    { "UCASE('a1'@en)", "A1" },
    { "UCASE('a1'^^<http://www.w3.org/2001/XMLSchema#string>)", "A1" },
    { "UCASE('a'^^<urn:d>)", NULL },
    { "UCASE(BNODE())", NULL },
    { "LCASE(true)", NULL },
    { "LCASE(STR(true))", "true" },
    { "STRLEN(12345)", NULL },
    { "STRLEN(NOW())", NULL },
    { "STRLEN(BNODE())", NULL },
    { "STRLEN('abc'@en)", "3" },
    { "STRLEN('abc'^^<http://www.w3.org/2001/XMLSchema#string>)", "3" },
    { "STRLEN('x'^^<http://www.w3.org/2001/XMLSchema#integer>)", NULL },
    { "REGEX(true, 'true')", NULL },
    { "REGEX('a1'^^<urn:d>, 'a1')", NULL },
    { "REGEX(BNODE(), '.')", NULL },
    { "REGEX('a1'@en, '1')", "true" },
    { "REGEX('a1'^^<http://www.w3.org/2001/XMLSchema#string>, '1')", "true" },
    { "REGEX(STR(1), '1')", "true" },
    { "LANGMATCHES(1, '*')", NULL },
    { "LANGMATCHES('en', 1)", NULL },
    { "LANGMATCHES('en', '*')", "true" },
    { "MD5(1)", NULL },
    { "SHA1(true)", NULL },
    { "ENCODE_FOR_URI(BNODE())", NULL },
    { "ENCODE_FOR_URI('a b'@en)", "a%20b" },
    { "CONTAINS(BNODE(), 'b')", NULL },
    { "STRSTARTS(BNODE(), 'b')", NULL },
    { "STRENDS(BNODE(), '1')", NULL },
    { "CONCAT(1, 2)", NULL },
    { "STRBEFORE(123, '2')", NULL },
    { "STRAFTER(123, '2')", NULL },
    { "REPLACE(123, '2', 'x')", NULL },
    { "STRDT(BNODE(), <urn:d>)", NULL },
    { "STRLANG(BNODE(), 'en')", NULL },
    { "STRDT('a', <urn:d>)", "a" },
    { "STRLANG('a', 'en')", "a" },
    /* arguments that must be a string or an IRI (issue 188) */
    { "REPLACE('a', 'a', 42)", NULL },
    { "REPLACE('a', 'a', 1.5)", NULL },
    { "REPLACE('a', 'a', true)", NULL },
    { "REPLACE('a', 'a', NOW())", NULL },
    { "REPLACE('a', 'a', <urn:x>)", NULL },
    { "REPLACE('a', 'a', BNODE())", NULL },
    { "REPLACE('a', 'a', 'b'^^<urn:d>)", NULL },
    { "REPLACE('a', 'a', ?u)", NULL },
    { "REPLACE('b', 'a', 42)", NULL },
    { "REPLACE('a', 'a', 42, 'i')", NULL },
    { "REPLACE('a', 'a', '42')", "42" },
    { "REPLACE('a', 'a', '')", "" },
    { "REPLACE('a', 'a', STR(42))", "42" },
    { "REPLACE('a', 'a', " XSD_TYPED("b", "string") ")", "b" },
    { "REPLACE('a', 'a', 'b'@en)", NULL },
    { "REPLACE('a'@en, 'a', 'b'@en)", NULL },
    { "LANG(REPLACE('a'@en, 'a', 'b'))", "en" },
    { "STRLANG('a', 42)", NULL },
    { "STRLANG('a', 1.5)", NULL },
    { "STRLANG('a', true)", NULL },
    { "STRLANG('a', NOW())", NULL },
    { "STRLANG('a', <urn:x>)", NULL },
    { "STRLANG('a', BNODE())", NULL },
    { "STRLANG('a', 'en'^^<urn:d>)", NULL },
    { "STRLANG('a', 'en'@fr)", NULL },
    { "STRLANG('a', ?u)", NULL },
    { "LANG(STRLANG('a', 'en'))", "en" },
    { "LANG(STRLANG('a', STR('en'@fr)))", "en" },
    { "LANG(STRLANG('a', " XSD_TYPED("en", "string") "))", "en" },
    { "STRDT('a', 42)", NULL },
    { "STRDT('a', 1.5)", NULL },
    { "STRDT('a', true)", NULL },
    { "STRDT('a', NOW())", NULL },
    { "STRDT('a', 'urn:d')", NULL },
    { "STRDT('a', 'urn:d'@en)", NULL },
    { "STRDT('a', " XSD_TYPED("urn:d", "string") ")", NULL },
    { "STRDT('a', BNODE())", NULL },
    { "STRDT('a', ?u)", NULL },
    { "DATATYPE(STRDT('a', <urn:d>))", "urn:d" },
    { "DATATYPE(STRDT('a', IRI('urn:d')))", "urn:d" },
    /* Values of xsd:date (issue 183) */
    { XSD_TYPED("2026-01-02", "date") " = " XSD_TYPED("2026-01-02", "date"),
      "true" },
    { XSD_TYPED("2026-01-02", "date") " = " XSD_TYPED("2026-01-03", "date"),
      "false" },
    { XSD_TYPED("2026-01-02", "date") " != " XSD_TYPED("2026-01-03", "date"),
      "true" },
    { XSD_TYPED("2026-01-02", "date") " < " XSD_TYPED("2026-01-03", "date"),
      "true" },
    { XSD_TYPED("2026-01-02", "date") " > " XSD_TYPED("2026-01-03", "date"),
      "false" },
    { XSD_TYPED("2026-01-02", "date") " <= " XSD_TYPED("2026-01-02", "date"),
      "true" },
    { XSD_TYPED("2026-01-02", "date") " >= " XSD_TYPED("2026-01-03", "date"),
      "false" },
    /* text order is not date order */
    { XSD_TYPED("9999-01-02", "date") " < " XSD_TYPED("10000-01-02", "date"),
      "true" },
    { XSD_TYPED("-0044-01-02", "date") " < " XSD_TYPED("-0043-01-02", "date"),
      "true" },
    { XSD_TYPED("-0001-12-31", "date") " < " XSD_TYPED("0001-01-01", "date"),
      "true" },
    { XSD_TYPED("2026-01-02+14:00", "date") " = "
      XSD_TYPED("2026-01-01-10:00", "date"),
      "true" },
    { XSD_TYPED("-0001-12-31-10:00", "date") " = "
      XSD_TYPED("0001-01-01+14:00", "date"), "true" },
    { XSD_TYPED("-0001-12-31-10:00", "date") " < "
      XSD_TYPED("0001-01-01", "date"), NULL },
    { XSD_TYPED("0001-01-01", "date") " > "
      XSD_TYPED("-0001-12-31-10:00", "date"), NULL },
    { XSD_TYPED("2026-01-02+05:00", "date") " < "
      XSD_TYPED("2026-01-02Z", "date"),
      "true" },
    { XSD_TYPED("2026-01-02", "date") " = " XSD_TYPED("2026-01-02Z", "date"),
      NULL },
    { XSD_TYPED("2026-01-02", "date") " < " XSD_TYPED("2026-01-02Z", "date"),
      NULL },
    { XSD_TYPED("2026-01-02", "date") " < " XSD_TYPED("2026-01-03Z", "date"),
      "true" },
    { XSD_TYPED("2026-01-02", "date") " IN (" XSD_TYPED("2026-01-03", "date")
      ", " XSD_TYPED("2026-01-02", "date") ")",
      "true" },
    /* a date is never equal to a dateTime and they have no order */
    { XSD_TYPED("2026-01-02", "date") " = "
      XSD_TYPED("2026-01-02T00:00:00Z", "dateTime"),
      "false" },
    { XSD_TYPED("2026-01-02", "date") " != "
      XSD_TYPED("2026-01-02T00:00:00Z", "dateTime"),
      "true" },
    { XSD_TYPED("2026-01-02", "date") " < "
      XSD_TYPED("2027-01-02T00:00:00Z", "dateTime"),
      NULL },
    { XSD_TYPED("2026-01-02", "date") " = '2026-01-02'", NULL },
    { XSD_TYPED("2026-01-02", "date") " = 2026", NULL },
    /* terms are not values */
    { "sameTerm(" XSD_TYPED("2026-01-02Z", "date") ", "
      XSD_TYPED("2026-01-02Z", "date") ")",
      "true" },
    { "sameTerm(" XSD_TYPED("2026-01-02Z", "date") ", "
      XSD_TYPED("2026-01-02+00:00", "date") ")",
      "false" },
    /* ill-typed dates */
    { XSD_TYPED("2026-02-30", "date"), "2026-02-30" },
    { XSD_TYPED("2026-02-30", "date") " = " XSD_TYPED("2026-02-30", "date"),
      "true" },
    { XSD_TYPED("2026-02-30", "date") " != " XSD_TYPED("2026-02-28", "date"),
      NULL },
    { XSD_TYPED("2026-02-30", "date") " < " XSD_TYPED("2026-02-28", "date"),
      NULL },
    { "YEAR(" XSD_TYPED("2026-02-30", "date") ")", NULL },
    /* a year too early to count is ill-typed */
    { XSD_TYPED("-2147483646-01-01", "date") " < "
      XSD_TYPED("2026-01-02", "date"),
      NULL },
    { "STR(" XSD_TYPED("0033-04-03", "date") ")", "0033-04-03" },
    { "STR(" XSD_TYPED("-0044-03-15+00:00", "date") ")", "-0044-03-15+00:00" },
    { "DATATYPE(" XSD_TYPED("2026-01-02", "date") ")",
      "http://www.w3.org/2001/XMLSchema#date" },
    { "IF(" XSD_TYPED("2026-01-02", "date") ", 1, 2)", NULL },
    { "!" XSD_TYPED("2026-01-02", "date"), NULL },
    /* casts */
    { XSD_CAST("date", "'2026-01-02'"), "2026-01-02" },
    { XSD_CAST("date",
      "'2026-01-02'^^<http://www.w3.org/2001/XMLSchema#string>"),
      "2026-01-02" },
    { XSD_CAST("date", "'2026-02-30'"), NULL },
    { XSD_CAST("date", "20260102"), NULL },
    { XSD_CAST("date", XSD_TYPED("2026-02-30", "date")), NULL },
    { XSD_CAST("date", XSD_TYPED("2026-01-02T23:30:00-05:00", "dateTime")),
      "2026-01-02-05:00" },
    { XSD_CAST("date", XSD_TYPED("0033-01-31T24:00:00Z", "dateTime")),
      "0033-02-01Z" },
    { XSD_CAST("date", XSD_TYPED("2147483646-12-31T24:00:00Z", "dateTime")),
      NULL },
    { XSD_CAST("dateTime", XSD_TYPED("2026-01-02", "date")),
      "2026-01-02T00:00:00" },
    { XSD_CAST("dateTime", XSD_TYPED("2026-01-02+05:30", "date")),
      "2026-01-02T00:00:00+05:30" },
    { XSD_CAST("dateTime", XSD_TYPED("2026-01-02-00:00", "date")),
      "2026-01-02T00:00:00-00:00" },
    { XSD_CAST("date", XSD_TYPED("2026-01-02T24:00:00-00:00", "dateTime")),
      "2026-01-03-00:00" },
    { "TZ(" XSD_CAST("dateTime", XSD_TYPED("2026-01-02-00:00", "date")) ")",
      "-00:00" },
    { "TZ(" XSD_CAST("date",
      XSD_TYPED("2026-01-02T00:00:00-00:00", "dateTime")) ")", "-00:00" },
    { XSD_CAST("dateTime", XSD_TYPED("2026-01-02Z", "date")) " = "
      XSD_TYPED("2026-01-02T00:00:00Z", "dateTime"),
      "true" },
    { XSD_CAST("dateTime", XSD_TYPED("0001-01-01+01:00", "date")) " = "
      XSD_TYPED("0001-01-01T00:00:00+01:00", "dateTime"),
      "true" },
    { XSD_CAST("string", XSD_TYPED("2026-01-02Z", "date")), "2026-01-02Z" },
    { XSD_CAST("integer", XSD_TYPED("2026-01-02", "date")), NULL },
    { XSD_CAST("dateTime",
      "'2026-01-02T00:00:00Z'^^<http://www.w3.org/2001/XMLSchema#string>"),
      "2026-01-02T00:00:00Z" },
    /* the parts of a date */
    { "YEAR(" XSD_TYPED("-0044-03-15", "date") ")", "-44" },
    { "MONTH(" XSD_TYPED("2026-01-02", "date") ")", "1" },
    { "DAY(" XSD_TYPED("2026-01-02+14:00", "date") ")", "2" },
    { "HOURS(" XSD_TYPED("2026-01-02", "date") ")", NULL },
    { "SECONDS(" XSD_TYPED("2026-01-02", "date") ")", NULL },
    { "TZ(" XSD_TYPED("2026-01-02", "date") ")", "" },
    { "TZ(" XSD_TYPED("2026-01-02+00:00", "date") ")", "+00:00" },
    { "TZ(" XSD_TYPED("2026-01-02-00:00", "date") ")", "-00:00" },
    { "TZ(" XSD_TYPED("2026-01-02-05:30", "date") ")", "-05:30" },
    { "TIMEZONE(" XSD_TYPED("2026-01-02+05:30", "date") ")", "PT5H30M" },
    { "TIMEZONE(" XSD_TYPED("2026-01-02", "date") ")", NULL },
    { "TO_UNIXTIME(" XSD_TYPED("2026-01-02", "date") ")", NULL },
    /* TIMEZONE of ten hours or more (issue 183) */
    { "TIMEZONE(" XSD_TYPED("2026-01-02T00:00:00+13:00", "dateTime") ")",
      "PT13H" },
    { "TIMEZONE(" XSD_TYPED("2026-01-02T00:00:00-10:30", "dateTime") ")",
      "-PT10H30M" },
    { "TIMEZONE(" XSD_TYPED("2026-01-02-12:45", "date") ")", "-PT12H45M" },
    { "TIMEZONE(" XSD_TYPED("2026-01-02+00:00", "date") ")", "PT0S" },
    { "TZ(" XSD_TYPED("2026-01-02T00:00:00+00:00", "dateTime") ")",
      "+00:00" },
    { "TZ(" XSD_TYPED("2026-01-02T00:00:00-00:00", "dateTime") ")",
      "-00:00" },
    { "TZ(" XSD_CAST("dateTime", "'2026-01-02T00:00:00-00:00'") ")",
      "-00:00" },
    { "STR(" XSD_TYPED("2026-01-02T00:00:00-00:00", "dateTime") ")",
      "2026-01-02T00:00:00-00:00" },
    { "TIMEZONE(" XSD_TYPED("2026-01-02T00:00:00-00:00", "dateTime") ")",
      "PT0S" },
    /* TO_UNIXTIME uses the timezone (issue 184) */
    { "TO_UNIXTIME(" XSD_TYPED("1970-01-01T01:00:00+01:00", "dateTime") ")",
      "0" },
    { "TO_UNIXTIME(" XSD_TYPED("1969-12-31T18:30:00-05:30", "dateTime") ")",
      "0" },
    { "TO_UNIXTIME(" XSD_TYPED("1970-01-01T00:00:00+14:00", "dateTime") ")",
      "-50400" },
    { "TO_UNIXTIME(" XSD_TYPED("1970-01-01T01:00:00", "dateTime") ")",
      "3600" },
    { "FROM_UNIXTIME(0) = " XSD_TYPED("1970-01-01T00:00:00Z", "dateTime"),
      "true" },
    { "FROM_UNIXTIME(1) > " XSD_TYPED("1970-01-01T01:00:00+01:00", "dateTime"),
      "true" },
    { "NOW() > " XSD_TYPED("2020-01-01T00:00:00Z", "dateTime"), "true" },
    /* end of tests */
    { NULL, NULL }
  };
  int failures = 0;
  int i;

  for(i = 0; tests[i].expression; i++)
    failures += test_expression_value(world, tests[i].expression, tests[i].value);

  /* Wide Unix timestamps need a time_t with at least 37 bits. */
  if(sizeof(time_t) * CHAR_BIT >= 37) {
    failures += test_expression_value(world,
      "TO_UNIXTIME(" XSD_TYPED("1900-01-01T00:00:00Z", "dateTime") ")"
      " = -2208988800", "true");
    failures += test_expression_value(world,
      "sameTerm(TO_UNIXTIME(" XSD_TYPED("2040-01-01T00:00:00Z", "dateTime") "),"
      "2208988800)", "true");
    failures += test_expression_value(world,
      "TO_UNIXTIME(" XSD_TYPED("0001-01-01T00:00:00+00:01", "dateTime") ")"
      " = TO_UNIXTIME(" XSD_TYPED("-0001-12-31T23:59:00Z", "dateTime") ")",
      "true");
    failures += test_expression_value(world,
      "TO_UNIXTIME(" XSD_TYPED("-0001-12-31T23:59:00Z", "dateTime") ")"
      " = -62135596860", "true");
    /* FROM_UNIXTIME is not limited to the range of int (issue 187) */
    failures += test_expression_value(world,
      "STR(FROM_UNIXTIME(2208988800))", "2040-01-01T00:00:00Z");
    failures += test_expression_value(world,
      "STR(FROM_UNIXTIME(-2208988800))", "1900-01-01T00:00:00Z");
    failures += test_expression_value(world,
      "STR(FROM_UNIXTIME(TO_UNIXTIME("
      XSD_TYPED("2040-01-01T00:00:00Z", "dateTime") ")))",
      "2040-01-01T00:00:00Z");
    failures += test_expression_value(world,
      "STR(FROM_UNIXTIME(TO_UNIXTIME("
      XSD_TYPED("1900-01-01T00:00:00Z", "dateTime") ")))",
      "1900-01-01T00:00:00Z");
    failures += test_expression_value(world,
      "STR(FROM_UNIXTIME(2208988800.9))", "2040-01-01T00:00:00Z");
    failures += test_expression_value(world,
      "STR(FROM_UNIXTIME(2208988800e0))", "2040-01-01T00:00:00Z");
    failures += test_expression_value(world,
      "STR(FROM_UNIXTIME('2208988800'))", "2040-01-01T00:00:00Z");
  } else if(sizeof(time_t) * CHAR_BIT == 32) {
    failures += test_expression_value(world, "FROM_UNIXTIME(2208988800)", NULL);
    failures += test_expression_value(world, "FROM_UNIXTIME(-2208988800)",
                                      NULL);
    failures += test_expression_value(world,
      "TO_UNIXTIME(" XSD_TYPED("2040-01-01T00:00:00Z", "dateTime") ")", NULL);
    failures += test_expression_value(world,
      "TO_UNIXTIME(" XSD_TYPED("1900-01-01T00:00:00Z", "dateTime") ")", NULL);
  }

  failures += test_decimal_cast_locale(world);
  return failures;
}


static int
test_concat_typed_node_error(rasqal_world* world)
{
  static const unsigned char text[] = "SELECT ?x {} ORDER BY CONCAT(?x, 'a')";
  rasqal_query* query = rasqal_new_query(world, "sparql11", NULL);
  rasqal_literal* integer = NULL;
  rasqal_literal* node = NULL;
  rasqal_literal* result;
  rasqal_expression* concat;
  int error = 0;
  int rc = 1;

  if(!query)
    return 1;
  if(rasqal_query_prepare(query, text, NULL))
    goto tidy;
  concat = rasqal_query_get_order_condition(query, 0);
  if(!concat)
    goto tidy;
  result = rasqal_expression_evaluate2(concat, query->eval_context, &error);
  if(result || error) {
    rasqal_free_literal(result);
    goto tidy;
  }
  integer = rasqal_new_integer_literal(world, RASQAL_LITERAL_INTEGER, 42);
  if(!integer)
    goto tidy;
  node = rasqal_literal_as_node(integer);
  if(!node || node->type != RASQAL_LITERAL_STRING)
    goto tidy;
  if(rasqal_query_set_variable2(query, RASQAL_VARIABLE_TYPE_NORMAL,
                                (const unsigned char*)"x", node))
    goto tidy;
  node = NULL;

  result = rasqal_expression_evaluate2(concat, query->eval_context, &error);
  rc = result != NULL || !error;
  rasqal_free_literal(result);

  tidy:
  rasqal_free_literal(node);
  rasqal_free_literal(integer);
  rasqal_free_query(query);
  return rc;
}


static int
test_order_by_typed_node(rasqal_world* world)
{
  static const unsigned char text[] = "SELECT ?i { VALUES ?i { 1 2 } } "
    "ORDER BY IF(?i = 1, ?x, " XSD_TYPED("2020-01-01T00:00:00Z", "dateTime") ")";
  rasqal_query* query = rasqal_new_query(world, "sparql11", NULL);
  rasqal_query_results* results = NULL;
  rasqal_literal* datetime = NULL;
  rasqal_literal* node = NULL;
  rasqal_literal* binding = NULL;
  int i;
  int rc = 1;

  if(!query)
    return 1;
  if(rasqal_query_prepare(query, text, NULL))
    goto tidy;
  datetime = rasqal_new_typed_literal(world, RASQAL_LITERAL_DATETIME,
                       (const unsigned char*)"2020-01-02T00:00:00Z");
  if(!datetime)
    goto tidy;
  node = rasqal_literal_as_node(datetime);
  if(!node || node->type != RASQAL_LITERAL_STRING)
    goto tidy;
  binding = rasqal_new_literal_from_literal(node);
  if(rasqal_query_set_variable2(query, RASQAL_VARIABLE_TYPE_NORMAL,
                                (const unsigned char*)"x", binding))
    goto tidy;
  binding = NULL;
  results = rasqal_query_execute(query);
  if(!results)
    goto tidy;

  for(i = 2; i > 0; i--) {
    rasqal_literal* value;
    int error = 0;

    if(rasqal_query_results_finished(results))
      goto tidy;
    value = rasqal_query_results_get_binding_value(results, 0);
    if(!value || rasqal_literal_as_integer(value, &error) != i || error) {
      fprintf(stderr, "Expected ORDER BY row %d, got ", i);
      rasqal_literal_print(value, stderr);
      fputc('\n', stderr);
      goto tidy;
    }
    rasqal_query_results_next(results);
  }

  rc = !rasqal_query_results_finished(results) ||
       node->type != RASQAL_LITERAL_STRING ||
       strcmp((const char*)node->string, "2020-01-02T00:00:00Z");

  tidy:
  if(results)
    rasqal_free_query_results(results);
  rasqal_free_literal(binding);
  rasqal_free_literal(node);
  rasqal_free_literal(datetime);
  rasqal_free_query(query);
  return rc;
}


/* Check the rows of query results and their order */
static int
test_result_rows(rasqal_world* world)
{
  static const struct {
    const char* query;
    /* values separated by commas with "-" if unbound; a space after a row */
    const char* rows;
  } tests[] = {
    { "SELECT ?a ?b (COUNT(*) AS ?n) { VALUES (?a ?b) "
      "{ (UNDEF 1) (UNDEF 2) (3 1) (UNDEF 1) } } GROUP BY ?a ?b",
      "-,1,2 -,2,1 3,1,1 " },
    { "SELECT (COUNT(DISTINCT *) AS ?n) { VALUES (?a ?b) "
      "{ (UNDEF 1) (UNDEF 2) (UNDEF 1) } }",
      "2 " },
    { "SELECT ?s (COUNT(*) AS ?n) { VALUES ?s { 2 1 2 } } "
      "GROUP BY ?s (?s/0)",
      "1,1 2,2 " },
    { "SELECT ?s (COUNT(*) AS ?n) { VALUES ?s { 2 1 2 } } "
      "GROUP BY (?s/0) ?s",
      "1,1 2,2 " },
    /* STRLEN of an unbound value is unbound but not an error */
    { "SELECT (COUNT(*) AS ?n) { VALUES ?q { 'x' UNDEF <urn:u> UNDEF } } "
      "GROUP BY (STRLEN(?q))",
      "3 1 " },
    { "SELECT (COUNT(*) AS ?n) { VALUES ?s { 2 1 0 0 } } "
      "GROUP BY (1/?s)",
      "2 1 1 " },
    { "SELECT ?s { VALUES ?s { 2 1 } } ORDER BY ?none ?s",
      "1 2 " },
    { "SELECT ?s { VALUES ?s { 2 1 } } ORDER BY (?s/0) DESC(?s)",
      "2 1 " },
    { "SELECT ?a ?s { VALUES (?a ?s) "
      "{ (1 1) (UNDEF 2) (2 3) (UNDEF 1) } } ORDER BY ?a ?s",
      "-,1 -,2 1,1 2,3 " },
    { "SELECT ?a ?s { VALUES (?a ?s) "
      "{ (1 1) (UNDEF 2) (2 3) (UNDEF 1) } } ORDER BY DESC(?a) ?s",
      "2,3 1,1 -,1 -,2 " },
    { "SELECT DISTINCT ?a { VALUES ?a { 'x'^^<urn:d> 'y'^^<urn:d> "
      "'yy'^^<urn:d> 'x'^^<urn:d> } } ORDER BY ?a",
      "x y yy " },
    /* REPLACE must not change its argument */
    { "SELECT (LANG(REPLACE(?a, 'a', 'z')) AS ?r) (LANG(?a) AS ?l) "
      "{ VALUES ?a { 'abc'@en } }",
      "en,en " },
    { "SELECT (DATATYPE(REPLACE(?a, 'a', 'z')) AS ?r) (DATATYPE(?a) AS ?d) "
      "{ VALUES ?a { 'abc'^^<http://www.w3.org/2001/XMLSchema#string> } }",
      "http://www.w3.org/2001/XMLSchema#string,"
      "http://www.w3.org/2001/XMLSchema#string " },
    { "SELECT (AVG(?a/1) AS ?v) { VALUES ?a { 'x' 1 2 3 } }",
      "- " },
    { "SELECT (AVG(?a/1) AS ?v) { VALUES ?a { 1 2 3 'x' } }",
      "- " },
    { "SELECT (AVG(?a) AS ?v) { VALUES ?a { 1 UNDEF 2 3 } }",
      "- " },
    { "SELECT (AVG(?a) AS ?v) { VALUES ?a { 'x' } }",
      "- " },
    { "SELECT ?g (AVG(?a) AS ?v) { VALUES (?g ?a) "
      "{ (1 'x') (1 1) (2 3) (2 5) } } GROUP BY ?g",
      "1,- 2,4.0 " },
    { "SELECT (AVG(?a) AS ?v) { VALUES ?a { UNDEF } }",
      "- " },
    /* no values to count */
    { "SELECT (AVG(?a) AS ?v) { VALUES ?a { } }",
      "0 " },
    /* DISTINCT must not depend on the order of the rows */
    { "SELECT (AVG(DISTINCT ?a/1) AS ?v) "
      "{ VALUES ?a { 'x' 1 2 'y' 1 3 } }",
      "- " },
    { "SELECT (AVG(DISTINCT ?a/1) AS ?v) "
      "{ VALUES ?a { 1 'x' 2 'y' 1 3 } }",
      "- " },
    { "SELECT (AVG(DISTINCT ?a) AS ?v) { VALUES ?a { 1 2 1 3 } }",
      "2.0 " },
    { "SELECT (SUM(?a/1) AS ?s) { VALUES ?a { 'x' 1 2 3 } }",
      "- " },
    { "SELECT (SUM(?a/1) AS ?s) { VALUES ?a { 1 2 3 'x' } }",
      "- " },
    { "SELECT (SUM(?a) AS ?s) { VALUES ?a { 1 UNDEF 2 3 } }",
      "- " },
    { "SELECT (SUM(?a) AS ?s) { VALUES ?a { UNDEF } }",
      "- " },
    { "SELECT (SUM(?a) AS ?s) { VALUES ?a { 'x' } }",
      "- " },
    { "SELECT (SUM(?a) AS ?s) { VALUES ?a { true } }",
      "- " },
    { "SELECT (SUM(?a) AS ?s) { VALUES ?a { } }",
      "0 " },
    { "SELECT (SUM(?a) AS ?s) { VALUES ?a { 5 } }",
      "5 " },
    { "SELECT ?s (DATATYPE(?s) AS ?type) { "
      "{ SELECT (SUM(?a) AS ?s) { VALUES ?a { 2147483647 1 } } } }",
      "2147483648,http://www.w3.org/2001/XMLSchema#integer " },
    { "SELECT ?s (DATATYPE(?s) AS ?type) { "
      "{ SELECT (SUM(?a) AS ?s) { VALUES ?a { 2147483647 1 1 } } } }",
      "2147483649,http://www.w3.org/2001/XMLSchema#integer " },
    { "SELECT ?g (SUM(?a) AS ?s) { VALUES (?g ?a) "
      "{ (1 'x') (1 1) (2 3) (2 5) } } GROUP BY ?g",
      "1,- 2,8 " },
    { "SELECT (SUM(DISTINCT ?a) AS ?s) { VALUES ?a { 1 2 1 3 } }",
      "6 " },
    /* #175: a boolean is not a number */
    { "SELECT (AVG(?a) AS ?v) { VALUES ?a { true } }",
      "- " },
    { "SELECT (AVG(?a) AS ?v) { VALUES ?a { 1 true } }",
      "- " },
    { "SELECT (AVG(?a) AS ?v) { VALUES ?a { true 1 } }",
      "- " },
    /* #174: an error or unbound row makes these aggregates an error */
    { "SELECT (MIN(?a+1) AS ?n) (MAX(?a+1) AS ?x) "
      "(GROUP_CONCAT(STR(?a+1)) AS ?g) { VALUES ?a { 1 2 3 } }",
      "2,4,2 3 4 " },
    { "SELECT (MIN(?a+1) AS ?n) (MAX(?a+1) AS ?x) "
      "(GROUP_CONCAT(STR(?a+1)) AS ?g) { VALUES ?a { 'x' 1 2 } }",
      "-,-,- " },
    { "SELECT (MIN(?a+1) AS ?n) (MAX(?a+1) AS ?x) "
      "(GROUP_CONCAT(STR(?a+1)) AS ?g) { VALUES ?a { 1 2 'x' } }",
      "-,-,- " },
    { "SELECT (MIN(?a) AS ?n) (MAX(?a) AS ?x) (GROUP_CONCAT(?a) AS ?g) "
      "{ VALUES ?a { 1 UNDEF 2 } }",
      "-,-,- " },
    { "SELECT (MIN(?a) AS ?n) (MAX(?a) AS ?x) (GROUP_CONCAT(?a) AS ?g) "
      "{ VALUES ?a { UNDEF } }",
      "-,-,- " },
    { "SELECT (MIN(?a) AS ?n) (MAX(?a) AS ?x) (GROUP_CONCAT(?a) AS ?g) "
      "{ VALUES ?a { } }",
      "-,-, " },
    { "SELECT (MIN(DISTINCT ?a+1) AS ?n) "
      "(GROUP_CONCAT(DISTINCT ?a) IN ('1 x', 'x 1') AS ?g) "
      "{ VALUES ?a { 1 'x' 1 } }",
      "-,true " },
    { "SELECT (GROUP_CONCAT(?a, ?a+1) AS ?g) (GROUP_CONCAT(?a+1, ?a) AS ?h) "
      "{ VALUES ?a { 1 'x' } }",
      "-,- " },
    { "SELECT (GROUP_CONCAT(?a, ?a+1) AS ?g) "
      "{ VALUES ?a { 1 2 } }",
      "1 2 2 3 " },
    { "SELECT (COUNT(?a+1) AS ?c) (SAMPLE(?a+1) AS ?s) "
      "{ VALUES ?a { 'x' UNDEF 1 2 } }",
      "2,2 " },
    { "SELECT ?g (MIN(?a+1) AS ?n) (GROUP_CONCAT(?a) AS ?c) "
      "{ VALUES (?g ?a) { (1 'x') (1 1) (2 3) (2 5) (3 UNDEF) } } GROUP BY ?g",
      "1,-,x 1 2,4,3 5 3,-,- " },
    /* #174: the sum of one value is a calculated value */
    { "SELECT (SUM(?a) AS ?s) (DATATYPE(SUM(?a)) AS ?d) "
      "{ VALUES ?a { '5'^^<http://www.w3.org/2001/XMLSchema#byte> } }",
      "5,http://www.w3.org/2001/XMLSchema#integer " },
    { "SELECT (SUM(?a) AS ?s) (DATATYPE(SUM(?a)) AS ?d) "
      "{ VALUES ?a { " XSD_TYPED("2147483648", "long") " } }",
      "2147483648,http://www.w3.org/2001/XMLSchema#integer " },
    { "SELECT (SUM(?a) AS ?s) (DATATYPE(SUM(?a)) AS ?d) "
      "{ VALUES ?a { " XSD_TYPED("18446744073709551615", "unsignedLong") " } }",
      "18446744073709551615,http://www.w3.org/2001/XMLSchema#integer " },
    { "SELECT (SUM(?a) AS ?s) (DATATYPE(SUM(?a)) AS ?d) "
      "{ VALUES ?a { 1.5e0 } }",
      "1.5E0,http://www.w3.org/2001/XMLSchema#double " },
    { "SELECT (SUM(?a) AS ?s) (DATATYPE(SUM(?a)) AS ?d) "
      "{ VALUES ?a { 1.50 } }",
      "1.50,http://www.w3.org/2001/XMLSchema#decimal " },
    { "SELECT (SUM(?a) AS ?s) { VALUES ?a { 1.0000000000000002e0 } }",
      "1.0000000000000002E0 " },
    { "SELECT (SUM(?a) AS ?s) { VALUES ?a { 0.000000000000000001 } }",
      "0.000000000000000001 " },
    { "SELECT (SUM(?a) AS ?s) { VALUES ?a { 0.00000000000000000001 } }",
      "0.00000000000000000001 " },
    { "SELECT (SUM(?a) AS ?s) { VALUES ?a "
      "{ 0.00000000000000000001 0.00000000000000000001 } }",
      "0.00000000000000000002 " },
    { "SELECT (AVG(?a) AS ?v) { VALUES ?a { 0.00000000000000000001 } }",
      "0.00000000000000000001 " },
    { "SELECT (SUM(?a) AS ?s) (AVG(?a) AS ?v) { VALUES ?a "
      "{ -0.0000000000000000000123 -0.0000000000000000000245 } }",
      "-0.0000000000000000000368,-0.0000000000000000000184 " },
    { "SELECT (SUM(?a) AS ?s) (DATATYPE(SUM(?a)) AS ?d) "
      "{ VALUES ?a { '1.5'^^<http://www.w3.org/2001/XMLSchema#float> } }",
      "1.5E0,http://www.w3.org/2001/XMLSchema#float " },
    { "SELECT (SUM(?a) AS ?s) (DATATYPE(SUM(?a)) AS ?d) "
      "{ VALUES ?a { 99999999999 } }",
      "99999999999,http://www.w3.org/2001/XMLSchema#integer " },
    /* but they are still put in order by text (issue 180) */
    { "SELECT ?a { VALUES ?a { 'c'^^<urn:d> 'a'^^<urn:d> 'b'^^<urn:d> } } "
      "ORDER BY ?a",
      "a b c " },
    { "SELECT ?a { VALUES ?a { 'c'^^<urn:d> 'a'^^<urn:d> 'b'^^<urn:d> } } "
      "ORDER BY DESC(?a)",
      "c b a " },
    { "SELECT (MIN(?a) AS ?min) (MAX(?a) AS ?max) "
      "{ VALUES ?a { 'b'^^<urn:d> 'a'^^<urn:d> 'c'^^<urn:d> } }",
      "a,c " },
    { "SELECT (MIN(?a) AS ?min) (MAX(?a) AS ?max) "
      "{ VALUES ?a { 'b' 'a' 'c' } }",
      "a,c " },
    { "SELECT (MIN(?a) AS ?min) (MAX(?a) AS ?max) "
      "{ VALUES ?a { 1.0000000000000002 1e0 1.0000000000000004e0 } }",
      "1e0,1.0000000000000004e0 " },
    /* Ill-typed numbers from data as a condition (issue 180) */
    { "SELECT ?a { VALUES ?a { 1 " XSD_TYPED("abc", "integer") " 0 "
      "'x'^^<urn:d> } FILTER(!?a) }",
      "abc 0 " },
    /* ORDER BY is a total order of any values (#178) */
    { "SELECT ?a { VALUES ?a { 'q'^^<urn:d> 2 <urn:x> 1.5 UNDEF 'x' "
      "'2020-01-01T00:00:00Z'^^<http://www.w3.org/2001/XMLSchema#dateTime> "
      "true 1e1 'bad'^^<http://www.w3.org/2001/XMLSchema#integer> } } "
      "ORDER BY ?a",
      "- urn:x true 1.5 2 1e1 x 2020-01-01T00:00:00Z bad q " },
    { "SELECT ?a { VALUES ?a { true 'x' <urn:x> 1e1 'q'^^<urn:d> UNDEF "
      "'bad'^^<http://www.w3.org/2001/XMLSchema#integer> 1.5 "
      "'2020-01-01T00:00:00Z'^^<http://www.w3.org/2001/XMLSchema#dateTime> "
      "2 } } ORDER BY ?a",
      "- urn:x true 1.5 2 1e1 x 2020-01-01T00:00:00Z bad q " },
    { "SELECT ?a { VALUES ?a { 'q'^^<urn:d> 2 <urn:x> 1.5 UNDEF 'x' "
      "'2020-01-01T00:00:00Z'^^<http://www.w3.org/2001/XMLSchema#dateTime> "
      "true 1e1 'bad'^^<http://www.w3.org/2001/XMLSchema#integer> } } "
      "ORDER BY DESC(?a)",
      "q bad 2020-01-01T00:00:00Z x 1e1 2 1.5 true urn:x - " },
    { "SELECT ?i { VALUES (?i ?a) { (1 'x'@en) (2 'x'^^<urn:d>) (3 'x') "
      "(4 'x'^^<urn:c>) } } ORDER BY ?a",
      "3 1 4 2 " },
    { "SELECT ?i { VALUES (?i ?a) { (1 'x'@en) (2 'x'^^<urn:d>) (3 'x') "
      "(4 'x'^^<urn:c>) } } ORDER BY DESC(?a)",
      "2 4 1 3 " },
    { "SELECT (isBlank(?b) AS ?r) { { BIND(<urn:x> AS ?b) } UNION "
      "{ BIND(BNODE() AS ?b) } UNION { BIND(1 AS ?b) } } ORDER BY ?b",
      "true false false " },
    { "SELECT ?a { VALUES ?a { 1 'NaN'^^<http://www.w3.org/2001/XMLSchema#"
      "double> 3 -2e0 'INF'^^<http://www.w3.org/2001/XMLSchema#float> 2 } } "
      "ORDER BY ?a",
      "-2e0 1 2 3 INF NaN " },
    { "SELECT ?i { VALUES (?i ?x) "
      "{ (3 1e0) (2 1.0000000000000002) (1 1.0000000000000004e0) } } "
      "ORDER BY ?x ?i",
      "3 2 1 " },
    /* two decimals that differ may be the same double */
    { "SELECT ?a { VALUES ?a { 1.00000000000000000002 1e0 "
      "1.00000000000000000001 } } ORDER BY ?a",
      "1e0 1.00000000000000000001 1.00000000000000000002 " },
    /* These finite decimals are outside the double range. */
#define ZEROES_10 "0000000000"
#define ZEROES_100 ZEROES_10 ZEROES_10 ZEROES_10 ZEROES_10 ZEROES_10 \
  ZEROES_10 ZEROES_10 ZEROES_10 ZEROES_10 ZEROES_10
#define HUGE_DECIMAL(digit) digit ZEROES_100 ZEROES_100 ZEROES_100 ZEROES_10 ".0"
    { "SELECT ?i { VALUES (?i ?x) { "
      "(3 " HUGE_DECIMAL("1") ") (2 " XSD_TYPED("INF", "double") ") "
      "(1 " HUGE_DECIMAL("2") ") (4 " XSD_TYPED("-INF", "float") ") "
      "(5 " HUGE_DECIMAL("-1") ") (6 " HUGE_DECIMAL("-2") ") "
      "(7 " XSD_TYPED("NaN", "double") ") } } ORDER BY ?x ?i",
      "4 6 5 3 1 2 7 " },
#undef HUGE_DECIMAL
#undef ZEROES_100
#undef ZEROES_10
    /* one dateTime has no timezone so < cannot compare them */
    { "SELECT ?i { VALUES (?i ?a) { "
      "(1 '2020-01-01T05:00:00'^^<http://www.w3.org/2001/XMLSchema#dateTime>) "
      "(2 '2020-01-01T04:00:00Z'^^<http://www.w3.org/2001/XMLSchema#dateTime>)"
      "(3 '2020-01-01T06:00:00Z'^^<http://www.w3.org/2001/XMLSchema#dateTime>)"
      "(4 '2020-01-01T03:00:00'^^<http://www.w3.org/2001/XMLSchema#dateTime>)"
      "} } ORDER BY ?a",
      "4 2 1 3 " },
    /* later keys are used only if the values of the first are equal (#178) */
    { "SELECT ?a ?i { VALUES (?a ?i) { ('x'^^<urn:d> 1) ('x'^^<urn:c> 3) "
      "('x'^^<urn:d> 0) ('x'^^<urn:c> 2) } } ORDER BY ?a ?i",
      "x,2 x,3 x,0 x,1 " },
    { "SELECT ?a ?i { VALUES (?a ?i) { ('x'^^<urn:d> 1) ('x'^^<urn:c> 3) "
      "('x'^^<urn:d> 0) ('x'^^<urn:c> 2) } } ORDER BY DESC(?a) ?i",
      "x,0 x,1 x,2 x,3 " },
    { "SELECT ?a ?i { VALUES (?a ?i) { (true 1) ('y'^^<urn:d> 2) ('x' 4) "
      "('y'^^<urn:d> 1) ('x' 3) (true 0) } } ORDER BY ?a DESC(?i)",
      "true,1 true,0 x,4 x,3 y,2 y,1 " },
    { "SELECT ?a ?i { VALUES (?a ?i) { (0.1 4) (1e0 3) (1.0 2) (01 1) "
      "(1e-1 0) (1 0) } } ORDER BY ?a ?i",
      "1e-1,0 0.1,4 1,0 01,1 1.0,2 1e0,3 " },
    /* aggregates as ORDER BY and HAVING conditions (#178) */
    { "SELECT ?p { VALUES (?p ?a) { (1 5) (2 1) (2 2) (3 3) (2 1) } } "
      "GROUP BY ?p ORDER BY SUM(?a)",
      "3 2 1 " },
    { "SELECT ?p { VALUES (?p ?a) { (1 5) (2 1) (2 2) (3 3) (2 1) } } "
      "GROUP BY ?p ORDER BY (SUM(?a))",
      "3 2 1 " },
    { "SELECT ?p { VALUES (?p ?a) { (1 5) (2 1) (2 2) (3 3) (2 1) } } "
      "GROUP BY ?p ORDER BY DESC(SUM(?a))",
      "1 2 3 " },
    { "SELECT ?p { VALUES (?p ?a) { (1 5) (2 1) (2 2) (3 3) (2 1) } } "
      "GROUP BY ?p ORDER BY COUNT(?a) DESC(?p)",
      "3 1 2 " },
    { "SELECT ?p { VALUES (?p ?a) { (1 5) (2 1) (2 2) (3 3) (2 1) } } "
      "GROUP BY ?p ORDER BY COUNT(*) MAX(?a)",
      "3 1 2 " },
    { "SELECT ?p { VALUES (?p ?a) { (1 5) (2 1) (2 2) (3 3) (2 1) } } "
      "GROUP BY ?p ORDER BY COUNT(DISTINCT ?a) MIN(?a) LIMIT 1",
      "3 " },
    { "SELECT ?p { VALUES (?p ?a) { (1 5) (2 1) (2 2) (3 3) (2 1) } } "
      "GROUP BY ?p HAVING COUNT(?a) ORDER BY ?p",
      "1 2 3 " },
    { "SELECT ?p { VALUES (?p ?a) { (1 5) (2 1) (2 2) (3 3) (2 1) } } "
      "GROUP BY ?p HAVING (SUM(?a) > 3) COUNT(?a) ORDER BY AVG(?a)",
      "2 1 " },
    { "SELECT ?p { VALUES (?p ?a) { (1 5) (2 1) (2 2) (3 3) (2 1) } } "
      "GROUP BY ?p HAVING MIN(?a - 1) ORDER BY SAMPLE(?p)",
      "1 3 " },
    /* Issue #179: white space and comments around a variable after AS */
    { "SELECT (1 AS # c\n ?x # d\n) (2 AS\n$y) {}",
      "1,2 " },
    /* Issue #179: the first and last code points of each UTF-8 length */
    { "SELECT ('\x7f\xc2\x80\xdf\xbf' AS ?a) "
      "(\"\xe0\xa0\x80\xef\xbf\xbf\" AS ?b) ('''\xed\x9f\xbf\xee\x80\x80''' AS ?c) "
      "(\"\"\"\xf0\x90\x80\x80\xf4\x8f\xbf\xbf\"\"\" AS ?d) {} # \xc3\xa9",
      "\x7f\xc2\x80\xdf\xbf,\xe0\xa0\x80\xef\xbf\xbf,"
      "\xed\x9f\xbf\xee\x80\x80,\xf0\x90\x80\x80\xf4\x8f\xbf\xbf " },
    { "PREFIX \xc3\xa9: <http://example.org/\xe2\x82\xac/> "
      "SELECT (\xc3\xa9:\xc3\xa0 AS ?\xc3\xa9) (<urn:\xc3\xa9> AS ?b) "
      "('\\u00e9\\U0001F600' AS ?c) {}",
      "http://example.org/\xe2\x82\xac/\xc3\xa0,urn:\xc3\xa9,"
      "\xc3\xa9\xf0\x9f\x98\x80 " },
    /* Values of xsd:date (issue 183) */
#define DATE_SET(a, b, c) XSD_TYPED(a, "date") " " XSD_TYPED(b, "date") " " \
  XSD_TYPED(c, "date")
    { "SELECT ?a { VALUES ?a { "
      DATE_SET("10000-01-01", "2026-01-02", "-0044-03-15") " "
      DATE_SET("2026-01-02+05:00", "2026-01-02Z", "2026-02-30") " "
      XSD_TYPED("2030-01-01T00:00:00Z", "dateTime") " 'x' } } ORDER BY ?a",
      "x 2030-01-01T00:00:00Z -0044-03-15 2026-01-02+05:00 2026-01-02 "
      "2026-01-02Z 10000-01-01 2026-02-30 " },
    { "SELECT ?a { VALUES ?a { "
      DATE_SET("9999-01-01", "10000-01-01", "2026-01-02") " } } "
      "ORDER BY DESC(?a)",
      "10000-01-01 9999-01-01 2026-01-02 " },
    { "SELECT (MIN(?a) AS ?min) (MAX(?a) AS ?max) { VALUES ?a { "
      DATE_SET("9999-01-01", "10000-01-01", "2026-01-02") " } }",
      "2026-01-02,10000-01-01 " },
    { "SELECT (MIN(?a) AS ?min) (MAX(?a) AS ?max) { VALUES ?a { "
      DATE_SET("2026-01-02", "2026-01-02+05:00", "2026-01-02Z") " } }",
      "2026-01-02+05:00,2026-01-02Z " },
    { "SELECT ?a { VALUES ?a { "
      DATE_SET("2025-12-31", "2026-01-01", "2026-01-02") " } "
      "FILTER(?a > " XSD_TYPED("2026-01-01", "date") ") }",
      "2026-01-02 " },
    /* These compare terms, so equal values in other timezones differ */
    { "SELECT DISTINCT ?a { VALUES ?a { "
      DATE_SET("2026-01-02Z", "2026-01-02+00:00", "2026-01-02Z") " } }",
      "2026-01-02Z 2026-01-02+00:00 " },
    { "SELECT ?a (COUNT(*) AS ?n) { VALUES ?a { "
      DATE_SET("2026-01-02Z", "2026-01-02+00:00", "2026-01-02Z") " } } "
      "GROUP BY ?a ORDER BY ?n",
      "2026-01-02+00:00,1 2026-01-02Z,2 " },
    { "SELECT ?a { { VALUES ?a { "
      DATE_SET("2026-01-02Z", "2026-01-02+00:00", "2026-01-03Z") " } } "
      "{ VALUES ?a { " XSD_TYPED("2026-01-02Z", "date") " } } }",
      "2026-01-02Z " },
    { "SELECT ?a { VALUES ?a { "
      DATE_SET("2026-01-02Z", "2026-01-02+00:00", "2026-01-03Z") " } "
      "MINUS { VALUES ?a { " XSD_TYPED("2026-01-02Z", "date") " } } }",
      "2026-01-02+00:00 2026-01-03Z " },
#undef DATE_SET
    /* AVG is an error if every row is an error (issue 184) */
    { "SELECT (AVG(?a/0) AS ?v) { VALUES ?a { 1 2 } }",
      "- " },
    { "SELECT (AVG(DISTINCT ?a) AS ?v) { VALUES ?a { UNDEF UNDEF } }",
      "- " },
    { "SELECT ?g (AVG(?a) AS ?v) { VALUES (?g ?a) "
      "{ (1 UNDEF) (1 UNDEF) (2 4) } } GROUP BY ?g",
      "1,- 2,4.0 " },
    { "SELECT (AVG(DISTINCT ?a) AS ?v) { VALUES ?a { } }",
      "0 " },
#define INTEGER_URI "http://www.w3.org/2001/XMLSchema#integer"
    /* Integer sums are exact in any order (#185) */
#define SUM_TYPE(values) \
  "SELECT (SUM(?x) AS ?s) (DATATYPE(SUM(?x)) AS ?d) { VALUES ?x { " values " } }"
    { SUM_TYPE("9223372036854775807 2 -9223372036854775807"),
      "2," INTEGER_URI " " },
    { SUM_TYPE("-9223372036854775807 2 9223372036854775807"),
      "2," INTEGER_URI " " },
    { SUM_TYPE("9223372036854775807 -9223372036854775807 2"),
      "2," INTEGER_URI " " },
    { SUM_TYPE("10000000000000000000000 1 -10000000000000000000000"),
      "1," INTEGER_URI " " },
    { SUM_TYPE("-10000000000000000000000 1 10000000000000000000000"),
      "1," INTEGER_URI " " },
    { SUM_TYPE("10000000000000000000000 -10000000000000000000000 1"),
      "1," INTEGER_URI " " },
    { SUM_TYPE("10000000000000000000000 -10000000000000000000000"),
      "0," INTEGER_URI " " },
    /* carry and borrow through every digit, and signs of the result */
    { SUM_TYPE("99999999999999999999999999999999 1"),
      "100000000000000000000000000000000," INTEGER_URI " " },
    { SUM_TYPE("-1 -99999999999999999999999999999999"),
      "-100000000000000000000000000000000," INTEGER_URI " " },
    { SUM_TYPE("-1 100000000000000000000000000000000"),
      "99999999999999999999999999999999," INTEGER_URI " " },
    { SUM_TYPE("1 -100000000000000000000000000000000"),
      "-99999999999999999999999999999999," INTEGER_URI " " },
    { SUM_TYPE("-9223372036854775808 -1"),
      "-9223372036854775809," INTEGER_URI " " },
    { SUM_TYPE("0010000000000000000000001 -0 +0000"),
      "10000000000000000000001," INTEGER_URI " " },
    { SUM_TYPE(XSD_TYPED("18446744073709551615", "unsignedLong") " 1 "
               XSD_TYPED("-18446744073709551615", "negativeInteger")),
      "1," INTEGER_URI " " },
#undef SUM_TYPE
    { "SELECT (AVG(?x) AS ?a) { VALUES ?x "
      "{ 10000000000000000000000 4 -10000000000000000000000 0 } }",
      "1.0 " },
    /* Wide integers keep their order in any input order (#186) */
#define ORDERED(values, low, high) \
    { "SELECT (MIN(?x) AS ?lo) (MAX(?x) AS ?hi) { VALUES ?x { " values " } }", \
      low "," high " " }, \
    { "SELECT ?x { VALUES ?x { " values " } } ORDER BY ?x", \
      low " " high " " }, \
    { "SELECT ?x { VALUES ?x { " values " } } ORDER BY DESC(?x)", \
      high " " low " " }
#define ORDERED_BOTH(low, high) \
    ORDERED(low " " high, low, high), ORDERED(high " " low, low, high)
    ORDERED_BOTH("9007199254740992", "9007199254740993"),
    ORDERED_BOTH("-9007199254740993", "-9007199254740992"),
    ORDERED_BOTH("10000000000000000000000", "10000000000000000000001"),
    ORDERED_BOTH("-10000000000000000000001", "-10000000000000000000000"),
    ORDERED_BOTH("9999999999999999999999", "10000000000000000000000"),
    ORDERED_BOTH("-10000000000000000000000", "2147483647"),
    /* against other numeric types */
    ORDERED_BOTH("9007199254740992e0", "9007199254740993"),
    ORDERED_BOTH("9007199254740991", "9007199254740992e0"),
    ORDERED_BOTH("10000000000000000000000.5", "10000000000000000000001"),
    ORDERED_BOTH("-10000000000000000000000.5", "-10000000000000000000000"),
    ORDERED_BOTH("1e22", "10000000000000000000000.000000000000000000000001"),
#undef ORDERED_BOTH
#undef ORDERED
    /* Calculated decimals have more digits than their string form (#186) */
#define COMPUTED(value1, value2, rows) \
    { "SELECT ?i { VALUES ?i { 1 2 } BIND(IF(?i=1, " value1 ", " value2 \
      ") AS ?x) } ORDER BY ?x ?i", \
      rows }, \
    { "SELECT ?i { VALUES ?i { 2 1 } BIND(IF(?i=1, " value1 ", " value2 \
      ") AS ?x) } ORDER BY ?x ?i", \
      rows }
#ifdef RASQAL_DECIMAL_NONE
#define THIRD_BELOW "0.3333333333333331"
#define THIRD_ABOVE "0.3333333333333334"
#else
#define THIRD_BELOW "0.3333333333333333332"
#define THIRD_ABOVE "0.3333333333333333334"
#endif
    COMPUTED("1.0/3.0", THIRD_BELOW, "2 1 "),
    COMPUTED("1.0/3.0", THIRD_ABOVE, "1 2 "),
    COMPUTED("-1.0/3.0", "-" THIRD_BELOW, "1 2 "),
    COMPUTED("-1.0/3.0", "-" THIRD_ABOVE, "2 1 "),
    COMPUTED("1.0/3.0", "333333333333333/1000000000000000.0", "2 1 "),
    { "SELECT (MIN(?x) = " THIRD_BELOW " AS ?lo) (MAX(?x) > " THIRD_BELOW
      " AS ?hi) { VALUES ?i { 1 2 } "
      "BIND(IF(?i=1, 1.0/3.0, " THIRD_BELOW ") AS ?x) }",
      "true,true " },
#undef THIRD_ABOVE
#undef THIRD_BELOW
    /* The native value is first: GMP has more digits than MPFR, where these
     * have the same native value as 1.0/3.0 so the digits decide. */
#ifdef RASQAL_DECIMAL_GMP
#define THIRD_ROWS "2 1 "
#else
#define THIRD_ROWS "1 2 "
#endif
#define THREES_10 "3333333333"
#define THREES_40 THREES_10 THREES_10 THREES_10 THREES_10
    COMPUTED("1.0/3.0", "0." THREES_40 "2", THIRD_ROWS),
    COMPUTED("1.0/3.0", "0." THREES_40 THREES_10 "33333332", THIRD_ROWS),
    COMPUTED("1.0/3.0", "0." THREES_40 "4", "1 2 "),
    COMPUTED("1.0/3.0", "0." THREES_40 THREES_10 "33333334", "1 2 "),
    /* The order agrees with the < operator whatever the precision */
#define AGREES(a, b) \
    { "SELECT (MIN(?x) = IF(" a " < " b ", " a ", " b ") AS ?lo) " \
      "(MAX(?x) = IF(" a " < " b ", " b ", " a ") AS ?hi) " \
      "{ VALUES ?i { 1 2 } BIND(IF(?i=1, " a ", " b ") AS ?x) }", \
      "true,true " }
    AGREES("0." THREES_40 "2", "1.0/3.0"),
    AGREES("1.0/3.0", "0." THREES_40 "2"),
    AGREES("0.1", "1.0/10.0"),
    AGREES("1.0/10.0", "0.1"),
    AGREES("19.99", "19.99*1.0"),
    AGREES("1234.56*1.0", "1234.56"),
#undef AGREES
#undef THREES_40
#undef THREES_10
#undef THIRD_ROWS
    /* but those equal to another number are still equal */
#ifndef RASQAL_DECIMAL_GMP
    /* GMP truncates so these are different values */
    COMPUTED("0.1", "1.0/10.0", "1 2 "),
    COMPUTED("1.0/10.0", "0.1", "1 2 "),
    COMPUTED("19.99", "19.99*1.0", "1 2 "),
    COMPUTED("19.99*1.0", "19.99", "1 2 "),
    COMPUTED("1234.56", "1234.56*1.0", "1 2 "),
    COMPUTED("1234.56*1.0", "1234.56", "1 2 "),
#endif
    COMPUTED("2", "4.0/2.0", "1 2 "),
    COMPUTED("4.0/2.0", "2", "1 2 "),
    COMPUTED("5e-1", "1.0/2.0", "1 2 "),
    COMPUTED("1.0/2.0", "5e-1", "1 2 "),
    COMPUTED("0", "1.0-1.0", "1 2 "),
    COMPUTED("1.0-1.0", "0", "1 2 "),
#undef COMPUTED
    /* Rows are numbered in order.  Equal values are ordered by ?i. */
#define MIXED(a, b, c, d) \
    { "SELECT ?i { VALUES (?i ?x) { " a b c d " } } ORDER BY ?x ?i", \
      "1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 " }
#define MIXED_A "(1 " XSD_TYPED("-INF", "float") ") " \
  "(2 -10000000000000000000001) (3 -10000000000000000000000.5) (4 -1e22) "
#define MIXED_B "(5 -0.0) (6 0) (7 -0e0) (8 00.10) (9 1e-1) "
#define MIXED_C "(10 9007199254740992) (11 9007199254740992e0) " \
  "(12 9007199254740992.0) (13 9007199254740992.5) (14 9007199254740993) "
#define MIXED_D "(15 " XSD_TYPED("INF", "double") ") " \
  "(16 " XSD_TYPED("NaN", "double") ") "
    MIXED(MIXED_A, MIXED_B, MIXED_C, MIXED_D),
    MIXED(MIXED_D, MIXED_C, MIXED_B, MIXED_A),
    MIXED(MIXED_C, MIXED_A, MIXED_D, MIXED_B),
#undef MIXED_D
#undef MIXED_C
#undef MIXED_B
#undef MIXED_A
#undef MIXED
#undef INTEGER_URI
    /* end of row tests */
    { NULL, NULL }
  };
  int failures = 0;
  int i;

  for(i = 0; tests[i].query; i++) {
    char rows[200];
    size_t len = 0;
    rasqal_query* query = rasqal_new_query(world, "sparql11", NULL);
    rasqal_query_results* results = NULL;

    if(!query)
      return failures + 1;
    *rows = '\0';
    if(!rasqal_query_prepare(query, (const unsigned char*)tests[i].query, NULL))
      results = rasqal_query_execute(query);
    while(results && !rasqal_query_results_finished(results)) {
      int size = rasqal_query_results_get_bindings_count(results);
      int j;

      for(j = 0; j < size; j++) {
        rasqal_literal* l = rasqal_query_results_get_binding_value(results, j);
        const char* value = "-";
        size_t value_len;

        if(l)
          value = (const char*)rasqal_literal_as_string(l);
        value_len = strlen(value);
        if(len + value_len + 2 > sizeof(rows))
          break;
        memcpy(rows + len, value, value_len);
        len += value_len;
        rows[len++] = (j + 1 < size) ? ',' : ' ';
        rows[len] = '\0';
      }
      if(rasqal_query_results_next(results))
        break;
    }
    if(!results || strcmp(rows, tests[i].rows)) {
      fprintf(stderr, "%s\nexpected rows '%s' but got '%s'\n", tests[i].query,
              tests[i].rows, results ? rows : "an error");
      failures++;
    }
    if(results)
      rasqal_free_query_results(results);
    rasqal_free_query(query);
  }
  return failures;
}


/* Every results format must keep the lexical form of a date, and its
 * datatype if the format has datatypes (issue 183) */
static int
test_date_result_formats(rasqal_world* world)
{
  static const char* const formats[] = {
    "xml", "json", "srj", "csv", "tsv", "html", "rdfxml", "turtle", NULL
  };
  int failures = 0;
  int i;

  for(i = 0; formats[i]; i++) {
    rasqal_query* query;
    rasqal_query_results* results = NULL;
    raptor_iostream* iostr;
    void* output = NULL;
    int rc = 1;

    if(!rasqal_query_results_formats_check2(world, formats[i], NULL, NULL,
                                            RASQAL_QUERY_RESULTS_FORMAT_FLAG_WRITER))
      continue;
    if(!strcmp(formats[i], "rdfxml") &&
       !raptor_world_is_serializer_name(world->raptor_world_ptr, "rdfxml-abbrev"))
      continue;

    query = rasqal_new_query(world, "sparql11", NULL);
    if(!query)
      return failures + 1;
    if(!rasqal_query_prepare(query, (const unsigned char*)
                             "SELECT (" XSD_TYPED("0033-04-03+00:00", "date")
                             " AS ?a) {}", NULL))
      results = rasqal_query_execute(query);
    iostr = raptor_new_iostream_to_string(world->raptor_world_ptr, &output,
                                          NULL, NULL);
    if(results && iostr)
      rc = rasqal_query_results_write(iostr, results, formats[i], NULL, NULL,
                                      NULL);
    if(iostr)
      raptor_free_iostream(iostr);
    if(rc || !output ||
       !strstr((const char*)output, "0033-04-03+00:00") ||
       (strcmp(formats[i], "csv") &&
        !strstr((const char*)output, "http://www.w3.org/2001/XMLSchema#date"))) {
      fprintf(stderr, "Writing a date as %s returned %d with output:\n%s\n",
              formats[i], rc, output ? (const char*)output : "(none)");
      failures++;
    }

    if(output)
      raptor_free_memory(output);
    if(results)
      rasqal_free_query_results(results);
    rasqal_free_query(query);
  }
  return failures;
}


static int
test_rowsource_graph_origin(rasqal_world* world)
{
  rasqal_query* query = rasqal_new_query(world, "sparql", NULL);
  rasqal_rowsource* rs = NULL;
  rasqal_evaluation_context context;
  rasqal_literal* origin = NULL;
  raptor_uri* uri;
  int rc = 1;

  if(!query)
    return 1;
  rs = rasqal_new_empty_rowsource(world, query);
  if(!rs)
    goto tidy;
  uri = raptor_new_uri(rasqal_world_get_raptor(world),
                       (const unsigned char*)"urn:graph");
  if(!uri)
    goto tidy;
  origin = rasqal_new_uri_literal(world, uri);
  if(!origin)
    goto tidy;

  rasqal_rowsource_set_origin(rs, origin);
  rasqal_rowsource_init_evaluation_context(rs, &context);
  if(context.graph_origin != origin || query->eval_context->graph_origin)
    goto tidy;

  /* The default graph must also override a graph on the shared context. */
  rasqal_evaluation_context_set_graph_origin(query->eval_context, origin);
  rasqal_rowsource_set_origin(rs, NULL);
  rasqal_rowsource_init_evaluation_context(rs, &context);
  if(!context.graph_origin && query->eval_context->graph_origin == origin)
    rc = 0;

  tidy:
  if(origin)
    rasqal_free_literal(origin);
  if(rs)
    rasqal_free_rowsource(rs);
  rasqal_free_query(query);
  return rc;
}


/* Accept the first graph and fail when the input changes graph. */
static int
fail_second_origin(rasqal_rowsource* rs, void* user_data,
                   rasqal_literal* origin)
{
  int* failure = (int*)user_data;
  return rs->count ? *failure : 0;
}


static int
test_graph_origin_failure(rasqal_world* world, int store, int failure)
{
  static const rasqal_rowsource_handler handler = {
    .version = 1, .name = "origin-test", .read_row = read_cache_test_row,
    .set_origin = fail_second_origin
  };
  static const unsigned char text[] =
    "SELECT ?g FROM NAMED <urn:first> FROM NAMED <urn:second> "
    "WHERE { GRAPH ?g {} }";
  rasqal_engine_algebra_data data = { 0 };
  rasqal_engine_error error = RASQAL_ENGINE_OK;
  rasqal_query* query = rasqal_new_query(world, "sparql", NULL);
  rasqal_rowsource* input;
  rasqal_variable* var;
  int rc = 1;

  if(!query)
    return 1;
  if(rasqal_query_prepare(query, text, NULL))
    goto tidy;
  var = rasqal_query_get_variable(query, 0);
  if(!var)
    goto tidy;
  input = rasqal_new_rowsource_from_handler(world, query, &failure, &handler,
                                             query->vars_table, 0);
  if(!input)
    goto tidy;
  data.query = query;
  data.rowsource = rasqal_new_graph_rowsource(world, query, input, var);
  if(!data.rowsource)
    goto tidy;

  if(store) {
    /* A partial result containing the first graph must be discarded. */
    raptor_sequence* rows = rasqal_query_engine_algebra.get_all_rows(&data,
                                                                      &error);
    if(rows) {
      raptor_free_sequence(rows);
      goto tidy;
    }
  } else {
    rasqal_row* row = rasqal_query_engine_algebra.get_row(&data, &error);
    if(!row)
      goto tidy;
    rasqal_free_row(row);
    row = rasqal_query_engine_algebra.get_row(&data, &error);
    if(row) {
      rasqal_free_row(row);
      goto tidy;
    }
  }
  rc = !query->failed || error != RASQAL_ENGINE_FAILED;

  tidy:
  if(data.rowsource)
    rasqal_free_rowsource(data.rowsource);
  rasqal_free_query(query);
  return rc;
}


typedef struct {
  int calls;
  int origin_failure;
} reset_test_input;


static int
reset_test_leaf(rasqal_rowsource* rs, void* user_data)
{
  return 0;
}


/* A resettable leaf has no children. Each visit asks for child zero
 * exactly once unless the visitor skips or aborts at this leaf. */
static rasqal_rowsource*
count_leaf_visit(rasqal_rowsource* rs, void* user_data, int offset)
{
  reset_test_input* input = (reset_test_input*)user_data;
  if(!offset)
    input->calls++;
  return NULL;
}


static int
set_test_leaf_origin(rasqal_rowsource* rs, void* user_data,
                     rasqal_literal* origin)
{
  reset_test_input* input = (reset_test_input*)user_data;
  return input->origin_failure;
}


static rasqal_rowsource*
new_reset_test_input(rasqal_world* world, rasqal_query* query,
                     reset_test_input* input)
{
  static const rasqal_rowsource_handler handler = {
    .version = 1, .name = "reset-test", .read_row = read_cache_test_row,
    .reset = reset_test_leaf, .get_inner_rowsource = count_leaf_visit,
    .set_origin = set_test_leaf_origin
  };
  return rasqal_new_rowsource_from_handler(world, query, input, &handler,
                                           query->vars_table, 0);
}


static int
test_rowsource_visit_skips(rasqal_world* world)
{
  static const unsigned char text[] =
    "SELECT ?g FROM NAMED <urn:inner> WHERE { GRAPH ?g {} }";
  rasqal_query* query = rasqal_new_query(world, "sparql", NULL);
  reset_test_input inputs[2] = { { 0, 0 } };
  rasqal_rowsource* rs = NULL;
  rasqal_rowsource* inner;
  rasqal_rowsource* sibling;
  rasqal_literal* origin = NULL;
  int rc = 1;

  if(!query)
    return 1;
  if(rasqal_query_prepare(query, text, NULL))
    goto tidy;

  inner = new_reset_test_input(world, query, &inputs[0]);
  rs = rasqal_new_sort_rowsource(world, query, inner, NULL, 0);
  if(!rs)
    goto tidy;
  rs = rasqal_new_graph_rowsource(world, query, rs,
                                  rasqal_query_get_variable(query, 0));
  if(!rs)
    goto tidy;
  sibling = new_reset_test_input(world, query, &inputs[1]);
  rs = rasqal_new_union_rowsource(world, query, rs, sibling, NULL);
  if(!rs)
    goto tidy;

  /* SORT caches its input. Only the sibling needs the reset request. */
  inputs[0].calls = inputs[1].calls = 0;
  if(rasqal_rowsource_set_requirements(rs, RASQAL_ROWSOURCE_REQUIRE_SAME_GRAPH_RESET) ||
     inputs[0].calls || inputs[1].calls != 1)
    goto tidy;

  /* The outer origin must reach the sibling but leave GRAPH alone. */
  origin = rasqal_new_uri_literal(world, raptor_new_uri(
      rasqal_world_get_raptor(world), (const unsigned char*)"urn:outer"));
  if(!origin || rasqal_rowsource_set_origin(rs, origin) ||
     !inner->graph_origin || inner->graph_origin == origin ||
     sibling->graph_origin != origin)
    goto tidy;
  rc = 0;

  tidy:
  if(origin)
    rasqal_free_literal(origin);
  if(rs)
    rasqal_free_rowsource(rs);
  rasqal_free_query(query);
  return rc;
}


static int
test_reset_requirements(rasqal_world* world)
{
  rasqal_query* query = rasqal_new_query(world, "sparql", NULL);
  reset_test_input inputs[3] = { { 0, 0 } };
  rasqal_rowsource* rs = NULL;
  int rc = 1;

  if(!query)
    return 1;
  if(rasqal_query_prepare(query, (const unsigned char*)"SELECT * WHERE {}",
                          NULL))
    goto tidy;

  /* Each request must reach all three inputs of (A MINUS B) MINUS C
   * exactly once, independently of requests made during construction. */
  rs = rasqal_new_minus_rowsource(world, query,
      new_reset_test_input(world, query, &inputs[0]),
      new_reset_test_input(world, query, &inputs[1]), 0);
  if(!rs)
    goto tidy;
  rs = rasqal_new_minus_rowsource(world, query, rs,
      new_reset_test_input(world, query, &inputs[2]), 0);
  if(!rs)
    goto tidy;
  inputs[0].calls = inputs[1].calls = inputs[2].calls = 0;
  if(rasqal_rowsource_set_requirements(rs, RASQAL_ROWSOURCE_REQUIRE_SAME_GRAPH_RESET) ||
     inputs[0].calls != 1 || inputs[1].calls != 1 || inputs[2].calls != 1) {
    fprintf(stderr, "Nested MINUS reset visits: %d %d %d (expected 1 1 1)\n",
            inputs[0].calls, inputs[1].calls, inputs[2].calls);
    goto tidy;
  }

  /* An origin error at B stops traversal before B's children and C. */
  inputs[0].calls = inputs[1].calls = inputs[2].calls = 0;
  inputs[1].origin_failure = 1;
  if(!rasqal_rowsource_set_origin(rs, NULL) ||
     inputs[0].calls != 1 || inputs[1].calls || inputs[2].calls)
    goto tidy;
  rc = 0;

  tidy:
  if(rs)
    rasqal_free_rowsource(rs);
  rasqal_free_query(query);
  return rc;
}


typedef struct {
  int failure;
  int resets;
  int empty;
  int read_after_failure;
} reset_probe;


static int
reset_probe_input(rasqal_rowsource* rs, void* user_data)
{
  reset_probe* probe = (reset_probe*)user_data;
  probe->resets++;
  return probe->failure;
}


static rasqal_row*
read_reset_probe(rasqal_rowsource* rs, void* user_data)
{
  reset_probe* probe = (reset_probe*)user_data;
  if(rs->query->failed || (probe->resets && probe->failure))
    probe->read_after_failure = 1;
  return probe->empty ? NULL : read_cache_test_row(rs, user_data);
}


enum {
  RESET_GRAPH,
  RESET_JOIN,
  RESET_OPTIONAL,
  RESET_CORRELATED_MINUS,
  RESET_MINUS_LEFT,
  RESET_MINUS_RIGHT,
  RESET_UNION
};


static int
test_reset_result(rasqal_world* world, int test, int store, int failure)
{
  static const rasqal_rowsource_handler handler = {
    .version = 1, .name = "reset-probe", .read_row = read_reset_probe,
    .reset = reset_probe_input
  };
  static const unsigned char text[] =
    "SELECT ?g FROM NAMED <urn:first> FROM NAMED <urn:second> "
    "WHERE { GRAPH ?g {} }";
  rasqal_query* query = rasqal_new_query(world, "sparql", NULL);
  rasqal_engine_algebra_data data = { 0 };
  rasqal_engine_error error = RASQAL_ENGINE_OK;
  reset_probe probe = { failure, 0, 0, 0 };
  reset_probe sibling = { 0, 0, 0, 0 };
  rasqal_rowsource* input;
  rasqal_rowsource* other;
  int expected = 1;
  int before_reset = 0;
  int count = 0;
  int rc = 1;

  if(!query)
    return 1;
  if(rasqal_query_prepare(query, text, NULL))
    goto tidy;
  data.query = query;
  input = rasqal_new_rowsource_from_handler(world, query, &probe, &handler,
                                            query->vars_table, 0);
  if(!input)
    goto tidy;

  if(test == RESET_JOIN || test == RESET_OPTIONAL) {
    /* Only a successful empty right side can give an unmatched left row. */
    probe.empty = test == RESET_OPTIONAL;
    data.rowsource = rasqal_new_join_rowsource(world, query,
        rasqal_new_empty_rowsource(world, query), input,
        test == RESET_JOIN ? RASQAL_JOIN_TYPE_NATURAL : RASQAL_JOIN_TYPE_LEFT,
        NULL, NULL);
  } else if(test == RESET_CORRELATED_MINUS) {
    data.rowsource = rasqal_new_minus_rowsource(world, query,
        rasqal_new_empty_rowsource(world, query), input, 1);
  } else {
    /* GRAPH returns one row before rewinding its child for the next graph.
     * For MINUS this also exercises cleanup of a populated right cache. */
    if(test == RESET_MINUS_LEFT || test == RESET_MINUS_RIGHT) {
      other = rasqal_new_rowsource_from_handler(world, query, &sibling,
                                                &handler, query->vars_table, 0);
      input = rasqal_new_minus_rowsource(world, query,
          test == RESET_MINUS_LEFT ? input : other,
          test == RESET_MINUS_LEFT ? other : input, 0);
      if(!input)
        goto tidy;
    }
    data.rowsource = rasqal_new_graph_rowsource(world, query, input,
        rasqal_query_get_variable(query, 0));
    if(!data.rowsource)
      goto tidy;
    before_reset = 1;
    expected = 2;
    if(test == RESET_GRAPH)
      data.rowsource->cache_state = RASQAL_ROWSOURCE_CACHE_COLLECTING;
    if(test == RESET_UNION) {
      other = rasqal_new_rowsource_from_handler(world, query, &sibling,
                                                &handler, query->vars_table, 0);
      data.rowsource = rasqal_new_union_rowsource(world, query, data.rowsource,
                                                  other, NULL);
      expected++;
    }
  }
  if(!data.rowsource)
    goto tidy;

  if(store) {
    raptor_sequence* rows = rasqal_query_engine_algebra.get_all_rows(&data,
                                                                      &error);
    if(rows) {
      count = raptor_sequence_size(rows);
      raptor_free_sequence(rows);
    } else
      count = -1;
  } else {
    rasqal_row* row;
    while((row = rasqal_query_engine_algebra.get_row(&data, &error))) {
      rasqal_free_row(row);
      if(++count > expected)
        goto tidy;
    }
  }

  if(probe.resets != 1 || probe.read_after_failure || sibling.read_after_failure)
    goto tidy;
  /* Only normal exhaustion completes the cache for replay. */
  if(test == RESET_GRAPH && failure && data.rowsource->rows_sequence)
    goto tidy;
  if(test == RESET_GRAPH &&
     data.rowsource->cache_state != (failure ? RASQAL_ROWSOURCE_CACHE_COLLECTING
                                             : RASQAL_ROWSOURCE_CACHE_COMPLETE))
    goto tidy;
  if(failure) {
    if(!query->failed || error != RASQAL_ENGINE_FAILED ||
       count != (store ? -1 : before_reset))
      goto tidy;
    if(test == RESET_MINUS_LEFT && sibling.resets)
      goto tidy;
  } else if(query->failed || count != expected ||
            error != (store ? RASQAL_ENGINE_OK : RASQAL_ENGINE_FINISHED))
    goto tidy;
  rc = 0;

  tidy:
  if(rc)
    fprintf(stderr, "Reset case %d store %d failure %d: %d rows, error %d\n",
            test, store, failure, count, error);
  if(data.rowsource)
    rasqal_free_rowsource(data.rowsource);
  rasqal_free_query(query);
  return rc;
}


static int
test_rowsource_resets(rasqal_world* world)
{
  int test;
  int store;
  int failure;

  for(test = RESET_GRAPH; test <= RESET_UNION; test++)
    for(store = 0; store <= 1; store++)
      for(failure = -1; failure <= 1; failure++)
        if(test_reset_result(world, test, store, failure))
          return 1;
  return 0;
}


static int
test_scoped_expression_error(rasqal_world* world)
{
  static const rasqal_rowsource_handler handler = {
    .version = 1, .name = "test"
  };
  rasqal_query* query = rasqal_new_query(world, "sparql", NULL);
  rasqal_rowsource* rs = NULL;
  rasqal_variable_lookup_context scope = { 0 };
  rasqal_evaluation_context context;
  rasqal_literal* result;
  rasqal_variable *v, *x, *bad;
  rasqal_literal* stale;
  int error = 0;
  int scoped;
  int rc = 1;

  if(!query)
    return 1;
  if(rasqal_query_prepare(query, (const unsigned char*)
                          "SELECT (?x + 1 AS ?y) "
                          "(COALESCE(?x, \"a\") + 1 AS ?bad) WHERE {}", NULL))
    goto tidy;
  /* The SELECT owns the alias expressions.  Their input is shared. */
  v = (rasqal_variable*)raptor_sequence_get_at(
      rasqal_query_get_bound_variable_sequence(query), 0);
  x = rasqal_variables_table_get_by_name(query->vars_table,
      RASQAL_VARIABLE_TYPE_NORMAL, (const unsigned char*)"x");
  bad = (rasqal_variable*)raptor_sequence_get_at(
      rasqal_query_get_bound_variable_sequence(query), 1);
  rs = rasqal_new_empty_rowsource(world, query);
  if(!rs || !x || !v || !v->expression || !bad || !bad->expression ||
     rasqal_rowsource_prepare_expression(rs, rs, v->expression) ||
     rasqal_rowsource_prepare_expression(rs, rs, bad->expression))
    goto tidy;
  stale = rasqal_new_integer_literal(world, RASQAL_LITERAL_INTEGER, 9);
  if(!stale)
    goto tidy;
  rasqal_variable_set_value(x, stale);
  scope.query = query;
  scope.rowsource = rs;
  rasqal_rowsource_init_evaluation_context(rs, &context);
  /* Both paths return NULL for an unbound operand and a type error.
   * Only adding a string to an integer sets the error flag. */
  for(scoped = 0; scoped <= 1; scoped++) {
    int expect_error;
    for(expect_error = 0; expect_error <= 1; expect_error++) {
      rasqal_expression* expr = expect_error ? bad->expression : v->expression;
      error = 0;
      result = rasqal_rowsource_evaluate_expression(rs, expr,
                                                    scoped ? &scope : NULL,
                                                    &context, &error);
      if(result || (error != 0) != expect_error || x->value != stale) {
        fprintf(stderr, "Unexpected result for %s %s expression\n",
                scoped ? "scoped" : "ordinary",
                expect_error ? "type error" : "unbound");
        if(result)
          rasqal_free_literal(result);
        goto tidy;
      }
    }
  }

  /* An interrupted save must also restore an originally unbound variable. */
  rasqal_variable_set_value(x, NULL);
  rasqal_rowsource_save_variables(rs);
  stale = rasqal_new_integer_literal(world, RASQAL_LITERAL_INTEGER, 9);
  if(!stale)
    goto tidy;
  rasqal_variable_set_value(x, stale);
  rasqal_free_rowsource(rs);
  rs = NULL;
  if(x->value)
    goto tidy;

  /* Repeat with a bound variable on a rowsource without a query. */
  stale = rasqal_new_integer_literal(world, RASQAL_LITERAL_INTEGER, 9);
  if(!stale)
    goto tidy;
  rasqal_variable_set_value(x, stale);
  rs = rasqal_new_rowsource_from_handler(world, NULL, NULL, &handler, NULL, 0);
  if(!rs || rasqal_rowsource_prepare_expression(rs, rs, v->expression))
    goto tidy;
  error = 0;
  result = rasqal_rowsource_evaluate_expression(rs, v->expression, NULL,
                                                query->eval_context, &error);
  if(result) {
    rasqal_free_literal(result);
    goto tidy;
  }
  if(!error)
    goto tidy;
  rasqal_rowsource_save_variables(rs);
  if(x->value)
    goto tidy;
  rasqal_free_rowsource(rs);
  rs = NULL;
  if(x->value == stale)
    rc = 0;

  tidy:
  if(rs)
    rasqal_free_rowsource(rs);
  rasqal_free_query(query);
  return rc;
}


static int
test_null_variable_lookup(void)
{
  rasqal_graph_pattern gp = { 0 };
  rasqal_literal origin = { 0 };
  rasqal_bindings bindings = { 0 };
  rasqal_variable var = { 0 };
  int rc;

  gp.op = RASQAL_GRAPH_PATTERN_OPERATOR_GRAPH;
  origin.type = RASQAL_LITERAL_URI;
  gp.origin = &origin;
  if(rasqal_graph_pattern_variable_bound_in(&gp, NULL))
    return 1;

  var.name = (const unsigned char*)"v";
  bindings.variables = raptor_new_sequence(NULL, NULL);
  if(!bindings.variables)
    return 1;
  rc = raptor_sequence_push(bindings.variables, &var) ||
       rasqal_bindings_has_variable(&bindings, NULL);
  raptor_free_sequence(bindings.variables);
  return rc;
}


/* Two patterns share a triples sequence across a gap in the child list.
 * Check separate, overlapping, empty and negative ranges as well.
 */
static int
test_bound_variables_index(void)
{
  rasqal_query query = { 0 };
  rasqal_graph_pattern root = { 0 };
  enum { PATTERN_COUNT = 7 };
  rasqal_graph_pattern patterns[PATTERN_COUNT] = { 0 };
  rasqal_variable vars[4] = { 0 };
  rasqal_literal terms[4] = { 0 };
  rasqal_triple triples[2] = { 0 };
  const int triple_counts[PATTERN_COUNT] = { 1, 1, 1, 1, 2, 0, 0 };
  const int expected[PATTERN_COUNT][4] = {
    { 1, 1, 1, 0 },
    { 1, 1, 1, 0 },
    { 0, 1, 0, 1 },
    { 0, 1, 0, 1 },
    { 1, 1, 1, 1 },
    { 0, 0, 0, 0 },
    { 0, 0, 0, 0 }
  };
  int i, j;
  int rc = 1;

  query.query_graph_pattern = &root;
  root.graph_patterns = raptor_new_sequence(NULL, NULL);
  patterns[0].triples = raptor_new_sequence(NULL, NULL);
  patterns[1].triples = patterns[0].triples;
  patterns[2].triples = raptor_new_sequence(NULL, NULL);
  for(i = 3; i < PATTERN_COUNT; i++)
    patterns[i].triples = patterns[0].triples;
  patterns[3].start_column = patterns[3].end_column = 1;
  patterns[4].end_column = 1;
  patterns[5].start_column = 1;
  patterns[6].start_column = -1;
  for(i = 0; i < 4; i++) {
    terms[i].type = RASQAL_LITERAL_VARIABLE;
    terms[i].value.variable = &vars[i];
  }
  triples[0].subject = &terms[0];
  triples[0].predicate = &terms[1];
  triples[0].object = &terms[2];
  triples[1].subject = triples[1].object = &terms[3];
  triples[1].predicate = &terms[1];
  if(!root.graph_patterns || !patterns[0].triples || !patterns[2].triples ||
     raptor_sequence_push(patterns[0].triples, &triples[0]) ||
     raptor_sequence_push(patterns[0].triples, &triples[1]) ||
     raptor_sequence_push(patterns[2].triples, &triples[1]) ||
     raptor_sequence_push(root.graph_patterns, &patterns[0]) ||
     raptor_sequence_set_at(root.graph_patterns, 2, &patterns[1]) ||
     raptor_sequence_push(root.graph_patterns, &patterns[2]))
    goto tidy;
  for(i = 3; i < PATTERN_COUNT; i++)
    if(raptor_sequence_push(root.graph_patterns, &patterns[i]))
      goto tidy;

  if(rasqal_graph_pattern_get_triple_count(&root))
    goto tidy;
  for(i = 0; i < PATTERN_COUNT; i++) {
    if(rasqal_graph_pattern_get_triple_count(&patterns[i]) != triple_counts[i]) {
      fprintf(stderr, "Triple count mismatch for pattern %d\n", i);
      goto tidy;
    }
    for(j = 0; j < 4; j++) {
      if(rasqal_graph_pattern_variable_bound_in(&patterns[i], &vars[j]) !=
         expected[i][j]) {
        fprintf(stderr, "Scan mismatch for pattern %d variable %d\n", i, j);
        goto tidy;
      }
    }
  }

  rasqal_query_begin_bound_variables_index(&query);
  rasqal_query_begin_bound_variables_index(&query);
  rasqal_query_end_bound_variables_index(&query);
  if(!patterns[0].triples_variables ||
     patterns[0].triples_variables != patterns[1].triples_variables ||
     !patterns[2].triples_variables || !patterns[3].triples_variables ||
     !patterns[4].triples_variables || patterns[5].triples_variables ||
     patterns[6].triples_variables ||
     patterns[0].triples_variables == patterns[3].triples_variables ||
     patterns[0].triples_variables == patterns[2].triples_variables) {
    fprintf(stderr, "Incorrect variable set sharing after nested lookup\n");
    goto end_index;
  }
  for(i = 0; i < PATTERN_COUNT; i++) {
    for(j = 0; j < 4; j++) {
      if(rasqal_graph_pattern_variable_bound_in(&patterns[i], &vars[j]) !=
         expected[i][j]) {
        fprintf(stderr, "Binding mismatch for pattern %d variable %d\n", i, j);
        goto end_index;
      }
    }
  }
  rc = 0;

  end_index:
  rasqal_query_end_bound_variables_index(&query);
  if(query.bound_variables_index_depth || query.bound_variables_sets ||
     patterns[0].triples_variables || patterns[1].triples_variables ||
     patterns[2].triples_variables || patterns[3].triples_variables ||
     patterns[4].triples_variables) {
    fprintf(stderr, "Variable index remained after final end call\n");
    rc = 1;
  }

  tidy:
  if(root.graph_patterns)
    raptor_free_sequence(root.graph_patterns);
  if(patterns[0].triples)
    raptor_free_sequence(patterns[0].triples);
  if(patterns[2].triples)
    raptor_free_sequence(patterns[2].triples);
  return rc;
}


static int
check_modify(rasqal_query* query)
{
  rasqal_update_operation *both, *del, *ins;
  rasqal_data_graph *a, *b, *c;
  rasqal_triple* triple;

  both = rasqal_query_get_update_operation(query, 0);
  del = rasqal_query_get_update_operation(query, 1);
  ins = rasqal_query_get_update_operation(query, 2);
  if(!both || !both->delete_templates || !both->insert_templates ||
     !both->where || both->graph_uri || both->using_graphs ||
     !del || !del->delete_templates || del->insert_templates || !del->where ||
     !ins || !ins->insert_templates || ins->delete_templates || !ins->where ||
     rasqal_query_get_update_operation(query, 3))
    return 1;

  if(!del->graph_uri ||
     strcmp((const char*)raptor_uri_as_string(del->graph_uri),
            "http://example.org/target") ||
     !del->using_graphs || raptor_sequence_size(del->using_graphs) != 2 ||
     !ins->using_graphs || raptor_sequence_size(ins->using_graphs) != 1)
    return 1;
  triple = (rasqal_triple*)raptor_sequence_get_at(del->delete_templates, 0);
  if(!triple || !triple->origin ||
     strcmp((const char*)rasqal_literal_as_string(triple->origin),
            "http://example.org/explicit"))
    return 1;

  a = (rasqal_data_graph*)raptor_sequence_get_at(del->using_graphs, 0);
  b = (rasqal_data_graph*)raptor_sequence_get_at(del->using_graphs, 1);
  c = (rasqal_data_graph*)raptor_sequence_get_at(ins->using_graphs, 0);
  return !a || a->flags != RASQAL_DATA_GRAPH_BACKGROUND ||
         strcmp((const char*)raptor_uri_as_string(a->uri), "http://example.org/a") ||
         !b || b->flags != RASQAL_DATA_GRAPH_NAMED || !b->name_uri ||
         strcmp((const char*)raptor_uri_as_string(b->name_uri), "http://example.org/b") ||
         !c || c->flags != RASQAL_DATA_GRAPH_BACKGROUND ||
         strcmp((const char*)raptor_uri_as_string(c->uri), "http://example.org/c");
}


/* CLEAR and DROP must record which graphs were named and SILENT */
static int
check_graph_operations(rasqal_query* query)
{
  static const rasqal_update_type types[2] = {
    RASQAL_UPDATE_TYPE_CLEAR, RASQAL_UPDATE_TYPE_DROP
  };
  static const rasqal_update_graph_applies applies[4] = {
    RASQAL_UPDATE_GRAPH_DEFAULT, RASQAL_UPDATE_GRAPH_NAMED,
    RASQAL_UPDATE_GRAPH_ALL, RASQAL_UPDATE_GRAPH_ONE
  };
  int i;

  for(i = 0; i < 16; i++) {
    rasqal_update_operation* update;
    int flags = (i & 4) ? RASQAL_UPDATE_FLAGS_SILENT : 0;

    update = rasqal_query_get_update_operation(query, i);
    if(!update || update->type != types[i / 8] ||
       update->applies != applies[i % 4] || update->flags != flags ||
       !update->graph_uri != (applies[i % 4] != RASQAL_UPDATE_GRAPH_ONE)) {
      fprintf(stderr, "Wrong graph update operation %d\n", i);
      return 1;
    }
  }
  return rasqal_query_get_update_operation(query, i) != NULL;
}


/* Return the templates in @triples one per line with their graphs */
static char*
templates_as_string(rasqal_world* world, raptor_sequence* triples)
{
  void* string = NULL;
  raptor_iostream* iostr;
  int i;

  iostr = raptor_new_iostream_to_string(world->raptor_world_ptr, &string,
                                        NULL, rasqal_alloc_memory);
  if(!iostr)
    return NULL;
  for(i = 0; i < raptor_sequence_size(triples); i++) {
    rasqal_triple_write((rasqal_triple*)raptor_sequence_get_at(triples, i),
                        iostr);
    raptor_iostream_write_byte('\n', iostr);
  }
  raptor_free_iostream(iostr);
  return (char*)string;
}


#define TEMPLATE(s, p, o) \
  "triple(variable(" s "), variable(" p "), variable(" o "))"
#define IN_G " with origin(uri<http://example.org/g>)\n"
#define IN_H " with origin(uri<http://example.org/h>)\n"

static void* write_query_to_string(rasqal_query* query);


/* The delete templates of DELETE WHERE must be the quads that it matches */
static int
test_delete_where_templates(rasqal_world* world)
{
  static const struct {
    const char* request;
    const char* templates;
  } tests[] = {
    { "DELETE WHERE { }", "" },
    { "DELETE WHERE { GRAPH :g { } }", "" },
    { "DELETE WHERE { GRAPH :g { } GRAPH :h { ?a ?b ?c } }",
      TEMPLATE("a", "b", "c") IN_H },
    { "DELETE WHERE { ?a ?b ?c . ?d ?e ?f }",
      TEMPLATE("a", "b", "c") "\n" TEMPLATE("d", "e", "f") "\n" },
    { "DELETE WHERE { GRAPH :g { ?a ?b ?c } }",
      TEMPLATE("a", "b", "c") IN_G },
    { "DELETE WHERE { GRAPH :g { ?a ?b ?c } . GRAPH :h { ?d ?e ?f } }",
      TEMPLATE("a", "b", "c") IN_G TEMPLATE("d", "e", "f") IN_H },
    { "DELETE WHERE { GRAPH ?v { ?a ?b ?c . ?d ?e ?f } }",
      TEMPLATE("a", "b", "c") " with origin(variable(v))\n"
      TEMPLATE("d", "e", "f") " with origin(variable(v))\n" },
    { "DELETE WHERE { ?a ?b ?c . GRAPH :g { ?d ?e ?f } ?g ?h ?i }",
      TEMPLATE("a", "b", "c") "\n" TEMPLATE("d", "e", "f") IN_G
      TEMPLATE("g", "h", "i") "\n" },
    { "DELETE WHERE { ?a ?b ?c . GRAPH :g { } "
      "GRAPH :h { ?d ?e ?f } . GRAPH ?v { ?g ?h ?i } ?j ?k ?l }",
      TEMPLATE("a", "b", "c") "\n" TEMPLATE("d", "e", "f") IN_H
      TEMPLATE("g", "h", "i") " with origin(variable(v))\n"
      TEMPLATE("j", "k", "l") "\n" },
    /* Full DELETE templates still accept group patterns in WHERE. */
    { "DELETE { ?x ?y ?z } WHERE { { GRAPH :g { GRAPH :h { ?x ?y ?z } } } }; "
      "DELETE WHERE { ?a ?b ?c }",
      TEMPLATE("a", "b", "c") "\n" },
    /* Triples of an earlier operation are not part of this one */
    { "DELETE { ?x ?y ?z } WHERE { ?x ?y ?z }; DELETE WHERE { ?a ?b ?c }",
      TEMPLATE("a", "b", "c") "\n" },
    { NULL, NULL }
  };
  int failures = 0;
  int i;

  for(i = 0; tests[i].request; i++) {
    rasqal_query* query = rasqal_new_query(world, "sparql11-update", NULL);
    rasqal_update_operation* update = NULL;
    char request[256];
    char* templates = NULL;
    void* written = NULL;
    int pass;

    if(!query)
      return 1;
    sprintf(request, "PREFIX : <http://example.org/> %s", tests[i].request);
    for(pass = 0; pass < 2; pass++) {
      const char* text = pass ? (const char*)written : request;
      int j;

      update = NULL;
      if(!rasqal_query_prepare(query, (const unsigned char*)text, NULL)) {
        /* Check the last operation */
        for(j = 0; rasqal_query_get_update_operation(query, j); j++)
          update = rasqal_query_get_update_operation(query, j);
      }
      if(update && update->type == RASQAL_UPDATE_TYPE_UPDATE &&
         update->flags == RASQAL_UPDATE_FLAGS_DELETE_WHERE && update->where &&
         update->delete_templates && !update->insert_templates)
        templates = templates_as_string(world, update->delete_templates);
      if(!templates || strcmp(templates, tests[i].templates)) {
        fprintf(stderr, "%s\nexpected templates:\n%sbut got:\n%s\n",
                tests[i].request, tests[i].templates,
                templates ? templates : "(none)");
        failures++;
        break;
      }
      rasqal_free_memory(templates);
      templates = NULL;
      if(pass) {
        void* written_again = write_query_to_string(query);

        if(!written_again ||
           strcmp((const char*)written_again, (const char*)written)) {
          fprintf(stderr, "DELETE WHERE changed after reparsing:\n%s\n", text);
          failures++;
        }
        if(written_again)
          rasqal_free_memory(written_again);
        break;
      }
      written = write_query_to_string(query);
      if(!written || !strstr((const char*)written, "DELETE WHERE") ||
         (strstr(request, "GRAPH :g { }") &&
          !strstr((const char*)written, "GRAPH :g {\n  }"))) {
        fprintf(stderr, "Wrong serialization for %s:\n%s\n", request,
                written ? (const char*)written : "(none)");
        failures++;
        break;
      }
      rasqal_free_query(query);
      query = rasqal_new_query(world, "sparql11-update", NULL);
      if(!query) {
        failures++;
        break;
      }
    }
    if(templates)
      rasqal_free_memory(templates);
    if(written)
      rasqal_free_memory(written);
    if(query)
      rasqal_free_query(query);
  }
  return failures;
}


struct error_log {
  int count;
  char text[256];
};

static void
save_error(void* user_data, raptor_log_message* message)
{
  struct error_log* log = (struct error_log*)user_data;

  if(message->level < RAPTOR_LOG_LEVEL_ERROR)
    return;
  log->count++;
  strncpy(log->text, message->text, sizeof(log->text) - 1);
}


/* Return non-0 unless @request fails with one error containing @error */
static int
check_rejected(rasqal_world* world, const char* language, const char* request,
               const char* error)
{
  rasqal_query* query = rasqal_new_query(world, language, NULL);
  struct error_log log = { 0, "" };
  int rc;

  if(!query)
    return 1;
  rasqal_world_set_log_handler(world, &log, save_error);
  rc = rasqal_query_prepare(query, (const unsigned char*)request, NULL);
  rasqal_world_set_log_handler(world, NULL, NULL);
  rasqal_free_query(query);
  if(rc && log.count == 1 && strstr(log.text, error))
    return 0;

  fprintf(stderr, "%s\nexpected error '%s' but got rc=%d, %d errors: %s\n",
          request, error, rc, log.count, log.text);
  return 1;
}


/* Anything but a quad pattern must be rejected with an error saying why */
static int
test_delete_where_errors(rasqal_world* world)
{
  static const char blank[] = "DELETE WHERE cannot contain blank nodes";
  static const struct {
    const char* pattern;
    const char* error;
  } tests[] = {
    { "?s ?p ?o FILTER(?o > 1)", "Filter pattern is not allowed" },
    { "?s ?p ?o FILTER EXISTS { ?s ?p 1 }", "Filter pattern is not allowed" },
    { "?s ?p ?o OPTIONAL { ?a ?b ?c }", "Optional pattern is not allowed" },
    { "{ ?s ?p ?o } UNION { ?a ?b ?c }", "Union pattern is not allowed" },
    { "?s ?p ?o MINUS { ?a ?b ?c }", "Minus pattern is not allowed" },
    { "?s ?p ?o BIND(1 AS ?x)", "Bind pattern is not allowed" },
    { "?s ?p ?o VALUES ?o { 1 }", "Values pattern is not allowed" },
    { "SERVICE <http://example.org/> { ?s ?p ?o }", "Service pattern is not allowed" },
    { "SELECT ?s { ?s ?p ?o }", "Select pattern is not allowed" },
    { "{ SELECT ?s { ?s ?p ?o } }", "Select pattern is not allowed" },
    { "GRAPH ?g { ?s ?p ?o FILTER(?o > 1) }", "Filter pattern is not allowed" },
    { "GRAPH <urn:a> { GRAPH <urn:b> { ?s ?p ?o } }",
      "Nested GRAPH is not allowed in DELETE WHERE" },
    { "GRAPH ?g { GRAPH ?h { } }", "Nested GRAPH is not allowed in DELETE WHERE" },
    { "{ ?s ?p ?o }", "Extra group is not allowed in DELETE WHERE" },
    { "{ }", "Extra group is not allowed in DELETE WHERE" },
    { "{ GRAPH ?g { ?s ?p ?o } }", "Extra group is not allowed in DELETE WHERE" },
    { "GRAPH ?g { { ?s ?p ?o } }", "Extra group is not allowed in DELETE WHERE" },
    { "_:a ?p ?o", blank },
    { "?s ?p _:a", blank },
    { "[] ?p ?o", blank },
    { "?s ?p [ ?q ?o ]", blank },
    { "?s ?p (1 2)", blank },
    { "GRAPH ?g { ?s ?p [] }", blank },
    { NULL, NULL }
  };
  int failures = 0;
  int i;

  for(i = 0; tests[i].pattern; i++) {
    char request[256];

    sprintf(request, "DELETE WHERE { %s }", tests[i].pattern);
    failures += check_rejected(world, "sparql11-update", request,
                               tests[i].error);
  }
  return failures;
}


static int
test_update_graph_references(rasqal_world* world)
{
  static const char* const verbs[] = { "ADD", "MOVE", "COPY", "CREATE" };
  static const rasqal_update_type types[] = {
    RASQAL_UPDATE_TYPE_ADD, RASQAL_UPDATE_TYPE_MOVE,
    RASQAL_UPDATE_TYPE_COPY, RASQAL_UPDATE_TYPE_CREATE
  };
  static const struct {
    const char* input;
    const char* canonical;
    int flags;
    int source;
    int target;
  } cases[] = {
    { " GRAPH <http://e/a> TO DEFAULT",
      " GRAPH <http://e/a> TO DEFAULT", 0, 1, 0 },
    { " SILENT GRAPH <http://e/a> TO GRAPH <http://e/b>",
      " SILENT GRAPH <http://e/a> TO GRAPH <http://e/b>",
      RASQAL_UPDATE_FLAGS_SILENT, 1, 1 },
    { " <http://e/a> TO <http://e/b>",
      " GRAPH <http://e/a> TO GRAPH <http://e/b>", 0, 1, 1 },
    { " DEFAULT TO GRAPH <http://e/b>",
      " DEFAULT TO GRAPH <http://e/b>", 0, 0, 1 },
    { " DEFAULT TO DEFAULT", " DEFAULT TO DEFAULT", 0, 0, 0 },
    { " GRAPH <http://e/a>", " GRAPH <http://e/a>", 0, 1, 0 },
    { " SILENT GRAPH <http://e/a>", " SILENT GRAPH <http://e/a>",
      RASQAL_UPDATE_FLAGS_SILENT, 1, 0 }
  };
  int failures = 0;
  int i;

  for(i = 0; i < 4; i++) {
    int j;
    for(j = (i == 3 ? 5 : 0); j < (i == 3 ? 7 : 5); j++) {
      char request[128];
      char expected[128];
      char* serialized = NULL;
      int pass;

      sprintf(request, "%s%s", verbs[i], cases[j].input);
      sprintf(expected, "%s%s\n", verbs[i], cases[j].canonical);
      for(pass = 0; pass < 2; pass++) {
        rasqal_query* query = rasqal_new_query(world, "sparql11-update", NULL);
        rasqal_update_operation* op = NULL;
        char* written = NULL;
        const char* input = pass ? serialized : request;

        if(!query) {
          failures++;
          break;
        }
        if(!rasqal_query_prepare(query, (const unsigned char*)input, NULL)) {
          op = rasqal_query_get_update_operation(query, 0);
          written = (char*)write_query_to_string(query);
        }
        if(!op || op->type != types[i] || op->flags != cases[j].flags ||
           op->applies != RASQAL_UPDATE_GRAPH_ONE ||
           !!op->graph_uri != cases[j].source ||
           !!op->document_uri != cases[j].target ||
           !written || strcmp(written, expected)) {
          fprintf(stderr, "Wrong update operation or serialization for %s\n",
                  input);
          failures++;
        }
        if(!pass)
          serialized = written;
        else if(written)
          rasqal_free_memory(written);
        rasqal_free_query(query);
        if(!serialized)
          break;
      }
      if(serialized)
        rasqal_free_memory(serialized);
    }
  }
  failures += check_rejected(world, "sparql11-update",
                             "ADD GRAPH DEFAULT TO DEFAULT", "syntax error");
  failures += check_rejected(world, "sparql11-update",
                             "MOVE GRAPH <http://e/a> TO GRAPH", "syntax error");
  failures += check_rejected(world, "sparql11-update",
                             "COPY GRAPH ?g TO DEFAULT", "syntax error");
  failures += check_rejected(world, "sparql11-update",
                             "CREATE GRAPH DEFAULT", "syntax error");
  return failures;
}


/* Line breaks and comments are allowed after PREFIX and AS */
static int
test_prefix_and_as_layout(rasqal_world* world)
{
  static const struct {
    const char* layout;
    int lines;
  } tests[] = {
    { " ", 0 },
    { " \t ", 0 },
    { "\n", 1 },
    { "\r\n", 1 },
    { "\r", 1 },
    { " \n\n  ", 2 },
    { "#\n", 1 },
    { " # e: ?y\n  # two\r\n", 2 },
    { NULL, 0 }
  };
  int failures = 0;
  int i;

  for(i = 0; tests[i].layout; i++) {
    int bad;

    /* The second query has an error at the end to check the line count */
    for(bad = 0; bad < 2; bad++) {
      char text[200];
      rasqal_query* query = rasqal_new_query(world, "sparql11", NULL);
      int rc;

      if(!query)
        return failures + 1;
      sprintf(text, "PREFIX%se: <http://example.org/> SELECT (e:a AS%s?x) {}%s",
              tests[i].layout, tests[i].layout, bad ? " }" : "");
      rc = rasqal_query_prepare(query, (const unsigned char*)text, NULL);
      if(bad ? (!rc || query->locator.line != 1 + 2 * tests[i].lines) : rc) {
        fprintf(stderr, "%s\n%s, at line %d\n", text,
                rc ? "failed to prepare" : "was not rejected",
                query->locator.line);
        failures++;
      }
      rasqal_free_query(query);
    }
  }
  return failures;
}


/* The text before an undeclared prefix can be a complete request, which must
 * not be accepted without the rest.
 */
static int
test_undeclared_prefixes(rasqal_world* world)
{
  static const char* const requests[] = {
    "CLEAR ex:g",
    "DROP ALL ; ex:b",
    "SELECT ?s ?o { ?s ?p ?o } ORDER BY ?s ex:f(?o)",
    "DESCRIBE <http://example.org/a> ex:b",
    "DESCRIBE <http://example.org/a> ex:",
    "DESCRIBE <http://example.org/a> :b",
    "DESCRIBE <http://example.org/a> :",
    "PREFIX : <http://example.org/> DESCRIBE :a ex:b",
    "PREFIX ex: <http://example.org/> DESCRIBE ex:a :b",
    "PREFIX ex: <http://example.org/> DESCRIBE ex:a e:b",
    /* incomplete before the prefix */
    "SELECT * { ?s ex:y ?o }",
    NULL
  };
  int failures = 0;
  int i;

  for(i = 0; requests[i]; i++)
    failures += check_rejected(world, "sparql", requests[i],
                               "was not declared");
  return failures;
}


/* Every update form must be rejected by a language without updates.  Run
 * this with a memory checker to see that the parsed parts are freed.
 */
static int
test_update_language_check(rasqal_world* world)
{
  static const char* const requests[] = {
    "DELETE FROM <http://example.org/> WHERE { ?s ?p ?o }",
    "DELETE DATA { <http://example.org/> <http://example.org/> 1 }",
    "DELETE WHERE { ?s ?p ?o }",
    "INSERT FROM <http://example.org/> WHERE { ?s ?p ?o }",
    "INSERT DATA { <http://example.org/> <http://example.org/> 1 }",
    "WITH <http://example.org/> INSERT DATA { "
      "<http://example.org/> <http://example.org/> 1 }",
    "DELETE { ?s ?p ?o } WHERE { ?s ?p ?o }",
    "CLEAR",
    "CLEAR ALL",
    "CLEAR GRAPH <http://example.org/>",
    "CREATE <http://example.org/>",
    "CREATE GRAPH <http://example.org/>",
    "DROP ALL",
    "DROP GRAPH <http://example.org/>",
    "LOAD <http://example.org/>",
    "LOAD <http://example.org/> INTO GRAPH <http://example.org/g>",
    "ADD <http://example.org/> TO <http://example.org/g>",
    "MOVE <http://example.org/> TO <http://example.org/g>",
    "COPY <http://example.org/> TO <http://example.org/g>",
    NULL
  };
  int failures = 0;
  int i;

  for(i = 0; requests[i]; i++)
    failures += check_rejected(world, "sparql10", requests[i],
                               "SPARQL 1.1 Update");
  return failures;
}


/*
 * Queries that parse but are rejected by the language or a later check. Run
 * this with a memory checker to see that the parsed parts are freed.
 */
static int
test_query_language_check(rasqal_world* world)
{
#define NOT_10 "can only be used with SPARQL 1.1"
#define NOT_UPDATE "can only be used with a SPARQL query"
#define GROUP_VAR "Expression in GROUP BY ( expression ) AS x contains"
#define FROM_G "FROM <http://example.org/g> "
#define NO_NAME "missing variable name after prefix"
#define NO_VAR "missing variable after AS"
#define NOT_UTF8 "UTF-8 encoding error"
  static const struct {
    const char* language;
    const char* query;
    const char* error;
  } tests[] = {
    { "sparql10", "SELECT (1 + ?o AS ?x) { ?s ?p ?o }", NOT_10 },
    { "sparql10", "SELECT * { ?s ?p ?o } HAVING (COUNT(?o) > 1)", NOT_10 },
    { "sparql10", "SELECT * { ?s ?p ?o } HAVING (?o > 1) (?o < 9)", NOT_10 },
    { "sparql10", "SELECT * { ?s ?p ?o } GROUP BY ?s ?p", NOT_10 },
    { "sparql10", "SELECT * { ?s ?p ?o } GROUP BY (?s + 1 AS ?x)", NOT_10 },
    { "sparql10", "SELECT * { ?s ?p ?o } ORDER BY (COUNT(*))", NOT_10 },
    { "sparql10", "SELECT * { ?s ?p ?o } ORDER BY (COUNT(DISTINCT ?o))",
      NOT_10 },
    { "sparql10", "SELECT * { ?s ?p ?o } ORDER BY (SUM(?o + 1))", NOT_10 },
    { "sparql10", "SELECT * { ?s ?p ?o } ORDER BY (AVG(?o + 1))", NOT_10 },
    { "sparql10", "SELECT * { ?s ?p ?o } ORDER BY (MIN(?o + 1))", NOT_10 },
    { "sparql10", "SELECT * { ?s ?p ?o } ORDER BY (MAX(?o + 1))", NOT_10 },
    { "sparql10", "SELECT * { ?s ?p ?o } ORDER BY (SAMPLE(?o + 1))", NOT_10 },
    { "sparql10", "SELECT * { ?s ?p ?o } ORDER BY (GROUP_CONCAT(?s, ?o))",
      NOT_10 },
    { "sparql10", "SELECT * { ?s ?p ?o } ORDER BY ("
      "GROUP_CONCAT(?s, ?o; SEPARATOR = \"-\"))", NOT_10 },
    { "sparql10", "SELECT * { ?s ?p ?o FILTER(COALESCE(?s, ?o + 1)) }",
      NOT_10 },
    { "sparql10", "SELECT * { ?s ?p ?o FILTER(NOW() > ?o) }", NOT_10 },
    { "sparql10", "SELECT * { ?s ?p ?o BIND(?o + 1 AS ?x) }", NOT_10 },
    { "sparql", "SELECT * { ?s ?p ?x } GROUP BY (?x + 1 AS ?x)", GROUP_VAR },
    { "sparql11-update", "SELECT ?s " FROM_G "{ ?s ?p ?o } LIMIT 1",
      NOT_UPDATE },
    { "sparql11-update", "CONSTRUCT { ?s ?p 1 } " FROM_G "{ ?s ?p ?o } LIMIT 1",
      NOT_UPDATE },
    { "sparql11-update", "CONSTRUCT " FROM_G "WHERE { ?s ?p ?o } LIMIT 1",
      NOT_UPDATE },
    { "sparql11-update", "DESCRIBE ?s " FROM_G "{ ?s ?p ?o } LIMIT 1",
      NOT_UPDATE },
    { "sparql11-update", "DESCRIBE * " FROM_G "{ ?s ?p ?o } LIMIT 1",
      NOT_UPDATE },
    { "sparql11-update", "ASK " FROM_G "{ ?s ?p ?o }", NOT_UPDATE },
    { NULL, "SELECT * { ?s ?p ?o FILTER(FROM_UNIXTIME(?o + 1)) }",
      "FROM_UNIXTIME()" },
    { NULL, "SELECT * { ?s ?p ?o FILTER(TO_UNIXTIME(?o + 1)) }",
      "TO_UNIXTIME()" },
    /* aggregates as ORDER BY and HAVING conditions (#178) */
    { "sparql10", "SELECT * { ?s ?p ?o } ORDER BY SUM(?o + 1)", NOT_10 },
    { "sparql10", "SELECT * { ?s ?p ?o } HAVING COUNT(?o)", NOT_10 },
    { "sparql11", "SELECT ?p { ?s ?p ?o } GROUP BY ?p ORDER BY SUM(?o) + 1",
      "syntax error" },
    { "sparql11", "SELECT ?p { ?s ?p ?o } GROUP BY ?p HAVING COUNT(?o) > 1",
      "syntax error" },
    /* Issue #179: nothing can separate ? or $ from the variable name */
    { NULL, "SELECT (1 AS ? x) { ?s ?p ?o }", NO_NAME },
    { NULL, "SELECT (1 AS $\tx) { ?s ?p ?o }", NO_NAME },
    { NULL, "SELECT (1 AS ?\nx) { ?s ?p ?o }", NO_NAME },
    { NULL, "SELECT (1 AS ? # c\n x) { ?s ?p ?o }", NO_NAME },
    { NULL, "SELECT (1 AS $# c\nx) { ?s ?p ?o }", NO_NAME },
    { NULL, "SELECT * { ?s ?p ?o BIND(1 AS ? x) }", NO_NAME },
    { NULL, "SELECT ? s { ?s ?p ?o }", NO_NAME },
    /* Issue #179: the error must say what is missing at the end */
    { NULL, "SELECT (1 AS ?", NO_NAME },
    { NULL, "SELECT (1 AS ?#c", NO_NAME },
    { NULL, "SELECT (1 AS", NO_VAR },
    { NULL, "SELECT (1 AS #c", NO_VAR },
    { NULL, "SELECT (1 AS #c\n", NO_VAR },
    { NULL, "SELECT (1 AS x) { ?s ?p ?o }", NO_VAR },
    { NULL, "SELECT (1 AS) { ?s ?p ?o }", NO_VAR },
    { NULL, "PREFIX #c", "syntax error" },
    /* Issue #179: a query must be UTF-8 */
    { NULL, "SELECT * { ?s ?p 'a\xff\xfe' }", NOT_UTF8 },
    { NULL, "SELECT * { ?s ?p \"a\xc3\" }", NOT_UTF8 },
    { NULL, "SELECT * { ?s ?p '''a\xa9''' }", NOT_UTF8 },
    { NULL, "SELECT * { ?s ?p \"\"\"a\nb\xe2\x82\"\"\" }", NOT_UTF8 },
    { NULL, "SELECT * { ?s ?p <http://example.org/\xc3\x28> }", NOT_UTF8 },
    { NULL, "PREFIX e: <http://e.org/\xff> SELECT * { ?s ?p e:a }", NOT_UTF8 },
    { NULL, "PREFIX e\xff: <http://e.org/> SELECT * { ?s ?p 1 }", NOT_UTF8 },
    { NULL, "PREFIX e: <http://e.org/> SELECT * { ?s ?p e:a\xe9 }", NOT_UTF8 },
    { NULL, "SELECT * { ?s ?p _:a\xe9 }", NOT_UTF8 },
    { NULL, "SELECT * { ?s ?p 'a'@en\xe9 }", NOT_UTF8 },
    { NULL, "SELECT * { ?s ?p ?o\xe9 }", NOT_UTF8 },
    { NULL, "SELECT * { ?s ?p ?o } # \xe9", NOT_UTF8 },
    { NULL, "SELECT * # \xe9\n{ ?s ?p ?o }", NOT_UTF8 },
    /* overlong, a surrogate, above U+10FFFF and five bytes */
    { NULL, "SELECT * { ?s ?p '\xc0\xaf' }", NOT_UTF8 },
    { NULL, "SELECT * { ?s ?p '\xe0\x9f\xbf' }", NOT_UTF8 },
    { NULL, "SELECT * { ?s ?p '\xf0\x8f\xbf\xbf' }", NOT_UTF8 },
    { NULL, "SELECT * { ?s ?p '\xed\xa0\x80' }", NOT_UTF8 },
    { NULL, "SELECT * { ?s ?p '\xf4\x90\x80\x80' }", NOT_UTF8 },
    { NULL, "SELECT * { ?s ?p '\xf8\x88\x80\x80\x80' }", NOT_UTF8 },
    { "sparql11-update", "INSERT DATA { <urn:s> <urn:p> '\xff' }", NOT_UTF8 },
    /* end of issue #179 */
    { NULL, NULL, NULL }
  };
  int failures = 0;
  int i;

  for(i = 0; tests[i].query; i++)
    failures += check_rejected(world, tests[i].language, tests[i].query,
                               tests[i].error);
  return failures;
#undef NOT_10
#undef NOT_UPDATE
#undef GROUP_VAR
#undef FROM_G
#undef NO_NAME
#undef NO_VAR
#undef NOT_UTF8
}


/*
 * Constant expressions that fail or are ill-typed do not make the query
 * fail. Run this with a memory checker as above.
 */
static int
test_folded_constants(rasqal_world* world)
{
  static const char* const expressions[] = {
    "YEAR(1)", "MONTH(true)", "DAY(\"x\")", "HOURS(1.5)", "MINUTES(<urn:x>)",
    "SECONDS(1)", "TIMEZONE(1)", "TZ(1)",
    "\"\"^^<http://www.w3.org/2001/XMLSchema#decimal>",
    "\".\"^^<http://www.w3.org/2001/XMLSchema#decimal>",
    "\"+.\"^^<http://www.w3.org/2001/XMLSchema#decimal>",
    NULL
  };
  int failures = 0;
  int i;

  for(i = 0; expressions[i]; i++) {
    char string[200];
    rasqal_query* query = rasqal_new_query(world, "sparql", NULL);

    if(!query)
      return failures + 1;
    sprintf(string, "SELECT * { BIND(%s AS ?x) }", expressions[i]);
    if(rasqal_query_prepare(query, (const unsigned char*)string, NULL)) {
      fprintf(stderr, "%s\nfailed to prepare\n", string);
      failures++;
    }
    rasqal_free_query(query);
  }
  return failures;
}


static int
check_boolean_terms(rasqal_query* query)
{
  static const char* const forms[] = { "0", "1", "false", "true" };
  int i;

  for(i = 0; i < 4; i++) {
    rasqal_triple* t = rasqal_query_get_triple(query, i);
    if(!t || !t->object || t->object->type != RASQAL_LITERAL_BOOLEAN ||
       strcmp((const char*)t->object->string, forms[i]))
      return 1;
  }
  return 0;
}


/* Describe a graph pattern without the indexes that depend on nesting */
static char*
graph_pattern_as_string(rasqal_graph_pattern* gp)
{
  static const char label[] = "graph pattern[";
  const size_t label_len = sizeof(label) - 1;
  raptor_iostream* iostr;
  void* string = NULL;
  char* from;
  char* to;
  int rc;

  iostr = raptor_new_iostream_to_string(gp->query->world->raptor_world_ptr,
                                        &string, NULL, rasqal_alloc_memory);
  if(!iostr)
    return NULL;
  rc = rasqal_graph_pattern_write(gp, iostr);
  raptor_free_iostream(iostr);
  if(rc || !string) {
    if(string)
      rasqal_free_memory(string);
    return NULL;
  }

  from = to = (char*)string;
  while(*from) {
    if(!strncmp(from, label, label_len)) {
      from += label_len;
      from += strspn(from, "0123456789]");
      *to++ = '#';
    } else
      *to++ = *from++;
  }
  *to = '\0';

  return (char*)string;
}


static int
compare_graph_patterns(const char* expected, rasqal_graph_pattern* gp)
{
  char* actual = gp ? graph_pattern_as_string(gp) : NULL;
  int failed = !expected || !actual || strcmp(expected, actual);

  if(failed)
    fprintf(stderr, "Graph pattern changed from\n%s\nto\n%s\n",
            expected ? expected : "(none)", actual ? actual : "(none)");
  if(actual)
    rasqal_free_memory(actual);
  return failed;
}


static void*
write_query_to_string(rasqal_query* query)
{
  raptor_iostream* iostr;
  void* output = NULL;
  int rc;

  iostr = raptor_new_iostream_to_string(query->world->raptor_world_ptr,
                                        &output, NULL, rasqal_alloc_memory);
  if(!iostr)
    return NULL;
  rc = rasqal_query_write(iostr, query, NULL, NULL);
  raptor_free_iostream(iostr);
  if(rc && output) {
    rasqal_free_memory(output);
    return NULL;
  }
  return output;
}


static int
test_query_round_trip(rasqal_world* world, const char* language,
                      const unsigned char* request,
                      const char* expected,
                      int (*check)(rasqal_query*))
{
  rasqal_query* query = rasqal_new_query(world, language, NULL);
  void* output = NULL;
  char* pattern = NULL;
  int rc = 1;

  if(!query)
    return 1;
  if(rasqal_query_prepare(query, request, NULL))
    goto tidy;
  if(query->query_graph_pattern) {
    pattern = graph_pattern_as_string(query->query_graph_pattern);
    if(!pattern)
      goto tidy;
  }
  if(check && check(query))
    goto tidy;

  output = write_query_to_string(query);
  if(!output)
    goto tidy;
  if(expected && strcmp((const char*)output, expected)) {
    fprintf(stderr, "Unexpected serialized query:\n%s", (const char*)output);
    rc = 1;
    goto tidy;
  }
  rasqal_free_query(query);
  query = rasqal_new_query(world, language, NULL);
  rc = !query || rasqal_query_prepare(query, (const unsigned char*)output, NULL) ||
       (pattern && compare_graph_patterns(pattern, query->query_graph_pattern)) ||
       (check && check(query));
  if(!rc) {
    void* written_again = write_query_to_string(query);
    rc = !written_again || strcmp((const char*)written_again, (const char*)output);
    if(rc)
      fprintf(stderr, "Serialized query changed after parsing again:\n%s",
              (const char*)output);
    if(written_again)
      rasqal_free_memory(written_again);
  }

  tidy:
  if(pattern)
    rasqal_free_memory(pattern);
  if(output)
    rasqal_free_memory(output);
  if(query)
    rasqal_free_query(query);
  return rc;
}


/* Check the text sent for a query that is a single SERVICE pattern.  A body
 * holding calls that the writer evaluates has another pattern when reparsed.
 */
static int
check_service_text(rasqal_query* query, const char* expected,
                   int same_pattern)
{
  rasqal_algebra_node* node = NULL;
  rasqal_graph_pattern* body;
  rasqal_query* remote = NULL;
  raptor_uri* remote_base = NULL;
  char* pattern = NULL;
  int failed = 1;

  body = rasqal_graph_pattern_get_sub_graph_pattern(query->query_graph_pattern,
                                                    0);
  if(!body)
    return 1;
  pattern = graph_pattern_as_string(body);
  if(!pattern)
    return 1;

  node = rasqal_algebra_pattern_to_algebra(query, query->query_graph_pattern);
  if(!node || node->op != RASQAL_ALGEBRA_OPERATOR_SERVICE ||
     !node->query_string)
    goto tidy;

  /* An endpoint resolves relative IRIs against a base of its own */
  remote_base = raptor_new_uri(query->world->raptor_world_ptr,
                               (const unsigned char*)"http://remote.example/");
  if(!remote_base)
    goto tidy;
  remote = rasqal_new_query(query->world, "sparql", NULL);
  failed = !remote ||
           rasqal_query_prepare(remote, node->query_string, remote_base) ||
           strcmp((const char*)node->query_string, expected) ||
           (same_pattern &&
            compare_graph_patterns(pattern, remote->query_graph_pattern));
  if(failed)
    fprintf(stderr, "Unexpected SERVICE query:\n%s", node->query_string);

  tidy:
  if(remote)
    rasqal_free_query(remote);
  if(remote_base)
    raptor_free_uri(remote_base);
  if(node)
    rasqal_free_algebra_node(node);
  rasqal_free_memory(pattern);
  return failed;
}


static int
check_service_query(rasqal_query* query, const char* expected)
{
  return check_service_text(query, expected, 1);
}


static int
check_bind_service(rasqal_query* query)
{
  static const char expected[] =
    "SELECT *\n"
    "WHERE {\n"
    "  {\n"
    "    ?s ?p ?x .\n"
    "  }\n\n"
    "  BIND(( ?x + 1 ) AS ?y)\n"
    "}\n";

  return check_service_query(query, expected);
}


static int
check_lone_bind_service(rasqal_query* query)
{
  static const char expected[] =
    "SELECT *\n"
    "WHERE {\n"
    "  BIND(1 AS ?y)\n"
    "}\n";

  return check_service_query(query, expected);
}


static int
check_subselect_service(rasqal_query* query)
{
  return check_service_query(query,
    "SELECT *\n"
    "WHERE {\n"
    "  SELECT ?s\n"
    "  WHERE {\n"
    "    ?s a <http://xmlns.com/foaf/0.1/Organization> .\n"
    "  }\n"
    "  LIMIT 1\n"
    "}\n");
}


static int
check_union_service(rasqal_query* query)
{
  return check_service_query(query,
    "SELECT *\n"
    "WHERE {\n"
    "  {\n"
    "    ?s ?q ?r .\n"
    "  } UNION {\n"
    "    MINUS {\n"
    "      SELECT ?s\n"
    "      WHERE {\n"
    "        ?s ?p ?o .\n"
    "      }\n"
    "      LIMIT 1\n"
    "    }\n"
    "  }\n"
    "}\n");
}


/* Groups in the body of an EXISTS are not merged, so any extra one that is
 * written stays in the query and another is added on every write.
 */
static int
test_exists_round_trips(rasqal_world* world)
{
  static const char* const bodies[] = {
    "{ SELECT ?s WHERE { ?s ?p ?o } } UNION { ?s ?q ?r }",
    "{ ?s ?p ?o } UNION { ?s ?q ?r } UNION { GRAPH ?g { ?s ?q ?r } }",
    "{ { ?s ?p ?o } UNION { ?s ?q ?r } } UNION { ?s ?q ?o }",
    "?s ?p ?o . { ?s ?p ?o } UNION { ?s ?q ?r } ?s ?q ?o",
    "OPTIONAL { ?s ?q ?r }",
    "?s ?p ?o OPTIONAL { ?s ?q ?r FILTER(?r = ?o) }",
    "?s ?p ?o OPTIONAL { { ?s ?q ?r FILTER(?r = 1) } }",
    "OPTIONAL { { ?s ?p ?o } UNION { ?s ?q ?r } }",
    "GRAPH ?g { ?s ?q ?r }",
    "GRAPH ?g { { ?s ?p ?o } UNION { ?s ?q ?r } }",
    "FILTER(?r = 1) { ?s ?p ?o } UNION { OPTIONAL { ?s ?q ?r } }",
    "?s ?p ?o FILTER NOT EXISTS { { ?s ?p ?o } UNION { ?s ?q ?r } }"
  };
  static const char* const operators[] = { "EXISTS", "NOT EXISTS" };
  static const char expected[] =
    "SELECT ?s\n"
    "WHERE {\n"
    "  {\n"
    "    ?s ?x ?r .\n"
    "  }\n"
    "  FILTER( EXISTS {\n"
    "    {\n"
    "      SELECT ?s\n"
    "      WHERE {\n"
    "        ?s ?p ?o .\n"
    "      }\n"
    "    } UNION {\n"
    "      ?s ?q ?r .\n"
    "    }\n"
    "  } )\n"
    "}\n";
  size_t i;
  size_t j;

  for(i = 0; i < sizeof(bodies) / sizeof(bodies[0]); i++) {
    for(j = 0; j < sizeof(operators) / sizeof(operators[0]); j++) {
      unsigned char request[256];
      void* first = NULL;
      void* output = NULL;
      int count;
      int rc = 0;

      raptor_snprintf((char*)request, sizeof(request),
                      "SELECT ?s WHERE { ?s ?x ?r FILTER %s { %s } }",
                      operators[j], bodies[i]);
      for(count = 0; count < 3 && !rc; count++) {
        rasqal_query* query = rasqal_new_query(world, "sparql", NULL);

        rc = !query ||
             rasqal_query_prepare(query, output ? (unsigned char*)output :
                                  request, NULL);
        if(output && output != first)
          rasqal_free_memory(output);
        output = NULL;
        if(!rc) {
          output = write_query_to_string(query);
          rc = !output;
        }
        if(query)
          rasqal_free_query(query);

        if(rc)
          break;
        if(!count) {
          first = output;
          if(!i && !j)
            rc = strcmp((const char*)output, expected);
        } else
          rc = strcmp((const char*)output, (const char*)first);
      }
      if(rc)
        fprintf(stderr, "Serialized query failed or changed for %s:\n%s",
                request, output ? (const char*)output : "");
      if(output && output != first)
        rasqal_free_memory(output);
      if(first)
        rasqal_free_memory(first);
      if(rc)
        return 1;
    }
  }

  return 0;
}


static int
test_union_operand_round_trips(rasqal_world* world)
{
  /* Each operand and the text written for it as part of a UNION */
  static const char* const operands[][2] = {
    { "MINUS { ?s ?q ?r }",
      "{\n"
      "    MINUS {\n"
      "      ?s ?q ?r .\n"
      "    }\n"
      "  }" },
    { "MINUS { SELECT ?s WHERE { ?s ?p ?o } LIMIT 1 }",
      "{\n"
      "    MINUS {\n"
      "      SELECT ?s\n"
      "      WHERE {\n"
      "        ?s ?p ?o .\n"
      "      }\n"
      "      LIMIT 1\n"
      "    }\n"
      "  }" },
    { "GRAPH <urn:graph> { ?s ?q ?r }",
      "{\n"
      "    GRAPH <urn:graph> {\n"
      "      ?s ?q ?r .\n"
      "    }\n"
      "  }" },
    { "SERVICE <http://example.org/sparql> { ?s ?q ?r }",
      "{\n"
      "    SERVICE <http://example.org/sparql> {\n"
      "      ?s ?q ?r .\n"
      "    }\n"
      "  }" },
    { "VALUES ?s { 1 2 }",
      "{\n"
      "    VALUES ?s { 1 2 }\n"
      "  }" }
  };
  static const char* const other[2] = {
    "?s ?p ?o",
    "{\n"
    "    ?s ?p ?o .\n"
    "  }"
  };
  unsigned char request[256];
  char expected[512];
  size_t i;
  int position;

  for(i = 0; i < sizeof(operands) / sizeof(operands[0]); i++) {
    for(position = 0; position < 2; position++) {
      const char* const* left = position == 0 ? operands[i] : other;
      const char* const* right = position == 0 ? other : operands[i];
      raptor_snprintf((char*)request, sizeof(request),
                      "SELECT ?s WHERE { { %s } UNION { %s } }",
                      left[0], right[0]);
      raptor_snprintf(expected, sizeof(expected),
                      "SELECT ?s\nWHERE {\n  %s UNION %s\n}\n",
                      left[1], right[1]);
      if(test_query_round_trip(world, "sparql", request, expected, NULL)) {
        fprintf(stderr, "UNION round trip failed for %s\n", request);
        return 1;
      }
    }
  }

  return test_query_round_trip(world, "sparql", (const unsigned char*)
    "SELECT ?s WHERE { SERVICE <http://example.org/sparql> { { ?s ?q ?r } "
    "UNION { MINUS { SELECT ?s WHERE { ?s ?p ?o } LIMIT 1 } } } }",
    NULL, check_union_service);
}


static int
test_subselect_round_trips(rasqal_world* world)
{
  static const struct {
    const char* request;
    const char* expected;
    int (*check)(rasqal_query*);
  } cases[] = {
    {
      "SELECT ?s WHERE { SERVICE <http://example.org/sparql> { "
      "SELECT ?s WHERE { ?s a <http://xmlns.com/foaf/0.1/Organization> } "
      "LIMIT 1 } }",
      "SELECT ?s\n"
      "WHERE {\n"
      "  SERVICE <http://example.org/sparql> {\n"
      "    SELECT ?s\n"
      "    WHERE {\n"
      "      ?s a <http://xmlns.com/foaf/0.1/Organization> .\n"
      "    }\n"
      "    LIMIT 1\n"
      "  }\n"
      "}\n",
      check_subselect_service
    },
    {
      "SELECT ?s WHERE { ?s ?q ?r . { SELECT ?s WHERE { ?s ?p ?o } LIMIT 1 } }",
      "SELECT ?s\n"
      "WHERE {\n"
      "  {\n"
      "    ?s ?q ?r .\n"
      "  }\n\n"
      "  {\n"
      "    SELECT ?s\n"
      "    WHERE {\n"
      "      ?s ?p ?o .\n"
      "    }\n"
      "    LIMIT 1\n"
      "  }\n"
      "}\n",
      NULL
    },
    {
      "SELECT ?s WHERE { { SELECT ?s WHERE { ?s ?p ?o } LIMIT 1 } }",
      "SELECT ?s\n"
      "WHERE {\n"
      "  SELECT ?s\n"
      "  WHERE {\n"
      "    ?s ?p ?o .\n"
      "  }\n"
      "  LIMIT 1\n"
      "}\n",
      NULL
    },
    {
      "SELECT ?k ?n WHERE { SELECT DISTINCT ?k (COUNT(DISTINCT ?o) AS ?n) "
      "WHERE { SELECT REDUCED * WHERE { ?s ?p ?o } } GROUP BY (?p AS ?k) "
      "HAVING (true) ORDER BY DESC(?n) LIMIT 0 OFFSET 2 "
      "VALUES ?k { 1 2 UNDEF } }",
      "SELECT ?k ?n\n"
      "WHERE {\n"
      "  SELECT DISTINCT ?k ( COUNT( DISTINCT ?o ) AS ?n )\n"
      "  WHERE {\n"
      "    SELECT REDUCED *\n"
      "    WHERE {\n"
      "      ?s ?p ?o .\n"
      "    }\n"
      "  }\n"
      "  GROUP BY ( ?p AS ?k )\n"
      "  HAVING ( true )\n"
      "  ORDER BY DESC( ?n )\n"
      "  LIMIT 0 OFFSET 2\n"
      "  VALUES ?k { 1 2 UNDEF }\n"
      "}\n",
      NULL
    },
    {
      "SELECT ?s ?r ?o WHERE { ?s ?q ?r OPTIONAL { "
      "{ SELECT ?s ?o WHERE { ?s ?p ?o } } FILTER(?o = ?r) } }",
      "SELECT ?s ?r ?o\n"
      "WHERE {\n"
      "  {\n"
      "    ?s ?q ?r .\n"
      "  }\n\n"
      "  OPTIONAL {\n"
      "    {\n"
      "      SELECT ?s ?o\n"
      "      WHERE {\n"
      "        ?s ?p ?o .\n"
      "      }\n"
      "    }\n"
      "    FILTER( ( ?o = ?r ) )\n"
      "  }\n"
      "}\n",
      NULL
    },
    {
      "SELECT ?s WHERE { ?s ?q ?r FILTER NOT EXISTS { "
      "{ SELECT ?s WHERE { ?s ?p ?o } } FILTER(?s != ?r) } }",
      "SELECT ?s\n"
      "WHERE {\n"
      "  {\n"
      "    ?s ?q ?r .\n"
      "  }\n"
      "  FILTER( NOT EXISTS {\n"
      "    {\n"
      "      SELECT ?s\n"
      "      WHERE {\n"
      "        ?s ?p ?o .\n"
      "      }\n"
      "    }\n"
      "    FILTER( ( ?s != ?r ) )\n"
      "  } )\n"
      "}\n",
      NULL
    }
  };
  size_t i;
  int failures = 0;

  for(i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
    if(test_query_round_trip(world, "sparql",
                             (const unsigned char*)cases[i].request,
                             cases[i].expected, cases[i].check)) {
      fprintf(stderr, "Subselect round trip failed for %s\n", cases[i].request);
      failures++;
    }
  }
  return failures;
}


static int
test_bind_round_trips(rasqal_world* world)
{
  static const struct {
    const char* request;
    const char* expected;
    int (*check)(rasqal_query*);
  } cases[] = {
    {
      /* BIND sees only the patterns before it so its position matters */
      "SELECT ?y WHERE { ?s ?p ?x BIND(?x + 1 AS ?y) ?s ?q ?z "
      "BIND(?z AS ?w) FILTER(?y > 1) }",
      "SELECT ?y\n"
      "WHERE {\n"
      "  {\n"
      "    ?s ?p ?x .\n"
      "  }\n\n"
      "  BIND(( ?x + 1 ) AS ?y)\n\n"
      "  {\n"
      "    ?s ?q ?z .\n"
      "  }\n\n"
      "  BIND(?z AS ?w)\n"
      "  FILTER( ( ?y > 1 ) )\n"
      "}\n",
      NULL
    },
    {
      "SELECT ?y WHERE { ?s ?p ?x OPTIONAL { ?s ?q ?z BIND(?z AS ?y) } "
      "OPTIONAL { BIND(2 AS ?w) } }",
      "SELECT ?y\n"
      "WHERE {\n"
      "  {\n"
      "    ?s ?p ?x .\n"
      "  }\n\n"
      "  OPTIONAL {\n"
      "    {\n"
      "      ?s ?q ?z .\n"
      "    }\n\n"
      "    BIND(?z AS ?y)\n"
      "  }\n\n"
      "  OPTIONAL {\n"
      "    BIND(2 AS ?w)\n"
      "  }\n"
      "}\n",
      NULL
    },
    {
      "SELECT ?y WHERE { SELECT ?y WHERE { ?s ?p ?x BIND(?x + 1 AS ?y) } "
      "LIMIT 1 }",
      "SELECT ?y\n"
      "WHERE {\n"
      "  SELECT ?y\n"
      "  WHERE {\n"
      "    {\n"
      "      ?s ?p ?x .\n"
      "    }\n\n"
      "    BIND(( ?x + 1 ) AS ?y)\n"
      "  }\n"
      "  LIMIT 1\n"
      "}\n",
      NULL
    },
    {
      "SELECT ?y WHERE { SERVICE <http://example.org/sparql> { "
      "?s ?p ?x BIND(?x + 1 AS ?y) } }",
      "SELECT ?y\n"
      "WHERE {\n"
      "  SERVICE <http://example.org/sparql> {\n"
      "    {\n"
      "      ?s ?p ?x .\n"
      "    }\n\n"
      "    BIND(( ?x + 1 ) AS ?y)\n"
      "  }\n"
      "}\n",
      check_bind_service
    },
    {
      "SELECT ?y WHERE { SERVICE <http://example.org/sparql> { "
      "BIND(1 AS ?y) } }",
      "SELECT ?y\n"
      "WHERE {\n"
      "  SERVICE <http://example.org/sparql> {\n"
      "    BIND(1 AS ?y)\n"
      "  }\n"
      "}\n",
      check_lone_bind_service
    }
  };
  size_t i;
  int failures = 0;

  for(i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
    if(test_query_round_trip(world, "sparql",
                             (const unsigned char*)cases[i].request,
                             cases[i].expected, cases[i].check)) {
      fprintf(stderr, "BIND round trip failed for %s\n", cases[i].request);
      failures++;
    }
  }
  return failures;
}


/* FILTER scope depends on the group holding it, so check the exact text */
static int
test_filter_scope_round_trips(rasqal_world* world)
{
  static const struct {
    const char* request;
    const char* expected;
  } cases[] = {
    {
      /* The FILTER is the join condition and sees the BIND */
      "SELECT * WHERE { BIND(1 AS ?z) "
      "OPTIONAL { VALUES ?o { 1 } FILTER(?z = ?o) } }",
      "SELECT *\n"
      "WHERE {\n"
      "  BIND(1 AS ?z)\n\n"
      "  OPTIONAL {\n"
      "    VALUES ?o { 1 }\n"
      "    FILTER( ( ?z = ?o ) )\n"
      "  }\n"
      "}\n"
    },
    {
      /* The FILTER is in a further group and does not see the BIND */
      "SELECT * WHERE { BIND(1 AS ?z) "
      "OPTIONAL { { { VALUES ?o { 1 } FILTER(?z = ?o) } } } }",
      "SELECT *\n"
      "WHERE {\n"
      "  BIND(1 AS ?z)\n\n"
      "  OPTIONAL {\n"
      "    {\n"
      "      VALUES ?o { 1 }\n"
      "      FILTER( ( ?z = ?o ) )\n"
      "    }\n"
      "  }\n"
      "}\n"
    },
    {
      "SELECT * WHERE { ?s ?p ?x OPTIONAL { ?s ?q ?o FILTER(?x = ?o) } }",
      "SELECT *\n"
      "WHERE {\n"
      "  {\n"
      "    ?s ?p ?x .\n"
      "  }\n\n"
      "  OPTIONAL {\n"
      "    {\n"
      "      ?s ?q ?o .\n"
      "    }\n"
      "    FILTER( ( ?x = ?o ) )\n"
      "  }\n"
      "}\n"
    },
    {
      "SELECT * WHERE { ?s ?p ?x OPTIONAL { { ?s ?q ?o FILTER(?x = ?o) } } }",
      "SELECT *\n"
      "WHERE {\n"
      "  {\n"
      "    ?s ?p ?x .\n"
      "  }\n\n"
      "  OPTIONAL {\n"
      "    {\n"
      "      {\n"
      "        ?s ?q ?o .\n"
      "      }\n"
      "      FILTER( ( ?x = ?o ) )\n"
      "    }\n"
      "  }\n"
      "}\n"
    },
    {
      "SELECT * WHERE { ?s ?p ?x OPTIONAL { "
      "{ SELECT ?s ?o WHERE { ?s ?q ?o } } FILTER(?x = ?o) } }",
      "SELECT *\n"
      "WHERE {\n"
      "  {\n"
      "    ?s ?p ?x .\n"
      "  }\n\n"
      "  OPTIONAL {\n"
      "    {\n"
      "      SELECT ?s ?o\n"
      "      WHERE {\n"
      "        ?s ?q ?o .\n"
      "      }\n"
      "    }\n"
      "    FILTER( ( ?x = ?o ) )\n"
      "  }\n"
      "}\n"
    },
    {
      "SELECT * WHERE { ?s ?p ?x OPTIONAL { "
      "{ { SELECT ?s ?o WHERE { ?s ?q ?o } } FILTER(?x = ?o) } } }",
      "SELECT *\n"
      "WHERE {\n"
      "  {\n"
      "    ?s ?p ?x .\n"
      "  }\n\n"
      "  OPTIONAL {\n"
      "    {\n"
      "      {\n"
      "        SELECT ?s ?o\n"
      "        WHERE {\n"
      "          ?s ?q ?o .\n"
      "        }\n"
      "      }\n"
      "      FILTER( ( ?x = ?o ) )\n"
      "    }\n"
      "  }\n"
      "}\n"
    },
    {
      "SELECT * WHERE { ?s ?p ?x OPTIONAL { ?s ?q ?o FILTER(?x = ?o) } "
      "OPTIONAL { { ?s ?r ?o FILTER(?o > 1) } FILTER(?x > 2) } }",
      "SELECT *\n"
      "WHERE {\n"
      "  {\n"
      "    ?s ?p ?x .\n"
      "  }\n\n"
      "  OPTIONAL {\n"
      "    {\n"
      "      ?s ?q ?o .\n"
      "    }\n"
      "    FILTER( ( ?x = ?o ) )\n"
      "  }\n\n"
      "  OPTIONAL {\n"
      "    {\n"
      "      {\n"
      "        ?s ?r ?o .\n"
      "      }\n"
      "      FILTER( ( ?o > 1 ) )\n"
      "    }\n"
      "    FILTER( ( ?x > 2 ) )\n"
      "  }\n"
      "}\n"
    },
    {
      "SELECT * WHERE { ?s ?p ?x GRAPH ?g { ?s ?q ?o FILTER(?o > 1) } "
      "MINUS { ?s ?r ?o FILTER(?o > 2) } "
      "OPTIONAL { GRAPH ?g { ?s ?t ?o FILTER(?o > 3) } } }",
      "SELECT *\n"
      "WHERE {\n"
      "  {\n"
      "    ?s ?p ?x .\n"
      "  }\n\n"
      "  GRAPH ?g {\n"
      "    {\n"
      "      ?s ?q ?o .\n"
      "    }\n"
      "    FILTER( ( ?o > 1 ) )\n"
      "  }\n\n"
      "  MINUS {\n"
      "    {\n"
      "      ?s ?r ?o .\n"
      "    }\n"
      "    FILTER( ( ?o > 2 ) )\n"
      "  }\n\n"
      "  OPTIONAL {\n"
      "    GRAPH ?g {\n"
      "      {\n"
      "        ?s ?t ?o .\n"
      "      }\n"
      "      FILTER( ( ?o > 3 ) )\n"
      "    }\n"
      "  }\n"
      "}\n"
    }
  };
  size_t i;
  int failures = 0;

  for(i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
    if(test_query_round_trip(world, "sparql",
                             (const unsigned char*)cases[i].request,
                             cases[i].expected, NULL)) {
      fprintf(stderr, "FILTER scope round trip failed for %s\n",
              cases[i].request);
      failures++;
    }
  }
  return failures;
}


static int
test_service_text(rasqal_world* world, const char* request,
                  raptor_uri* document_uri, const char* expected,
                  int same_pattern)
{
  rasqal_query* query = rasqal_new_query(world, "sparql", NULL);
  int failed;

  if(!query)
    return 1;
  failed = rasqal_query_prepare(query, (const unsigned char*)request,
                                document_uri) ||
           check_service_text(query, expected, same_pattern);
  if(failed)
    fprintf(stderr, "SERVICE query changed for %s\n", request);
  rasqal_free_query(query);
  return failed;
}


/* Check that a SERVICE body keeps its meaning when sent to an endpoint */
static int
test_service_queries(rasqal_world* world)
{
#define TEST_BASE "BASE <http://example.org/base/> "
#define TEST_PREFIX "PREFIX ex: <http://example.org/ns#> "
#define TEST_SERVICE "SELECT * WHERE { SERVICE <http://example.org/sparql> "
  static const struct {
    const char* request;
    const char* expected;
    int same_pattern;
  } cases[] = {
    {
      TEST_BASE TEST_SERVICE "{ <a> <p> ?o } }",
      "SELECT *\n"
      "WHERE {\n"
      "  <http://example.org/base/a> <http://example.org/base/p> ?o .\n"
      "}\n",
      1
    },
    {
      TEST_PREFIX TEST_SERVICE "{ ex:a ex:p ?o } }",
      "SELECT *\n"
      "WHERE {\n"
      "  <http://example.org/ns#a> <http://example.org/ns#p> ?o .\n"
      "}\n",
      1
    },
    {
      TEST_BASE "PREFIX ex: <ns#> " TEST_SERVICE "{ <a> ex:p ?o } }",
      "SELECT *\n"
      "WHERE {\n"
      "  <http://example.org/base/a> <http://example.org/base/ns#p> ?o .\n"
      "}\n",
      1
    },
    {
      /* No BASE: relative to the URI of the query document */
      TEST_SERVICE "{ <a> <#p> ?o } }",
      "SELECT *\n"
      "WHERE {\n"
      "  <http://example.org/dir/a> <http://example.org/dir/query.rq#p> ?o .\n"
      "}\n",
      1
    },
    {
      /* The XML namespace has no prefix in SPARQL unless it is declared */
      TEST_SERVICE "{ ?s <http://www.w3.org/XML/1998/namespacelang> ?o } }",
      "SELECT *\n"
      "WHERE {\n"
      "  ?s <http://www.w3.org/XML/1998/namespacelang> ?o .\n"
      "}\n",
      1
    },
    {
      /* IRIs outside triple subjects and predicates */
      TEST_BASE TEST_PREFIX
      "PREFIX xsd: <http://www.w3.org/2001/XMLSchema#> "
      TEST_SERVICE "{ ?s a ex:C ; <p> \"1\"^^<dt> "
      "GRAPH <g> { ?s <q> ?o } "
      "BIND(<fn>(?o, ex:v) AS ?z) VALUES ?v { <v> } "
      "SERVICE <inner> { ?s <r> ?z } "
      "FILTER(xsd:integer(?o) = 1 && ?o != <x>) } }",
      "SELECT *\n"
      "WHERE {\n"
      "  {\n"
      "    ?s a <http://example.org/ns#C> .\n"
      "    ?s <http://example.org/base/p> "
      "\"1\"^^<http://example.org/base/dt> .\n"
      "  }\n\n"
      "  GRAPH <http://example.org/base/g> {\n"
      "    ?s <http://example.org/base/q> ?o .\n"
      "  }\n\n"
      "  BIND(<http://example.org/base/fn>( ?o, <http://example.org/ns#v> ) "
      "AS ?z)\n\n"
      "  VALUES ?v { <http://example.org/base/v> }\n\n"
      "  SERVICE <http://example.org/base/inner> {\n"
      "    ?s <http://example.org/base/r> ?z .\n"
      "  }\n"
      "  FILTER( ( ( <http://www.w3.org/2001/XMLSchema#integer>( ?o ) = 1 ) "
      "&& ( ?o != <http://example.org/base/x> ) ) )\n"
      "}\n",
      1
    },
    {
      /* The FILTER is the join condition of the OPTIONAL */
      TEST_SERVICE "{ BIND(1 AS ?z) "
      "OPTIONAL { VALUES ?o { 1 } FILTER(?z = ?o) } } }",
      "SELECT *\n"
      "WHERE {\n"
      "  BIND(1 AS ?z)\n\n"
      "  OPTIONAL {\n"
      "    VALUES ?o { 1 }\n"
      "    FILTER( ( ?z = ?o ) )\n"
      "  }\n"
      "}\n",
      1
    },
    {
      /* IRI() of a constant uses the base of this query, not the endpoint's.
       * A string only known during execution has to be left alone.
       */
      TEST_BASE TEST_SERVICE "{ SELECT (IRI(\"foo\") AS ?u) "
      "(URI(CONCAT(\"b\", \"ar\")) AS ?v) (IRI(?o) AS ?w) "
      "(IRI(STRUUID()) AS ?x) (IRI(\"foo\"@en) AS ?y) "
      "WHERE { ?s ?p ?o } "
      "GROUP BY IRI(\"g\") (IRI(\"h\") AS ?h) ?o "
      "HAVING (?h = URI(\"i\")) "
      "ORDER BY IRI(\"j\") DESC(IRI(\"k\")) } }",
      "SELECT *\n"
      "WHERE {\n"
      "  SELECT ( <http://example.org/base/foo> AS ?u ) "
      "( <http://example.org/base/bar> AS ?v ) ( IRI( ?o ) AS ?w ) "
      "( IRI( STRUUID(  ) ) AS ?x ) ( IRI( \"foo\"@en ) AS ?y )\n"
      "  WHERE {\n"
      "    ?s ?p ?o .\n"
      "  }\n"
      "  GROUP BY ( <http://example.org/base/g> ) "
      "( <http://example.org/base/h> AS ?h ) ?o\n"
      "  HAVING ( ?h = <http://example.org/base/i> )\n"
      "  ORDER BY ASC( <http://example.org/base/j> ) "
      "DESC( <http://example.org/base/k> )\n"
      "}\n",
      0
    },
    {
      TEST_BASE TEST_SERVICE "{ SELECT (IRI(\"foo\") AS ?u) WHERE {} } }",
      "SELECT *\n"
      "WHERE {\n"
      "  SELECT ( <http://example.org/base/foo> AS ?u )\n"
      "  WHERE {\n"
      "  }\n"
      "}\n",
      0
    },
    {
      TEST_SERVICE "{ SELECT (<urn:f>(DISTINCT ?o, 1) AS ?u) WHERE { ?s ?p ?o "
      "FILTER(<urn:f>(DISTINCT ?o)) FILTER(<urn:f> (DISTINCT ?o)) "
      "FILTER(<http://www.w3.org/2001/XMLSchema#integer>(DISTINCT ?o)) "
      "} } }",
      "SELECT *\n"
      "WHERE {\n"
      "  SELECT ( <urn:f>( DISTINCT ?o, 1 ) AS ?u )\n"
      "  WHERE {\n"
      "    {\n"
      "      ?s ?p ?o .\n"
      "    }\n"
      "    FILTER( <urn:f>( DISTINCT ?o ) )\n"
      "    FILTER( <urn:f>( DISTINCT ?o ) )\n"
      "    FILTER( <http://www.w3.org/2001/XMLSchema#integer>( DISTINCT ?o ) )\n"
      "  }\n"
      "}\n",
      1
    }
  };
#undef TEST_BASE
#undef TEST_PREFIX
#undef TEST_SERVICE
  raptor_uri* document_uri;
  size_t i;
  int failures = 0;

  document_uri = raptor_new_uri(world->raptor_world_ptr,
                                (const unsigned char*)"http://example.org/dir/query.rq");
  if(!document_uri)
    return 1;

  for(i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
    if(test_service_text(world, cases[i].request, document_uri,
                         cases[i].expected, cases[i].same_pattern))
      failures++;
  }
  raptor_free_uri(document_uri);
  return failures;
}


static int
test_numeric_round_trips(rasqal_world* world)
{
  /* Each lexical form and datatype, and the form expected in a query */
  static const struct {
    const char* lexical;
    const char* datatype;
    const char* expected;
  } cases[] = {
    { "1", "integer", "1" },
    { "01", "integer", "01" },
    { "+1", "integer", "+1" },
    { "-1", "integer", "-1" },
    { "2147483647", "integer", "2147483647" },
    { "+02147483648", "integer", "+02147483648" },
    { "-2147483648", "integer", "-2147483648" },
    { "-2147483649", "integer", "-2147483649" },
    { "99999999999999999999", "integer", "99999999999999999999" },
    { "1", "int", NULL },
    { "+02147483648", "long", NULL },
    { "-2147483649", "long", NULL },
    { "18446744073709551615", "unsignedLong", NULL },
    { "1", "decimal", NULL },
    { "2147483647", "decimal", NULL },
    { "+02147483648", "decimal", NULL },
    { "-2147483648", "decimal", NULL },
    { "-2147483649", "decimal", NULL },
    { "1.50", "decimal", "1.50" },
    { "-.5", "decimal", "-.5" },
    { "1.", "decimal", NULL },
    { "1", "double", NULL },
    { "1.5", "double", NULL },
    { "1e0", "double", "1e0" },
    { "-1.5E+01", "double", "-1.5E+01" },
    { ".5e1", "double", ".5e1" },
    { "1.e1", "double", "1.e1" },
    { "INF", "double", NULL },
    { "NaN", "double", NULL },
    { "1", "float", NULL },
    { "1.5", "float", NULL },
    { "1.5e1", "float", NULL },
    { "2026-01-02", "date", NULL },
    { "-0044-03-15+00:00", "date", NULL }
  };
#define TEST_XSD "http://www.w3.org/2001/XMLSchema#"
  size_t i;
  int failures = 0;

  for(i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
    char request[512];
    char expected[512];
    char typed[128];
    const char* term = cases[i].expected;

    raptor_snprintf(typed, sizeof(typed), "\"%s\"^^<" TEST_XSD "%s>",
                    cases[i].lexical, cases[i].datatype);
    if(!term)
      term = typed;
    raptor_snprintf(request, sizeof(request),
                    "SELECT * WHERE { SERVICE <http://example.org/sparql> { "
                    "?s ?p %s BIND(%s AS ?x) VALUES ?v { %s } "
                    "FILTER(?o = %s) } }", typed, typed, typed, typed);
    raptor_snprintf(expected, sizeof(expected),
                    "SELECT *\n"
                    "WHERE {\n"
                    "  {\n"
                    "    ?s ?p %s .\n"
                    "  }\n\n"
                    "  BIND(%s AS ?x)\n\n"
                    "  VALUES ?v { %s }\n"
                    "  FILTER( ( ?o = %s ) )\n"
                    "}\n", term, term, term, term);
    if(test_service_text(world, request, NULL, expected, 1)) {
      fprintf(stderr, "Numeric literal %s changed\n", typed);
      failures++;
    }
  }
#undef TEST_XSD
  return failures;
}


static int
test_distinct_function_round_trip(rasqal_world* world)
{
  static const unsigned char request[] =
    "PREFIX xsd: <http://www.w3.org/2001/XMLSchema#> "
    "PREFIX ex: <http://example.org/> SELECT * WHERE { ?s ?p ?o "
    "FILTER(ex:f(DISTINCT ?o)) FILTER(ex:f (DISTINCT ?o, 1)) "
    "FILTER(xsd:integer(DISTINCT ?o)) FILTER(xsd:integer (DISTINCT ?o)) }";
  static const char expected[] =
    "PREFIX xsd: <http://www.w3.org/2001/XMLSchema#>\n"
    "PREFIX ex: <http://example.org/>\n"
    "SELECT *\n"
    "WHERE {\n"
    "  {\n"
    "    ?s ?p ?o .\n"
    "  }\n"
    "  FILTER( ex:f( DISTINCT ?o ) )\n"
    "  FILTER( ex:f( DISTINCT ?o, 1 ) )\n"
    "  FILTER( xsd:integer( DISTINCT ?o ) )\n"
    "  FILTER( xsd:integer( DISTINCT ?o ) )\n"
    "}\n";

  return test_query_round_trip(world, "sparql", request, expected, NULL);
}


/* Check IRIs in a whole query, which unlike a SERVICE body has PREFIXes */
static int
test_iri_round_trips(rasqal_world* world)
{
  static const unsigned char constructors[] =
    "BASE <http://example.org/base/> SELECT (IRI(\"a\") AS ?u) WHERE { "
    "?s ?p ?o } GROUP BY IRI(\"g\") HAVING IRI(\"h a%20b<>{}|^\") "
    "ORDER BY IRI(\"j\")";
  static const char expected_constructors[] =
    "SELECT ( <http://example.org/base/a> AS ?u )\n"
    "WHERE {\n"
    "  ?s ?p ?o .\n"
    "}\n"
    "GROUP BY ( <http://example.org/base/g> )\n"
    "HAVING ( <http://example.org/base/h%20a%20b%3C%3E%7B%7D%7C%5E> )\n"
    "ORDER BY ( <http://example.org/base/j> )\n";
  /* Only names that SPARQL allows after a prefix can be abbreviated */
  static const unsigned char names[] =
    "PREFIX ex: <http://example.org/> PREFIX : <http://example.org/ns#> "
    "SELECT * WHERE { <http://example.org/s.> <http://example.org/a.b> "
    "<http://example.org/1a>, <http://example.org/>, <http://example.org/a-1>, "
    "<http://example.org/-a>, <http://example.org/a/b>, "
    "<http://example.org/a%20b>, <http://example.org/\\u00E9\\u00B7>, "
    "<http://example.org/ns#c>, <http://example.org/ns#c.>, "
    "\"1\"^^<http://example.org/dt.> "
    "GRAPH <http://example.org/g.> { ?s ?p ?o } "
    "FILTER(<http://example.org/f.>(?o) && <http://example.org/f>(?o)) }";
  static const char expected_names[] =
    "PREFIX ex: <http://example.org/>\n"
    "PREFIX : <http://example.org/ns#>\n"
    "SELECT *\n"
    "WHERE {\n"
    "  {\n"
    "    <http://example.org/s.> ex:a.b <http://example.org/1a> .\n"
    "    <http://example.org/s.> ex:a.b <http://example.org/> .\n"
    "    <http://example.org/s.> ex:a.b ex:a-1 .\n"
    "    <http://example.org/s.> ex:a.b <http://example.org/-a> .\n"
    "    <http://example.org/s.> ex:a.b <http://example.org/a/b> .\n"
    "    <http://example.org/s.> ex:a.b <http://example.org/a%20b> .\n"
    "    <http://example.org/s.> ex:a.b ex:\xC3\xA9\xC2\xB7 .\n"
    "    <http://example.org/s.> ex:a.b :c .\n"
    "    <http://example.org/s.> ex:a.b <http://example.org/ns#c.> .\n"
    "    <http://example.org/s.> ex:a.b \"1\"^^<http://example.org/dt.> .\n"
    "  }\n\n"
    "  GRAPH <http://example.org/g.> {\n"
    "    ?s ?p ?o .\n"
    "  }\n"
    "  FILTER( ( <http://example.org/f.>( ?o ) && ex:f( ?o ) ) )\n"
    "}\n";
  static const unsigned char request[] =
    "PREFIX xsd: <http://www.w3.org/2001/XMLSchema#> SELECT * WHERE { "
    "?s <http://www.w3.org/XML/1998/namespacelang> ?o "
    "FILTER(xsd:integer(?o) = 1 && <http://example.org/fn>(?o)) }";
  static const char expected[] =
    "PREFIX xsd: <http://www.w3.org/2001/XMLSchema#>\n"
    "SELECT *\n"
    "WHERE {\n"
    "  {\n"
    "    ?s <http://www.w3.org/XML/1998/namespacelang> ?o .\n"
    "  }\n"
    "  FILTER( ( ( xsd:integer( ?o ) = 1 ) && "
    "<http://example.org/fn>( ?o ) ) )\n"
    "}\n";

  return test_query_round_trip(world, "sparql", request, expected, NULL) ||
         test_query_round_trip(world, "sparql", names, expected_names, NULL) ||
         test_query_round_trip(world, "sparql", constructors,
                               expected_constructors, NULL);
}


/* Append each warning about variable use to a string */
static void
collect_variable_warnings(void* user_data, raptor_log_message* message)
{
  char* text = (char*)user_data;
  size_t len = strlen(text);
  char name[16];
  const char* type;

  if(message->level != RAPTOR_LOG_LEVEL_WARN ||
     sscanf(message->text, "Variable %15s", name) != 1)
    return;
  if(strstr(message->text, "was bound but is unused"))
    type = "unused";
  else if(strstr(message->text, "is never bound"))
    type = "unbound";
  else if(strstr(message->text, "was selected but is unused"))
    type = "strict";
  else
    type = "other";
  snprintf(text + len, 256 - len, "%s:%s ", name, type);
}


static int
check_variable_use_warnings(rasqal_world* world, const char* language,
                            const char* text, const char* expected)
{
  rasqal_query* query = rasqal_new_query(world, language, NULL);
  unsigned char full_text[256];
  char warnings[256] = "";
  int rc;

  if(!query)
    return 1;
  snprintf((char*)full_text, sizeof(full_text),
           "PREFIX : <http://example.org/> %s", text);
  rasqal_world_set_log_handler(world, warnings, collect_variable_warnings);
  rc = rasqal_query_prepare(query, full_text, NULL);
  rasqal_world_set_log_handler(world, NULL, NULL);
  rasqal_free_query(query);
  if(rc || strcmp(warnings, expected)) {
    fprintf(stderr, "Query %s returned %d with warnings '%s', expected '%s'\n",
            text, rc, warnings, expected);
    return 1;
  }
  return 0;
}


static int
test_variable_use_warnings(rasqal_world* world)
{
  static const struct {
    const char* query;
    const char* warnings;
  } tests[] = {
    /* Used by the results */
    { "CONSTRUCT { ?s ?p ?o } WHERE { ?s ?p ?o }", "" },
    { "CONSTRUCT { ?s :n ?t } WHERE { ?s :p ?o BIND(STR(?o) AS ?t) }", "" },
    { "DESCRIBE ?s WHERE { ?s :p :o }", "" },
    { "DESCRIBE * WHERE { ?s :p ?o }", "" },
    { "ASK { ?s :p ?o }", "" },
    { "SELECT * { ?s :p ?o }", "" },
    { "SELECT (1 AS ?x) (?x + 1 AS ?y) {}", "" },
    { "SELECT (STR(?s) AS ?x) { ?s :p :o }", "" },
    { "SELECT (EXISTS { ?s :p :o } AS ?x) { ?s :q :o }", "" },
    { "SELECT ?w (SUM(?z) AS ?x) { ?w :p ?z } GROUP BY ?w", "" },
    { "SELECT (GROUP_CONCAT(?z; SEPARATOR=\",\") AS ?x) { ?z :p :o }", "" },
    { "SELECT (COUNT(*) AS ?x) { ?s :p ?o }", "" },
    { "SELECT ?w { ?w :p ?o } GROUP BY ?w HAVING (COUNT(*) > 1)", "" },
    { "SELECT ?l { ?w :p :o } GROUP BY (STR(?w) AS ?l)", "" },
    { "SELECT ?w { ?w :p ?o } ORDER BY ?o", "" },
    /* Used to join or test */
    { "SELECT ?n { ?s :p :o . ?s :name ?n }", "" },
    { "SELECT ?n { ?n :p ?s , ?t . ?t ?s :o }", "" },
    { "SELECT ?n { ?n :p ?s . ?s :q ?s }", "" },
    { "SELECT ?n { ?s :p :o OPTIONAL { ?s :name ?n } }", "" },
    { "SELECT ?n { ?s :name ?n MINUS { ?s :p :o } }", "" },
    { "SELECT ?n { ?s :name ?n FILTER NOT EXISTS { ?s :p :o } }", "" },
    { "SELECT ?n { GRAPH ?g { ?g :name ?n } }", "" },
    { "SELECT ?n { VALUES ?s { :a } ?s :name ?n }", "" },
    { "SELECT ?n { ?s :name ?n } VALUES ?s { :a }", "" },
    { "SELECT ?n { ?s :name ?n { SELECT ?s { ?s :p :o } } }", "" },
    { "SELECT ?n { ?s :name ?n { SELECT * { ?s :p :o } } }", "" },
    { "SELECT ?n { [] :name ?n }", "" },
    /* Not used */
    { "SELECT ?w { ?z :q ?w ; :p ?u ; :key ?k } "
      "GROUP BY ?w ?k HAVING (COUNT(?z) = 1)", "u:unused " },
    { "SELECT ?s { ?s :p ?u }", "u:unused " },
    { "SELECT ?s { ?s :p :o BIND(1 AS ?u) }", "u:unused " },
    { "SELECT ?s { GRAPH ?u { ?s :p :o } }", "u:unused " },
    { "SELECT ?s { ?s :p :o VALUES ?u { 1 } }", "u:unused " },
    { "SELECT (STR(?s) AS ?x) { ?s :p ?u }", "u:unused " },
    { "SELECT (COUNT(?s) AS ?x) { ?s :p ?u }", "u:unused " },
    { "CONSTRUCT { ?s :n :o } WHERE { ?s :p ?u }", "u:unused " },
    { "DESCRIBE ?s WHERE { ?s :p ?u }", "u:unused " },
    { "SELECT ?s { ?s :p :o { SELECT ?u { ?u :q ?v . ?v :r :o } } }",
      "u:unused " },
    /* The sub-SELECT has its own ?u */
    { "SELECT ?s { ?s :p ?u { SELECT ?s { ?s :q ?u . ?u :r :o } } }",
      "u:unused " },
    /* Not bound */
    { "SELECT ?n { :s :p :o }", "n:unbound " },
    { "SELECT ?n (1 AS ?x) {}", "n:unbound " },
    { "SELECT ?n (COUNT(?s) AS ?x) { ?s :p :o } GROUP BY ?n", "n:unbound " },
    { "SELECT (?n AS ?x) {}", "n:unbound " },
    { "SELECT ?n (STR(?n) AS ?x) {}", "n:unbound " },
    { "SELECT (EXISTS { ?n :p :o } AS ?x) {}", "" },
    { "CONSTRUCT { ?s :n ?n } WHERE { ?s :p :o }", "n:unbound " },
    { "CONSTRUCT { ?s :n [] } WHERE { ?s :p :o }", "" },
    { "DESCRIBE ?n WHERE { :s :p :o }", "n:unbound " },
    /* MINUS and EXISTS give no bindings to the pattern outside */
    { "SELECT ?n { VALUES ?x { 1 } MINUS { VALUES (?n ?x) { (2 2) } } }",
      "n:unbound " },
    { "SELECT ?n { ?s :p :o FILTER EXISTS { ?s :q ?n } }", "n:unbound " },
    { "SELECT ?s { ?s :p :o MINUS { ?s :q ?u } }", "" },
    /* The alternatives of a UNION do not join with each other */
    { "SELECT ?x { { ?x :p ?u } UNION { ?x :q ?u } }", "u:unused " },
    { "SELECT ?x { { ?x :p ?n } UNION { ?x :q ?n } ?n :r :o }", "" },
    { "SELECT ?x { ?n :r :o { ?x :p ?n } UNION { ?x :q :o } }", "" },
    { "SELECT ?x { { ?x :p ?n } UNION { ?x :q ?n . ?n :r :o } }", "" },
    { "SELECT ?x { { { ?x :p ?u } UNION { ?x :q ?u } } UNION "
      "{ ?x :r ?u } }", "u:unused " },
    { "SELECT ?x ?n { { ?x :p ?n } UNION { ?x :q :o } }", "" },
    /* Each sub-SELECT is checked by itself */
    { "SELECT ?s { { SELECT ?s { ?s :p :o BIND(1 AS ?u) } } }", "u:unused " },
    { "SELECT ?s { ?s :p :o { SELECT ?n {} } }", "n:unbound " },
    { "SELECT ?s { { SELECT ?s (?n AS ?s2) { ?s :p :o } } ?s2 :q :o }",
      "n:unbound " },
    { "SELECT ?s { { SELECT DISTINCT ?s ?n { ?s :p ?n } } }", "" },
    { "SELECT ?s { { SELECT REDUCED ?s ?n { ?s :p ?n } } }", "" },
    { "SELECT ?s { { SELECT ?s (1 AS ?u) { ?s :p :o } } }", "u:unused " },
    { "SELECT ?s { ?s :p ?x { SELECT (?y AS ?x) { :s :p ?y } } }", "" },
    { "SELECT ?s { { SELECT * { ?s :p ?n . ?n :q :o } } }", "" },
    { "SELECT ?s { { SELECT * { ?s :p ?u } } }", "u:unused " },
    { "SELECT ?s { { SELECT ?s { ?s :p ?n } ORDER BY ?n } }", "" },
    { "SELECT ?s { { SELECT ?s { ?s :p :o } VALUES ?u { 1 } } }",
      "u:unused " },
    { "SELECT * { { SELECT ?s { ?s :p ?u } } }", "u:unused " },
    { "ASK { { SELECT ?s { ?s :p ?u } } }", "u:unused " },
    /* COUNT(*) uses only the variables of its own SELECT */
    { "SELECT ?s { ?s :p ?u { SELECT * {} HAVING (COUNT(*) > 0) } }",
      "u:unused " },
    { "SELECT ?x { { SELECT (COUNT(*) AS ?x) { ?s :p ?n } } }", "" },
    { "SELECT ?x { { SELECT * { ?x :p ?n } HAVING (COUNT(DISTINCT *) > 1) } }",
      "" },
    /* A sub-SELECT in EXISTS can use variables from outside it */
    { "SELECT ?s { ?s :p ?n FILTER EXISTS { "
      "{ SELECT (?n AS ?x) {} } FILTER(?x = 1) } }", "" },
    { "SELECT ?s { ?s :p ?n FILTER EXISTS { { SELECT ?x { ?x :q ?n } } } }",
      "" },
    { "SELECT ?s { ?s :p ?n FILTER EXISTS { "
      "{ SELECT ?x { { SELECT (?n AS ?x) {} } } } } }", "" },
    { "SELECT ?s { ?s :p ?n FILTER EXISTS { { SELECT ?n {} } } }", "" },
    { "SELECT ?s { ?s :p :o FILTER EXISTS { { SELECT (?n AS ?x) {} } } }",
      "n:unbound " },
    { "SELECT ?s { ?s :p ?u MINUS { { SELECT (?u AS ?s) {} } } }",
      "u:unbound u:unused " },
    /* The variable can also be bound inside the outer EXISTS, or in MINUS */
    { "SELECT ?s { ?s :p :o FILTER EXISTS { BIND(1 AS ?n) FILTER EXISTS { "
      "{ SELECT (?n AS ?x) {} } } } }", "" },
    { "SELECT ?s { ?s :p :o FILTER EXISTS { FILTER NOT EXISTS { "
      "{ SELECT (?n AS ?x) {} } } ?s :q ?n } }", "" },
    { "SELECT ?s { ?s :p :o MINUS { ?s :q ?n FILTER EXISTS { "
      "{ SELECT (?n AS ?x) {} } } } }", "" },
    { "SELECT ?s { ?s :p :o FILTER EXISTS { ?s :q :o FILTER EXISTS { "
      "{ SELECT (?n AS ?x) {} } } } }", "n:unbound " },
    { "SELECT ?s ?n { ?s :p :o MINUS { ?s :q ?n FILTER EXISTS { "
      "{ SELECT (?n AS ?x) {} } } } }", "n:unbound " },
    /* A sub-SELECT cannot leave out an alias that it uses */
    { "SELECT ?b { { SELECT (1 AS ?a) (?a + 1 AS ?b) {} } }", "" },
    { "SELECT ?b { { SELECT * { { SELECT (1 AS ?a) (?a + 1 AS ?b) {} } } } }",
      "" },
    { "SELECT ?s { { SELECT ?s (COUNT(?o) AS ?n) { ?s :p ?o } GROUP BY ?s "
      "ORDER BY DESC(?n) LIMIT 1 } }", "" },
    { "SELECT ?s { { SELECT ?s ?u { ?s :p ?u } ORDER BY ?u } }", "u:unused " },
    /* An unbound column of a sub-SELECT is reported once and is not a join */
    { "SELECT ?n { { SELECT ?n {} } }", "n:unbound " },
    { "SELECT ?n { { SELECT * { { SELECT ?n {} } } } }", "n:unbound " },
    { "SELECT ?s { { SELECT ?u {} } VALUES (?s ?u) { (1 2) } }",
      "u:unbound u:unused " },
    { "DESCRIBE ?n", "n:unbound " },
    { "DESCRIBE :s", "" },
    { NULL, NULL }
  };
  static const struct {
    const char* query;
    int level;
    const char* warnings;
  } level_tests[] = {
    /* The strict style level has another warning for the outer SELECT */
    { "SELECT ?n {}", RASQAL_WARNING_LEVEL_MAX, "n:unbound n:strict " },
    { "SELECT ?s { ?s :p :o { SELECT ?n {} } }", RASQAL_WARNING_LEVEL_MAX,
      "n:unbound " },
    { "CONSTRUCT { ?n :p :o } WHERE {}", RASQAL_WARNING_LEVEL_MAX,
      "n:unbound " },
    { "DESCRIBE ?n", RASQAL_WARNING_LEVEL_MAX, "n:unbound " },
    { NULL, 0, NULL }
  }, update_tests[] = {
    { "INSERT { ?s :p ?n } WHERE { ?s :q :o }",
      RASQAL_WARNING_LEVEL_DEFAULT, "n:unbound " },
    { "DELETE { ?s :p ?n } WHERE { ?s :q :o }",
      RASQAL_WARNING_LEVEL_DEFAULT, "n:unbound " },
    { "INSERT { GRAPH ?n { ?s :p :o } } WHERE { ?s :q :o }",
      RASQAL_WARNING_LEVEL_DEFAULT, "n:unbound " },
    { "INSERT { :s :p :o } WHERE { ?s :q :o } ; "
      "INSERT { ?s :p :o } WHERE { :s :q :o }",
      RASQAL_WARNING_LEVEL_DEFAULT, "s:unbound " },
    { "INSERT { GRAPH ?g { ?s :p [] } } WHERE { GRAPH ?g { ?s :q :o } }",
      RASQAL_WARNING_LEVEL_MAX, "" },
    { "DELETE { ?s :p ?o } INSERT { ?s :q ?o } WHERE { ?s :p ?o }",
      RASQAL_WARNING_LEVEL_MAX, "" },
    { "DELETE WHERE { ?s :p ?o }", RASQAL_WARNING_LEVEL_MAX, "" },
    { "INSERT DATA { :s :p :o }", RASQAL_WARNING_LEVEL_MAX, "" },
    { "INSERT { ?n :p :o }", RASQAL_WARNING_LEVEL_DEFAULT, "n:unbound " },
    { "WITH :g DELETE { ?s :p ?o }", RASQAL_WARNING_LEVEL_MAX, "" },
    { "DELETE DATA { :s :p :o }", RASQAL_WARNING_LEVEL_MAX, "" },
    { "CLEAR GRAPH :g", RASQAL_WARNING_LEVEL_MAX, "" },
    { "DELETE FROM :g WHERE { ?u :p :o }", RASQAL_WARNING_LEVEL_DEFAULT, "" },
    { "DELETE FROM :g WHERE { ?u :p :o }", RASQAL_WARNING_LEVEL_MAX,
      "u:unused " },
    { "DELETE FROM :g WHERE { :s :p :o } ; INSERT { ?n :p :o } WHERE {}",
      RASQAL_WARNING_LEVEL_DEFAULT, "n:unbound " },
    { "INSERT { ?s :p :o } WHERE { ?s :q ?u }",
      RASQAL_WARNING_LEVEL_DEFAULT, "" },
    { "INSERT { ?s :p :o } WHERE { ?s :q ?u }",
      RASQAL_WARNING_LEVEL_MAX, "u:unused " },
    { NULL, 0, NULL }
  };
  int failures = 0;
  int i;

  for(i = 0; tests[i].query; i++)
    failures += check_variable_use_warnings(world, "sparql", tests[i].query,
                                            tests[i].warnings);

  for(i = 0; level_tests[i].query; i++) {
    rasqal_world_set_warning_level(world,
      RASQAL_GOOD_CAST(unsigned int, level_tests[i].level));
    failures += check_variable_use_warnings(world, "sparql",
                                            level_tests[i].query,
                                            level_tests[i].warnings);
  }

  for(i = 0; update_tests[i].query; i++) {
    rasqal_world_set_warning_level(world,
      RASQAL_GOOD_CAST(unsigned int, update_tests[i].level));
    failures += check_variable_use_warnings(world, "sparql11-update",
                                            update_tests[i].query,
                                            update_tests[i].warnings);
  }
  rasqal_world_set_warning_level(world, RASQAL_WARNING_LEVEL_DEFAULT);

  return failures;
}


static void
ignore_log_message(void* user_data, raptor_log_message* message)
{
}


/* Read all the rows, checking ?m = 1, 2 in order. */
static int
check_reexecuted_rows(rasqal_query_results* results)
{
  static const char* const expected[] = { "1", "2" };
  int i;

  for(i = 0; i < 2; i++) {
    rasqal_literal* value;
    if(rasqal_query_results_finished(results))
      return 1;
    value = rasqal_query_results_get_binding_value(results, 0);
    if(!value || !rasqal_literal_as_string(value) ||
       strcmp((const char*)rasqal_literal_as_string(value), expected[i]))
      return 1;
    rasqal_query_results_next(results);
  }
  return !rasqal_query_results_finished(results) ||
         rasqal_query_results_get_count(results) != 2;
}


/* Execute a query while its dataset is missing.  GRAPH inside EXISTS then
 * has no input, so the evaluator fails on the first outer solution.
 * Streaming results fail when read and are returned in *failed_p.  Stored
 * results fail in the execute call. */
static int
execute_without_dataset(rasqal_query* query, int store,
                        rasqal_query_results** failed_p)
{
  raptor_sequence* data_graphs = query->data_graphs;
  rasqal_query_results* results;
  int rc;

  query->data_graphs = NULL;
  results = rasqal_query_execute(query);
  if(store)
    rc = results != NULL;
  else
    rc = !results || !rasqal_query_results_finished(results) ||
         rasqal_query_results_get_count(results) != -1;
  query->data_graphs = data_graphs;
  *failed_p = results;
  return rc || !query->failed;
}


/* A failure inside EXISTS must end only the execution it happened in. */
static int
test_execute_after_failure(rasqal_world* world, int negate, int store)
{
  static const unsigned char data[] = "# no triples\n";
  const char* text = negate ?
    "SELECT ?m { VALUES ?m { 1 2 } "
    "FILTER NOT EXISTS { GRAPH ?g { ?s ?p ?o } } }" :
    "SELECT ?m { VALUES ?m { 1 2 } "
    "FILTER EXISTS { GRAPH ?g {} } }";
  raptor_world* raptor = rasqal_world_get_raptor(world);
  rasqal_query* query = rasqal_new_query(world, "sparql", NULL);
  rasqal_query_results* failed_results = NULL;
  rasqal_query_results* results = NULL;
  raptor_iostream* iostr = NULL;
  raptor_uri* uri = NULL;
  rasqal_data_graph* graph;
  int rc = 1;

  if(!query)
    return 1;
  if(rasqal_query_prepare(query, (const unsigned char*)text, NULL))
    goto tidy;
  uri = raptor_new_uri(raptor, (const unsigned char*)"urn:graph");
  /* Every read of the dataset gives one empty named graph. */
  iostr = raptor_new_iostream_from_string(raptor, (void*)data,
                                          sizeof(data) - 1);
  if(!uri || !iostr)
    goto tidy;
  graph = rasqal_new_data_graph_from_iostream(world, iostr, uri, uri,
                                              RASQAL_DATA_GRAPH_NAMED, NULL,
                                              "turtle", NULL);
  if(!graph || rasqal_query_add_data_graph(query, graph) ||
     rasqal_query_set_store_results(query, store))
    goto tidy;

  if(execute_without_dataset(query, store, &failed_results)) {
    fprintf(stderr, "Missing dataset did not fail the first execution\n");
    goto tidy;
  }
  /* The query is still prepared. */
  if(rasqal_query_prepare(query, (const unsigned char*)text, NULL))
    goto tidy;

  results = rasqal_query_execute(query);
  if(!results || check_reexecuted_rows(results) || query->failed) {
    fprintf(stderr, "Execution after a failure did not return its rows\n");
    goto tidy;
  }

  if(!store) {
    /* Success elsewhere must not turn an error into normal exhaustion. */
    rc = !rasqal_query_results_next(failed_results) ||
         rasqal_query_results_get_count(failed_results) != -1;
    goto tidy;
  }

  /* A later failure leaves complete stored results available. */
  if(execute_without_dataset(query, store, &failed_results) ||
     rasqal_query_results_rewind(results) || check_reexecuted_rows(results)) {
    fprintf(stderr, "Failed execution affected earlier stored results\n");
    goto tidy;
  }
  rc = 0;

  tidy:
  if(rc)
    fprintf(stderr, "Execution after failure: %s, store %d\n", text, store);
  if(failed_results)
    rasqal_free_query_results(failed_results);
  if(results)
    rasqal_free_query_results(results);
  rasqal_free_query(query);
  if(iostr)
    raptor_free_iostream(iostr);
  if(uri)
    raptor_free_uri(uri);
  return rc;
}


/* Unlike an execution failure, a prepare failure is permanent. */
static int
test_execute_after_prepare_failure(rasqal_world* world)
{
  static const char* const texts[] = {
    /* syntax error */
    "SELECT ?m WHERE { VALUES ?m { 1 2 }",
    /* undeclared prefix */
    "SELECT ?m WHERE { ?m a undeclared:type }",
    /* complete query followed by an error: it has a result type and
     * rows, so only the prepare failure stops it from executing */
    "SELECT ?m WHERE { VALUES ?m { 1 2 } } junk"
  };
  static const int texts_count = (int)(sizeof(texts) / sizeof(texts[0]));
  static const unsigned char valid[] = "SELECT ?m WHERE { VALUES ?m { 1 2 } }";
  int i, j;
  int rc = 0;

  rasqal_world_set_log_handler(world, NULL, ignore_log_message);
  for(i = 0; !rc && i < texts_count; i++) {
    rasqal_query* query = rasqal_new_query(world, "sparql", NULL);
    if(!query) {
      rc = 1;
      break;
    }
    rc = !rasqal_query_prepare(query, (const unsigned char*)texts[i], NULL);
    /* Neither executing nor preparing again may clear the error. */
    for(j = 0; !rc && j < 2; j++) {
      rasqal_query_results* results = rasqal_query_execute(query);
      if(results) {
        rasqal_free_query_results(results);
        rc = 1;
      }
      if(!rasqal_query_prepare(query, valid, NULL))
        rc = 1;
    }
    rasqal_free_query(query);
  }
  rasqal_world_set_log_handler(world, NULL, NULL);
  return rc;
}


typedef struct {
  /* Text expected in a warning or NULL if there should be none */
  const char* expected;
  int count;
  int matched;
} file_iri_warnings;


static void
count_file_iri_warnings(void* user_data, raptor_log_message* message)
{
  file_iri_warnings* warnings = (file_iri_warnings*)user_data;

  if(message->level == RAPTOR_LOG_LEVEL_WARN &&
     strstr(message->text, "contains local file IRI")) {
    warnings->count++;
    if(warnings->expected && !strcmp(message->text, warnings->expected))
      warnings->matched++;
  }
}


/* Prepare a query that is a single SERVICE and return the text to send */
static char*
service_text_with_warnings(rasqal_world* world, const char* request,
                           raptor_uri* document_uri,
                           file_iri_warnings* warnings)
{
  rasqal_query* query = rasqal_new_query(world, "sparql", NULL);
  rasqal_algebra_node* node = NULL;
  char* text = NULL;

  if(!query)
    return NULL;
  rasqal_world_set_log_handler(world, warnings, count_file_iri_warnings);
  if(!rasqal_query_prepare(query, (const unsigned char*)request, document_uri))
    node = rasqal_algebra_query_to_algebra(query);
  rasqal_world_set_log_handler(world, NULL, NULL);

  if(node && node->op == RASQAL_ALGEBRA_OPERATOR_SERVICE &&
     node->query_string) {
    size_t len = strlen((const char*)node->query_string);
    text = (char*)rasqal_alloc_memory(len + 1);
    if(text)
      memcpy(text, node->query_string, len + 1);
  }
  if(node)
    rasqal_free_algebra_node(node);
  rasqal_free_query(query);
  return text;
}


/* Count the warnings when a query is executed twice, without network use */
static int
count_warnings_executing_twice(rasqal_world* world, const char* request,
                               raptor_uri* document_uri,
                               file_iri_warnings* warnings)
{
  rasqal_query* query = rasqal_new_query(world, "sparql", NULL);
  int rc = 1;
  int i;

  if(!query)
    return 1;
  rasqal_world_set_log_handler(world, warnings, count_file_iri_warnings);
  if(rasqal_query_set_feature(query, RASQAL_FEATURE_NO_NET, 1) ||
     rasqal_query_prepare(query, (const unsigned char*)request, document_uri))
    goto tidy;
  for(i = 0; i < 2; i++) {
    rasqal_query_results* results = rasqal_query_execute(query);
    if(!results)
      goto tidy;
    while(!rasqal_query_results_finished(results))
      rasqal_query_results_next(results);
    rasqal_free_query_results(results);
  }
  rc = 0;

  tidy:
  rasqal_world_set_log_handler(world, NULL, NULL);
  rasqal_free_query(query);
  return rc;
}


static int
test_service_file_iri_warnings(rasqal_world* world)
{
#define TEST_ENDPOINT "http://localhost:1/sparql"
#define TEST_SERVICE "SERVICE SILENT <" TEST_ENDPOINT "> "
#define TEST_WARNING(iri) "SERVICE <" TEST_ENDPOINT "> query contains local " \
    "file IRI <" iri ">; add a BASE to the query or use absolute IRIs"
#define TEST_ALL_POSITIONS "SELECT * WHERE { " TEST_SERVICE "{ " \
    "<s> <p> \"x\"^^<dt> FILTER(<fn>(1)) } }"
  static const struct {
    const char* request;
    const char* expected;
  } cases[] = {
    /* Relative IRIs with no BASE, each position alone and then together */
    { "SELECT * WHERE { " TEST_SERVICE "{ <s> ?p ?o } }",
      TEST_WARNING("file:///local/s") },
    { "SELECT * WHERE { " TEST_SERVICE "{ ?s <p> ?o } }",
      TEST_WARNING("file:///local/p") },
    { "SELECT * WHERE { " TEST_SERVICE "{ ?s ?p \"x\"^^<dt> } }",
      TEST_WARNING("file:///local/dt") },
    { "SELECT * WHERE { " TEST_SERVICE "{ ?s ?p ?o FILTER(<fn>(?o)) } }",
      TEST_WARNING("file:///local/fn") },
    { TEST_ALL_POSITIONS, TEST_WARNING("file:///local/s") },
    /* Written in full, whatever the BASE and the case of the scheme */
    { "BASE <http://example.org/> SELECT * WHERE { " TEST_SERVICE
      "{ ?s <p> <file:///etc/x> } }", TEST_WARNING("file:///etc/x") },
    { "SELECT * WHERE { " TEST_SERVICE "{ ?s ?p <FILE:///etc/x> } }",
      TEST_WARNING("FILE:///etc/x") },
    /* No local file IRI in the text that is sent */
    { "BASE <http://example.org/> " TEST_ALL_POSITIONS, NULL },
    { "PREFIX ex: <http://example.org/> SELECT * WHERE { " TEST_SERVICE
      "{ ex:s <http://example.org/file:p> \"file:///x\"^^ex:dt } }", NULL },
    { "SELECT * WHERE { " TEST_SERVICE "{ ?s <filesystem:/x> <files:/x> } }",
      NULL }
  };
  static const struct {
    const char* request;
    int count;
  } executed[] = {
    { TEST_ALL_POSITIONS, 1 },
    { "SELECT * WHERE { VALUES ?ep { <" TEST_ENDPOINT "> } "
      "SERVICE SILENT ?ep { ?s <p> ?o } }", 1 },
    { "SELECT * WHERE { VALUES ?s { 1 2 } FILTER NOT EXISTS { "
      TEST_SERVICE "{ <s> <p> <o> } } }", 1 },
    { "SELECT * WHERE { VALUES ?s { 1 2 } OPTIONAL { " TEST_SERVICE
      "{ <s> <p> <o> } } { SELECT ?p WHERE { " TEST_SERVICE
      "{ <s> ?p <o> } } } }", 2 },
    { "SELECT * WHERE { <s> ?p <file:///local/o> " TEST_SERVICE
      "{ ?s ?p <http://example.org/o> } }", 0 }
  };
  raptor_uri* document_uri;
  size_t i;
  int rc = 1;

  document_uri = raptor_new_uri(rasqal_world_get_raptor(world),
                                (const unsigned char*)"file:///local/q.rq");
  if(!document_uri)
    return 1;

  for(i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
    file_iri_warnings shown = { NULL, 0, 0 };
    file_iri_warnings hidden = { NULL, 0, 0 };
    char* text;
    char* quiet_text;
    int failed;

    shown.expected = cases[i].expected;
    text = service_text_with_warnings(world, cases[i].request, document_uri,
                                      &shown);
    rasqal_world_set_warning_level(world, 0);
    quiet_text = service_text_with_warnings(world, cases[i].request,
                                            document_uri, &hidden);
    rasqal_world_set_warning_level(world, RASQAL_WARNING_LEVEL_DEFAULT);

    failed = !text || !quiet_text || strcmp(text, quiet_text) ||
             hidden.count || shown.count != (cases[i].expected ? 1 : 0) ||
             shown.matched != shown.count;
    if(text)
      rasqal_free_memory(text);
    if(quiet_text)
      rasqal_free_memory(quiet_text);
    if(failed) {
      fprintf(stderr, "%d warnings, %d suppressed, for %s\n", shown.count,
              hidden.count, cases[i].request);
      goto tidy;
    }
  }

  for(i = 0; i < sizeof(executed) / sizeof(executed[0]); i++) {
    file_iri_warnings warnings = { NULL, 0, 0 };

    if(count_warnings_executing_twice(world, executed[i].request, document_uri,
                                      &warnings) ||
       warnings.count != executed[i].count) {
      fprintf(stderr, "%d warnings executing twice %s\n", warnings.count,
              executed[i].request);
      goto tidy;
    }
  }
  rc = 0;

  tidy:
  raptor_free_uri(document_uri);
  return rc;
#undef TEST_ENDPOINT
#undef TEST_SERVICE
#undef TEST_WARNING
#undef TEST_ALL_POSITIONS
}


int
main(int argc, char **argv) {
  static const unsigned char modify[] =
    "PREFIX : <http://example.org/> "
    "DELETE { ?s :p ?o } INSERT { ?o :p ?s } WHERE { ?s :p ?o }; "
    "WITH :target DELETE { GRAPH :explicit { ?s :p ?o } } "
    "USING :a USING NAMED :b "
    "WHERE { ?s :p ?o }; "
    "INSERT { ?s :p ?o } USING :c WHERE { ?s :p ?o }";
  static const unsigned char graph_operations[] =
    "CLEAR DEFAULT; CLEAR NAMED; CLEAR ALL; CLEAR GRAPH <http://example.org/>; "
    "CLEAR SILENT DEFAULT; CLEAR SILENT NAMED; CLEAR SILENT ALL; "
    "CLEAR SILENT GRAPH <http://example.org/>; "
    "DROP DEFAULT; DROP NAMED; DROP ALL; DROP GRAPH <http://example.org/>; "
    "DROP SILENT DEFAULT; DROP SILENT NAMED; DROP SILENT ALL; "
    "DROP SILENT GRAPH <http://example.org/>";
  static const unsigned char booleans[] =
    "PREFIX xsd: <http://www.w3.org/2001/XMLSchema#> "
    "SELECT * WHERE { ?s ?p \"0\"^^xsd:boolean . ?s ?p \"1\"^^xsd:boolean . "
    "?s ?p false . ?s ?p true }";
  const char *program = rasqal_basename(argv[0]);
  rasqal_query *query = NULL;
  rasqal_query_results *results = NULL;
  raptor_uri *base_uri = NULL;
  unsigned char *data_string;
  unsigned char *uri_string;
  const char *query_language_name = QUERY_LANGUAGE;
  const char *query_format = QUERY_FORMAT;
  unsigned char *query_string;
  int count;
  rasqal_world *world;
  const char *data_file;
  size_t qs_len;
  int rc = 0;
  
  world=rasqal_new_world();
  if(!world || rasqal_world_open(world)) {
    fprintf(stderr, "%s: rasqal_world init failed\n", program);
    return(1);
  }

  if(test_variable_use_warnings(world)) {
    fprintf(stderr, "%s: Variable use warnings test failed\n", program);
    rc = 1;
    goto tidy;
  }

  if(test_query_round_trip(world, "sparql", booleans, NULL, check_boolean_terms)) {
    fprintf(stderr, "%s: Boolean round trip failed\n", program);
    rc = 1;
    goto tidy;
  }

  if(test_query_round_trip(world, "sparql11-update", modify, NULL, check_modify)) {
    fprintf(stderr, "%s: SPARQL Update Modify test failed\n", program);
    rc = 1;
    goto tidy;
  }

  if(test_query_round_trip(world, "sparql11-update", graph_operations,
                           NULL, check_graph_operations)) {
    fprintf(stderr, "%s: SPARQL Update CLEAR and DROP test failed\n", program);
    rc = 1;
    goto tidy;
  }

  if(test_update_graph_references(world) + test_delete_where_templates(world) +
     test_delete_where_errors(world)) {
    fprintf(stderr, "%s: SPARQL Update regression tests failed\n", program);
    rc = 1;
    goto tidy;
  }

  if(test_undeclared_prefixes(world)) {
    fprintf(stderr, "%s: undeclared prefix test failed\n", program);
    rc = 1;
    goto tidy;
  }

  if(test_update_language_check(world)) {
    fprintf(stderr, "%s: SPARQL Update language check test failed\n", program);
    rc = 1;
    goto tidy;
  }

  if(test_query_language_check(world)) {
    fprintf(stderr, "%s: Query language check test failed\n", program);
    rc = 1;
    goto tidy;
  }

  if(test_prefix_and_as_layout(world)) {
    fprintf(stderr, "%s: PREFIX and AS layout test failed\n", program);
    rc = 1;
    goto tidy;
  }

  if(test_folded_constants(world)) {
    fprintf(stderr, "%s: Folded constants test failed\n", program);
    rc = 1;
    goto tidy;
  }

  if(test_subselect_round_trips(world)) {
    rc = 1;
    goto tidy;
  }

  if(test_bind_round_trips(world)) {
    rc = 1;
    goto tidy;
  }

  if(test_filter_scope_round_trips(world)) {
    rc = 1;
    goto tidy;
  }

  if(test_service_queries(world)) {
    rc = 1;
    goto tidy;
  }

  if(test_numeric_round_trips(world)) {
    rc = 1;
    goto tidy;
  }

  if(test_distinct_function_round_trip(world)) {
    fprintf(stderr, "%s: DISTINCT function round trip failed\n", program);
    rc = 1;
    goto tidy;
  }

  if(test_iri_round_trips(world)) {
    fprintf(stderr, "%s: IRI round trip failed\n", program);
    rc = 1;
    goto tidy;
  }

  if(test_service_file_iri_warnings(world)) {
    fprintf(stderr, "%s: SERVICE file IRI warning test failed\n", program);
    rc = 1;
    goto tidy;
  }

  if(test_exists_round_trips(world)) {
    fprintf(stderr, "%s: EXISTS round trip failed\n", program);
    rc = 1;
    goto tidy;
  }

  if(test_union_operand_round_trips(world)) {
    fprintf(stderr, "%s: UNION operand round trip failed\n", program);
    rc = 1;
    goto tidy;
  }

  if(test_empty_row_cache(world)) {
    fprintf(stderr, "%s: empty row cache test failed\n", program);
    rc = 1;
    goto tidy;
  }

  if(test_cached_row_lifetime(world)) {
    fprintf(stderr, "%s: cached row lifetime test failed\n", program);
    rc = 1;
    goto tidy;
  }

  if(test_rowsource_cache_state(world)) {
    fprintf(stderr, "%s: rowsource cache state test failed\n", program);
    rc = 1;
    goto tidy;
  }

  if(test_cache_copy_failure(world, 1) || test_cache_copy_failure(world, 0)) {
    fprintf(stderr, "%s: cache copy failure test failed\n", program);
    rc = 1;
    goto tidy;
  }

  if(test_slice_limit(world)) {
    fprintf(stderr, "%s: slice LIMIT read past its last row\n", program);
    rc = 1;
    goto tidy;
  }

  if(test_partial_row_cache(world, 1, 0) ||
     test_partial_row_cache(world, 1, 1) ||
     test_partial_row_cache(world, 0, 0)) {
    fprintf(stderr, "%s: partial row cache test failed\n", program);
    rc = 1;
    goto tidy;
  }

  if(test_expression_binding(world)) {
    fprintf(stderr, "%s: initial expression binding test failed\n", program);
    rc = 1;
    goto tidy;
  }

  if(test_service_endpoint_binding(world)) {
    fprintf(stderr, "%s: SERVICE endpoint binding test failed\n", program);
    rc = 1;
    goto tidy;
  }

  if(test_filter_graph_origin(world)) {
    fprintf(stderr, "%s: FILTER graph origin escaped its evaluation\n", program);
    rc = 1;
    goto tidy;
  }

  if(test_expression_values(world)) {
    fprintf(stderr, "%s: Expression values test failed\n", program);
    rc = 1;
    goto tidy;
  }

  if(test_result_rows(world)) {
    fprintf(stderr, "%s: Result rows test failed\n", program);
    rc = 1;
    goto tidy;
  }

  if(test_order_by_typed_node(world)) {
    fprintf(stderr, "%s: ORDER BY typed node test failed\n", program);
    rc = 1;
    goto tidy;
  }

  if(test_concat_typed_node_error(world)) {
    fprintf(stderr, "%s: CONCAT typed node error test failed\n", program);
    rc = 1;
    goto tidy;
  }

  if(test_date_result_formats(world)) {
    fprintf(stderr, "%s: Date result formats test failed\n", program);
    rc = 1;
    goto tidy;
  }

  if(test_group_concat(world)) {
    fprintf(stderr, "%s: GROUP_CONCAT test failed\n", program);
    rc = 1;
    goto tidy;
  }

  if(test_rowsource_graph_origin(world)) {
    fprintf(stderr, "%s: rowsource graph origin test failed\n", program);
    rc = 1;
    goto tidy;
  }

  /* Both streaming and stored results must reject either error sign. */
  if(test_graph_origin_failure(world, 0, 1) ||
     test_graph_origin_failure(world, 0, -1) ||
     test_graph_origin_failure(world, 1, 1) ||
     test_graph_origin_failure(world, 1, -1)) {
    fprintf(stderr, "%s: graph origin failure was ignored\n", program);
    rc = 1;
    goto tidy;
  }

  if(test_rowsource_visit_skips(world)) {
    fprintf(stderr, "%s: rowsource visitor skipped the wrong nodes\n", program);
    rc = 1;
    goto tidy;
  }

  if(test_reset_requirements(world)) {
    fprintf(stderr, "%s: rowsource reset requirements test failed\n", program);
    rc = 1;
    goto tidy;
  }

  if(test_rowsource_resets(world)) {
    fprintf(stderr, "%s: rowsource reset test failed\n", program);
    rc = 1;
    goto tidy;
  }

  if(test_execute_after_failure(world, 0, 0) ||
     test_execute_after_failure(world, 0, 1) ||
     test_execute_after_failure(world, 1, 0) ||
     test_execute_after_failure(world, 1, 1)) {
    fprintf(stderr, "%s: execution after a failed execution failed\n", program);
    rc = 1;
    goto tidy;
  }

  if(test_execute_after_prepare_failure(world)) {
    fprintf(stderr, "%s: query that failed to prepare was usable\n", program);
    rc = 1;
    goto tidy;
  }

  if(test_scoped_expression_error(world)) {
    fprintf(stderr, "%s: scoped expression error test failed\n", program);
    rc = 1;
    goto tidy;
  }

  if(test_null_variable_lookup()) {
    fprintf(stderr, "%s: NULL variable lookup test failed\n", program);
    rc = 1;
    goto tidy;
  }

  if(test_bound_variables_index()) {
    fprintf(stderr, "%s: bound variables index test failed\n", program);
    rc = 1;
    goto tidy;
  }

  if((data_file = getenv("RDF_DATA_FILE"))) {
    /* got data from environment */
  } else {
    if(argc != 2) {
      fprintf(stderr, "USAGE: %s data-filename\n", program);
      rc = 1;
      goto tidy;
    }
    data_file = argv[1];
  }
    
  data_string = raptor_uri_filename_to_uri_string(data_file);
  qs_len = strlen(RASQAL_GOOD_CAST(const char*, data_string)) + strlen(query_format);
  query_string = RASQAL_MALLOC(unsigned char*, qs_len + 1);
  PRAGMA_IGNORE_WARNING_FORMAT_NONLITERAL_START
  raptor_snprintf(RASQAL_GOOD_CAST(char*, query_string), qs_len, query_format, data_string);
  PRAGMA_IGNORE_WARNING_END
  raptor_free_memory(data_string);
  
  uri_string=raptor_uri_filename_to_uri_string("");
  base_uri = raptor_new_uri(world->raptor_world_ptr, uri_string);
  raptor_free_memory(uri_string);

  query = rasqal_new_query(world, query_language_name, NULL);
  if(!query) {
    RASQAL_FREE(char*, query_string);
    fprintf(stderr, "%s: creating query in language %s FAILED\n", program,
            query_language_name);
    rc = 1;
    goto tidy;
  }

  printf("%s: preparing %s query\n", program, query_language_name);
  if(rasqal_query_prepare(query, query_string, base_uri)) {
    RASQAL_FREE(char*, query_string);
    fprintf(stderr, "%s: %s query prepare FAILED\n", program, 
            query_language_name);
    rc = 1;
    goto tidy;
  }

  RASQAL_FREE(char*, query_string);

  printf("%s: executing query #1\n", program);
  results = rasqal_query_execute(query);
  if(!results) {
    fprintf(stderr, "%s: query execution 1 FAILED\n", program);
    rc = 1;
    goto tidy;
  }

  count=0;
  while(results && !rasqal_query_results_finished(results)) {
    int i;
    for(i=0; i<rasqal_query_results_get_bindings_count(results); i++) {
      const unsigned char *name=rasqal_query_results_get_binding_name(results, i);
      rasqal_literal *value=rasqal_query_results_get_binding_value(results, i);

      printf("result %d: variable %s=", count+1, RASQAL_GOOD_CAST(char*, name));
      rasqal_literal_print(value, stdout);
      putchar('\n');
    }
    rasqal_query_results_next(results);
    count++;
  }
  if(results) {
    rasqal_free_query_results(results);
    results = NULL;
  }
  if(count != EXPECTED_RESULTS_COUNT) {
    fprintf(stderr, "%s: query execution 1 returned %d results, expected %d\n",
            program, count, EXPECTED_RESULTS_COUNT);
    rc = 1;
    goto tidy;
  }

  printf("%s: executing query #2\n", program);
  results = rasqal_query_execute(query);
  if(!results) {
    fprintf(stderr, "%s: query execution 2 FAILED\n", program);
    rc = 1;
    goto tidy;
  }

  count=0;
  while(results && !rasqal_query_results_finished(results)) {
    int i;
    for(i=0; i<rasqal_query_results_get_bindings_count(results); i++) {
      const unsigned char *name=rasqal_query_results_get_binding_name(results, i);
      rasqal_literal *value=rasqal_query_results_get_binding_value(results, i);

      printf("result %d: variable %s=", count+1, RASQAL_GOOD_CAST(char*, name));
      rasqal_literal_print(value, stdout);
      putchar('\n');
    }
    rasqal_query_results_next(results);
    count++;
  }
  if(results) {
    rasqal_free_query_results(results);
    results = NULL;
  }
  if(count != EXPECTED_RESULTS_COUNT) {
    fprintf(stderr, "%s: query execution 2 returned %d results, expected %d\n", 
            program, count, EXPECTED_RESULTS_COUNT);
    rc = 1;
    goto tidy;
  }

  printf("%s: executing query #3\n", program);
  results = rasqal_query_execute(query);
  if(!results) {
    fprintf(stderr, "%s: query execution 3 FAILED\n", program);
    rc = 1;
    goto tidy;
  }

  rasqal_free_query_results(results);
  results = NULL;

  if(raptor_sequence_size(query->results)) {
    fprintf(stderr, "%s: released results left slots in the query\n", program);
    rc = 1;
    goto tidy;
  }

  printf("%s: executing query #4\n", program);
  results = rasqal_query_execute(query);
  if(!results) {
    fprintf(stderr, "%s: query execution 4 FAILED\n", program);
    rc = 1;
    goto tidy;
  }

  /* Release the first of two live results, then the caller's query
   * reference. The remaining result must keep the query alive. */
  {
    rasqal_query_results* other = rasqal_query_execute(query);
    if(!other) {
      rc = 1;
      goto tidy;
    }
    rasqal_free_query_results(results);
    results = other;
    if(raptor_sequence_size(query->results) != 1 ||
       raptor_sequence_get_at(query->results, 0) != other)
      rc = 1;
    rasqal_free_query(query);
    query = NULL;
  }

  tidy:
  if(results)
    rasqal_free_query_results(results);

  if(query)
    rasqal_free_query(query);

  if(base_uri)
    raptor_free_uri(base_uri);

  if(world)
    rasqal_free_world(world);

  return rc;
}

#endif
