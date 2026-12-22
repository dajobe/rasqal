/* -*- Mode: c; c-basic-offset: 2 -*-
 *
 * 73.c - Regression tests for issue #73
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

const regression_test tests_73[] = {
  { "EXISTS requires compatible inner patterns", INLINE_QUERY, "graph-a.ttl",
    SELECT_QUERY("?s", "{ ?s :p ?v FILTER EXISTS { "
                 "{ ?x :q ?n } { ?n :p ?m } } }"), "?s\n" },
  { "NOT EXISTS rejects a complete inner join", INLINE_QUERY, "graph-a.ttl",
    SELECT_QUERY("?s", "{ ?s :p ?v FILTER NOT EXISTS { "
                 "{ ?x :q ?n } { ?x :p ?m } } }"), "?s\n" },
  { "EXISTS joins adjacent triples", INLINE_QUERY, "graph-a.ttl",
    SELECT_QUERY("?s", "{ ?s :p ?v FILTER EXISTS { "
                 "?x :q ?n . ?n :p ?m } }"), "?s\n" },
  { "EXISTS accepts a complete inner join", INLINE_QUERY, "graph-a.ttl",
    SELECT_QUERY("?s", "{ ?s :p ?v FILTER EXISTS { "
                 "?x :q ?n . ?x :p ?m } }"), "?s\n<http://example.org/a>\n" },
  { "Inner FILTER sees a local binding", INLINE_QUERY, "graph-a.ttl",
    SELECT_QUERY("?s", "{ ?s :p ?v FILTER EXISTS { :a :q ?y FILTER(?y = 2) } }"),
    "?s\n<http://example.org/a>\n" },
  { "NOT EXISTS negates the filtered solution", INLINE_QUERY, "graph-a.ttl",
    SELECT_QUERY("?s", "{ ?s :p ?v FILTER NOT EXISTS { :a :q ?y FILTER(?y = 2) } }"),
    "?s\n" },
  { "Left subgroup filter preserves join constraints", INLINE_QUERY, "53.ttl",
    SELECT_QUERY("?s", "{ ?s :p ?v FILTER EXISTS { "
                 "{ ?x :q ?n FILTER(?n = 2) } { ?n :p ?m } } }"), "?s\n" },
  { "Right subgroup filter preserves join constraints", INLINE_QUERY, "53.ttl",
    SELECT_QUERY("?s", "{ ?s :p ?v FILTER EXISTS { "
                 "{ ?x :q ?n } { ?n :p ?m FILTER(?m > 0) } } }"), "?s\n" },
  { "A nested filter cannot see a sibling-only variable", INLINE_QUERY, "53.ttl",
    SELECT_QUERY("?s", "{ ?s :p ?v FILTER EXISTS { "
                 "{ ?x :q ?n FILTER(BOUND(?m)) } { ?x :p ?m } } }"), "?s\n" },
  { "Nested filters retain outer bindings", INLINE_QUERY, "53.ttl",
    SELECT_QUERY("?s", "{ ?s :p ?v FILTER NOT EXISTS { "
                 "{ ?x :q ?n FILTER(?n = ?v) } { ?x :p ?m } } }"),
    "?s\n<http://example.org/b>\n" },
  TEST_END
};
