/* -*- Mode: c; c-basic-offset: 2 -*-
 *
 * 52.c - Regression tests for issue #52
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

const regression_test tests_52[] = {
  BOTH("filtered right input", "?x ?o ?v",
       "{ ?x :q ?o OPTIONAL { VALUES ?v { 1 2 } FILTER(?v > 1) } }",
       "?x\t?o\t?v\n"
       "<http://example.org/a>\t\"first\"\t2\n"),
  BOTH("right UNDEF preserves left", "?x ?o ?v",
       "{ ?x :q ?o OPTIONAL { VALUES (?x ?v) "
       "{ (UNDEF 2) } FILTER(BOUND(?x)) } }",
       "?x\t?o\t?v\n"
       "<http://example.org/a>\t\"first\"\t2\n"),
  BOTH("shared column at different offsets", "?a ?x ?v",
       "{ VALUES (?a ?x) { (1 UNDEF) (2 2) (3 4) } OPTIONAL { VALUES "
       "(?v ?x) { (\"yes\" 2) (\"no\" 3) } FILTER(?x = 2) } } ORDER BY ?a",
       "?a\t?x\t?v\n"
       "1\t2\t\"yes\"\n"
       "2\t2\t\"yes\"\n"
       "3\t4\t\n"),
  BOTH("condition uses both sides", "?a ?v",
       "{ VALUES ?a { 1 2 3 } OPTIONAL { VALUES ?v "
       "{ 1 2 } FILTER(?v > ?a) } } ORDER BY ?a",
       "?a\t?v\n"
       "1\t2\n"
       "2\t\n"
       "3\t\n"),
  BOTH("empty right input", "?a ?v",
       "{ VALUES ?a { 1 2 } OPTIONAL { VALUES ?v "
       "{ } FILTER(?a > 0) } } ORDER BY ?a",
       "?a\t?v\n"
       "1\t\n"
       "2\t\n"),
  TEST_END
};
