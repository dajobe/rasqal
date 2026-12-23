/* -*- Mode: c; c-basic-offset: 2 -*-
 *
 * 98.c - Regression tests for issue #98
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

const regression_test tests_98[] = {
  { "HAVING EXISTS ignores private MINUS bindings", INLINE_QUERY, "98.ttl",
    SELECT_QUERY("?s", "{ ?s :p ?v MINUS { ?s :r ?w } } GROUP BY ?s "
                 "HAVING (EXISTS { ?s :q ?w })"),
    "?s\n<http://example.org/a>\n" },
  { "HAVING NOT EXISTS retains the group key", INLINE_QUERY, "98.ttl",
    SELECT_QUERY("?s", "{ ?s :p ?v MINUS { ?s :r ?w } } GROUP BY ?s "
                 "HAVING (NOT EXISTS { ?s :q ?w })"),
    "?s\n<http://example.org/e>\n" },
  { "SUM ignores private MINUS bindings", INLINE_QUERY, "98.ttl",
    SELECT_QUERY("(SUM(IF(EXISTS { ?s :q ?w }, 1, 0)) AS ?n)",
                 "{ ?s :p ?v MINUS { ?s :r ?w } }"),
    "?n\n1\n" },
  { "Renaming the MINUS variable preserves SUM", INLINE_QUERY, "98.ttl",
    SELECT_QUERY("(SUM(IF(EXISTS { ?s :q ?w }, 1, 0)) AS ?n)",
                 "{ ?s :p ?v MINUS { ?s :r ?z } }"),
    "?n\n1\n" },
  TEST_END
};
