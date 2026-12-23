/* -*- Mode: c; c-basic-offset: 2 -*-
 *
 * 100.c - Regression tests for issue #100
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

const regression_test tests_100[] = {
  { "Ascending COUNT stays out of the projection", INLINE_QUERY, "53.ttl",
    SELECT_QUERY("?w", "{ ?z :q ?w } GROUP BY ?w ORDER BY ASC(COUNT(?z))"),
    "?w\n2\n1\n" },
  { "Descending COUNT stays out of the projection", INLINE_QUERY, "53.ttl",
    SELECT_QUERY("?w", "{ ?z :q ?w } GROUP BY ?w ORDER BY DESC(COUNT(?z))"),
    "?w\n1\n2\n" },
  TEST_END
};

const regression_test tests_100_style_warnings[] = {
  { "SUM of a constant depends on group size", INLINE_QUERY, "53.ttl",
    SELECT_QUERY("?w", "{ ?z :q ?w } GROUP BY ?w ORDER BY DESC(SUM(1)) ?w"),
    "?w\n1\n2\n" },
  { "COUNT of a constant depends on group size", INLINE_QUERY, "53.ttl",
    SELECT_QUERY("?w", "{ ?z :q ?w } GROUP BY ?w ORDER BY ASC(COUNT(1))"),
    "?w\n2\n1\n" },
  { "SAMPLE of a constant leaves tied groups", INLINE_QUERY, "53.ttl",
    SELECT_QUERY("?w", "{ ?z :q ?w } GROUP BY ?w "
                       "ORDER BY DESC(SAMPLE(\"k\")) DESC(?w)"),
    "?w\n2\n1\n" },
  { "Arithmetic around SUM is evaluated per group", INLINE_QUERY, "53.ttl",
    SELECT_QUERY("?w", "{ ?z :q ?w } GROUP BY ?w "
                       "ORDER BY ASC(SUM(1) + 1) ?w"),
    "?w\n2\n1\n" },
  { "GROUP_CONCAT of constants retains each group member", INLINE_QUERY, "53.ttl",
    SELECT_QUERY("?w", "{ ?z :q ?w } GROUP BY ?w "
                       "ORDER BY ASC(STRLEN(GROUP_CONCAT(\"k\"))) ?w"),
    "?w\n2\n1\n" },
  { "SELECT, HAVING and ORDER BY share COUNT", INLINE_QUERY, "53.ttl",
    SELECT_QUERY("?w (COUNT(?z) AS ?n)",
                 "{ ?z :q ?w } GROUP BY ?w HAVING (COUNT(?z) > 0) "
                 "ORDER BY ASC(COUNT(?z))"),
    "?w\t?n\n2\t1\n1\t2\n" },
  TEST_END
};
