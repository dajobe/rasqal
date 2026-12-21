/* -*- Mode: c; c-basic-offset: 2 -*-
 *
 * 68.c - Regression tests for issue #68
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

#define GRAPH_FILTER(name, pattern, expected) \
  { name, GRAPH_PAIR_QUERY, NULL, \
    SELECT_QUERY("?s", "{ GRAPH :graph { ?s :p ?v FILTER EXISTS { " \
                 pattern " } } }"), "?s\n" expected }

#define MATCH_A "<http://example.org/a>\n"

const regression_test tests_68[] = {
  { "Nested FILTER resolves a relative IRI against BASE", INLINE_QUERY,
    "graph-a.ttl",
    "BASE <http://example.org/> SELECT ?s WHERE { ?s <p> ?v "
    "FILTER EXISTS { FILTER(IRI(\"a\") = <a>) } }",
    "?s\n" MATCH_A },
  GRAPH_FILTER("Nested FILTER compares integer and decimal values",
               "FILTER(?v = 1.0)", MATCH_A),
  GRAPH_FILTER("Nested FILTER rejects a different decimal value",
               "FILTER(?v = 2.0)", ""),
  { "Nested FILTER error leaves outer bindings intact", GRAPH_PAIR_QUERY, NULL,
    SELECT_QUERY("?s ?v", "{ GRAPH :graph { ?s :p ?v "
                 "FILTER(!EXISTS { FILTER(1 / (?v - 1) > 0) } && ?v = 1) } }"),
    "?s\t?v\n<http://example.org/a>\t1\n" },
  GRAPH_FILTER("Inner GRAPH leaves the next EXISTS filter in the outer graph",
               "GRAPH :other { :b :p 4 } FILTER EXISTS { :a :r 3 }", MATCH_A),
  GRAPH_FILTER("Inner GRAPH overrides the origin for a nested FILTER",
               "GRAPH :other { :b :p 4 FILTER EXISTS { :b :p 4 } }", MATCH_A),
  GRAPH_FILTER("Nested EXISTS with ground triples",
               ":a :q 2 FILTER EXISTS { :a :r 3 }", MATCH_A),
  GRAPH_FILTER("Nested EXISTS with variables",
               "?x :q ?y FILTER EXISTS { ?z :r ?w }", MATCH_A),
  GRAPH_FILTER("Nested EXISTS without a preceding triple",
               "FILTER EXISTS { :a :r 3 }", MATCH_A),
  GRAPH_FILTER("Nested NOT EXISTS sees the active graph",
               ":a :q 2 FILTER NOT EXISTS { :a :r 3 }", ""),
  GRAPH_FILTER("Nested NOT EXISTS ignores the other graph",
               ":a :q 2 FILTER NOT EXISTS { :b :p 4 }", MATCH_A),
  { "NOT EXISTS excludes a matching nested filter", GRAPH_PAIR_QUERY, NULL,
    SELECT_QUERY("?s", "{ GRAPH :graph { ?s :p ?v FILTER NOT EXISTS { "
                 ":a :q 2 FILTER EXISTS { :a :r 3 } } } }"),
    "?s\n" },
  { "NOT EXISTS keeps a row when the nested filter fails", GRAPH_PAIR_QUERY, NULL,
    SELECT_QUERY("?s", "{ GRAPH :graph { ?s :p ?v FILTER NOT EXISTS { "
                 ":a :q 2 FILTER EXISTS { :b :p 4 } } } }"),
    "?s\n" MATCH_A },
  GRAPH_FILTER("Flat EXISTS in a named graph", ":a :q 2 . :a :r 3", MATCH_A),
  { "Nested EXISTS in the default graph", INLINE_QUERY, "graph-a.ttl",
    SELECT_QUERY("?s", "{ ?s :p ?v FILTER EXISTS { :a :q 2 "
                 "FILTER EXISTS { :a :r 3 } } }"),
    "?s\n" MATCH_A },
  GRAPH_FILTER("Nested EXISTS finds a matching UNION branch",
               "FILTER EXISTS { { :b :p 4 } UNION { :a :r 3 } }", MATCH_A),
  GRAPH_FILTER("Nested NOT EXISTS rejects a matching UNION branch",
               "FILTER NOT EXISTS { { :b :p 4 } UNION { :a :r 3 } }", ""),
  GRAPH_FILTER("Nested NOT EXISTS accepts an unmatched UNION",
               "FILTER NOT EXISTS { { :b :p 4 } UNION { :a :r 4 } }", MATCH_A),
  GRAPH_FILTER("Nested EXISTS retains an unmatched OPTIONAL",
               "FILTER EXISTS { :a :q 2 OPTIONAL { :b :p 4 } }", MATCH_A),
  GRAPH_FILTER("Nested NOT EXISTS checks the required pattern",
               "FILTER NOT EXISTS { :a :q 2 OPTIONAL { :a :r 3 } }", ""),
  GRAPH_FILTER("An OPTIONAL match cannot replace a missing required triple",
               "FILTER NOT EXISTS { :b :p 4 OPTIONAL { :a :r 3 } }", MATCH_A),
  TEST_END
};
