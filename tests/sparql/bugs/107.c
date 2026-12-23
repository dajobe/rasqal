/* -*- Mode: c; c-basic-offset: 2 -*-
 *
 * 107.c - Regression tests for issue #107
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

const regression_test tests_107[] = {
  EXPLICIT("Grouping consumes the input and binds the projected alias", "?c",
           "{ VALUES ?v { 1 2 } } GROUP BY (?v+10 AS ?c) ORDER BY ?c",
           "?c\n11\n12\n"),
  BOTH("Sibling GROUP BY aliases keep their own expressions", "?c",
       "{ { SELECT ?c { VALUES ?v { 1 } } GROUP BY (?v AS ?c) } UNION "
       "{ SELECT ?c { VALUES ?v { 2 } } GROUP BY (?v+10 AS ?c) } } ORDER BY ?c",
       "?c\n1\n12\n"),
  BOTH("Reversing GROUP BY branches preserves both keys", "?c",
       "{ { SELECT ?c { VALUES ?v { 2 } } GROUP BY (?v+10 AS ?c) } UNION "
       "{ SELECT ?c { VALUES ?v { 1 } } GROUP BY (?v AS ?c) } } ORDER BY ?c",
       "?c\n1\n12\n"),
  BOTH("Plain projection stays unbound beside a grouping alias", "?c",
       "{ { SELECT ?c {} GROUP BY (1 AS ?c) } UNION { SELECT ?c {} } } "
       "ORDER BY ?c", "?c\n\n1\n"),
  BOTH("HAVING and COUNT use each branch's grouping key", "?c ?n",
       "{ { SELECT ?c (COUNT(*) AS ?n) { VALUES ?v { 1 1 2 } } "
       "GROUP BY (?v AS ?c) HAVING (?c = 1) } UNION "
       "{ SELECT ?c (COUNT(*) AS ?n) { VALUES ?v { 1 2 } } "
       "GROUP BY (?v+10 AS ?c) HAVING (?c = 12) } } ORDER BY ?c",
       "?c\t?n\n1\t2\n12\t1\n"),
  TEST_END
};
