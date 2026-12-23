/* -*- Mode: c; c-basic-offset: 2 -*-
 *
 * 104.c - Regression tests for issue #104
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

const regression_test tests_104[] = {
  { "Shared graph variable keeps the subject", SELF_GRAPH_QUERY, NULL,
    SELECT_QUERY("?g ?s", "{ GRAPH ?g { ?s :self ?g } } ORDER BY ?g"),
    "?g\t?s\n<http://example.org/g1.ttl>\t<http://example.org/a>\n"
    "<http://example.org/g2.ttl>\t<http://example.org/b>\n" },
  { "Subject before the shared graph variable", SELF_GRAPH_QUERY, NULL,
    SELECT_QUERY("?s ?g", "{ GRAPH ?g { ?s :self ?g } } ORDER BY ?s"),
    "?s\t?g\n<http://example.org/a>\t<http://example.org/g1.ttl>\n"
    "<http://example.org/b>\t<http://example.org/g2.ttl>\n" },
  { "Reject another graph's name", SELF_GRAPH_QUERY, NULL,
    SELECT_QUERY("?g", "{ GRAPH ?g { :wrong :self ?g } }"), "?g\n" },
  { "UNION fills an unbound graph column", SELF_GRAPH_QUERY, NULL,
    SELECT_QUERY("?g ?s", "{ GRAPH ?g { { ?s :self ?g } UNION "
                 "{ ?s :self :g2.ttl } } } ORDER BY ?g ?s"),
    "?g\t?s\n<http://example.org/g1.ttl>\t<http://example.org/a>\n"
    "<http://example.org/g1.ttl>\t<http://example.org/wrong>\n"
    "<http://example.org/g2.ttl>\t<http://example.org/b>\n"
    "<http://example.org/g2.ttl>\t<http://example.org/b>\n" },
  TEST_END
};
