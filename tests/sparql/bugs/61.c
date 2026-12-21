/* -*- Mode: c; c-basic-offset: 2 -*-
 *
 * 61.c - Regression tests for issue #61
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

const regression_test tests_61[] = {
  EXPLICIT("projection allocates per solution including duplicates",
           "(COUNT(DISTINCT ?b) AS ?count)",
           "{ { SELECT (BNODE(\"x\") AS ?b) WHERE { VALUES ?n { 1 1 2 } } } }",
           "?count\n3\n"),
  EXPLICIT("BIND allocates fresh nodes on join reset",
           "(COUNT(DISTINCT ?b) AS ?count)",
           "{ { VALUES ?a { 1 2 } } { VALUES ?n { 1 1 } "
           "BIND(BNODE(\"x\") AS ?b) } }",
           "?count\n4\n"),
  EXPLICIT("BIND and projection share keys within each solution",
           "(IF(sameTerm(?a, ?b) && sameTerm(?a, BNODE(\"x\")) && "
           "!sameTerm(?a, BNODE(\"y\")), 1, 0) AS ?ok)",
           "{ VALUES ?s { \"x\" \"x\" } BIND(BNODE(?s) AS ?a) "
           "BIND(BNODE(\"x\") AS ?b) }",
           "?ok\n1\n1\n"),
  EXPLICIT("zero argument calls are always fresh",
           "(IF(isBlank(?a) && !sameTerm(?a, BNODE()) && "
           "!sameTerm(BNODE(), BNODE()), 1, 0) AS ?ok)",
           "{ VALUES ?n { 1 2 } BIND(BNODE() AS ?a) }",
           "?ok\n1\n1\n"),
  EXPLICIT("OPTIONAL condition shares nodes within a candidate",
           "?n ?v",
           "{ VALUES ?n { 1 2 } OPTIONAL { VALUES ?v { 3 } "
           "FILTER(sameTerm(BNODE(\"x\"), BNODE(\"x\"))) } } ORDER BY ?n",
           "?n\t?v\n1\t3\n2\t3\n"),
  EXPLICIT("aggregate argument shares nodes within each solution",
           "(SUM(IF(sameTerm(BNODE(\"x\"), BNODE(\"x\")), 1, 0)) AS ?n)",
           "{ VALUES ?v { 1 2 } }",
           "?n\n2\n"),
  EXPLICIT("unmatched OPTIONAL retains the left solution",
           "(IF(sameTerm(?a, BNODE(\"x\")), 1, 0) AS ?ok)",
           "{ VALUES ?n { 1 } BIND(BNODE(\"x\") AS ?a) "
           "OPTIONAL { VALUES ?n { 9 } } }",
           "?ok\n1\n"),
  EXPLICIT("MINUS retains the surviving solution",
           "(IF(sameTerm(?a, BNODE(\"x\")), 1, 0) AS ?ok)",
           "{ VALUES ?n { 1 } BIND(BNODE(\"x\") AS ?a) "
           "MINUS { VALUES ?n { 2 } } }",
           "?ok\n1\n"),
  EXPLICIT("subquery exports values but not BNODE keys",
           "(IF(sameTerm(?a, BNODE(\"x\")), 1, 0) AS ?same)",
           "{ { SELECT (BNODE(\"x\") AS ?a) WHERE { VALUES ?n { 1 } } } }",
           "?same\n0\n"),
  EXPLICIT("sorted subquery replay isolates each projection",
           "?n (IF(sameTerm(?a, ?b), 1, 0) AS ?same)",
           "{ { VALUES ?n { 1 2 } } { SELECT ?v ?a (BNODE(\"x\") AS ?b) "
           "WHERE { { SELECT ?v ?a WHERE { VALUES ?v { 3 } "
           "BIND(BNODE(\"x\") AS ?a) } ORDER BY ?v } } } } ORDER BY ?n",
           "?n\t?same\n1\t0\n2\t0\n"),
  EXPLICIT("EXISTS has a separate BNODE scope",
           "?n",
           "{ VALUES ?n { 1 } BIND(BNODE(\"x\") AS ?a) "
           "FILTER EXISTS { FILTER(!sameTerm(?a, BNODE(\"x\")) && "
           "sameTerm(BNODE(\"x\"), BNODE(\"x\"))) } }",
           "?n\n1\n"),
  EXPLICIT("NOT EXISTS sees a fresh node for an outer key",
           "(IF((NOT EXISTS { FILTER(sameTerm(?a, BNODE(\"x\"))) }) = "
           "(NOT EXISTS { FILTER(sameTerm(?a, BNODE())) }), 1, 0) AS ?ok)",
           "{ VALUES ?n { 1 } BIND(BNODE(\"x\") AS ?a) }",
           "?ok\n1\n"),
  EXPLICIT("a filter cannot add keys to a replayed sorted row",
           "(COUNT(DISTINCT ?b) AS ?count)",
           "{ { VALUES ?k { 1 2 } } { SELECT ?n (BNODE('x') AS ?b) WHERE { "
           "{ SELECT ?n WHERE { VALUES ?n { 3 } } ORDER BY ?n } "
           "FILTER(isBlank(BNODE('x'))) } } }",
           "?count\n2\n"),
  EXPLICIT("different aggregates share keys for the same input row",
           "(IF(sameTerm(SAMPLE(BNODE('x')), MIN(BNODE('x'))), 1, 0) AS ?ok)",
           "{ VALUES ?n { 1 } }",
           "?ok\n1\n"),
  { "constant GRAPH preserves the inner SELECT scope",
    NAMED_GRAPH_QUERY, "38-data.ttl",
    SELECT_QUERY("(IF(sameTerm(?a, ?b) && !sameTerm(?b, BNODE('x')), "
                 "1, 0) AS ?ok)",
                 "{ GRAPH :graph { { SELECT ?a (BNODE('x') AS ?b) WHERE { "
                 "VALUES ?n { 1 } BIND(BNODE('x') AS ?a) } } } }"),
    "?ok\n1\n" },
  EXPLICIT("sorted and sliced subquery exports values without private keys",
           "?n (IF(sameTerm(?a, BNODE('x')), 1, 0) AS ?same)",
           "{ VALUES ?n { 1 2 } { SELECT ?a WHERE { VALUES ?v { 3 4 } "
           "BIND(BNODE('x') AS ?a) } ORDER BY ?v LIMIT 1 } } ORDER BY ?n",
           "?n\t?same\n1\t0\n2\t0\n"),
  TEST_END
};
