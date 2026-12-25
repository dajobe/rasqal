/* -*- Mode: c; c-basic-offset: 2 -*-
 *
 * rasqal_uuid_fail_test.c - UUID() and STRUUID() without entropy test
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

#include "rasqal.h"
#include "rasqal_internal.h"

/* Automake exit status for a skipped test */
#define EXIT_SKIPPED 77

#if !defined(RASQAL_QUERY_SPARQL) || !defined(RASQAL_UUID_INTERNAL)

int
main(int argc, char *argv[])
{
  fprintf(stderr, "%s: No SPARQL or internal UUID support, skipping test\n",
          rasqal_basename(argv[0]));
  return EXIT_SKIPPED;
}

#else

/* This program has its own copies of rasqal_expr_numerics.c and
 * rasqal_random.c, compiled with RASQAL_RANDOM_FAIL_TEST so that the
 * entropy source can be made to fail. The library has neither of the
 * variables used for that.
 */

typedef rasqal_literal* (*uuid_evaluator)(rasqal_expression *e,
                                          rasqal_evaluation_context *eval_context,
                                          int *error_p);

#define COLUMNS 4

/* ?a and ?b use the UUIDs directly, ?c and ?d are for errors */
static const char* const queries[] = {
  "SELECT (UUID() AS ?a) (STRUUID() AS ?b) "
  "(STR(UUID()) AS ?c) (STRLEN(STRUUID()) AS ?d) "
  "WHERE { VALUES ?x { 0 1 2 } }",

  "SELECT ?a ?b ?c ?d WHERE { VALUES ?x { 0 1 2 } "
  "BIND(UUID() AS ?a) BIND(STRUUID() AS ?b) "
  "BIND(STR(UUID()) AS ?c) BIND(STRLEN(STRUUID()) AS ?d) }",
  NULL
};

#define ROWS 3


/* Call an evaluator; returns non-0 if whether it gives a value is not as
 * expected
 */
static int
test_evaluator(rasqal_world* world, rasqal_evaluation_context* eval_context,
               rasqal_op op, uuid_evaluator evaluator, int fail)
{
  rasqal_expression* e;
  rasqal_literal* l;
  int count = rasqal_random_fail_test_count;
  int error = 0;
  int failed = 0;

  e = rasqal_new_0op_expression(world, op);
  if(!e)
    return 1;

  rasqal_random_fail_test_enabled = fail;
  l = evaluator(e, eval_context, &error);
  rasqal_random_fail_test_enabled = 0;

  if(fail && l) {
    fprintf(stderr, "returned '%s' without entropy\n",
            RASQAL_GOOD_CAST(const char*, rasqal_literal_as_string(l)));
    failed = 1;
  } else if(!fail && (!l || error)) {
    fprintf(stderr, "returned no value with entropy\n");
    failed = 1;
  }

  if((rasqal_random_fail_test_count - count) != fail) {
    fprintf(stderr, "did not use the entropy source as expected\n");
    failed = 1;
  }

  if(l)
    rasqal_free_literal(l);
  rasqal_free_expression(e);
  return failed;
}


/* Execute a query, expecting all values to be bound or, on failure, all
 * unbound. That includes there being no nil UUID.
 */
static int
test_query(rasqal_world* world, const char* query_string, int fail)
{
  rasqal_query* query;
  rasqal_query_results* results = NULL;
  int rows = 0;
  int failed = 1;

  query = rasqal_new_query(world, "sparql", NULL);
  if(!query)
    return 1;
  if(rasqal_query_prepare(query,
                          RASQAL_GOOD_CAST(const unsigned char*, query_string),
                          NULL))
    goto tidy;

  rasqal_random_fail_test_enabled = fail;
  results = rasqal_query_execute(query);
  if(!results)
    goto tidy;

  while(!rasqal_query_results_finished(results)) {
    int i;

    for(i = 0; i < COLUMNS; i++) {
      rasqal_literal* l = rasqal_query_results_get_binding_value(results, i);

      if((l == NULL) != fail) {
        fprintf(stderr, "row %d column %d is '%s'\n", rows, i,
                l ? RASQAL_GOOD_CAST(const char*, rasqal_literal_as_string(l)) : "NULL");
        goto tidy;
      }
    }

    rows++;
    if(rasqal_query_results_next(results))
      break;
  }

  failed = (rows != ROWS);
  if(failed)
    fprintf(stderr, "returned %d rows, expected %d\n", rows, ROWS);

  tidy:
  rasqal_random_fail_test_enabled = 0;
  if(results)
    rasqal_free_query_results(results);
  rasqal_free_query(query);
  return failed;
}


/* Find if queries executed by the library use the code in this program.
 * That is so for a static library and usually for an ELF shared library,
 * but not where a library is bound to its own functions.
 */
static int
library_uses_test_source(rasqal_world* world,
                         rasqal_evaluation_context* eval_context)
{
  rasqal_expression* e;
  rasqal_literal* l;
  int count = rasqal_random_fail_test_count;
  int error = 0;

  e = rasqal_new_0op_expression(world, RASQAL_EXPR_STRUUID);
  if(!e)
    return 0;

  rasqal_random_fail_test_enabled = 1;
  l = rasqal_expression_evaluate2(e, eval_context, &error);
  rasqal_random_fail_test_enabled = 0;

  if(l)
    rasqal_free_literal(l);
  rasqal_free_expression(e);
  return rasqal_random_fail_test_count != count;
}


int
main(int argc, char *argv[])
{
  const char *program = rasqal_basename(argv[0]);
  rasqal_world* world;
  rasqal_evaluation_context* eval_context = NULL;
  int failures = 0;
  int fail;
  int i;

  world = rasqal_new_world();
  if(!world || rasqal_world_open(world)) {
    fprintf(stderr, "%s: rasqal_world init failed\n", program);
    failures++;
    goto tidy;
  }

  eval_context = rasqal_new_evaluation_context(world, NULL, 0);
  if(!eval_context) {
    fprintf(stderr, "%s: rasqal_new_evaluation_context() failed\n", program);
    failures++;
    goto tidy;
  }

  /* Fail first, then check that a later evaluation does work */
  for(fail = 1; fail >= 0; fail--) {
    if(test_evaluator(world, eval_context, RASQAL_EXPR_UUID,
                      rasqal_expression_evaluate_uriuuid, fail)) {
      fprintf(stderr, "%s: FAILED UUID() with failure %d\n", program, fail);
      failures++;
    }
    if(test_evaluator(world, eval_context, RASQAL_EXPR_STRUUID,
                      rasqal_expression_evaluate_struuid, fail)) {
      fprintf(stderr, "%s: FAILED STRUUID() with failure %d\n", program, fail);
      failures++;
    }
  }

  if(!library_uses_test_source(world, eval_context)) {
    fprintf(stderr, "%s: Library does not use the test entropy source, "
            "skipping queries\n", program);
    goto tidy;
  }

  for(i = 0; queries[i]; i++) {
    for(fail = 1; fail >= 0; fail--) {
      if(test_query(world, queries[i], fail)) {
        fprintf(stderr, "%s: FAILED with failure %d, query %s\n", program,
                fail, queries[i]);
        failures++;
      }
    }
  }

  tidy:
  if(eval_context)
    rasqal_free_evaluation_context(eval_context);
  if(world)
    rasqal_free_world(world);

  return failures;
}

#endif
