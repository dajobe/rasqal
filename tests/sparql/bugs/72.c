/* -*- Mode: c; c-basic-offset: 2 -*-
 *
 * 72.c - Regression tests for issue #72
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

const regression_test tests_72[] = {
  { "Both UNION branches retain the graph name", NAMED_GRAPH_QUERY,
    "graph-a.ttl",
    SELECT_QUERY("?g ?v", "{ GRAPH ?g { { :a :p ?v } UNION { :a :q ?v } } } "
                 "ORDER BY ?v"),
    "?g\t?v\n<http://example.org/graph>\t1\n<http://example.org/graph>\t2\n" },
  { "Right-only matches use the current graph", GRAPH_PAIR_QUERY, NULL,
    SELECT_QUERY("?g ?v", "{ GRAPH ?g { { :a :q ?v } UNION { ?s :p ?v } } } "
                 "ORDER BY ?v"),
    "?g\t?v\n<http://example.org/graph>\t1\n<http://example.org/graph>\t2\n"
    "<http://example.org/other>\t4\n" },
  { "UNION keeps branch-only variables separate", NAMED_GRAPH_QUERY,
    "graph-a.ttl",
    SELECT_QUERY("?x ?y", "{ GRAPH :graph { { :a :p ?x } UNION { :a :q ?y } } } "
                 "ORDER BY ?y"),
    "?x\t?y\n1\t\n\t2\n" },
  TEST_END
};
