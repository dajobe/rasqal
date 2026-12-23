/* -*- Mode: c; c-basic-offset: 2 -*-
 *
 * 99.c - Regression tests for issue #99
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

const regression_test tests_99[] = {
  { "EXISTS matches the outer BIND value", INLINE_QUERY, "53.ttl",
    SELECT_QUERY("?s", "{ ?s :p ?v BIND(?v AS ?w) "
                 "FILTER EXISTS { ?s :q ?w } }"),
    "?s\n<http://example.org/a>\n" },
  { "NOT EXISTS rejects the matching outer BIND value", INLINE_QUERY, "53.ttl",
    SELECT_QUERY("?s", "{ ?s :p ?v BIND(?v AS ?w) "
                 "FILTER NOT EXISTS { ?s :q ?w } }"),
    "?s\n<http://example.org/b>\n" },
  { "EXISTS rejects nonmatching computed values", INLINE_QUERY, "53.ttl",
    SELECT_QUERY("?s", "{ ?s :p ?v BIND(?v + 2 AS ?w) "
                 "FILTER EXISTS { ?s :q ?w } }"),
    "?s\n" },
  { "Failed BIND leaves the next EXISTS variable unbound", INLINE_QUERY, "53.ttl",
    SELECT_QUERY("?s", "{ ?s :p ?v BIND(IF(?v = 1, 99, 1/0) AS ?w) "
                 "FILTER EXISTS { ?s :q ?w } }"),
    "?s\n<http://example.org/b>\n" },
  TEST_END
};
