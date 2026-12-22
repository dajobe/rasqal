/* -*- Mode: c; c-basic-offset: 2 -*-
 *
 * 93.c - Regression tests for issue #93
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

const regression_test tests_93[] = {
  { "EXISTS VALUES before triple", INLINE_QUERY, "53.ttl",
    SELECT_QUERY("?s", "{ ?s :p ?v FILTER EXISTS { "
                 "VALUES ?w { 2 } ?s :q ?w } }"),
    "?s\n<http://example.org/a>\n" },
  { "NOT EXISTS VALUES before triple", INLINE_QUERY, "53.ttl",
    SELECT_QUERY("?s", "{ ?s :p ?v FILTER NOT EXISTS { "
                 "VALUES ?w { 2 } ?s :q ?w } }"),
    "?s\n<http://example.org/b>\n" },
  { "EXISTS VALUES after triple", INLINE_QUERY, "53.ttl",
    SELECT_QUERY("?s", "{ ?s :p ?v FILTER EXISTS { "
                 "?s :q ?w VALUES ?w { 2 } } }"),
    "?s\n<http://example.org/a>\n" },
  { "NOT EXISTS VALUES after triple", INLINE_QUERY, "53.ttl",
    SELECT_QUERY("?s", "{ ?s :p ?v FILTER NOT EXISTS { "
                 "?s :q ?w VALUES ?w { 2 } } }"),
    "?s\n<http://example.org/b>\n" },
  { "EXISTS VALUES restricts outer subject", INLINE_QUERY, "53.ttl",
    SELECT_QUERY("?s", "{ ?s :p ?v FILTER EXISTS { "
                 "VALUES ?s { :a } } }"),
    "?s\n<http://example.org/a>\n" },
  { "NOT EXISTS VALUES restricts outer subject", INLINE_QUERY, "53.ttl",
    SELECT_QUERY("?s", "{ ?s :p ?v FILTER NOT EXISTS { "
                 "VALUES ?s { :a } } }"),
    "?s\n<http://example.org/b>\n" },
  { "UNDEF preserves an outer filter binding", INLINE_QUERY, "53.ttl",
    SELECT_QUERY("?s", "{ ?s :p ?v FILTER EXISTS { "
                 "VALUES ?v { UNDEF } FILTER(?v = 1) } }"),
    "?s\n<http://example.org/a>\n" },
  TEST_END
};
