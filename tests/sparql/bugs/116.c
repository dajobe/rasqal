/* -*- Mode: c; c-basic-offset: 2 -*-
 *
 * 116.c - Regression tests for issue #116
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

/* Run a query as given and again after writing it out and reparsing it */
#define WRITTEN(name, values, columns, body, tsv) \
  EXPLICIT(name, columns, body, tsv), \
  { name " (written)", WRITTEN_QUERY, "38-data.ttl", \
    SELECT_QUERY(columns, body), tsv, values }

#define INVALID(name, body, message) \
  { name, INVALID_QUERY, NULL, SELECT_QUERY("*", body), message }

#define COUNT "(COUNT(*) AS ?n)"

const regression_test tests_116[] = {
  /* A solution without bindings is an empty TSV line after the header */
  WRITTEN("Two empty rows are two solutions", "0x2;", "*",
          "{ VALUES () { () () } }", "\n\n\n"),
  WRITTEN("One empty row is one solution", "0x1;", "*",
          "{ VALUES () { () } }", "\n\n"),
  WRITTEN("No rows is no solutions", "0x0;", "*", "{ VALUES () { } }", "\n"),
  EXPLICIT("COUNT of two empty rows", COUNT,
           "{ VALUES () { () () } }", "?n\n2\n"),
  EXPLICIT("COUNT of one empty row", COUNT, "{ VALUES () { () } }", "?n\n1\n"),
  EXPLICIT("COUNT of no rows", COUNT, "{ VALUES () { } }", "?n\n0\n"),
  EXPLICIT("Whitespace and comments inside ()", COUNT,
           "{ VALUES ( ) { ( ) (\n) ( # comment\n ) } }", "?n\n3\n"),

  WRITTEN("Two empty rows double a triple pattern", "0x2;", "?s ?o",
          "{ ?s :p ?o VALUES () { () () } }",
          "?s\t?o\n<http://example.org/a>\t\"private\"\n"
          "<http://example.org/a>\t\"private\"\n"),
  WRITTEN("Two empty rows before a triple pattern", "0x2;", "?s ?o",
          "{ VALUES () { () () } ?s :p ?o }",
          "?s\t?o\n<http://example.org/a>\t\"private\"\n"
          "<http://example.org/a>\t\"private\"\n"),
  WRITTEN("One empty row is the join identity", "0x1;", "?s ?o",
          "{ ?s :p ?o VALUES () { () } }",
          "?s\t?o\n<http://example.org/a>\t\"private\"\n"),
  WRITTEN("No rows empties a join", "0x0;", "?s ?o",
          "{ ?s :p ?o VALUES () { } }", "?s\t?o\n"),
  WRITTEN("Two blocks multiply", "0x2;0x3;", "*",
          "{ VALUES () { () () } VALUES () { () () () } }", "\n\n\n\n\n\n\n"),

  WRITTEN("Trailing VALUES doubles solutions", "trailing 0x2;", "?s",
          "{ ?s :p ?o } VALUES () { () () }",
          "?s\n<http://example.org/a>\n<http://example.org/a>\n"),
  WRITTEN("Trailing VALUES with one row", "trailing 0x1;", "?s",
          "{ ?s :p ?o } VALUES () { () }", "?s\n<http://example.org/a>\n"),
  WRITTEN("Trailing VALUES with no rows", "trailing 0x0;", "?s",
          "{ ?s :p ?o } VALUES () { }", "?s\n"),
  WRITTEN("Trailing VALUES after ORDER BY and LIMIT", "trailing 0x2;", "?s",
          "{ ?s ?p ?o } ORDER BY DESC(?s) LIMIT 3 VALUES () { () () }",
          "?s\n<http://example.org/b>\n<http://example.org/b>\n"
          "<http://example.org/a>\n"),
  WRITTEN("Trailing VALUES on an empty group", "trailing 0x2;", "*",
          "{ } VALUES () { () () }", "\n\n\n"),
  EXPLICIT("Trailing VALUES joins after aggregation", COUNT,
           "{ ?s :p ?o } VALUES () { () () }", "?n\n1\n1\n"),

  EXPLICIT("VALUES inside a subselect", "?s",
           "{ { SELECT ?s { ?s :p ?o VALUES () { () () } } } }",
           "?s\n<http://example.org/a>\n<http://example.org/a>\n"),
  EXPLICIT("Trailing VALUES of a subselect", "?s",
           "{ { SELECT ?s { ?s :p ?o } VALUES () { () () } } }",
           "?s\n<http://example.org/a>\n<http://example.org/a>\n"),
  EXPLICIT("Trailing VALUES of a subselect with no rows", "?s",
           "{ { SELECT ?s { ?s :p ?o } VALUES () { } } }", "?s\n"),

  EXPLICIT("OPTIONAL keeps solutions when there are no rows", "?s",
           "{ ?s :p ?o OPTIONAL { VALUES () { } } }",
           "?s\n<http://example.org/a>\n"),
  EXPLICIT("EXISTS is true for an empty row", "?s",
           "{ ?s :p ?o FILTER EXISTS { VALUES () { () } } }",
           "?s\n<http://example.org/a>\n"),
  EXPLICIT("EXISTS is false for no rows", "?s",
           "{ ?s :p ?o FILTER EXISTS { VALUES () { } } }", "?s\n"),

  INVALID("Value without a variable", "{ VALUES () { (1) } }",
          "VALUES row 1 has 1 values but there are 0 variables"),
  INVALID("UNDEF without a variable", "{ VALUES () { (UNDEF) } }",
          "VALUES row 1 has 1 values but there are 0 variables"),
  INVALID("Later row with a value", "{ VALUES () { () (1) } }",
          "VALUES row 2 has 1 values but there are 0 variables"),
  INVALID("Trailing value without a variable", "{ } VALUES () { (1) }",
          "VALUES row 1 has 1 values but there are 0 variables"),
  INVALID("Empty row for one variable", "{ VALUES (?x) { () } }",
          "VALUES row 1 has 0 values but there are 1 variables"),
  INVALID("Empty row for two variables", "{ VALUES (?x ?y) { (1 2) () } }",
          "VALUES row 2 has 0 values but there are 2 variables"),

  WRITTEN("One variable", "1x1;", "?x", "{ VALUES (?x) { (1) } }", "?x\n1\n"),
  WRITTEN("One variable with no rows", "1x0;", "?x",
          "{ VALUES (?x) { } }", "?x\n"),
  EXPLICIT("One variable with UNDEF", "?x", "{ VALUES (?x) { (1) (UNDEF) } }",
           "?x\n1\n\n"),
  WRITTEN("Two variables with UNDEF", "2x3;", "?x ?y",
          "{ VALUES (?x ?y) { (1 2) (UNDEF 3) (UNDEF UNDEF) } }",
          "?x\t?y\n1\t2\n\t3\n\t\n"),
  TEST_END
};
