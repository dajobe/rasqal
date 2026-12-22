/* -*- Mode: c; c-basic-offset: 2 -*-
 *
 * 94.c - Regression tests for issue #94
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

const regression_test tests_94[] = {
  { "Unmatched OPTIONAL returns one empty mapping", INLINE_QUERY, "53.ttl",
    SELECT_QUERY("*", "{ OPTIONAL { ?s :zz ?o } }"),
    "?s\t?o\n\t\n" },
  { "Unmatched OPTIONAL satisfies ASK", INLINE_QUERY, "53.ttl",
    "PREFIX : <http://example.org/> ASK WHERE { OPTIONAL { ?s :zz ?o } }",
    "true\n" },
  { "Matched OPTIONAL returns only its matches", INLINE_QUERY, "53.ttl",
    SELECT_QUERY("?s ?o", "{ OPTIONAL { ?s :p ?o } } ORDER BY ?s"),
    "?s\t?o\n<http://example.org/a>\t1\n<http://example.org/b>\t5\n" },
  TEST_END
};
