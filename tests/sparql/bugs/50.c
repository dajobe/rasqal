/* -*- Mode: c; c-basic-offset: 2 -*-
 *
 * 50.c - Regression tests for issue #50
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

const regression_test tests_50[] = {
  BOTH("sort unsorted values", "?a",
       "{ VALUES ?a { 3 1 2 } } ORDER BY ?a",
       "?a\n"
       "1\n"
       "2\n"
       "3\n"),
  BOTH("filter current row", "?a",
       "{ VALUES ?a { 1 2 3 } FILTER(?a > 1) } ORDER BY ?a",
       "?a\n"
       "2\n"
       "3\n"),
  BOTH("filter unbound cells", "?a ?b",
       "{ VALUES (?a ?b) { (3 2) (1 UNDEF) (2 4) } "
       "FILTER(BOUND(?b)) } ORDER BY ?a",
       "?a\t?b\n"
       "2\t4\n"
       "3\t2\n"),
  BOTH("reset filtered VALUES", "?x ?p ?s",
       "{ ?x ?p ?s { VALUES ?x { :a :b } FILTER(?x = :b) } }",
       "?x\t?p\t?s\n"
       "<http://example.org/b>\t<http://example.org/r>\t\"second\"\n"),
  TEST_END
};
