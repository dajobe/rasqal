/* -*- Mode: c; c-basic-offset: 2 -*-
 *
 * 69.c - Regression tests for issue #69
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

const regression_test tests_69[] = {
  { "Directly nested constant GRAPH keeps the innermost origin",
    GRAPH_PAIR_QUERY, NULL,
    SELECT_QUERY("?s", "{ GRAPH :graph { GRAPH :other { ?s :p ?v } } }"),
    "?s\n<http://example.org/b>\n" },
  { "Nested constant GRAPH keeps its own triples", GRAPH_PAIR_QUERY, NULL,
    SELECT_QUERY("?s ?t", "{ GRAPH :graph { ?s :p ?v "
                 "GRAPH :other { ?t :p ?w } } }"),
    "?s\t?t\n<http://example.org/a>\t<http://example.org/b>\n" },
  { "Inner GRAPH leaves surrounding expressions and triples in scope",
    GRAPH_PAIR_QUERY, NULL,
    SELECT_QUERY("?v ?w ?x", "{ GRAPH :graph { GRAPH :other { ?t :p ?w "
                 "BIND(IF(EXISTS { :b :p 4 }, 1, 0) AS ?x) } "
                 "?s :p ?v FILTER EXISTS { :a :q 2 } } }"),
    "?v\t?w\t?x\n1\t4\t1\n" },
  { "Variable GRAPH changes only the outer origin", GRAPH_PAIR_QUERY, NULL,
    SELECT_QUERY("?v ?w", "{ GRAPH ?g { ?s :p ?v "
                 "GRAPH :other { ?t :p ?w } } } ORDER BY ?v"),
    "?v\t?w\n1\t4\n4\t4\n" },
  { "Nested variable GRAPH starts with its own first graph",
    GRAPH_PAIR_QUERY, NULL,
    SELECT_QUERY("?g ?v ?w", "{ GRAPH :other { GRAPH ?g { ?t :p ?w } "
                 "?s :p ?v } } ORDER BY ?g"),
    "?g\t?v\t?w\n<http://example.org/graph>\t4\t1\n"
    "<http://example.org/other>\t4\t4\n" },
  { "Nested variable graphs iterate independently", GRAPH_PAIR_QUERY, NULL,
    SELECT_QUERY("?v ?w", "{ GRAPH ?g { ?s :p ?v "
                 "GRAPH ?h { ?t :p ?w } } } ORDER BY ?v ?w"),
    "?v\t?w\n1\t1\n1\t4\n4\t1\n4\t4\n" },
  TEST_END
};
