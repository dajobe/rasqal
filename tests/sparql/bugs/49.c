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
  BOTH("same name in separate projections", "?c",
       "{ { SELECT (1 AS ?c) {} } UNION "
       "{ SELECT ?c {} VALUES ?c { 2 } } } ORDER BY ?c",
       "?c\n1\n2\n"),
  BOTH("private trailing variable", "?x",
       "{ { SELECT ?x WHERE { ?x :q ?shared } VALUES ?v { \"val\" } } }",
       "?x\n"
       "<http://example.org/a>\n"),
  BOTH("exported trailing variable", "?x ?v",
       "{ { SELECT ?x ?v WHERE { ?x :q ?shared } VALUES ?v { \"val\" } } }",
       "?x\t?v\n"
       "<http://example.org/a>\t\"val\"\n"),
  BOTH("private name in UNION", "?x ?v",
       "{ { SELECT ?x { ?x :q ?s } VALUES ?v "
       "{ \"val\" } } UNION { ?x :r ?v } } ORDER BY ?x",
       "?x\t?v\n"
       "<http://example.org/a>\t\n"
       "<http://example.org/b>\t\"second\"\n"),
  BOTH("independent outer join", "?x ?v",
       "{ ?x :q ?v { SELECT ?x { ?x :q ?s } VALUES ?v { \"val\" } } }",
       "?x\t?v\n"
       "<http://example.org/a>\t\"first\"\n"),
  BOTH("constraint on local variable", "?x",
       "{ { SELECT ?x { ?x :q ?s } VALUES ?s { \"nope\" } } }",
       "?x\n"),
  BOTH("projection alias", "?w",
       "{ { SELECT (?v AS ?w) { ?x :q ?s } VALUES ?v { \"val\" } } }",
       "?w\n"
       "\"val\"\n"),
  BOTH("trailing VALUES after HAVING before projection", "?x ?w",
       "{ { SELECT ?x (?v AS ?w) { ?x ?p ?o FILTER(?x = :a) } "
       "GROUP BY ?x HAVING(!BOUND(?v)) "
       "VALUES ?v { 1 2 } } } ORDER BY ?w",
       "?x\t?w\n"
       "<http://example.org/a>\t1\n"
       "<http://example.org/a>\t2\n"),
  BOTH("ORDER BY and LIMIT", "?x ?v",
       "{ { SELECT ?x ?v { ?x :q ?s } "
       "ORDER BY ?v LIMIT 1 VALUES ?v { 2 1 } } }",
       "?x\t?v\n"
       "<http://example.org/a>\t1\n"),
  BOTH("DISTINCT", "?x",
       "{ { SELECT DISTINCT ?x { ?x :q ?s } VALUES ?v { 1 2 } } }",
       "?x\n"
       "<http://example.org/a>\n"),
  BOTH("empty group with expression", "?w",
       "{ { SELECT (?v + 1 AS ?w) {} VALUES ?v { 3 1 2 } } } ORDER BY ?w",
       "?w\n"
       "2\n"
       "3\n"
       "4\n"),
  TEST_END
};
