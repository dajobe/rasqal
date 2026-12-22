/* -*- Mode: c; c-basic-offset: 2 -*-
 *
 * 91.c - Regression tests for issue #91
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

const regression_test tests_91[] = {
  { "EXISTS Filter sees BIND result", INLINE_QUERY, "53.ttl",
    SELECT_QUERY("?s", "{ ?s :p ?v FILTER EXISTS { "
                 "?s :q ?w BIND(?w + 1 AS ?k) FILTER(?k = 3) } }"),
    "?s\n<http://example.org/a>\n" },
  { "NOT EXISTS Filter sees BIND result", INLINE_QUERY, "53.ttl",
    SELECT_QUERY("?s", "{ ?s :p ?v FILTER NOT EXISTS { "
                 "?s :q ?w BIND(?w + 1 AS ?k) FILTER(?k = 3) } }"),
    "?s\n<http://example.org/b>\n" },
  { "EXISTS BIND reads outer value", INLINE_QUERY, "53.ttl",
    SELECT_QUERY("?s", "{ ?s :p ?v FILTER EXISTS { "
                 "?s :q ?w BIND(?w + ?v AS ?k) FILTER(?k = 3) } }"),
    "?s\n<http://example.org/a>\n" },
  { "NOT EXISTS BIND reads outer value", INLINE_QUERY, "53.ttl",
    SELECT_QUERY("?s", "{ ?s :p ?v FILTER NOT EXISTS { "
                 "?s :q ?w BIND(?w + ?v AS ?k) FILTER(?k = 3) } }"),
    "?s\n<http://example.org/b>\n" },
  TEST_END
};
