/* -*- Mode: c; c-basic-offset: 2 -*-
 *
 * rasqal_limit_test.c - Rasqal RDF Query LIMIT Tests
 *
 * Copyright (C) 2007-2008, David Beckett http://www.dajobe.org/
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

#ifdef RASQAL_QUERY_SPARQL
#define QUERY_LANGUAGE "sparql"
#define QUERY_UNSORTED "\
SELECT $letter \
FROM <%s> \
WHERE { <http://example.org/> <http://example.org#pred> $letter } \
"
#define QUERY_SORTED QUERY_UNSORTED " ORDER BY $letter \
"

#define QUERY_SUBSELECT "\
SELECT $letter \
  FROM <%s> \
  WHERE { \
    SELECT $letter \
    WHERE { <http://example.org/> <http://example.org#pred> $letter } \
    ORDER BY $letter \
    %s %s \
} \
"

#else
#define NO_QUERY_LANGUAGE
#endif


#ifdef NO_QUERY_LANGUAGE
int
main(int argc, char **argv) {
  const char *program=rasqal_basename(argv[0]);
  fprintf(stderr, "%s: SPARQL query language not available, skipping test\n", program);
  return(0);
}
#else

#define NQUERIES 3
static int row_requests;

static rasqal_row*
counted_get_row(void *data, rasqal_engine_error *error)
{
  row_requests++;
  return rasqal_query_engine_algebra.get_row(data, error);
}


static int
test_distinct_limit(rasqal_world *world, raptor_uri *base_uri,
                    int limit, int stored, int ordered)
{
  const char *text = ordered ?
    "SELECT DISTINCT ?v WHERE { VALUES ?v { 4 3 3 2 2 1 1 } } ORDER BY ?v" :
    "SELECT DISTINCT ?v WHERE { VALUES ?v { 1 1 2 2 3 3 4 } }";
  rasqal_query_execution_factory engine = rasqal_query_engine_algebra;
  rasqal_query *query = rasqal_new_query(world, QUERY_LANGUAGE, NULL);
  rasqal_query_results *results = NULL;
  int count = 0;
  int failed = 1;

  if(!query || rasqal_query_prepare(query, (const unsigned char*)text, base_uri))
    goto done;
  rasqal_query_set_limit(query, limit);
  rasqal_query_set_offset(query, 1);
  rasqal_query_set_store_results(query, stored);
  engine.get_row = counted_get_row;
  row_requests = 0;
  results = rasqal_query_execute_with_engine(query, &engine);
  if(!results)
    goto done;
  if(stored || ordered) {
    /* Rewind with the first and then the second visible row held. */
    if(rasqal_query_results_finished(results) ||
       rasqal_query_results_rewind(results) ||
       rasqal_query_results_finished(results) ||
       rasqal_query_results_next(results) ||
       rasqal_query_results_rewind(results))
      goto done;
  }
  while(!rasqal_query_results_finished(results)) {
    rasqal_literal *v = rasqal_query_results_get_binding_value(results, 0);
    int error = 0;
    if(!v || rasqal_literal_as_integer(v, &error) != count + 2 || error)
      goto done;
    count++;
    rasqal_query_results_next(results);
  }
  if(count != limit || rasqal_query_results_get_count(results) != count)
    goto done;
  if(stored || ordered) {
    rasqal_literal *first;
    int error = 0;
    if(rasqal_query_results_rewind(results))
      goto done;
    first = rasqal_query_results_get_binding_value(results, 0);
    failed = !first || rasqal_literal_as_integer(first, &error) != 2 ||
             error || row_requests;
  } else
    failed = row_requests != (limit ? limit + 1 : 0);

  done:
  if(failed)
    fprintf(stderr, "DISTINCT LIMIT failed with %d rows and %d requests\n",
            count, row_requests);
  if(results)
    rasqal_free_query_results(results);
  if(query)
    rasqal_free_query(query);
  return failed;
}


static const char* limit_queries[NQUERIES]= { 
  QUERY_UNSORTED,
  QUERY_SORTED,
  QUERY_SUBSELECT
};


typedef struct 
{
  int limit;
  int offset;
  int expected_count;
  const char *expected_results[NQUERIES];
} limit_test;

#define NONE (-1)
static limit_test limit_offset_tests[]={
/* limit offset count results */
  { NONE, NONE,   26, { "jcthzguxwpnefbioqadmrvykls",
                        "abcdefghijklmnopqrstuvwxyz",
                        "abcdefghijklmnopqrstuvwxyz" } },
  { 0,    NONE,    0, { "", "", "" } },
  { NONE,    0,   26, { "jcthzguxwpnefbioqadmrvykls",
                        "abcdefghijklmnopqrstuvwxyz",
                        "abcdefghijklmnopqrstuvwxyz" } },
  { 10,   NONE,   10, { "jcthzguxwp", "abcdefghij", "abcdefghij" } },
  { NONE,    5,   21, { "guxwpnefbioqadmrvykls",
                        "fghijklmnopqrstuvwxyz",
                        "fghijklmnopqrstuvwxyz" } },
  { 10,      5,   10, { "guxwpnefbi", "fghijklmno", "fghijklmno" } },
  { 5,      10,    5, { "nefbi", "klmno", "klmno" } },
  { 0,       2,    0, { "", "", "" } },
  { NONE,   30,    0, { "", "", "" } },
  { NONE, NONE, NONE, { NULL, NULL, NULL } }
};

    


int
main(int argc, char **argv) {
  const char *program=rasqal_basename(argv[0]);
  const char *query_language_name=QUERY_LANGUAGE;
  raptor_uri *base_uri;
  unsigned char *uri_string;
  int test_i;
  limit_test* test;
  int tests_failed_count=0;
  int single_shot= -1;
  int query_i;
  rasqal_world *world;
  
  world=rasqal_new_world();
  if(!world || rasqal_world_open(world)) {
    fprintf(stderr, "%s: rasqal_world init failed\n", program);
    return(1);
  }
  
  if(argc < 2 || argc > 3) {
    fprintf(stderr, "USAGE: %s data-filename [test number]\n", program);
    return(1);
  }
    
  if(argv[2])
    single_shot=atoi(argv[2]);
  
  uri_string=raptor_uri_filename_to_uri_string("");
  base_uri = raptor_new_uri(world->raptor_world_ptr, uri_string);
  raptor_free_memory(uri_string);

  for(query_i=0; query_i < NQUERIES; query_i++) {
    const char *query_format = limit_queries[query_i];
    int dynamic_limits = (strstr(query_format, "%s %s") != NULL);
    
    for(test_i=(single_shot >=0 ? single_shot : 0);
        (test=&limit_offset_tests[test_i]) && (test->expected_count >=0);
        test_i++) {
      int result_i;
      rasqal_query *query = NULL;
      rasqal_query_results *results = NULL;
      const char* expected_results;
      int test_ok=1;
      unsigned char *data_string;
      unsigned char *query_string;
      size_t qs_len;

#define LIM_OFF_BUF_SIZE 20
      data_string=raptor_uri_filename_to_uri_string(argv[1]);
      qs_len = strlen((const char*)data_string) + strlen(query_format) + (2 * LIM_OFF_BUF_SIZE);
      query_string = RASQAL_MALLOC(unsigned char*, qs_len + 1);

      if(dynamic_limits) {
        char lim[LIM_OFF_BUF_SIZE];
        char off[LIM_OFF_BUF_SIZE];
        if(test->limit >= 0)
          raptor_snprintf(lim, LIM_OFF_BUF_SIZE, "LIMIT %d", test->limit);
        else
          *lim = '\0';
        if(test->offset >= 0)
          raptor_snprintf(off, LIM_OFF_BUF_SIZE, "OFFSET %d", test->offset);
        else
          *off = '\0';
        PRAGMA_IGNORE_WARNING_FORMAT_NONLITERAL_START
        raptor_snprintf((char*)query_string, qs_len, query_format, data_string, lim, off);
        PRAGMA_IGNORE_WARNING_END
      }
      else {
        PRAGMA_IGNORE_WARNING_FORMAT_NONLITERAL_START
        raptor_snprintf((char*)query_string, qs_len, query_format, data_string);
        PRAGMA_IGNORE_WARNING_END
      }
      raptor_free_memory(data_string);

      query = rasqal_new_query(world, query_language_name, NULL);
      if(!query) {
        fprintf(stderr, "%s: creating query in language %s FAILED\n", program,
                query_language_name);
        return(1);
      }

#if defined(RASQAL_DEBUG) && RASQAL_DEBUG > 1
      fprintf(stderr, 
              "%s: preparing query %d test %d - %s\n", program, query_i, test_i,
              query_string);
#endif
      if(rasqal_query_prepare(query, query_string, base_uri)) {
        fprintf(stderr, "%s: query %d test %d prepare '%s' FAILED\n", program, 
                query_i, test_i, query_string);
        return(1);
      }

      if(!dynamic_limits) {
        rasqal_query_set_limit(query, test->limit);
        rasqal_query_set_offset(query, test->offset);
      }

#if defined(RASQAL_DEBUG) && RASQAL_DEBUG > 1
      fprintf(stderr, "%s: executing query %d test %d\n", program, query_i,
              test_i);
#endif
      results=rasqal_query_execute(query);
      if(!results) {
        fprintf(stderr, "%s: query %d test %d FAILED\n", program,
                query_i, test_i);
        return(1);
      }


      /* check results */
      expected_results=test->expected_results[query_i];

      result_i=0;
      while(results && !rasqal_query_results_finished(results)) {
        rasqal_literal *value;
        const char* str = NULL;
        char expected_str[2]={0,0};
        int failed=1;

        if(result_i < test->expected_count)
          expected_str[0]=expected_results[result_i];

        value=rasqal_query_results_get_binding_value(results, 0);
        if(value) {
          int error=0;
          str=(const char*)rasqal_literal_as_string_flags(value, 0, &error);
          if(!error && str) {
            size_t len=strlen(str);
            if(len == 1 && str[0] == expected_str[0])
              failed=0;
          }
        }
        if(failed) {
          fprintf(stderr,
                  "%s: query %d test %d result %d FAILED returning value '%s' expected value '%s'\n",
                  program, query_i, test_i, result_i, (str ? str: "NULL"),
                  expected_str);
          test_ok=0;
        }

        rasqal_query_results_next(results);
        result_i++;
      }
      if(rasqal_query_results_get_count(results) != result_i)
        test_ok = 0;
      /* The ordered query stores rows, including when OFFSET is omitted. */
      if(query_format == limit_queries[1] && result_i) {
        rasqal_row *first = rasqal_query_results_get_row_by_offset(results, 0);
        const unsigned char *value = first && first->size && first->values[0] ?
            rasqal_literal_as_string(first->values[0]) : NULL;
        if(!value || value[0] != (unsigned char)expected_results[0] || value[1])
          test_ok = 0;
        if(first)
          rasqal_free_row(first);
      }
      if(results)
        rasqal_free_query_results(results);

      if(!test_ok) {
        fprintf(stderr, "%s: query %d test %d limit %d offset %d FAILED\n",
                program, query_i, test_i, test->limit, test->offset);
      } else {
        if(result_i != test->expected_count) {
          fprintf(stderr,
                  "%s: query %d test %d limit %d offset %d FAILED returned %d results, expected %d\n",
                  program, 
                  query_i, test_i, test->limit, test->offset, result_i,
                  test->expected_count);
          test_ok=0;
        }
      }


      if(!test_ok) {
        tests_failed_count++;
      } else {
#if defined(RASQAL_DEBUG) && RASQAL_DEBUG > 1
        fprintf(stderr, "%s: query %d test %d OK\n", program, query_i, test_i);
#endif
      }

      rasqal_free_query(query);

      RASQAL_FREE(char*, query_string);

      if(single_shot >=0)
        break;

    } /* end test loop */

  } /* end query loop */
  
  if(single_shot < 0) {
    tests_failed_count += test_distinct_limit(world, base_uri, 2, 0, 0);
    tests_failed_count += test_distinct_limit(world, base_uri, 0, 0, 0);
    tests_failed_count += test_distinct_limit(world, base_uri, 2, 1, 0);
    tests_failed_count += test_distinct_limit(world, base_uri, 2, 0, 1);
  }
  raptor_free_uri(base_uri);

  rasqal_free_world(world);

  return tests_failed_count;
}

#endif
