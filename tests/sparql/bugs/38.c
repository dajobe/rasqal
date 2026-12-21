/* -*- Mode: c; c-basic-offset: 2 -*-
 *
 * 38.c - Regression tests for issue #38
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

const regression_test tests_38[] = {
  { "select", FILE_QUERY, "38-data.ttl", "38-select.rq",
    "38-select-result.tsv" },
  { "union", FILE_QUERY, "38-data.ttl", "38-union.rq",
    "38-union-result.tsv" },
  { "minus", FILE_QUERY, "38-data.ttl", "38-minus.rq",
    "38-union-result.tsv" },
  { "exists", FILE_QUERY, "38-data.ttl", "38-exists.rq",
    "38-union-result.tsv" },
  BOTH("MINUS private column", "?x ?shared",
       "{ ?x :q ?shared MINUS { ?x :r ?hidden } }",
       "?x\t?shared\n"
       "<http://example.org/a>\t\"first\"\n"),
  BOTH("EXISTS private column", "?x ?shared",
       "{ ?x :q ?shared FILTER EXISTS { ?x :p ?hidden } }",
       "?x\t?shared\n"
       "<http://example.org/a>\t\"first\"\n"),
  EXPLICIT("EXISTS uses outer subject", "?shared",
           "{ ?x :q ?shared FILTER EXISTS { ?x :p ?hidden } }",
           "?shared\n"
           "\"first\"\n"),
  BOTH("NOT EXISTS private column", "?x ?shared",
       "{ ?x :q ?shared FILTER NOT EXISTS { ?x :r ?hidden } }",
       "?x\t?shared\n"
       "<http://example.org/a>\t\"first\"\n"),
  EXPLICIT("NOT EXISTS uses outer subject", "?shared",
           "{ ?x :q ?shared FILTER NOT EXISTS { ?x :r ?hidden } }",
           "?shared\n"
           "\"first\"\n"),
  BOTH("subquery inside EXISTS", "?x ?shared",
       "{ ?x :q ?shared FILTER EXISTS { "
       "{ SELECT ?x ?y WHERE { ?x :p ?y } } } }",
       "?x\t?shared\n"
       "<http://example.org/a>\t\"first\"\n"),
  BOTH("nested subquery local filter", "?x ?shared",
       "{ { SELECT ?x WHERE { { SELECT ?x ?inner WHERE { ?x :p ?inner } } "
       "FILTER(?inner = \"private\") } } ?x :q ?shared }",
       "?x\t?shared\n"
       "<http://example.org/a>\t\"first\"\n"),
  BOTH("subquery inside MINUS", "?x ?shared",
       "{ ?x :q ?shared MINUS { { SELECT ?x ?y WHERE "
       "{ ?x :p ?y } } FILTER(?y = \"private\") } }",
       "?x\t?shared\n"),
  BOTH("projection order", "?x ?shared ?last",
       "{ { SELECT ?x WHERE { ?x :p ?first ; :q ?second } } "
       "?x :q ?shared ; :p ?last }",
       "?x\t?shared\t?last\n"
       "<http://example.org/a>\t\"first\"\t\"private\"\n"),
  BOTH("standalone trailing VALUES", "?v",
       "{} VALUES ?v { 7 }", "?v\n7\n"),
  BOTH("unbound BIND after an omitted column", "?x ?shared ?z",
       "{ ?x :q ?shared BIND(?missing AS ?z) }",
       "?x\t?shared\t?z\n<http://example.org/a>\t\"first\"\t\n"),
  BOTH("nested filter without outer triples", "?x",
       "{ { SELECT ?x { { SELECT ?x ?local { ?x :p ?local } } "
       "FILTER(?local = \"private\") } } }",
       "?x\n<http://example.org/a>\n"),
  BOTH("computed subquery column", "?n",
       "{ { SELECT (1 AS ?n) {} } }", "?n\n1\n"),
  BOTH("inline VALUES with MINUS", "?x ?shared ?v",
       "{ ?x :q ?shared VALUES ?v { \"val\" } MINUS { ?x :r ?v } }",
       "?x\t?shared\t?v\n"
       "<http://example.org/a>\t\"first\"\t\"val\"\n"),
  BOTH("trailing VALUES with MINUS", "?x ?shared ?v",
       "{ ?x :q ?shared MINUS { ?x :r ?v } } VALUES ?v { \"val\" }",
       "?x\t?shared\t?v\n"
       "<http://example.org/a>\t\"first\"\t\"val\"\n"),
  NAMED("OPTIONAL condition inherits GRAPH", "?s ?z",
        "{ GRAPH :graph { ?s :p \"private\" FILTER(true) OPTIONAL { ?s :q ?z "
        "FILTER EXISTS { ?s :p ?x } } } }",
        "?s\t?z\n<http://example.org/a>\t\"first\"\n"),
  NAMED("subquery projection inherits GRAPH without FILTER", "?s ?x",
        "{ GRAPH :graph { { SELECT ?s (IF(EXISTS { ?s :q ?z }, 1, 0) AS ?x) "
        "WHERE { ?s :p \"private\" } } } }",
        "?s\t?x\n<http://example.org/a>\t1\n"),
  NAMED("subquery projection inherits GRAPH with FILTER", "?s ?x",
        "{ GRAPH :graph { { SELECT ?s (IF(EXISTS { ?s :q ?z }, 1, 0) AS ?x) "
        "WHERE { ?s :p \"private\" FILTER(true) } } } }",
        "?s\t?x\n<http://example.org/a>\t1\n"),
  NAMED("FILTER origin stays inside GRAPH", "?s ?x",
        "{ GRAPH :graph { ?s :p \"private\" FILTER(true) } "
        "BIND(IF(EXISTS { ?s :q ?z }, 1, 0) AS ?x) }",
        "?s\t?x\n<http://example.org/a>\t0\n"),
  NAMED("graph origin with EXISTS", "?g ?x ?shared",
        "{ GRAPH ?g { ?x :q ?shared } FILTER EXISTS { ?g :p ?hidden } }",
        "?g\t?x\t?shared\n"),
  NAMED("graph origin", "?g ?x ?shared",
        "{ GRAPH ?g { ?x :q ?shared } }",
        "?g\t?x\t?shared\n"
        "<http://example.org/graph>\t<http://example.org/a>\t\"first\"\n"),

  /* Expressions must see only the current input bindings. */
  BOTH("alias chain inside subquery", "?a ?b",
       "{ { SELECT (1 AS ?a) (?a + 1 AS ?b) WHERE {} } }",
       "?a\t?b\n1\t2\n"),
  BOTH("previous BIND output", "?a ?d",
       "{ VALUES ?a { 1 2 3 } BIND(COALESCE(?d, 0) + ?a AS ?d) } ORDER BY ?a",
       "?a\t?d\n"
       "1\t1\n"
       "2\t2\n"
       "3\t3\n"),
  BOTH("later join column", "?a ?x ?d ?o",
       "{ VALUES ?a { 1 2 } BIND(COALESCE(?x, \"none\") AS ?d) "
       "?x :q ?o } ORDER BY ?a",
       "?a\t?x\t?d\t?o\n"
       "1\t<http://example.org/a>\t\"none\"\t\"first\"\n"
       "2\t<http://example.org/a>\t\"none\"\t\"first\"\n"),
  BOTH("later VALUES in OPTIONAL", "?a ?b ?w",
       "{ VALUES ?a { 1 2 } OPTIONAL { VALUES ?b { 1 } "
       "FILTER(!BOUND(?w)) } VALUES ?w { 3 } } ORDER BY ?a",
       "?a\t?b\t?w\n"
       "1\t1\t3\n"
       "2\t1\t3\n"),
  BOTH("private name in BIND", "?x ?w",
       "{ { SELECT ?x { ?x :p ?h } } BIND(COALESCE(?h, \"none\") AS ?w) }",
       "?x\t?w\n"
       "<http://example.org/a>\t\"none\"\n"),
  BOTH("private name in projection", "?x ?w",
       "{ { SELECT ?x (COALESCE(?h, \"none\") AS ?w) "
       "WHERE { { SELECT ?x { ?x :p ?h } } } } }",
       "?x\t?w\n"
       "<http://example.org/a>\t\"none\"\n"),
  BOTH("private name in FILTER", "?x",
       "{ { SELECT ?x { ?x :p ?h } } FILTER(BOUND(?h)) }",
       "?x\n"),
  BOTH("private name in OPTIONAL", "?x ?o",
       "{ { SELECT ?x { ?x :p ?h } } OPTIONAL "
       "{ ?x :q ?o FILTER(!BOUND(?h)) } }",
       "?x\t?o\n"
       "<http://example.org/a>\t\"first\"\n"),
  /* The anonymous variable _:h must not expose the private variable ?h. */
  BOTH("blank node in BIND input", "?x ?w",
       "{ { SELECT ?x { ?x :p ?h } } ?x :q _:h "
       "BIND(COALESCE(?h, \"none\") AS ?w) }",
       "?x\t?w\n<http://example.org/a>\t\"none\"\n"),
  BOTH("blank node in FILTER input", "?x",
       "{ { SELECT ?x { ?x :p ?h } } ?x :q _:h FILTER(BOUND(?h)) }",
       "?x\n"),
  BOTH("blank node in OPTIONAL input", "?x ?o",
       "{ { SELECT ?x { ?x :p ?h } } OPTIONAL "
       "{ ?x :q ?o ; :p _:h FILTER(!BOUND(?h)) } }",
       "?x\t?o\n<http://example.org/a>\t\"first\"\n"),
  /* A later binding of ?h needs its own column even when _:h came first. */
  BOTH("blank node on left of MINUS", "?x",
       "{ ?x :q _:h MINUS { ?x :p ?h FILTER(BOUND(?h)) } }",
       "?x\n"),
  BOTH("blank node on right of MINUS", "?x ?h",
       "{ ?x :q ?h MINUS { ?x :p _:h } }",
       "?x\t?h\n"),
  BOTH("named column from OPTIONAL after blank node", "?x ?h",
       "{ ?x :q _:h OPTIONAL { ?x :p ?h } }",
       "?x\t?h\n<http://example.org/a>\t\"private\"\n"),
  BOTH("blank node outside NOT EXISTS", "?x",
       "{ ?x :q _:h FILTER NOT EXISTS { ?x :p ?h } }",
       "?x\n"),
  EXPLICIT("blank node inside EXISTS", "?x",
           "{ ?x :q ?h FILTER(?h = \"first\") FILTER EXISTS { ?x :p _:h } }",
           "?x\n<http://example.org/a>\n"),
  BOTH("BIND target after blank node", "?x ?h",
       "{ ?x :q _:h BIND(7 AS ?h) }",
       "?x\t?h\n<http://example.org/a>\t7\n"),
  EXPLICIT("named BIND input after blank node", "?x ?w",
           "{ { ?x :q _:h } OPTIONAL { ?x :p ?h } BIND(?h AS ?w) }",
           "?x\t?w\n<http://example.org/a>\t\"private\"\n"),
  EXPLICIT("named FILTER input after blank node", "?x",
           "{ { ?x :q _:h } OPTIONAL { ?x :p ?h } FILTER(BOUND(?h)) }",
           "?x\n<http://example.org/a>\n"),
  EXPLICIT("named OPTIONAL input after blank node", "?x ?o",
           "{ { ?x :q _:h } OPTIONAL { ?x :p ?h } "
           "OPTIONAL { ?x :q ?o FILTER(BOUND(?h)) } }",
           "?x\t?o\n<http://example.org/a>\t\"first\"\n"),
  EXPLICIT("named variable in second UNION branch", "?x ?w",
           "{ { ?x :q _:h } UNION { ?x :p ?h } BIND(?h AS ?w) } "
           "ORDER BY BOUND(?w)",
           "?x\t?w\n<http://example.org/a>\t\n"
           "<http://example.org/a>\t\"private\"\n"),
  BOTH("blank node before named variable in one pattern", "?x ?h ?w",
       "{ ?x :q _:h . ?x :p ?h BIND(?h AS ?w) }",
       "?x\t?h\t?w\n<http://example.org/a>\t\"private\"\t\"private\"\n"),
  BOTH("named variable before blank node", "?x ?h",
       "{ { ?x :p ?h } { ?x :q _:h } }",
       "?x\t?h\n<http://example.org/a>\t\"private\"\n"),
  EXPLICIT("joined blank node with bound test", "?x",
           "{ { ?x :q _:h } { ?x :p ?h } FILTER(BOUND(?h)) }",
           "?x\n<http://example.org/a>\n"),
  EXPLICIT("joined blank node with value test", "?x",
           "{ { ?x :q _:h } { ?x :p ?h } FILTER(?h = \"private\") }",
           "?x\n<http://example.org/a>\n"),
  BOTH("independent outer binding", "?x ?h ?visible",
       "{ { SELECT ?x { ?x :p ?h } } ?x :p ?h BIND(?h AS ?visible) }",
       "?x\t?h\t?visible\n"
       "<http://example.org/a>\t\"private\"\t\"private\"\n"),
  TEST_END
};

const regression_test tests_38_aliases[] = {
  EXPLICIT("group by named column after blank node", "?h (COUNT(*) AS ?c)",
           "{ ?x :q _:h OPTIONAL { ?x :p ?h } } GROUP BY ?h",
           "?h\t?c\n\"private\"\t1\n"),
  EXPLICIT("named projection input after blank node", "?x (?h AS ?w)",
           "{ { ?x :q _:h } OPTIONAL { ?x :p ?h } }",
           "?x\t?w\n<http://example.org/a>\t\"private\"\n"),
  EXPLICIT("blank node in projection input", "?x (COALESCE(?h, \"none\") AS ?w)",
           "{ { SELECT ?x { ?x :p ?h } } ?x :q _:h }",
           "?x\t?w\n<http://example.org/a>\t\"none\"\n"),
  EXPLICIT("earlier alias", "(1 AS ?a) (?a + 1 AS ?b)", "{}",
           "?a\t?b\n1\t2\n"),
  EXPLICIT("aggregate alias", "?x (COUNT(?p) AS ?n) (?n * 2 AS ?m)",
           "{ ?x ?p ?h } GROUP BY ?x ORDER BY ?x",
           "?x\t?n\t?m\n"
           "<http://example.org/a>\t2\t4\n"
           "<http://example.org/b>\t1\t2\n"),
  EXPLICIT("forward and backward references on successive rows",
           "(COALESCE(?t, \"none\") AS ?q) (STR(?h) AS ?t) (STRLEN(?t) AS ?n)",
           "{ ?x ?p ?h } ORDER BY ?h",
           "?q\t?t\t?n\n"
           "\"none\"\t\"first\"\t5\n"
           "\"none\"\t\"private\"\t7\n"
           "\"none\"\t\"second\"\t6\n"),
  EXPLICIT("failed alias cannot retain the previous value",
           "(?v + 1 AS ?a) (COALESCE(?a, 0) AS ?b)",
           "{ VALUES ?v { 1 UNDEF } }",
           "?a\t?b\n2\t2\n\t0\n"),
  TEST_END
};
