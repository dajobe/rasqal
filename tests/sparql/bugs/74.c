/* -*- Mode: c; c-basic-offset: 2 -*-
 *
 * 74.c - Regression tests for issue #74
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

const regression_test tests_74[] = {
  EXPLICIT("GROUP BY emits one row per key without aggregates", "?s",
           "{ VALUES ?s { :a :a :b } } GROUP BY ?s ORDER BY ?s",
           "?s\n<http://example.org/a>\n<http://example.org/b>\n"),
  EXPLICIT("Projection may hide different group keys", "?s",
           "{ VALUES (?s ?v) { (:a 1) (:a 1) (:a 2) } } GROUP BY ?s ?v",
           "?s\n<http://example.org/a>\n<http://example.org/a>\n"),
  EXPLICIT("Empty explicit grouping has no groups", "?s",
           "{ VALUES ?s { } } GROUP BY ?s", "?s\n"),
  EXPLICIT("HAVING and slicing apply to groups", "?v",
           "{ VALUES ?v { 1 2 2 3 4 } } GROUP BY ?v HAVING(?v > 1) "
           "ORDER BY ?v LIMIT 1 OFFSET 1", "?v\n3\n"),
  EXPLICIT("An outer aggregate counts subquery groups", "(COUNT(*) AS ?n)",
           "{ { SELECT ?v WHERE { VALUES ?v { 1 1 2 } } GROUP BY ?v } }",
           "?n\n2\n"),
  TEST_END
};
