/* -*- Mode: c; c-basic-offset: 2 -*-
 *
 * 66.c - Regression tests for issue #66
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

const regression_test tests_66[] = {
  BOTH("JOIN matches only identical decimal terms", "?v",
       "{ { VALUES ?v { 1.0 01.0 } } { VALUES ?v { 01.0 } } }",
       "?v\n01.0\n"),
  BOTH("MINUS removes only identical decimal terms", "?v",
       "{ VALUES ?v { 1.0 01.0 } MINUS { VALUES ?v { 01.0 } } }",
       "?v\n1.0\n"),
  EXPLICIT("FILTER compares decimal values across different variables",
           "?v", "{ VALUES ?v { 1.0 } VALUES ?w { 01.0 } FILTER(?v = ?w) }",
           "?v\n1.0\n"),
  EXPLICIT("JOIN matches plain and explicit xsd:string bindings", "?v",
           "{ VALUES ?v { 'abc' } "
           "VALUES ?v { 'abc'^^<http://www.w3.org/2001/XMLSchema#string> } }",
           "?v\n\"abc\"\n"),
  EXPLICIT("MINUS removes an equivalent plain string binding", "?v",
           "{ VALUES ?v { 'abc' } MINUS { "
           "VALUES ?v { 'abc'^^<http://www.w3.org/2001/XMLSchema#string> } } }",
           "?v\n"),
  EXPLICIT("OPTIONAL rejects different integer spellings", "?v ?n",
           "{ VALUES ?v { 1 } OPTIONAL { VALUES (?v ?n) { (01 2) } } }",
           "?v\t?n\n1\t\n"),
  EXPLICIT("JOIN accepts an unbound shared variable", "?v",
           "{ VALUES ?v { 1 } VALUES ?v { UNDEF } }", "?v\n1\n"),
  EXPLICIT("MINUS needs a shared bound variable", "?v",
           "{ VALUES ?v { 1 } MINUS { VALUES ?v { UNDEF } } }", "?v\n1\n"),
  TEST_END
};
