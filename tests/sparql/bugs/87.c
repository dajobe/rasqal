/* -*- Mode: c; c-basic-offset: 2 -*-
 *
 * 87.c - Regression tests for issue #87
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

const regression_test tests_87[] = {
  EXPLICIT("GROUP BY counts repeated decimal terms separately by spelling",
           "?v (COUNT(*) AS ?n)",
           "{ VALUES ?v { 1.0 01.0 1.0 } } GROUP BY ?v ORDER BY STR(?v)",
           "?v\t?n\n01.0\t1\n1.0\t2\n"),
  { "Numeric FILTER accepts all equivalent Turtle decimals before grouping",
    INLINE_QUERY, "62.ttl",
    SELECT_QUERY("?v (COUNT(*) AS ?n)",
                 "{ ?s :value ?v FILTER(?v = 1.0) } GROUP BY ?v ORDER BY STR(?v)"),
    "?v\t?n\n+1.0\t1\n01.0\t1\n1.0\t2\n" },
  EXPLICIT("Grouping aliases preserve terms without an aggregate",
           "?key", "{ VALUES ?v { 01.0 1.0 01.0 } } "
           "GROUP BY (?v AS ?key) ORDER BY STR(?key)",
           "?key\n01.0\n1.0\n"),
  EXPLICIT("GROUP BY distinguishes equal numbers of different datatypes",
           "?v (COUNT(*) AS ?n)",
           "{ VALUES ?v { 1 1.0 1 1.0 } } GROUP BY ?v ORDER BY STR(?v)",
           "?v\t?n\n1\t2\n1.0\t2\n"),
  EXPLICIT("ORDER BY still sorts grouped decimals numerically",
           "?v (COUNT(*) AS ?n)",
           "{ VALUES ?v { 10.0 2.0 2.0 } } GROUP BY ?v ORDER BY ?v",
           "?v\t?n\n2.0\t2\n10.0\t1\n"),
  TEST_END
};
