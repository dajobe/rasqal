/* -*- Mode: c; c-basic-offset: 2 -*-
 *
 * 71.c - Regression tests for issue #71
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

const regression_test tests_71[] = {
  { "MINUS excludes a match in a constant graph", GRAPH_PAIR_QUERY, NULL,
    SELECT_QUERY("?s", "{ GRAPH :graph { ?s :p ?v MINUS { ?s :q ?w } } }"),
    "?s\n" },
  { "MINUS uses each active graph", GRAPH_PAIR_QUERY, NULL,
    SELECT_QUERY("?g ?s", "{ GRAPH ?g { ?s :p ?v MINUS { ?s :q ?w } } }"),
    "?g\t?s\n<http://example.org/other>\t<http://example.org/b>\n" },
  { "MINUS rechecks the same subject after switching graphs",
    GRAPH_PAIR_QUERY, NULL,
    SELECT_QUERY("?g ?s", "{ GRAPH ?g { VALUES ?s { :a } "
                 "MINUS { ?s :q ?w } } }"),
    "?g\t?s\n<http://example.org/other>\t<http://example.org/a>\n" },
  { "MINUS rebuilds an empty sorted right side in the next graph",
    GRAPH_PAIR_QUERY, NULL,
    SELECT_QUERY("?g ?s", "{ GRAPH ?g { VALUES ?s { :b } "
                 "MINUS { SELECT ?s WHERE { ?s :p 4 } ORDER BY ?s } } }"),
    "?g\t?s\n<http://example.org/graph>\t<http://example.org/b>\n" },
  { "MINUS respects a nested GRAPH on the right", GRAPH_PAIR_QUERY, NULL,
    SELECT_QUERY("?s", "{ GRAPH :graph { ?s :p ?v "
                 "MINUS { GRAPH :other { ?s :p ?w } } } }"),
    "?s\n<http://example.org/a>\n" },
  { "Replay MINUS within each graph", GRAPH_PAIR_QUERY, NULL,
    SELECT_QUERY("?g ?x ?s", "{ GRAPH ?g { VALUES ?x { 1 2 } "
                 "{ ?s :p ?v MINUS { ?s :q ?w } } } } ORDER BY ?x"),
    "?g\t?x\t?s\n<http://example.org/other>\t1\t<http://example.org/b>\n"
    "<http://example.org/other>\t2\t<http://example.org/b>\n" },
  TEST_END
};
