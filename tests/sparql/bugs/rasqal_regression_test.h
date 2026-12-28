/* -*- Mode: c; c-basic-offset: 2 -*-
 *
 * rasqal_regression_test.h - SPARQL regression test tables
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
 */

#ifndef RASQAL_REGRESSION_TEST_H
#define RASQAL_REGRESSION_TEST_H

#include <stddef.h>

typedef enum {
  INLINE_QUERY,
  INVALID_QUERY, /* prepare fails with one error containing expected */
  NAMED_GRAPH_QUERY,
  TWO_NAMED_GRAPHS_QUERY,
  GRAPH_PAIR_QUERY, /* graph-a.ttl as :graph, graph-b.ttl as :other */
  SELF_GRAPH_QUERY, /* g1.ttl and g2.ttl named by their own IRIs */
  REVERSED_SELF_GRAPH_QUERY, /* same graphs in reverse order */
  DEFAULT_AND_NAMED_QUERY, /* test data plus graph-a.ttl as :graph */
  WRITTEN_QUERY, /* execute the query after writing and reparsing it */
  FILE_QUERY
} regression_kind;

typedef struct {
  const char* name;
  regression_kind kind;
  const char* data;
  const char* query;
  const char* expected;
  /* WRITTEN_QUERY: VALUES blocks as <variables>x<rows>; in order with
   * "trailing " before the one that follows the WHERE clause */
  const char* values;
  int line; /* INVALID_QUERY: line of the error or 0 to not check it */
} regression_test;

#define TEST_END { NULL, INLINE_QUERY, NULL, NULL, NULL, NULL, 0 }

/* Exercise both projection paths against the same exact TSV, including
 * the header when no solutions are returned. */
#define SELECT_QUERY(columns, body) \
  "PREFIX : <http://example.org/> SELECT " columns " WHERE " body

#define BOTH(name, columns, body, tsv) \
  { name " (*)", INLINE_QUERY, "38-data.ttl", SELECT_QUERY("*", body), tsv }, \
  { name, INLINE_QUERY, "38-data.ttl", SELECT_QUERY(columns, body), tsv }

#define EXPLICIT(name, columns, body, tsv) \
  { name, INLINE_QUERY, "38-data.ttl", SELECT_QUERY(columns, body), tsv }

#define NAMED(name, columns, body, tsv) \
  { name " (*)", NAMED_GRAPH_QUERY, "38-data.ttl", SELECT_QUERY("*", body), tsv }, \
  { name, NAMED_GRAPH_QUERY, "38-data.ttl", SELECT_QUERY(columns, body), tsv }

extern const regression_test tests_38[];
extern const regression_test tests_38_aliases[];
extern const regression_test tests_48[];
extern const regression_test tests_49[];
extern const regression_test tests_50[];
extern const regression_test tests_51[];
extern const regression_test tests_52[];
extern const regression_test tests_53[];
extern const regression_test tests_54[];
extern const regression_test tests_55[];
extern const regression_test tests_56[];
extern const regression_test tests_57[];
extern const regression_test tests_61[];
extern const regression_test tests_62[];
extern const regression_test tests_65[];
extern const regression_test tests_66[];
extern const regression_test tests_67[];
extern const regression_test tests_68[];
extern const regression_test tests_69[];
extern const regression_test tests_70[];
extern const regression_test tests_71[];
extern const regression_test tests_72[];
extern const regression_test tests_73[];
extern const regression_test tests_74[];
extern const regression_test tests_75[];
extern const regression_test tests_76[];
extern const regression_test tests_86[];
extern const regression_test tests_87[];
extern const regression_test tests_89[];
extern const regression_test tests_90[];
extern const regression_test tests_91[];
extern const regression_test tests_92[];
extern const regression_test tests_93[];
extern const regression_test tests_94[];
extern const regression_test tests_95[];
extern const regression_test tests_96[];
extern const regression_test tests_97[];
extern const regression_test tests_98[];
extern const regression_test tests_99[];
extern const regression_test tests_100[];
extern const regression_test tests_100_style_warnings[];
extern const regression_test tests_103[];
extern const regression_test tests_104[];
extern const regression_test tests_107[];
extern const regression_test tests_116[];
extern const regression_test tests_119[];
extern const regression_test tests_122[];
extern const regression_test tests_145[];
extern const regression_test tests_146[];
extern const regression_test tests_190[];
extern const regression_test tests_191[];

#endif
