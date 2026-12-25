/* -*- Mode: c; c-basic-offset: 2 -*-
 *
 * 119.c - SPARQL expression writer regression tests
 *
 * This file is part of Rasqal and is licensed under the LGPL 2.1 or later,
 * GPL 2 or later, or Apache License 2.0. See LICENSE.html for details.
 */

#include "rasqal_regression_test.h"

#define EXPRESSION(name, expression, expected) \
  { name, WRITTEN_QUERY, NULL, \
    SELECT_QUERY("?result", "{ VALUES ?x { \"abc\" } " \
                            "BIND(" expression " AS ?result) }"), \
    "?result\n" expected "\n", "1x1;" }

#define BOOLEAN(value) "\"" value "\"^^<http://www.w3.org/2001/XMLSchema#boolean>"

const regression_test tests_119[] = {
  EXPRESSION("REPLACE without flags", "REPLACE(?x, \"a\", \"x\")",
             "\"xbc\""),
  EXPRESSION("REPLACE with flags", "REPLACE(?x, \"A\", \"x\", \"i\")",
             "\"xbc\""),
  EXPRESSION("sameTerm compares both operands", "sameTerm(?x, \"ab\")",
             BOOLEAN("false")),
  EXPRESSION("STRLANG", "STRLANG(?x, \"en\")", "\"abc\"@en"),
  EXPRESSION("STRDT", "STRDT(?x, <urn:dt>)", "\"abc\"^^<urn:dt>"),
  EXPRESSION("STRSTARTS", "STRSTARTS(?x, \"ab\")", BOOLEAN("true")),
  EXPRESSION("STRENDS", "STRENDS(?x, \"bc\")", BOOLEAN("true")),
  EXPRESSION("CONTAINS", "CONTAINS(?x, \"b\")", BOOLEAN("true")),
  EXPRESSION("STRBEFORE", "STRBEFORE(?x, \"b\")", "\"a\""),
  EXPRESSION("STRAFTER", "STRAFTER(?x, \"b\")", "\"c\""),
  EXPRESSION("REGEX without flags", "REGEX(?x, \"ABC\")", BOOLEAN("false")),
  EXPRESSION("REGEX with flags", "REGEX(?x, \"ABC\", \"i\")", BOOLEAN("true")),
  EXPRESSION("SUBSTR without length", "SUBSTR(?x, 2)", "\"bc\""),
  EXPRESSION("SUBSTR with length", "SUBSTR(?x, 2, 1)", "\"b\""),
  EXPRESSION("LANGMATCHES", "LANGMATCHES(LANG(STRLANG(?x, \"en-us\")), \"en\")",
             BOOLEAN("true")),
  EXPRESSION("IF with nested calls",
             "IF(sameTerm(?x, \"abc\") && 1 + 2 = 3, STRAFTER(?x, \"a\"), \"x\")",
             "\"bc\""),
  TEST_END
};
