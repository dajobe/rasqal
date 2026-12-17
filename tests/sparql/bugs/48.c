/* -*- Mode: c; c-basic-offset: 2 -*-
 *
 * 48.c - Regression tests for issue #48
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

const regression_test tests_48[] = {
  BOTH("empty list", "?a",
       "{ VALUES ?a {  } }",
       "?a\n"),
  BOTH("join with empty list", "?x ?shared ?a",
       "{ ?x :q ?shared VALUES ?a {  } }",
       "?x\t?shared\t?a\n"),
  BOTH("one value", "?a",
       "{ VALUES ?a { 1 } }",
       "?a\n"
       "1\n"),
  BOTH("join with one value", "?x ?shared ?a",
       "{ ?x :q ?shared VALUES ?a { 1 } }",
       "?x\t?shared\t?a\n"
       "<http://example.org/a>\t\"first\"\t1\n"),
  BOTH("two values", "?a",
       "{ VALUES ?a { 1 2 } }",
       "?a\n"
       "1\n"
       "2\n"),
  BOTH("join with two values", "?x ?shared ?a",
       "{ ?x :q ?shared VALUES ?a { 1 2 } }",
       "?x\t?shared\t?a\n"
       "<http://example.org/a>\t\"first\"\t1\n"
       "<http://example.org/a>\t\"first\"\t2\n"),
  BOTH("UNDEF", "?a",
       "{ VALUES ?a { UNDEF 2 } }",
       "?a\n"
       "\n"
       "2\n"),
  BOTH("join with UNDEF", "?x ?shared ?a",
       "{ ?x :q ?shared VALUES ?a { UNDEF 2 } }",
       "?x\t?shared\t?a\n"
       "<http://example.org/a>\t\"first\"\t\n"
       "<http://example.org/a>\t\"first\"\t2\n"),
  BOTH("duplicate values", "?a",
       "{ VALUES ?a { 1 1 } }",
       "?a\n"
       "1\n"
       "1\n"),
  BOTH("join with duplicate values", "?x ?shared ?a",
       "{ ?x :q ?shared VALUES ?a { 1 1 } }",
       "?x\t?shared\t?a\n"
       "<http://example.org/a>\t\"first\"\t1\n"
       "<http://example.org/a>\t\"first\"\t1\n"),
  TEST_END
};
