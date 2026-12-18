/* -*- Mode: c; c-basic-offset: 2 -*-
 *
 * 62.c - Regression tests for issue #62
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

const regression_test tests_62[] = {
  EXPLICIT("DISTINCT preserves decimal spellings in VALUES",
           "DISTINCT ?v", "{ VALUES ?v { 1.0 01.0 +1.0 1.0 } }",
           "?v\n1.0\n01.0\n+1.0\n"),
  { "DISTINCT preserves Turtle terms after numeric equality",
    INLINE_QUERY, "62.ttl",
    SELECT_QUERY("DISTINCT ?v",
                 "{ ?s :value ?v FILTER(isIRI(?s) && ?v = 1.0) } "
                 "ORDER BY STR(?v)"),
    "?v\n+1.0\n01.0\n1.0\n" },
  EXPLICIT("DISTINCT decimal ordering remains numeric", "DISTINCT ?v",
           "{ VALUES ?v { 10.0 2.0 +3.0 2.0 } } ORDER BY ?v",
           "?v\n2.0\n+3.0\n10.0\n"),
  EXPLICIT("COUNT DISTINCT counts decimal terms",
           "(COUNT(DISTINCT ?v) AS ?n)",
           "{ VALUES ?v { 1.0 01.0 +1.0 1.0 01.0 +1.0 2.0 } "
           "FILTER(?v = 1) }",
           "?n\n3\n"),
  EXPLICIT("DISTINCT aggregates preserve double spellings",
           "(COUNT(DISTINCT ?v) AS ?n) (SUM(DISTINCT ?v) AS ?s)",
           "{ VALUES ?v { 1.5e0 1e0 01e0 1e0 } }",
           "?n\t?s\n3\t3.5E0\n"),
  EXPLICIT("DISTINCT aggregates are independent of double input order",
           "(COUNT(DISTINCT ?v) AS ?n) (SUM(DISTINCT ?v) AS ?s)",
           "{ VALUES ?v { 1e0 1.5e0 01e0 1e0 } }",
           "?n\t?s\n3\t3.5E0\n"),
  TEST_END
};
