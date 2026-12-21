/* -*- Mode: c; c-basic-offset: 2 -*-
 *
 * 67.c - Regression tests for issue #67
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

#include "rasqal_regression_test.h"

#define GRAPH_EXPR(name, columns, pattern, modifiers, expected) \
  { name, NAMED_GRAPH_QUERY, "38-data.ttl", \
    SELECT_QUERY("*", "{ GRAPH :graph { { SELECT " columns \
                 " WHERE { " pattern " } " modifiers " } } }"), expected }, \
  { name " with FILTER", NAMED_GRAPH_QUERY, "38-data.ttl", \
    SELECT_QUERY("*", "{ GRAPH :graph { { SELECT " columns \
                 " WHERE { " pattern " FILTER(true) } " modifiers " } } }"), expected }

const regression_test tests_67[] = {
  { "BIND inside GRAPH preserves each graph's matches",
    GRAPH_PAIR_QUERY, NULL,
    SELECT_QUERY("?g ?s ?x",
                 "{ GRAPH ?g { ?s :p ?v BIND(1 AS ?x) } } ORDER BY ?g"),
    "?g\t?s\t?x\n"
    "<http://example.org/graph>\t<http://example.org/a>\t1\n"
    "<http://example.org/other>\t<http://example.org/b>\t1\n" },
  { "Chained BIND expressions use the current graph",
    GRAPH_PAIR_QUERY, NULL,
    SELECT_QUERY("?g ?x ?y",
                 "{ GRAPH ?g { ?s :p ?v "
                 "BIND(IF(EXISTS { ?s :q ?w }, ?v, 0) AS ?x) "
                 "BIND(IF(NOT EXISTS { ?s :q ?w }, ?v, ?x + 10) AS ?y) } } "
                 "ORDER BY ?g"),
    "?g\t?x\t?y\n"
    "<http://example.org/graph>\t1\t11\n"
    "<http://example.org/other>\t0\t4\n" },
  { "BIND uses the constant graph",
    GRAPH_PAIR_QUERY, NULL,
    SELECT_QUERY("?x", "{ GRAPH :graph { ?s :p ?v "
                 "BIND(IF(EXISTS { ?s :q ?w }, ?v + 1, 0) AS ?x) } }"),
    "?x\n2\n" },
  GRAPH_EXPR("HAVING in GRAPH", "?s (COUNT(*) AS ?n)", "?s :p ?v",
             "GROUP BY ?s HAVING(EXISTS { ?s :q ?w })",
             "?s\t?n\n<http://example.org/a>\t1\n"),
  GRAPH_EXPR("SUM in GRAPH", "(SUM(IF(EXISTS { ?s :q ?w },1,0)) AS ?n)", "?s ?p ?v",
             "", "?n\n2\n"),
  GRAPH_EXPR("GROUP BY in GRAPH", "(COUNT(*) AS ?n)", "?s ?p ?v",
             "GROUP BY IF(EXISTS { ?s :q ?w },1,0) ORDER BY ?n",
             "?n\n1\n2\n"),
  GRAPH_EXPR("ORDER BY in GRAPH", "?s", "?s ?p ?v",
             "ORDER BY DESC(IF(EXISTS { ?s :r ?w },1,0)) ?s LIMIT 1",
             "?s\n<http://example.org/b>\n"),
  TEST_END
};
