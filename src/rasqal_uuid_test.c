/* -*- Mode: c; c-basic-offset: 2 -*-
 *
 * rasqal_uuid_test.c - Rasqal SPARQL UUID() and STRUUID() tests
 *
 * Copyright (C) 2026, David Beckett https://www.dajobe.org/
 *
 * This package is Free Software and part of Redland https://librdf.org/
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

#include "rasqal.h"
#include "rasqal_internal.h"

/* Automake exit status for a skipped test */
#define EXIT_SKIPPED 77

#if !defined(RASQAL_QUERY_SPARQL) || defined(RASQAL_UUID_NONE)

int
main(int argc, char *argv[])
{
  fprintf(stderr, "%s: No SPARQL or UUID support, skipping test\n",
          rasqal_basename(argv[0]));
  return EXIT_SKIPPED;
}

#else

#define URI_PREFIX "urn:uuid:"
#define URI_PREFIX_LEN 9

#define UUID_LEN 36
#define UUID_DIGITS 32
#define NIL_UUID "00000000-0000-0000-0000-000000000000"

/* Digit indexes when not counting the '-'s */
#define VERSION_DIGIT 12
#define VARIANT_DIGIT 16

/* Bit mask of the UUID versions that are allowed */
#define TIME_VERSION 1
#define RANDOM_VERSION 4
#if defined(RASQAL_UUID_OSSP)
/* Asked for time-based UUIDs */
#define ALLOWED_VERSIONS (1 << TIME_VERSION)
#elif defined(RASQAL_UUID_INTERNAL)
#define ALLOWED_VERSIONS (1 << RANDOM_VERSION)
#else
/* uuid_generate() makes time-based UUIDs if it has no source of randomness */
#define ALLOWED_VERSIONS ((1 << TIME_VERSION) | (1 << RANDOM_VERSION))
#endif

#define ROWS 64
#define ROWS_PATTERN "VALUES ?x { 0 1 2 3 4 5 6 7 } VALUES ?y { 0 1 2 3 4 5 6 7 } "
#define COLUMNS 4
#define EXECUTIONS 2
#define MAX_UUIDS (ROWS * COLUMNS * EXECUTIONS)

/* Any fixed value for the randSeed feature */
#define RAND_SEED 12345

/* Number of queries, each prepared separately, in the duplicate check.
 *
 * Seeding a generator for each query limits the first UUID of a query to
 * as many values as there are seeds, S, and N queries are then expected
 * to give about N^2 / 2S duplicates. With the fixed randSeed used here,
 * S is 1 and the second query already repeats the first. For any other
 * weak source, 20000 queries give 2 * 10^8 pairs, so about three or more
 * duplicates are expected for S up to 2^26. They would give only 0.05
 * for 32-bit seeds that differ for each query, which is why the seed is
 * fixed. With 122 random bits the expected number is 4 * 10^-29.
 */
#define DUPLICATE_QUERIES 20000

/* Number of RAND() values in a row of the RAND() queries */
#define RAND_COLUMNS 2
#define MAX_RANDS (ROWS * RAND_COLUMNS)

typedef struct {
  char uuids[MAX_UUIDS][UUID_LEN + 1];
  int count;
  /* number of those that are random (version 4) */
  int random_count;
  /* AND and OR of all the values seen for each digit */
  int all_set[UUID_DIGITS];
  int any_set[UUID_DIGITS];
} uuid_set;

/* The ?x and ?y digits of each row in result order */
typedef struct {
  char digits[ROWS * 2];
  int count;
} row_order;

/* The ?a and ?b RAND() values of each row in result order */
typedef struct {
  double values[MAX_RANDS];
  int count;
} rand_values;

/* Handle the current row; returns NULL or a description of the failure */
typedef const char* (*row_handler)(rasqal_query_results* results,
                                   void* user_data);

/* ?a and ?b must be URIs, ?c and ?d must be strings */
static const char* const value_queries[] = {
  "SELECT (UUID() AS ?a) (UUID() AS ?b) (STRUUID() AS ?c) (STRUUID() AS ?d) "
  "WHERE { " ROWS_PATTERN "}",

  "SELECT ?a ?b ?c ?d WHERE { " ROWS_PATTERN
  "BIND(UUID() AS ?a) BIND(UUID() AS ?b) "
  "BIND(STRUUID() AS ?c) BIND(STRUUID() AS ?d) }",
  NULL
};

/* Each row or group has an even chance of being returned. MD5() gives that
 * for time-based UUIDs too, where neighbours share most of their digits.
 */
static const char* const filter_queries[] = {
  "SELECT ?x WHERE { " ROWS_PATTERN "FILTER(MD5(STR(UUID())) < \"8\") }",
  "SELECT ?x WHERE { " ROWS_PATTERN "FILTER(MD5(STRUUID()) < \"8\") }",

  "SELECT ?x WHERE { " ROWS_PATTERN
  "OPTIONAL { VALUES ?z { 0 } FILTER(MD5(STR(UUID())) < \"8\") } "
  "FILTER(BOUND(?z)) }",
  "SELECT ?x WHERE { " ROWS_PATTERN
  "OPTIONAL { VALUES ?z { 0 } FILTER(MD5(STRUUID()) < \"8\") } "
  "FILTER(BOUND(?z)) }",

  "SELECT ?x ?y WHERE { " ROWS_PATTERN "} "
  "GROUP BY ?x ?y HAVING(MD5(STR(UUID())) < \"8\")",
  "SELECT ?x ?y WHERE { " ROWS_PATTERN "} "
  "GROUP BY ?x ?y HAVING(MD5(STRUUID()) < \"8\")",
  NULL
};

/* MD5() is needed since time-based UUIDs are made in sorted order */
static const char* const order_queries[] = {
  "SELECT ?x ?y WHERE { " ROWS_PATTERN "} ORDER BY MD5(STR(UUID()))",
  "SELECT ?x ?y WHERE { " ROWS_PATTERN "} ORDER BY MD5(STRUUID())",
  NULL
};

static const char* const rand_query =
  "SELECT (RAND() AS ?a) (RAND() AS ?b) WHERE { " ROWS_PATTERN "}";

/* The same with UUIDs made for each row before its RAND() values */
static const char* const rand_uuid_query =
  "SELECT (RAND() AS ?a) (RAND() AS ?b) WHERE { " ROWS_PATTERN
  "BIND(UUID() AS ?u) BIND(STRUUID() AS ?v) }";

static const char* const duplicate_query =
  "SELECT ?u WHERE { BIND(STRUUID() AS ?u) }";


static int
hex_value(char c)
{
  static const char digits[] = "0123456789abcdef";
  const char* p = c ? strchr(digits, c) : NULL;

  return p ? RASQAL_GOOD_CAST(int, p - digits) : -1;
}


/* Check one UUID and add it to the set; returns NULL or the failure */
static const char*
add_uuid(uuid_set* set, const char* uuid)
{
  int version = 0;
  int digit = 0;
  int i;

  if(set->count >= MAX_UUIDS)
    return "too many UUIDs";
  if(strlen(uuid) != UUID_LEN)
    return "malformed UUID";
  if(!strcmp(uuid, NIL_UUID))
    return "nil UUID";

  for(i = 0; i < UUID_LEN; i++) {
    int value;

    if(i == 8 || i == 13 || i == 18 || i == 23) {
      if(uuid[i] != '-')
        return "malformed UUID";
      continue;
    }

    value = hex_value(uuid[i]);
    if(value < 0)
      return "malformed UUID";

    if(digit == VERSION_DIGIT) {
      version = value;
      if(!((1 << version) & ALLOWED_VERSIONS))
        return "wrong UUID version";
    }
    if(digit == VARIANT_DIGIT && (value & 0xC) != 0x8)
      return "wrong UUID variant";

    set->all_set[digit] &= value;
    set->any_set[digit] |= value;
    digit++;
  }

  for(i = 0; i < set->count; i++) {
    if(!strcmp(set->uuids[i], uuid))
      return "repeated UUID";
  }

  memcpy(set->uuids[set->count++], uuid, UUID_LEN + 1);
  if(version == RANDOM_VERSION)
    set->random_count++;
  return NULL;
}


/* Check one result value and add its UUID to the set; returns NULL or the
 * failure
 */
static const char*
check_value(uuid_set* set, rasqal_literal* l, int want_uri)
{
  const char* str;

  if(!l)
    return "unbound value";
  if((rasqal_literal_get_rdf_term_type(l) == RASQAL_LITERAL_URI) != want_uri)
    return want_uri ? "value that is not a URI" : "value that is a URI";

  str = RASQAL_GOOD_CAST(const char*, rasqal_literal_as_string(l));
  if(!str)
    return "value with no string";

  if(want_uri) {
    if(strncmp(str, URI_PREFIX, URI_PREFIX_LEN))
      return "URI without the " URI_PREFIX " prefix";
    str += URI_PREFIX_LEN;
  }

  return add_uuid(set, str);
}


/* Check all the values in a row of a value query */
static const char*
check_values_row(rasqal_query_results* results, void* user_data)
{
  uuid_set* set = (uuid_set*)user_data;
  int i;

  for(i = 0; i < COLUMNS; i++) {
    rasqal_literal* l = rasqal_query_results_get_binding_value(results, i);
    const char* failure = check_value(set, l, i < 2);

    if(failure) {
      const unsigned char* str = l ? rasqal_literal_as_string(l) : NULL;

      fprintf(stderr, "column %d value is '%s'\n", i,
              str ? RASQAL_GOOD_CAST(const char*, str) : "NULL");
      return failure;
    }
  }

  return NULL;
}


/* Record which row this is */
static const char*
record_order_row(rasqal_query_results* results, void* user_data)
{
  row_order* order = (row_order*)user_data;
  int i;

  for(i = 0; i < 2; i++) {
    rasqal_literal* l = rasqal_query_results_get_binding_value(results, i);
    const unsigned char* str = l ? rasqal_literal_as_string(l) : NULL;

    if(!str)
      return "unbound value";
    if(order->count >= ROWS * 2)
      return "too many rows";
    order->digits[order->count++] = RASQAL_GOOD_CAST(char, str[0]);
  }

  return NULL;
}


/* Record the RAND() values of this row */
static const char*
record_rand_row(rasqal_query_results* results, void* user_data)
{
  rand_values* rands = (rand_values*)user_data;
  int i;

  for(i = 0; i < RAND_COLUMNS; i++) {
    rasqal_literal* l = rasqal_query_results_get_binding_value(results, i);
    int error = 0;

    if(!l)
      return "unbound value";
    if(rands->count >= MAX_RANDS)
      return "too many rows";
    rands->values[rands->count++] = rasqal_literal_as_double(l, &error);
    if(error)
      return "value that is not a number";
  }

  return NULL;
}


/* Copy the string value of a row into a buffer of UUID_LEN + 1 chars */
static const char*
copy_uuid_row(rasqal_query_results* results, void* user_data)
{
  rasqal_literal* l = rasqal_query_results_get_binding_value(results, 0);
  const unsigned char* str = l ? rasqal_literal_as_string(l) : NULL;

  if(!str)
    return "unbound value";
  if(strlen(RASQAL_GOOD_CAST(const char*, str)) != UUID_LEN)
    return "malformed UUID";

  memcpy(user_data, str, UUID_LEN + 1);
  return NULL;
}


/* Every bit except the version and variant must be seen as both 0 and 1 */
static int
check_random_bits(uuid_set* set)
{
  int digit;

  for(digit = 0; digit < UUID_DIGITS; digit++) {
    int fixed = 0;
    int varying = 0xF;

    if(digit == VERSION_DIGIT) {
      fixed = RANDOM_VERSION;
      varying = 0;
    } else if(digit == VARIANT_DIGIT) {
      fixed = 0x8;
      varying = 0x3;
    }

    if(set->all_set[digit] != fixed ||
       set->any_set[digit] != (fixed | varying)) {
      fprintf(stderr, "digit %d has bits that never change\n", digit);
      return 1;
    }
  }

  return 0;
}


/* Execute a prepared query, passing each row to the handler if there is
 * one. Returns the number of rows or < 0 on failure.
 */
static int
execute_query(rasqal_query* query, row_handler handler, void* user_data)
{
  rasqal_query_results* results;
  int rows = 0;

  results = rasqal_query_execute(query);
  if(!results)
    return -1;

  while(!rasqal_query_results_finished(results)) {
    const char* failure = handler ? handler(results, user_data) : NULL;

    if(failure) {
      fprintf(stderr, "row %d has %s\n", rows, failure);
      rows = -1;
      break;
    }

    rows++;
    if(rasqal_query_results_next(results))
      break;
  }

  rasqal_free_query_results(results);
  return rows;
}


/* Prepare a query, first setting the randSeed feature if seed is not 0 */
static rasqal_query*
new_seeded_query(rasqal_world* world, const char* query_string, int seed)
{
  rasqal_query* query = rasqal_new_query(world, "sparql", NULL);

  if(!query)
    return NULL;

  if((seed && rasqal_query_set_feature(query, RASQAL_FEATURE_RAND_SEED,
                                       seed)) ||
     rasqal_query_prepare(query,
                          RASQAL_GOOD_CAST(const unsigned char*, query_string),
                          NULL)) {
    rasqal_free_query(query);
    query = NULL;
  }

  return query;
}


static rasqal_query*
new_prepared_query(rasqal_world* world, const char* query_string)
{
  return new_seeded_query(world, query_string, 0);
}


/* Prepare and execute a new query with the given seed; returns non-0
 * unless it gives the expected number of rows
 */
static int
run_seeded_query(rasqal_world* world, const char* query_string, int seed,
                 int expected_rows, row_handler handler, void* user_data)
{
  rasqal_query* query = new_seeded_query(world, query_string, seed);
  int rows;

  if(!query)
    return 1;

  rows = execute_query(query, handler, user_data);
  rasqal_free_query(query);

  if(rows == expected_rows)
    return 0;

  if(rows >= 0)
    fprintf(stderr, "returned %d rows, expected %d\n", rows, expected_rows);
  return 1;
}


/* Every value must differ, across calls, rows and executions */
static int
test_values(rasqal_world* world, const char* query_string)
{
  rasqal_query* query;
  uuid_set* set;
  int failed = 1;
  int i;

  set = RASQAL_CALLOC(uuid_set*, 1, sizeof(*set));
  if(!set)
    return 1;
  for(i = 0; i < UUID_DIGITS; i++)
    set->all_set[i] = 0xF;

  query = new_prepared_query(world, query_string);
  if(!query)
    goto tidy;

  for(i = 0; i < EXECUTIONS; i++) {
    int rows = execute_query(query, check_values_row, set);

    if(rows != ROWS) {
      if(rows >= 0)
        fprintf(stderr, "returned %d rows, expected %d\n", rows, ROWS);
      goto tidy;
    }
  }

  /* The bits of time-based UUIDs are not expected to vary */
  if(set->random_count == set->count)
    failed = check_random_bits(set);
  else
    failed = 0;

  tidy:
  if(query)
    rasqal_free_query(query);
  RASQAL_FREE(uuid_set*, set);
  return failed;
}


/* A filter evaluated once for the query passes either no rows or all of
 * them. Evaluated for each row, the chance of that is 1 in 2^63.
 */
static int
test_filter(rasqal_world* world, const char* query_string)
{
  rasqal_query* query;
  int rows;

  query = new_prepared_query(world, query_string);
  if(!query)
    return 1;

  rows = execute_query(query, NULL, NULL);
  rasqal_free_query(query);

  if(rows > 0 && rows < ROWS)
    return 0;

  fprintf(stderr, "filter passed %d of %d rows\n", rows, ROWS);
  return 1;
}


/* A sort key evaluated once for the query gives every execution the same
 * order. Evaluated for each row, the chance of that is 1 in 64!.
 */
static int
test_order(rasqal_world* world, const char* query_string)
{
  rasqal_query* query;
  row_order orders[2];
  int failed = 1;
  int i;

  memset(orders, 0, sizeof(orders));

  query = new_prepared_query(world, query_string);
  if(!query)
    return 1;

  for(i = 0; i < 2; i++) {
    if(execute_query(query, record_order_row, &orders[i]) != ROWS)
      goto tidy;
  }

  failed = !memcmp(orders[0].digits, orders[1].digits,
                   sizeof(orders[0].digits));
  if(failed)
    fprintf(stderr, "two executions returned rows in the same order\n");

  tidy:
  rasqal_free_query(query);
  return failed;
}


/* Two queries with the same randSeed must not share any UUIDs */
static int
test_seeded_values(rasqal_world* world, const char* query_string)
{
  uuid_set* set;
  int failed = 0;
  int i;

  set = RASQAL_CALLOC(uuid_set*, 1, sizeof(*set));
  if(!set)
    return 1;

  /* The set has space for EXECUTIONS results and rejects repeats */
  for(i = 0; i < EXECUTIONS && !failed; i++)
    failed = run_seeded_query(world, query_string, RAND_SEED, ROWS,
                              check_values_row, set);

  RASQAL_FREE(uuid_set*, set);
  return failed;
}


/* The randSeed fixes the RAND() values, whether or not UUIDs are made */
static int
test_seeded_rand(rasqal_world* world)
{
  rand_values* first;
  rand_values* other;
  int failed = 1;

  first = RASQAL_CALLOC(rand_values*, 2, sizeof(*first));
  if(!first)
    return 1;
  other = first + 1;

  if(run_seeded_query(world, rand_query, RAND_SEED, ROWS,
                      record_rand_row, first) ||
     run_seeded_query(world, rand_query, RAND_SEED, ROWS,
                      record_rand_row, other))
    goto tidy;
  if(memcmp(first, other, sizeof(*first))) {
    fprintf(stderr, "RAND() values differ for the same randSeed\n");
    goto tidy;
  }

  other->count = 0;
  if(run_seeded_query(world, rand_uuid_query, RAND_SEED, ROWS,
                      record_rand_row, other))
    goto tidy;
  if(memcmp(first, other, sizeof(*first))) {
    fprintf(stderr, "RAND() values are changed by making UUIDs\n");
    goto tidy;
  }

  /* Check that the values do depend on the seed */
  other->count = 0;
  if(run_seeded_query(world, rand_query, RAND_SEED + 1, ROWS,
                      record_rand_row, other))
    goto tidy;
  if(!memcmp(first, other, sizeof(*first))) {
    fprintf(stderr, "RAND() values are the same for another randSeed\n");
    goto tidy;
  }

  failed = 0;

  tidy:
  RASQAL_FREE(rand_values*, first);
  return failed;
}


static int
compare_uuids(const void* a, const void* b)
{
  return memcmp(a, b, UUID_LEN + 1);
}


/* Many queries with the same randSeed must not give a UUID twice */
static int
test_duplicates(rasqal_world* world)
{
  const size_t size = UUID_LEN + 1;
  char* uuids;
  int duplicates = 0;
  int failed = 1;
  int i;

  uuids = RASQAL_CALLOC(char*, DUPLICATE_QUERIES, size);
  if(!uuids)
    return 1;

  for(i = 0; i < DUPLICATE_QUERIES; i++) {
    if(run_seeded_query(world, duplicate_query, RAND_SEED, 1, copy_uuid_row,
                        uuids + RASQAL_GOOD_CAST(size_t, i) * size))
      goto tidy;
  }

  qsort(uuids, DUPLICATE_QUERIES, size, compare_uuids);
  for(i = 1; i < DUPLICATE_QUERIES; i++) {
    const char* uuid = uuids + RASQAL_GOOD_CAST(size_t, i) * size;

    if(!compare_uuids(uuid - size, uuid))
      duplicates++;
  }

  failed = (duplicates > 0);
  if(failed)
    fprintf(stderr, "%d duplicate UUIDs from %d queries\n", duplicates,
            DUPLICATE_QUERIES);

  tidy:
  RASQAL_FREE(char*, uuids);
  return failed;
}


int
main(int argc, char *argv[])
{
  const char *program = rasqal_basename(argv[0]);
  rasqal_world* world;
  int failures = 0;
  int i;

  world = rasqal_new_world();
  if(!world || rasqal_world_open(world)) {
    fprintf(stderr, "%s: rasqal_world init failed\n", program);
    if(world)
      rasqal_free_world(world);
    return 1;
  }

  for(i = 0; value_queries[i]; i++) {
    if(test_values(world, value_queries[i])) {
      fprintf(stderr, "%s: FAILED query %s\n", program, value_queries[i]);
      failures++;
    }

    if(test_seeded_values(world, value_queries[i])) {
      fprintf(stderr, "%s: FAILED with a fixed randSeed, query %s\n",
              program, value_queries[i]);
      failures++;
    }
  }

  if(test_seeded_rand(world)) {
    fprintf(stderr, "%s: FAILED RAND() with a fixed randSeed\n", program);
    failures++;
  }

  if(test_duplicates(world)) {
    fprintf(stderr, "%s: FAILED duplicate check\n", program);
    failures++;
  }

  for(i = 0; filter_queries[i]; i++) {
    if(test_filter(world, filter_queries[i])) {
      fprintf(stderr, "%s: FAILED query %s\n", program, filter_queries[i]);
      failures++;
    }
  }

  for(i = 0; order_queries[i]; i++) {
    if(test_order(world, order_queries[i])) {
      fprintf(stderr, "%s: FAILED query %s\n", program, order_queries[i]);
      failures++;
    }
  }

  rasqal_free_world(world);

  return failures;
}

#endif
