/* -*- Mode: c; c-basic-offset: 2 -*-
 *
 * 103.c - Regression tests for issue #103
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

static const char graph_right[] =
  SELECT_QUERY("?g ?v", "{ { ?s :r ?v } UNION { GRAPH ?g { ?s :q ?v } } } "
               "ORDER BY ?v");
static const char graph_left[] =
  SELECT_QUERY("?g ?v", "{ { GRAPH ?g { ?s :q ?v } } UNION { ?s :r ?v } } "
               "ORDER BY ?v");

/* Only the default graph row has an unbound graph name. */
static const char expected[] =
  "?g\t?v\n"
  "<http://example.org/g1.ttl>\t2\n"
  "\t3\n"
  "<http://example.org/g2.ttl>\t5\n"
  "<http://example.org/g1.ttl>\t11\n";

const regression_test tests_103[] = {
  { "GRAPH on right of UNION, g1 first", SELF_GRAPH_QUERY, "g1.ttl",
    graph_right, expected },
  { "GRAPH on right of UNION, g2 first", REVERSED_SELF_GRAPH_QUERY, "g1.ttl",
    graph_right, expected },
  { "GRAPH on left of UNION, g1 first", SELF_GRAPH_QUERY, "g1.ttl",
    graph_left, expected },
  { "GRAPH on left of UNION, g2 first", REVERSED_SELF_GRAPH_QUERY, "g1.ttl",
    graph_left, expected },
  TEST_END
};
