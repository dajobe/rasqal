/* -*- Mode: c; c-basic-offset: 2 -*-
 *
 * 146.c - Regression tests for issue #146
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

/* The first four left rows have no matches. Exercise both the bucket
 * lookup and full scan after the switch, including duplicates and order. */
#define LEFT_VALUES "VALUES (?a ?b) { (0 0) (0 0) (0 0) (0 0) " \
                    "(1 0) (1 2) (UNDEF 2) (1 UNDEF) } "
#define RIGHT_VALUES "VALUES (?b ?a ?x) { (2 1 1) (UNDEF 1 2) (2 1 1) " \
                     "(2 3 3) (2 UNDEF 4) (3 1 5) }"
#define JOIN_ROWS "?a\t?b\t?x\n" \
                  "1\t0\t2\n" \
                  "1\t2\t1\n1\t2\t2\n1\t2\t1\n1\t2\t4\n" \
                  "1\t2\t1\n1\t2\t2\n1\t2\t1\n3\t2\t3\n\t2\t4\n" \
                  "1\t2\t1\n1\t\t2\n1\t2\t1\n1\t2\t4\n1\t3\t5\n"

const regression_test tests_146[] = {
  EXPLICIT("Unbound keys on either side", "?a ?b ?x",
           "{ " LEFT_VALUES RIGHT_VALUES " }", JOIN_ROWS),
  EXPLICIT("Unbound keys with a subquery", "?a ?b ?x",
           "{ " LEFT_VALUES "{ SELECT ?b ?a ?x WHERE { " RIGHT_VALUES
           " } } }", JOIN_ROWS),
  { "UNION with different output columns", INLINE_QUERY, "145.ttl",
    SELECT_QUERY("?a ?x ?y", "{ VALUES ?a { :x :x :x :x :a :d } "
                 "{ ?a :next ?x } UNION { ?a :colour ?y } }"),
    "?a\t?x\t?y\n" A "\t" B "\t\n" D "\t\t\"red\"\n" },
  { "Volatile subquery projection", INLINE_QUERY, "145.ttl",
    SELECT_QUERY("(COUNT(DISTINCT ?r) AS ?n)",
                 "{ VALUES ?a { :a :a :a :a :a :a } "
                 "{ SELECT ?a (BNODE() AS ?r) { ?a :next :b } } }"),
    "?n\n6\n" },

  /* Lexical forms may collide across languages and datatypes. */
  BOTH("RDF term equality", "?a ?n",
       "{ VALUES ?a { 0 0 0 0 'str' 'str'@en 'str'@fr 1 "
       "'01'^^<http://www.w3.org/2001/XMLSchema#integer> } "
       "VALUES (?a ?n) { ('str'^^<http://www.w3.org/2001/XMLSchema#string> 1) "
       "('str'@EN 2) (1 3) ('01'^^<http://www.w3.org/2001/XMLSchema#integer> 4) } }",
       "?a\t?n\n\"str\"\t1\n\"str\"@en\t2\n1\t3\n01\t4\n"),

  { "OPTIONAL matches rejected by a filter", INLINE_QUERY, "145.ttl",
    SELECT_QUERY("*", "{ VALUES (?a ?n) { (:d 0) (:d 1) (:a 2) (:d 6) (:b 3) "
                 "(:b 4) (:d 5) } OPTIONAL { ?a :next ?x FILTER (?n = 3) } }"),
    "?a\t?n\t?x\n" D "\t0\t\n" D "\t1\t\n" A "\t2\t\n" D "\t6\t\n"
    B "\t3\t" C "\n" B "\t4\t\n" D "\t5\t\n" },
  { "Nested group filter", INLINE_QUERY, "146.ttl",
    SELECT_QUERY("*", "{ ?b :next ?c . { ?d :next ?b FILTER(?d != :x) } }"),
    "?b\t?c\t?d\n" B "\t" C "\t" A "\n" C "\t" D "\t" B "\n" },
  { "One row after filtering", INLINE_QUERY, "146.ttl",
    SELECT_QUERY("*", "{ ?b :next ?c . { ?d :next ?b FILTER(?d = :b) } }"),
    "?b\t?c\t?d\n" C "\t" D "\t" B "\n" },
  { "No rows after filtering", INLINE_QUERY, "146.ttl",
    SELECT_QUERY("*", "{ ?b :next ?c . { ?d :next ?b FILTER(?d = :x) } }"),
    "?b\t?c\t?d\n" },
  { "Reset between named graphs", GRAPH_PAIR_QUERY, NULL,
    SELECT_QUERY("?g ?s ?x", "{ GRAPH ?g { VALUES ?s { :c :c :c :c :a :b } "
                 "?s ?p ?x } } ORDER BY ?x"),
    "?g\t?s\t?x\n"
    "<http://example.org/graph>\t" A "\t1\n"
    "<http://example.org/graph>\t" A "\t2\n"
    "<http://example.org/graph>\t" A "\t3\n"
    "<http://example.org/other>\t" B "\t4\n" },
  TEST_END
};
