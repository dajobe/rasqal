/* -*- Mode: c; c-basic-offset: 2 -*-
 *
 * 191.c - Regression tests for issue #191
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

/* SELECT DISTINCT * inside GRAPH ?g declares ?g without binding it.  BIND
 * then has to fill that column instead of adding a second one.  The extra
 * value was written past the end of the GRAPH row, which can leave the
 * results unchanged, so run these under Valgrind as well. */
#define DISTINCT_BIND(value) \
  "{ SELECT DISTINCT * { ?s :p ?v } } ?t :p ?w BIND(" value " AS ?g)"

const regression_test tests_191[] = {
  { "Nested GRAPH with a shared variable has one graph column",
    GRAPH_PAIR_QUERY, NULL,
    SELECT_QUERY("*", "{ GRAPH ?g { ?a :p ?b GRAPH ?g { "
                 DISTINCT_BIND(":graph") " } } }"),
    "?g\t?a\t?b\t?s\t?v\t?t\t?w\n"
    "<http://example.org/graph>\t<http://example.org/a>\t1\t"
    "<http://example.org/a>\t1\t<http://example.org/a>\t1\n" },
  { "Graph column keeps its projected position", GRAPH_PAIR_QUERY, NULL,
    SELECT_QUERY("?w ?b ?g ?s", "{ GRAPH ?g { ?a :p ?b GRAPH ?g { "
                 DISTINCT_BIND(":other") " } } }"),
    "?w\t?b\t?g\t?s\n"
    "4\t4\t<http://example.org/other>\t<http://example.org/b>\n" },
  { "BIND selects one graph", GRAPH_PAIR_QUERY, NULL,
    SELECT_QUERY("?s ?g ?w", "{ GRAPH ?g { " DISTINCT_BIND(":graph") " } }"),
    "?s\t?g\t?w\n<http://example.org/a>\t<http://example.org/graph>\t1\n" },
  { "BIND conflicts with every graph name", GRAPH_PAIR_QUERY, NULL,
    SELECT_QUERY("?g ?s", "{ GRAPH ?g { " DISTINCT_BIND("1") " } }"),
    "?g\t?s\n" },
  { "BIND error leaves the graph column to GRAPH", GRAPH_PAIR_QUERY, NULL,
    SELECT_QUERY("?g ?s ?w", "{ GRAPH ?g { " DISTINCT_BIND("1/0")
                 " } } ORDER BY ?g"),
    "?g\t?s\t?w\n"
    "<http://example.org/graph>\t<http://example.org/a>\t1\n"
    "<http://example.org/other>\t<http://example.org/b>\t4\n" },
  TEST_END
};
