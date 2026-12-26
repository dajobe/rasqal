/* -*- Mode: c; c-basic-offset: 2 -*-
 *
 * 145.c - Regression tests for issue #145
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

#define A "<http://example.org/a>"
#define B "<http://example.org/b>"
#define C "<http://example.org/c>"
#define D "<http://example.org/d>"

/* Run a query with SELECT *, with the same columns given, and again after
 * writing it out and reparsing it.  The writer puts the patterns that are
 * not merged in groups of their own. */
#define ROWS(name, columns, body, tsv) \
  { name " (*)", INLINE_QUERY, "145.ttl", SELECT_QUERY("*", body), tsv }, \
  { name, INLINE_QUERY, "145.ttl", SELECT_QUERY(columns, body), tsv }, \
  { name " (written)", WRITTEN_QUERY, "145.ttl", \
    SELECT_QUERY(columns, body), tsv, "" }

#define GRAPH_ROWS(name, columns, body, tsv) \
  { name " (*)", NAMED_GRAPH_QUERY, "145.ttl", SELECT_QUERY("*", body), tsv }, \
  { name, NAMED_GRAPH_QUERY, "145.ttl", SELECT_QUERY(columns, body), tsv }

/* The same joins with the nested group in each place.  The triples of the
 * last pattern are between those of the outer group and the nested group
 * when the nested group is in the middle. */
#define FIRST(last) "{ { ?d :next ?b } ?b :next ?c . " last " } ORDER BY ?b ?x"
#define MIDDLE(last) "{ ?b :next ?c . { ?d :next ?b } " last " } ORDER BY ?b ?x"
#define LAST(last) "{ ?b :next ?c . " last " { ?d :next ?b } } ORDER BY ?b ?x"

/* ?x is not visible outside MINUS and EXISTS so cannot be in ORDER BY */
#define FIRST_ONE(last) "{ { ?d :next ?b } ?b :next ?c . " last " }"
#define MIDDLE_ONE(last) "{ ?b :next ?c . { ?d :next ?b } " last " }"
#define LAST_ONE(last) "{ ?b :next ?c . " last " { ?d :next ?b } }"

#define OPTIONAL "OPTIONAL { ?c :colour ?x }"
#define UNION "{ ?c :colour ?x } UNION { ?c :next ?x }"
#define MINUS "MINUS { ?c :colour ?x }"
#define EXISTS "FILTER EXISTS { ?c :colour ?x }"
#define NOT_EXISTS "FILTER NOT EXISTS { ?c :colour ?x }"

const regression_test tests_145[] = {
  ROWS("Nested group first, OPTIONAL", "?d ?b ?c ?x", FIRST(OPTIONAL),
       "?d\t?b\t?c\t?x\n"
       A "\t" B "\t" C "\t\n"
       B "\t" C "\t" D "\t\"red\"\n"),
  ROWS("Nested group in the middle, OPTIONAL", "?b ?c ?d ?x",
       MIDDLE(OPTIONAL),
       "?b\t?c\t?d\t?x\n"
       B "\t" C "\t" A "\t\n"
       C "\t" D "\t" B "\t\"red\"\n"),
  ROWS("Nested group last, OPTIONAL", "?b ?c ?x ?d", LAST(OPTIONAL),
       "?b\t?c\t?x\t?d\n"
       B "\t" C "\t\t" A "\n"
       C "\t" D "\t\"red\"\t" B "\n"),

  ROWS("Nested group first, UNION", "?d ?b ?c ?x", FIRST(UNION),
       "?d\t?b\t?c\t?x\n"
       A "\t" B "\t" C "\t" D "\n"
       B "\t" C "\t" D "\t\"red\"\n"),
  ROWS("Nested group in the middle, UNION", "?b ?c ?d ?x", MIDDLE(UNION),
       "?b\t?c\t?d\t?x\n"
       B "\t" C "\t" A "\t" D "\n"
       C "\t" D "\t" B "\t\"red\"\n"),
  ROWS("Nested group last, UNION", "?b ?c ?x ?d", LAST(UNION),
       "?b\t?c\t?x\t?d\n"
       B "\t" C "\t" D "\t" A "\n"
       C "\t" D "\t\"red\"\t" B "\n"),

  ROWS("Nested group first, MINUS", "?d ?b ?c", FIRST_ONE(MINUS),
       "?d\t?b\t?c\n" A "\t" B "\t" C "\n"),
  ROWS("Nested group in the middle, MINUS", "?b ?c ?d", MIDDLE_ONE(MINUS),
       "?b\t?c\t?d\n" B "\t" C "\t" A "\n"),
  ROWS("Nested group last, MINUS", "?b ?c ?d", LAST_ONE(MINUS),
       "?b\t?c\t?d\n" B "\t" C "\t" A "\n"),

  ROWS("Nested group first, EXISTS", "?d ?b ?c", FIRST_ONE(EXISTS),
       "?d\t?b\t?c\n" B "\t" C "\t" D "\n"),
  ROWS("Nested group in the middle, EXISTS", "?b ?c ?d", MIDDLE_ONE(EXISTS),
       "?b\t?c\t?d\n" C "\t" D "\t" B "\n"),
  ROWS("Nested group last, EXISTS", "?b ?c ?d", LAST_ONE(EXISTS),
       "?b\t?c\t?d\n" C "\t" D "\t" B "\n"),

  ROWS("Nested group first, NOT EXISTS", "?d ?b ?c", FIRST_ONE(NOT_EXISTS),
       "?d\t?b\t?c\n" A "\t" B "\t" C "\n"),
  ROWS("Nested group in the middle, NOT EXISTS", "?b ?c ?d",
       MIDDLE_ONE(NOT_EXISTS),
       "?b\t?c\t?d\n" B "\t" C "\t" A "\n"),
  ROWS("Nested group last, NOT EXISTS", "?b ?c ?d", LAST_ONE(NOT_EXISTS),
       "?b\t?c\t?d\n" B "\t" C "\t" A "\n"),

  /* The nested groups can be merged with each other but not with the
   * triples before them */
  ROWS("Two nested groups", "?b ?c ?d ?p ?x",
       "{ ?b :next ?c . { ?d :next ?b } { ?b ?p ?c } " OPTIONAL " } "
       "ORDER BY ?b",
       "?b\t?c\t?d\t?p\t?x\n"
       B "\t" C "\t" A "\t<http://example.org/next>\t\n"
       C "\t" D "\t" B "\t<http://example.org/next>\t\"red\"\n"),
  /* No pattern has triples in between so these are all merged */
  ROWS("Two nested groups and nothing else", "?b ?c ?d ?p",
       "{ ?b :next ?c . { ?d :next ?b } { ?b ?p ?c } } ORDER BY ?b",
       "?b\t?c\t?d\t?p\n"
       B "\t" C "\t" A "\t<http://example.org/next>\n"
       C "\t" D "\t" B "\t<http://example.org/next>\n"),
  ROWS("Triples after the nested group", "?b ?c ?d ?p ?x",
       "{ ?b :next ?c . { ?d :next ?b } ?b ?p ?c . " OPTIONAL " } "
       "ORDER BY ?b",
       "?b\t?c\t?d\t?p\t?x\n"
       B "\t" C "\t" A "\t<http://example.org/next>\t\n"
       C "\t" D "\t" B "\t<http://example.org/next>\t\"red\"\n"),
  ROWS("Blank node in the outer triples", "?c ?d ?x",
       "{ _:b :next ?c . { ?c :next ?d } OPTIONAL { ?d :colour ?x } } "
       "ORDER BY ?c",
       "?c\t?d\t?x\n"
       B "\t" C "\t\n"
       C "\t" D "\t\"red\"\n"),
  ROWS("Blank node in the nested group", "?b ?c ?x",
       "{ ?b :next ?c . { _:d :next ?b } " OPTIONAL " } ORDER BY ?b",
       "?b\t?c\t?x\n"
       B "\t" C "\t\n"
       C "\t" D "\t\"red\"\n"),
  ROWS("Different blank nodes in both patterns", "?c ?x",
       "{ _:b :next ?c . { _:d :next ?c } " OPTIONAL " } ORDER BY ?c",
       "?c\t?x\n"
       B "\t\n"
       C "\t\n"
       D "\t\"red\"\n"),
  ROWS("Blank node joining the outer triples", "?c ?z ?d ?x",
       "{ _:b :next ?c . ?z :next _:b . { ?d :next ?c } " OPTIONAL " } "
       "ORDER BY ?c",
       "?c\t?z\t?d\t?x\n"
       C "\t" A "\t" B "\t\n"
       D "\t" B "\t" C "\t\"red\"\n"),
  /* ?c is not visible in the nested group */
  ROWS("FILTER in the nested group", "?b ?c ?d ?x",
       "{ ?b :next ?c . { ?d :next ?b FILTER(!BOUND(?c)) } " OPTIONAL " } "
       "ORDER BY ?b",
       "?b\t?c\t?d\t?x\n"
       B "\t" C "\t" A "\t\n"
       C "\t" D "\t" B "\t\"red\"\n"),
  ROWS("FILTER on both patterns", "?b ?c ?d ?x",
       "{ ?b :next ?c . { ?d :next ?b } FILTER(?d != :b && ?c != :d) "
       OPTIONAL " }",
       "?b\t?c\t?d\t?x\n" B "\t" C "\t" A "\t\n"),

  ROWS("OPTIONAL with a FILTER using the nested group", "?b ?c ?d ?e ?x",
       "{ ?b :next ?c . { ?d :next ?b } "
       "OPTIONAL { ?c :next ?e . { ?e :colour ?x } FILTER(?d = :b) } } "
       "ORDER BY ?b",
       "?b\t?c\t?d\t?e\t?x\n"
       B "\t" C "\t" A "\t\t\n"
       C "\t" D "\t" B "\t\t\n"),
  ROWS("Followed by a subquery", "?b ?c ?d ?x",
       MIDDLE("{ SELECT ?x WHERE { ?z :colour ?x } }"),
       "?b\t?c\t?d\t?x\n"
       B "\t" C "\t" A "\t\"red\"\n"
       C "\t" D "\t" B "\t\"red\"\n"),
  ROWS("Followed by a group with OPTIONAL", "?b ?c ?d ?x ?y",
       MIDDLE("{ ?c :colour ?x OPTIONAL { ?x :next ?y } }"),
       "?b\t?c\t?d\t?x\t?y\n"
       C "\t" D "\t" B "\t\"red\"\t\n"),

  ROWS("Inside a nested OPTIONAL", "?z ?b ?c ?d ?x",
       "{ ?z :next ?b OPTIONAL " MIDDLE_ONE(OPTIONAL) " } ORDER BY ?z",
       "?z\t?b\t?c\t?d\t?x\n"
       A "\t" B "\t" C "\t" A "\t\n"
       B "\t" C "\t" D "\t" B "\t\"red\"\n"
       C "\t" D "\t\t\t\n"),
  ROWS("Inside a subquery", "?b ?c ?d ?x",
       "{ { SELECT ?b ?c ?d ?x WHERE " MIDDLE_ONE(OPTIONAL) " } } ORDER BY ?b",
       "?b\t?c\t?d\t?x\n"
       B "\t" C "\t" A "\t\n"
       C "\t" D "\t" B "\t\"red\"\n"),
  GRAPH_ROWS("Inside GRAPH", "?g ?b ?c ?d ?x",
             "{ GRAPH ?g " MIDDLE_ONE(OPTIONAL) " } ORDER BY ?b",
             "?g\t?b\t?c\t?d\t?x\n"
             "<http://example.org/graph>\t" B "\t" C "\t" A "\t\n"
             "<http://example.org/graph>\t" C "\t" D "\t" B "\t\"red\"\n"),
  TEST_END
};
