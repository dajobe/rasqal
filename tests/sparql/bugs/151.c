/* -*- Mode: c; c-basic-offset: 2 -*-
 *
 * 151.c - SPARQL SUBSTR() regression tests
 *
 * This file is part of Rasqal and is licensed under the LGPL 2.1 or later,
 * GPL 2 or later, or Apache License 2.0. See LICENSE.html for details.
 */

#include "rasqal_regression_test.h"

#define EXPRESSION(name, expression, expected) \
  { name, WRITTEN_QUERY, NULL, \
    SELECT_QUERY("?result", "{ VALUES ?x { \"12345\" } " \
                            "BIND(" expression " AS ?result) }"), \
    "?result\n" expected "\n", "1x1;" }

const regression_test tests_151[] = {
  EXPRESSION("start after the end", "SUBSTR(?x, 6)", "\"\""),
  EXPRESSION("empty string", "SUBSTR(\"\", 1)", "\"\""),
  EXPRESSION("zero length", "SUBSTR(?x, 2, 0)", "\"\""),
  EXPRESSION("negative length", "SUBSTR(?x, 2, -1)", "\"\""),
  EXPRESSION("start before the string", "SUBSTR(?x, 0)", "\"12345\""),
  EXPRESSION("start before the string with length", "SUBSTR(?x, 0, 3)", "\"12\""),
  EXPRESSION("range before the string", "SUBSTR(?x, -3, 3)", "\"\""),
  EXPRESSION("length after the end", "SUBSTR(?x, 4, 9)", "\"45\""),
  EXPRESSION("whole string", "SUBSTR(?x, 1, 5)", "\"12345\""),
  TEST_END
};
