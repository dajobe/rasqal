/* -*- Mode: c; c-basic-offset: 2 -*-
 *
 * 56.c - Regression tests for issue #56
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

const regression_test tests_56[] = {
  BOTH("Sibling aliases keep their own expressions", "?c",
       "{ { SELECT (1 AS ?c) {} } UNION { SELECT (2 AS ?c) {} } } ORDER BY ?c",
       "?c\n1\n2\n"),
  BOTH("Reversing sibling aliases preserves both values", "?c",
       "{ { SELECT (2 AS ?c) {} } UNION { SELECT (1 AS ?c) {} } } ORDER BY ?c",
       "?c\n1\n2\n"),
  BOTH("A plain projection does not inherit a sibling expression", "?c",
       "{ { SELECT (1 AS ?c) {} } UNION { SELECT ?c {} } } ORDER BY ?c",
       "?c\n\n1\n"),
  BOTH("A later alias leaves a plain projection unbound", "?c",
       "{ { SELECT ?c {} } UNION { SELECT (2 AS ?c) {} } } ORDER BY ?c",
       "?c\n\n2\n"),
  BOTH("Sibling aggregates retain distinct definitions", "?c",
       "{ { SELECT (COUNT(*) AS ?c) { VALUES ?v { 1 2 } } } UNION "
       "{ SELECT (SUM(?v) AS ?c) { VALUES ?v { 1 2 } } } } ORDER BY ?c",
       "?c\n2\n3\n"),
  TEST_END
};
