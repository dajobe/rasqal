/* -*- Mode: c; c-basic-offset: 2 -*-
 *
 * 95.c - Regression tests for issue #95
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

const regression_test tests_95[] = {
  { "COUNT only in HAVING selects the singleton group", INLINE_QUERY, "53.ttl",
    SELECT_QUERY("?w", "{ ?z :q ?w } GROUP BY ?w HAVING (COUNT(?z) = 1)"),
    "?w\n2\n" },
  { "HAVING repeats a projected COUNT", INLINE_QUERY, "53.ttl",
    SELECT_QUERY("?w (COUNT(?z) AS ?n)",
                 "{ ?z :q ?w } GROUP BY ?w HAVING (COUNT(?z) = 2)"),
    "?w\t?n\n1\t2\n" },
  { "HAVING adds COUNT alongside projected SUM", INLINE_QUERY, "53.ttl",
    SELECT_QUERY("?w (SUM(?w) AS ?total)",
                 "{ ?z :q ?w } GROUP BY ?w HAVING (COUNT(?z) = 1)"),
    "?w\t?total\n2\t2\n" },
  { "HAVING filters the group key without aggregates", INLINE_QUERY, "53.ttl",
    SELECT_QUERY("?w", "{ ?z :q ?w } GROUP BY ?w HAVING (?w = 1)"),
    "?w\n1\n" },
  { "HAVING counts rows then distinct subjects", INLINE_QUERY, "53.ttl",
    SELECT_QUERY("?w", "{ ?z :q ?w . ?z ?p ?o } GROUP BY ?w "
                 "HAVING (COUNT(?z) = 3 && COUNT(DISTINCT ?z) = 1)"),
    "?w\n2\n" },
  { "HAVING counts distinct subjects then rows", INLINE_QUERY, "53.ttl",
    SELECT_QUERY("?w", "{ ?z :q ?w . ?z ?p ?o } GROUP BY ?w "
                 "HAVING (COUNT(DISTINCT ?z) = 1 && COUNT(?z) = 3)"),
    "?w\n2\n" },
  { "Projected COUNT differs from HAVING COUNT DISTINCT", INLINE_QUERY, "53.ttl",
    SELECT_QUERY("?w (COUNT(?z) AS ?n)", "{ ?z :q ?w . ?z ?p ?o } "
                 "GROUP BY ?w HAVING (COUNT(DISTINCT ?z) = 1)"),
    "?w\t?n\n2\t3\n" },
  { "Projected COUNT DISTINCT differs from HAVING COUNT", INLINE_QUERY, "53.ttl",
    SELECT_QUERY("?w (COUNT(DISTINCT ?z) AS ?n)", "{ ?z :q ?w . ?z ?p ?o } "
                 "GROUP BY ?w HAVING (COUNT(?z) = 3)"),
    "?w\t?n\n2\t1\n" },
  { "HAVING sums different variables", INLINE_QUERY, "53.ttl",
    SELECT_QUERY("?w", "{ ?z :q ?w . ?z :p ?o } GROUP BY ?w "
                 "HAVING (SUM(?w) = 2 && SUM(?o) = 6)"),
    "?w\n1\n" },
  { "HAVING sums different variables in reverse order", INLINE_QUERY, "53.ttl",
    SELECT_QUERY("?w", "{ ?z :q ?w . ?z :p ?o } GROUP BY ?w "
                 "HAVING (SUM(?o) = 6 && SUM(?w) = 2)"),
    "?w\n1\n" },
  { "SELECT and HAVING sum different variables", INLINE_QUERY, "53.ttl",
    SELECT_QUERY("?w (SUM(?w) AS ?s)", "{ ?z :q ?w . ?z :p ?o } "
                 "GROUP BY ?w HAVING (SUM(?o) = 6)"),
    "?w\t?s\n1\t2\n" },
  { "Compound SUM arguments retain their variables", INLINE_QUERY, "53.ttl",
    SELECT_QUERY("?w (SUM(?o + 1) AS ?s)", "{ ?z :q ?w . ?z :p ?o } "
                 "GROUP BY ?w HAVING (SUM(?w + 1) = 4)"),
    "?w\t?s\n1\t8\n" },
  { "Repeated SUM agrees across projection and HAVING", INLINE_QUERY, "53.ttl",
    SELECT_QUERY("?w (SUM(?o) AS ?a) (SUM(?o) AS ?b)",
                 "{ ?z :q ?w . ?z :p ?o } GROUP BY ?w "
                 "HAVING (SUM(?o) = 6 && SUM(?o) > 5)"),
    "?w\t?a\t?b\n1\t6\t6\n" },
  { "COUNT DISTINCT star compares complete group rows", INLINE_QUERY, "53.ttl",
    SELECT_QUERY("?w (COUNT(*) AS ?a) (COUNT(DISTINCT *) AS ?b)",
                 "{ ?z :q ?w . ?z ?p ?o } GROUP BY ?w ORDER BY ?w"),
    "?w\t?a\t?b\n1\t5\t5\n2\t3\t3\n" },
  EXPLICIT("COUNT DISTINCT star drops repeated mappings",
           "(COUNT(DISTINCT *) AS ?d) (COUNT(*) AS ?n)",
           "{ VALUES (?x ?y) { (1 2) (1 3) (1 2) (2 2) } }",
           "?d\t?n\n3\t4\n"),
  EXPLICIT("COUNT DISTINCT star preserves unbound positions",
           "(COUNT(DISTINCT *) AS ?d)",
           "{ VALUES (?x ?y) { (1 UNDEF) (UNDEF 1) (1 UNDEF) } }",
           "?d\n2\n"),
  EXPLICIT("HAVING counts distinct mappings within each group",
           "?x", "{ VALUES (?x ?y) { (1 2) (1 2) (2 2) (2 3) } } "
           "GROUP BY ?x HAVING (COUNT(*) = 2 && COUNT(DISTINCT *) = 1)",
           "?x\n1\n"),
  TEST_END
};
