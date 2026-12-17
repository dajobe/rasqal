/* -*- Mode: c; c-basic-offset: 2 -*-
 *
 * 49.c - Regression tests for issue #49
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

const regression_test tests_49[] = {
  { "VALUES cannot supply a subquery aggregate alias", INVALID_QUERY, NULL,
    "SELECT ?x ?c { { SELECT ?x (COUNT(*) AS ?c) { ?x ?p ?s } "
    "GROUP BY ?x VALUES ?c { 2 } } }",
    "SELECT alias ?c" },
  { "VALUES cannot supply a projection alias", INVALID_QUERY, NULL,
    "SELECT (1 AS ?c) {} VALUES (?other ?c) { (1 2) }",
    "SELECT alias ?c" },
  TEST_END
};
