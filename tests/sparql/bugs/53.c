/* -*- Mode: c; c-basic-offset: 2 -*-
 *
 * 53.c - Regression tests for issue #53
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

const regression_test tests_53[] = {
  { "EXISTS compares local and outer bindings", INLINE_QUERY, "53.ttl",
    SELECT_QUERY("?s", "{ ?s :p ?v FILTER EXISTS { ?s :q ?w FILTER(?w = ?v) } }"),
    "?s\n<http://example.org/a>\n" },
  { "NOT EXISTS excludes only matching outer rows", INLINE_QUERY, "53.ttl",
    SELECT_QUERY("?s", "{ ?s :p ?v FILTER NOT EXISTS { ?s :q ?w FILTER(?w = ?v) } }"),
    "?s\n<http://example.org/b>\n" },
  { "Each filter sees the same candidate", INLINE_QUERY, "53.ttl",
    SELECT_QUERY("?s", "{ ?s :p ?v FILTER EXISTS { FILTER(?w > 1) "
                 "?s :q ?w FILTER(?w = 2) } }"),
    "?s\n<http://example.org/a>\n" },
  { "Separate candidates cannot satisfy different filters", INLINE_QUERY, "53.ttl",
    SELECT_QUERY("?s", "{ ?s :p ?v FILTER EXISTS { ?s :q ?w "
                 "FILTER(?w = 1) FILTER(?w = 2) } }"),
    "?s\n" },
  { "Nested EXISTS sees the current candidate", INLINE_QUERY, "53.ttl",
    SELECT_QUERY("?s", "{ ?s :p ?v FILTER EXISTS { ?s :q ?w "
                 "FILTER EXISTS { ?s :p ?w } } }"),
    "?s\n<http://example.org/a>\n" },
  TEST_END
};
