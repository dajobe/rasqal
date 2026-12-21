/* -*- Mode: c; c-basic-offset: 2 -*-
 *
 * 70.c - Regression tests for issue #70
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

#define GRAPH_SUBQUERY(name, columns, subquery, expected) \
  { name, GRAPH_PAIR_QUERY, NULL, \
    SELECT_QUERY("?g " columns, "{ GRAPH ?g { { SELECT " subquery \
                 " } } } ORDER BY ?g"), expected }

#define SUBJECTS "?g\t?s\n<http://example.org/graph>\t<http://example.org/a>\n" \
                 "<http://example.org/other>\t<http://example.org/b>\n"

const regression_test tests_70[] = {
  GRAPH_SUBQUERY("Aggregates share BNODE keys and use the current graph", "?ok",
                 "(IF(sameTerm(SAMPLE(BNODE('x')), MIN(BNODE('x'))), "
                 "SUM(IF(EXISTS { ?s :q ?w }, 1, 0)), -1) AS ?ok) "
                 "WHERE { ?s :p ?v }",
                 "?g\t?ok\n<http://example.org/graph>\t1\n<http://example.org/other>\t0\n"),
  GRAPH_SUBQUERY("Sort each graph", "?s",
                 "?s WHERE { ?s :p ?v } ORDER BY ?s", SUBJECTS),
  GRAPH_SUBQUERY("Group each graph", "?s",
                 "?s WHERE { ?s :p ?v } GROUP BY ?s", SUBJECTS),
  GRAPH_SUBQUERY("Empty first sort does not hide later matches", "?s",
                 "?s WHERE { ?s :p 4 } ORDER BY ?s",
                 "?g\t?s\n<http://example.org/other>\t<http://example.org/b>\n"),
  GRAPH_SUBQUERY("Empty graph has no explicit groups", "?s ?n",
                 "?s (COUNT(*) AS ?n) WHERE { ?s :q ?v } GROUP BY ?s",
                 "?g\t?s\t?n\n<http://example.org/graph>\t<http://example.org/a>\t1\n"),
  GRAPH_SUBQUERY("Count an empty implicit group", "?n",
                 "(COUNT(*) AS ?n) WHERE { ?s :q ?v }",
                 "?g\t?n\n<http://example.org/graph>\t1\n<http://example.org/other>\t0\n"),
  GRAPH_SUBQUERY("Limit each sorted graph", "?v",
                 "?v WHERE { ?s ?p ?v } ORDER BY DESC(?v) LIMIT 1",
                 "?g\t?v\n<http://example.org/graph>\t3\n<http://example.org/other>\t4\n"),
  GRAPH_SUBQUERY("Count distinct values in each group", "?n",
                 "(COUNT(DISTINCT ?v) AS ?n) WHERE { ?s ?p ?v } GROUP BY ?s",
                 "?g\t?n\n<http://example.org/graph>\t3\n<http://example.org/other>\t1\n"),
  GRAPH_SUBQUERY("A limited group leaves no pending rows in the next graph",
                 "?s ?n", "?s (COUNT(*) AS ?n) WHERE { ?s ?p ?v } "
                 "GROUP BY ?s ?v LIMIT 1",
                 "?g\t?s\t?n\n<http://example.org/graph>\t<http://example.org/a>\t1\n"
                 "<http://example.org/other>\t<http://example.org/b>\t1\n"),
  /* Group by identity so the test does not depend on generated labels.
   * Recomputing on every join gives four groups, sharing across graphs one. */
  { "Replay one sampled blank node per graph", GRAPH_PAIR_QUERY, NULL,
    SELECT_QUERY("(COUNT(*) AS ?rows) (COUNT(DISTINCT ?g) AS ?graphs)",
                 "{ GRAPH ?g { VALUES ?x { 1 2 } "
                 "{ SELECT (SAMPLE(BNODE()) AS ?b) WHERE { ?s ?p ?v } } "
                 "} } GROUP BY ?b"),
    "?rows\t?graphs\n2\t1\n2\t1\n" },
  { "Replay sorted counts for each join within a graph", GRAPH_PAIR_QUERY, NULL,
    SELECT_QUERY("?x ?n", "{ GRAPH ?g { VALUES ?x { 1 2 } "
                 "{ SELECT (COUNT(*) AS ?n) WHERE { ?s ?p ?v } "
                 "ORDER BY ?n } } } ORDER BY ?g ?x"),
    "?x\t?n\n1\t3\n2\t3\n1\t1\n2\t1\n" },
  { "Replay distinct predicates within each graph", GRAPH_PAIR_QUERY, NULL,
    SELECT_QUERY("?g ?x ?n", "{ GRAPH ?g { VALUES ?x { 1 2 } "
                 "{ SELECT (COUNT(DISTINCT ?p) AS ?n) WHERE { ?s ?p ?v } } "
                 "} } ORDER BY ?g ?x"),
    "?g\t?x\t?n\n"
    "<http://example.org/graph>\t1\t3\n"
    "<http://example.org/graph>\t2\t3\n"
    "<http://example.org/other>\t1\t1\n"
    "<http://example.org/other>\t2\t1\n" },
  TEST_END
};
