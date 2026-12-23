/* -*- Mode: c; c-basic-offset: 2 -*-
 *
 * 76.c - Regression tests for issue #76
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

#define SERVICE_ONE "SERVICE <76-one.srx> { ?s ?p ?v }"
#define GRAPH_ROWS "?g\t?v\n<http://example.org/g1.ttl>\t\"one\"\n" \
                   "<http://example.org/g2.ttl>\t\"one\"\n"

const regression_test tests_76[] = {
  { "Replay SERVICE for both graphs", SELF_GRAPH_QUERY, NULL,
    SELECT_QUERY("?g ?v", "{ GRAPH ?g { " SERVICE_ONE " } } ORDER BY ?g"),
    GRAPH_ROWS },
  { "Replay SERVICE in reverse graph order", REVERSED_SELF_GRAPH_QUERY, NULL,
    SELECT_QUERY("?g ?v", "{ GRAPH ?g { " SERVICE_ONE " } } ORDER BY ?g"),
    GRAPH_ROWS },
  { "Rebuild COUNT over SERVICE for each graph", SELF_GRAPH_QUERY, NULL,
    SELECT_QUERY("?g ?n", "{ GRAPH ?g { { SELECT (COUNT(*) AS ?n) WHERE { "
                 SERVICE_ONE " } } } } ORDER BY ?g"),
    "?g\t?n\n<http://example.org/g1.ttl>\t1\n<http://example.org/g2.ttl>\t1\n" },
  { "Join rewinds a sorted SERVICE within each graph", SELF_GRAPH_QUERY, NULL,
    SELECT_QUERY("?g ?x ?v", "{ GRAPH ?g { VALUES ?x { 1 2 } "
                 "{ SELECT ?v WHERE { " SERVICE_ONE " } ORDER BY ?v } "
                 "} } ORDER BY ?g ?x"),
    "?g\t?x\t?v\n<http://example.org/g1.ttl>\t1\t\"one\"\n"
    "<http://example.org/g1.ttl>\t2\t\"one\"\n"
    "<http://example.org/g2.ttl>\t1\t\"one\"\n"
    "<http://example.org/g2.ttl>\t2\t\"one\"\n" },
  { "LIMIT rewinds a partially read SERVICE", SELF_GRAPH_QUERY, NULL,
    SELECT_QUERY("?g ?v", "{ GRAPH ?g { { SELECT ?v WHERE { "
                 "SERVICE <76-two.srx> { ?s ?p ?v } } LIMIT 1 } } } ORDER BY ?g"),
    GRAPH_ROWS },
  { "Local triples change while SERVICE replays", SELF_GRAPH_QUERY, NULL,
    SELECT_QUERY("?g ?n", "{ GRAPH ?g { { SELECT (COUNT(*) AS ?n) WHERE { "
                 "?a :q ?b . " SERVICE_ONE " } } } } ORDER BY ?g"),
    "?g\t?n\n<http://example.org/g1.ttl>\t2\n<http://example.org/g2.ttl>\t1\n" },
  TEST_END
};
