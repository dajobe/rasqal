/* -*- Mode: c; c-basic-offset: 2 -*-
 *
 * 65.c - Regression tests for issue #65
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

const regression_test tests_65[] = {
  EXPLICIT("sameTerm distinguishes decimal spellings but equality does not",
           "(IF(sameTerm(1.0, 01.0), 1, 0) AS ?same) "
           "(IF(1.0 = 01.0, 1, 0) AS ?equal) "
           "(IF(sameTerm(1.0, 1.0), 1, 0) AS ?identical)",
           "{}", "?same\t?equal\t?identical\n0\t1\t1\n"),
  EXPLICIT("sameTerm preserves integer spellings and string equivalence",
           "(IF(sameTerm(1, 01), 1, 0) AS ?integer) "
           "(IF(sameTerm('abc', 'abc'^^<http://www.w3.org/2001/XMLSchema#string>), "
           "1, 0) AS ?string)",
           "{}", "?integer\t?string\n0\t1\n"),
  EXPLICIT("sameTerm checks lexical forms and datatypes",
           "(IF(sameTerm(1e0, 1.0e0), 1, 0) AS ?double) "
           "(IF(sameTerm(true, '1'^^<http://www.w3.org/2001/XMLSchema#boolean>), "
           "1, 0) AS ?boolean) (IF(sameTerm(1, 1.0), 1, 0) AS ?mixed)",
           "{}", "?double\t?boolean\t?mixed\n0\t0\t0\n"),
  { "sameTerm matches one decimal spelling from Turtle",
    INLINE_QUERY, "62.ttl",
    SELECT_QUERY("?v", "{ :a :value ?v FILTER(sameTerm(?v, 01.0)) }"),
    "?v\n01.0\n" },
  TEST_END
};
