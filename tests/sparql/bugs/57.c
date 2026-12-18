/* -*- Mode: c; c-basic-offset: 2 -*-
 *
 * 57.c - Regression tests for issue #57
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

const regression_test tests_57[] = {
  EXPLICIT("replay aggregate join under BIND", "?z ?n ?m",
           "{ { VALUES ?z { 1 2 } } { { SELECT (COUNT(*) AS ?n) "
           "{ ?x ?p ?h } } { VALUES ?v { 10 20 } } BIND(?v+1 AS ?m) } } "
           "ORDER BY ?z ?m",
           "?z\t?n\t?m\n1\t3\t11\n1\t3\t21\n2\t3\t11\n2\t3\t21\n"),
  { "replay aggregate join for each graph", TWO_NAMED_GRAPHS_QUERY,
    "38-data.ttl",
    "SELECT ?g ?n ?v { GRAPH ?g { { SELECT (COUNT(*) AS ?n) "
    "{ ?x ?p ?h } } { VALUES ?v { 10 20 } } } } ORDER BY ?g ?v",
    "?g\t?n\t?v\n"
    "<http://example.org/graph>\t3\t10\n"
    "<http://example.org/graph>\t3\t20\n"
    "<http://example.org/other>\t3\t10\n"
    "<http://example.org/other>\t3\t20\n" },
  EXPLICIT("trailing VALUES preserves duplicate aggregate results",
           "(COUNT(*) AS ?n)",
           "{ ?x ?p ?h } VALUES (?v ?w) { (10 1) (20 2) }",
           "?n\n3\n3\n"),
  EXPLICIT("inline VALUES contributes to the aggregate",
           "(COUNT(*) AS ?n)",
           "{ ?x ?p ?h VALUES (?v ?w) { (10 1) (20 2) } }",
           "?n\n6\n"),
  EXPLICIT("empty trailing VALUES removes the aggregate result",
           "(COUNT(*) AS ?n)", "{ ?x ?p ?h } VALUES ?v {}",
           "?n\n"),
  EXPLICIT("trailing VALUES after HAVING before SELECT expressions",
           "?x (COUNT(*) AS ?n) (?v + 1 AS ?w)",
           "{ ?x ?p ?h } GROUP BY ?x HAVING(COUNT(*) > 1) "
           "ORDER BY ?w VALUES ?v { 2 1 }",
           "?x\t?n\t?w\n"
           "<http://example.org/a>\t2\t2\n"
           "<http://example.org/a>\t2\t3\n"),
  EXPLICIT("trailing VALUES with empty WHERE", "(?v + 1 AS ?w)",
           "{} ORDER BY ?w VALUES ?v { 2 1 }",
           "?w\n2\n3\n"),
  TEST_END
};
