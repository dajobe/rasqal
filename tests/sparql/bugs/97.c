/* -*- Mode: c; c-basic-offset: 2 -*-
 *
 * 97.c - Regression tests for issue #97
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

const regression_test tests_97[] = {
  { "COUNT skips an unmatched OPTIONAL", INLINE_QUERY, "53.ttl",
    SELECT_QUERY("(COUNT(?o) AS ?n) (COUNT(*) AS ?rows)",
                 "{ ?s :p 1 OPTIONAL { ?s :missing ?o } }"),
    "?n\t?rows\n0\t1\n" },
  EXPLICIT("COUNT skips unbound values before DISTINCT",
           "(COUNT(?o) AS ?n) (COUNT(DISTINCT ?o) AS ?d) (COUNT(*) AS ?rows)",
           "{ VALUES ?o { 1 UNDEF 1 2 UNDEF } }",
           "?n\t?d\t?rows\n3\t2\t5\n"),
  EXPLICIT("COUNT skips expression errors",
           "(COUNT(?o + 1) AS ?n) (COUNT(*) AS ?rows)",
           "{ VALUES ?o { 1 :bad 2 } }",
           "?n\t?rows\n2\t3\n"),
  EXPLICIT("COUNT retains groups with no bound values",
           "?g (COUNT(?o) AS ?n) (COUNT(DISTINCT ?o) AS ?d) (COUNT(*) AS ?rows)",
           "{ VALUES (?g ?o) { (1 2) (1 UNDEF) (2 UNDEF) } } "
           "GROUP BY ?g ORDER BY ?g",
           "?g\t?n\t?d\t?rows\n1\t1\t1\t2\n2\t0\t0\t1\n"),
  TEST_END
};
