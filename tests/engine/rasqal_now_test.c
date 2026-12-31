/* -*- Mode: c; c-basic-offset: 2 -*-
 *
 * rasqal_now_test.c - Check NOW() has one value in each query execution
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
#ifdef HAVE_SYS_TIME_H
#include <sys/time.h>
#endif

#include "rasqal.h"
#include "rasqal_internal.h"

#ifndef HAVE_GETTIMEOFDAY
#define gettimeofday(x,y) rasqal_gettimeofday(x,y)
#endif

/* Two solutions, evaluated one at a time unless the results are stored */
#define ROWS "{ BIND(1 AS ?x) } UNION { BIND(2 AS ?x) } "

/* Long enough for an xsd:dateTime with microseconds */
#define TIME_SIZE 64

/* Every query returns ?x of 1 then 2 and the same ?time in both rows.  Rows
 * that are missing, reversed or have no ?time show a NOW() that differs
 * from the others in the execution. */
typedef struct {
  const char* name;
  const char* text;
  int store_results;
} now_case;

static const now_case cases[] = {
  { "projection",
    "SELECT ?x (NOW() AS ?time) WHERE { " ROWS "}", 0 },
  { "BIND and FILTER",
    "SELECT ?x ?time WHERE { " ROWS
    "BIND(NOW() AS ?time) FILTER(?time = NOW()) }", 0 },
  { "projection and BIND",
    "SELECT ?x (IF(?t = NOW(), ?t, ?none) AS ?time) WHERE { " ROWS
    "BIND(NOW() AS ?t) }", 0 },
  { "projection and FILTER",
    "SELECT ?x ?time WHERE { { SELECT ?x (NOW() AS ?time) WHERE { " ROWS
    "} } FILTER(?time = NOW()) }", 0 },
  { "projection and FILTER using NOW() in other functions",
    "SELECT ?x ?time WHERE { { SELECT ?x (NOW() AS ?time) WHERE { " ROWS
    "} } FILTER(STR(?time) = CONCAT(\"\", STR(NOW()))) }", 0 },
  { "FILTER with CURRENT_DATETIME",
    "SELECT ?x ?time WHERE { " ROWS
    "BIND(NOW() AS ?time) FILTER(?time = CURRENT_DATETIME()) }", 0 },
  { "subquery FILTER",
    "SELECT ?x ?time WHERE { { SELECT ?x ?time WHERE { " ROWS
    "BIND(NOW() AS ?time) FILTER(?time = NOW()) } } }", 0 },
  { "EXISTS",
    "SELECT ?x ?time WHERE { " ROWS "BIND(NOW() AS ?time) "
    "FILTER EXISTS { FILTER(?time = NOW()) } }", 0 },
  { "NOT EXISTS",
    "SELECT ?x ?time WHERE { " ROWS "BIND(NOW() AS ?time) "
    "FILTER NOT EXISTS { FILTER(?time != NOW()) } }", 0 },
  { "OPTIONAL condition",
    "SELECT ?x ?time WHERE { " ROWS
    "OPTIONAL { BIND(NOW() AS ?time) FILTER(?time = NOW()) } }", 0 },
  { "aggregate and HAVING",
    "SELECT ?x (MAX(NOW()) AS ?time) WHERE { " ROWS "} "
    "GROUP BY ?x HAVING(MAX(NOW()) = NOW())", 0 },
  { "ORDER BY",
    "SELECT ?x ?time WHERE { " ROWS "BIND(NOW() AS ?time) } "
    "ORDER BY IF(?time = NOW(), ?x, 0 - ?x)", 0 },
  { "stored results",
    "SELECT ?x ?time WHERE { " ROWS
    "BIND(NOW() AS ?time) FILTER(?time = NOW()) }", 1 },
  { "CONSTRUCT",
    "CONSTRUCT { <urn:s> <urn:x> ?x . <urn:s> <urn:time> ?time } WHERE { "
    ROWS "BIND(NOW() AS ?time) FILTER(?time = NOW()) }", 0 }
};

#define CASES_COUNT RASQAL_GOOD_CAST(int, sizeof(cases) / sizeof(cases[0]))

typedef enum {
  /* read both rows with nothing in between */
  MODE_ALONE,
  /* execute another query between the rows */
  MODE_OTHER_QUERY,
  /* execute the same prepared query between the rows */
  MODE_SAME_QUERY,
  /* execute the same prepared query after freeing the first results */
  MODE_AGAIN
} now_mode;

static const char* const mode_labels[] = {
  "alone", "with another query", "overlapping itself", "executed again"
};


/* Wait until the system clock has a new value */
static void
wait_for_clock(void)
{
  struct timeval start;
  struct timeval tv;

  gettimeofday(&start, NULL);
  do {
    gettimeofday(&tv, NULL);
  } while(tv.tv_sec == start.tv_sec && tv.tv_usec == start.tv_usec);
}


static rasqal_query*
prepare_query(rasqal_world* world, const char* text, int store_results)
{
  rasqal_query* query = rasqal_new_query(world, "sparql", NULL);

  if(query &&
     (rasqal_query_prepare(query, (const unsigned char*)text, NULL) ||
      rasqal_query_set_store_results(query, store_results))) {
    rasqal_free_query(query);
    query = NULL;
  }
  if(!query)
    fprintf(stderr, "Failed to prepare %s\n", text);
  return query;
}


static int
copy_time(const unsigned char* string, char* time)
{
  if(!string || strlen((const char*)string) >= TIME_SIZE)
    return 1;
  strcpy(time, (const char*)string);
  return 0;
}


static const unsigned char*
get_binding(rasqal_query_results* results, const char* name)
{
  rasqal_literal* l;

  l = rasqal_query_results_get_binding_value_by_name(results,
          (const unsigned char*)name);
  return l ? rasqal_literal_as_string(l) : NULL;
}


/* Read row @x, moving to it if it is not the first.  This does not ask for
 * the row after it, since that would evaluate it. */
static int
read_row(rasqal_query_results* results, int x, char* time)
{
  const unsigned char* x_string;

  time[0] = '\0';
  if(rasqal_query_results_is_graph(results)) {
    raptor_statement* triple;

    if(x > 1 && rasqal_query_results_next_triple(results))
      return 1;
    triple = rasqal_query_results_get_triple(results);
    if(!triple || triple->object->type != RAPTOR_TERM_TYPE_LITERAL ||
       atoi((const char*)triple->object->value.literal.string) != x ||
       rasqal_query_results_next_triple(results))
      return 1;
    triple = rasqal_query_results_get_triple(results);
    if(!triple || triple->object->type != RAPTOR_TERM_TYPE_LITERAL)
      return 1;
    return copy_time(triple->object->value.literal.string, time);
  }

  if(x > 1 && rasqal_query_results_next(results))
    return 1;
  x_string = get_binding(results, "x");
  if(!x_string || atoi((const char*)x_string) != x)
    return 1;
  return copy_time(get_binding(results, "time"), time);
}


static int
at_end(rasqal_query_results* results)
{
  if(rasqal_query_results_is_graph(results))
    return rasqal_query_results_next_triple(results);

  return rasqal_query_results_next(results) &&
         rasqal_query_results_finished(results) &&
         rasqal_query_results_get_count(results) == 2;
}


static int
test_case(rasqal_world* world, const now_case* test, now_mode mode)
{
  rasqal_query* queries[2] = { NULL, NULL };
  rasqal_query_results* results[2] = { NULL, NULL };
  char first[2][TIME_SIZE] = { "", "" };
  char second[2][TIME_SIZE] = { "", "" };
  const char* message = "query failed";
  int count = (mode == MODE_ALONE) ? 1 : 2;
  int i;

  queries[0] = prepare_query(world, test->text, test->store_results);
  if(mode == MODE_OTHER_QUERY)
    queries[1] = prepare_query(world, test->text, test->store_results);
  if(!queries[0] || (mode == MODE_OTHER_QUERY && !queries[1]))
    goto done;

  for(i = 0; i < count; i++) {
    /* Make this differ from the preparation or the previous execution */
    wait_for_clock();
    results[i] = rasqal_query_execute(queries[i] ? queries[i] : queries[0]);
    if(!results[i])
      goto done;
    message = i ? "wrong first row in second execution" : "wrong first row";
    if(read_row(results[i], 1, first[i]))
      goto done;

    if(mode == MODE_AGAIN) {
      message = "wrong second row";
      if(read_row(results[i], 2, second[i]) || !at_end(results[i]))
        goto done;
      rasqal_free_query_results(results[i]);
      results[i] = NULL;
    }
  }

  if(mode != MODE_AGAIN)
    wait_for_clock();
  for(i = 0; mode != MODE_AGAIN && i < count; i++) {
    message = i ? "wrong second row in second execution" : "wrong second row";
    if(read_row(results[i], 2, second[i]) || !at_end(results[i]))
      goto done;
  }

  message = NULL;
  for(i = 0; i < count; i++) {
    if(strcmp(first[i], second[i]))
      message = "time changed between rows";
  }
  if(!message && count > 1 && !strcmp(first[0], first[1]))
    message = "two executions have the same time";

  done:
  if(message)
    fprintf(stderr,
            "FAILED %s, %s: %s\n  first execution  %s then %s\n"
            "  second execution %s then %s\n",
            test->name, mode_labels[RASQAL_GOOD_CAST(int, mode)], message,
            first[0], second[0], first[1], second[1]);
  for(i = 0; i < 2; i++) {
    if(results[i])
      rasqal_free_query_results(results[i]);
  }
  for(i = 0; i < 2; i++) {
    if(queries[i])
      rasqal_free_query(queries[i]);
  }
  return message != NULL;
}


static int
test_ask(rasqal_world* world)
{
  rasqal_query* query;
  rasqal_query_results* results;
  int result = -1;
  int i;

  query = prepare_query(world, "ASK { { SELECT (NOW() AS ?time) "
                               "WHERE { } } FILTER(?time = NOW()) }", 0);
  if(!query)
    return 1;
  for(i = 0; i < 2; i++) {
    wait_for_clock();
    results = rasqal_query_execute(query);
    result = results ? rasqal_query_results_get_boolean(results) : -1;
    if(results)
      rasqal_free_query_results(results);
    if(result != 1)
      break;
  }
  rasqal_free_query(query);
  if(result != 1)
    fprintf(stderr, "FAILED ASK: expected 1, got %d\n", result);
  return result != 1;
}


typedef struct {
  /* one evaluated a row at a time and one that stores its results */
  rasqal_query* queries[2];
  int running;
  int count;
  int failures;
} nested_state;

/* Execute each query twice while another is being evaluated.  Using the
 * time of the outer execution would give both executions the same time. */
static void
nested_log_handler(void* user_data, raptor_log_message* message)
{
  nested_state* state = (nested_state*)user_data;
  rasqal_query_results* results;
  char times[2][TIME_SIZE];
  int i;

  if(message->level != RAPTOR_LOG_LEVEL_TRACE || state->running)
    return;

  /* The nested queries must not call this again */
  state->running = 1;
  state->count++;
  for(i = 0; i < 4; i++) {
    wait_for_clock();
    results = rasqal_query_execute(state->queries[i / 2]);
    if(!results || read_row(results, 1, times[i % 2]) ||
       ((i % 2) && !strcmp(times[0], times[1])))
      state->failures++;
    if(results)
      rasqal_free_query_results(results);
  }
  state->running = 0;
}


/* The error in the FILTER logs a message after the first row is returned and
 * before the second is found.  Executing a query there must not alter the
 * value of NOW() in the second row. */
static int
test_nested(rasqal_world* world)
{
  static const now_case test = {
    "nested execution",
    "SELECT ?x (NOW() AS ?time) WHERE { { BIND(1 AS ?x) } "
    "UNION { BIND(3 AS ?x) FILTER(?unbound) } UNION { BIND(2 AS ?x) } }", 0
  };
  nested_state state = { { NULL, NULL }, 0, 0, 0 };
  int rc = 1;
  int i;

  for(i = 0; i < 2; i++)
    state.queries[i] = prepare_query(world, cases[0].text, i);
  if(state.queries[0] && state.queries[1]) {
    rasqal_world_set_log_handler(world, &state, nested_log_handler);
    rc = test_case(world, &test, MODE_ALONE);
    rasqal_world_set_log_handler(world, NULL, NULL);
  }
  for(i = 0; i < 2; i++) {
    if(state.queries[i])
      rasqal_free_query(state.queries[i]);
  }
  if(state.count != 1 || state.failures) {
    fprintf(stderr, "FAILED nested execution: %d failures in %d calls\n",
            state.failures, state.count);
    rc = 1;
  }
  return rc;
}


static int
evaluate_now(rasqal_world* world, char* time)
{
  rasqal_evaluation_context* context;
  rasqal_expression* e;
  rasqal_literal* l = NULL;
  int error = 0;
  int rc = 1;

  context = rasqal_new_evaluation_context(world, NULL, 0);
  e = rasqal_new_0op_expression(world, RASQAL_EXPR_NOW);
  if(context && e)
    l = rasqal_expression_evaluate2(e, context, &error);
  if(l && !error)
    rc = copy_time(rasqal_literal_as_string(l), time);
  if(l)
    rasqal_free_literal(l);
  if(e)
    rasqal_free_expression(e);
  if(context)
    rasqal_free_evaluation_context(context);
  return rc;
}


/* Direct evaluation keeps one value until a query execution starts, and
 * then uses the time of that execution. */
static int
test_direct(rasqal_world* world)
{
  rasqal_query* query = prepare_query(world, cases[0].text, 0);
  rasqal_query_results* results = NULL;
  char times[2][TIME_SIZE];
  char row_times[2][TIME_SIZE];
  int rc = 1;

  if(!query || evaluate_now(world, times[0]))
    goto done;
  wait_for_clock();
  if(evaluate_now(world, times[1]) || strcmp(times[0], times[1]))
    goto done;

  results = rasqal_query_execute(query);
  if(!results || read_row(results, 1, row_times[0]) ||
     !strcmp(row_times[0], times[0]))
    goto done;
  wait_for_clock();
  if(evaluate_now(world, times[1]) || strcmp(times[1], row_times[0]) ||
     read_row(results, 2, row_times[1]) || strcmp(row_times[1], row_times[0]))
    goto done;
  rc = 0;

  done:
  if(rc)
    fprintf(stderr, "FAILED direct evaluation\n");
  if(results)
    rasqal_free_query_results(results);
  if(query)
    rasqal_free_query(query);
  return rc;
}


int
main(void)
{
  rasqal_world* world = rasqal_new_world();
  int failures = 0;
  int i;

  if(!world)
    return 1;
  if(rasqal_world_open(world)) {
    rasqal_free_world(world);
    return 1;
  }

  /* First, before any query has set a time */
  failures += test_direct(world);
  for(i = 0; i < CASES_COUNT; i++) {
    failures += test_case(world, &cases[i], MODE_ALONE);
    failures += test_case(world, &cases[i], MODE_OTHER_QUERY);
    failures += test_case(world, &cases[i], MODE_SAME_QUERY);
    failures += test_case(world, &cases[i], MODE_AGAIN);
  }
  failures += test_ask(world);
  failures += test_nested(world);

  rasqal_free_world(world);
  if(failures)
    fprintf(stderr, "%d NOW() tests failed\n", failures);
  return failures != 0;
}
