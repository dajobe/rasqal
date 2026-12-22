/* -*- Mode: c; c-basic-offset: 2 -*-
 *
 * 92.c - Regression tests for issue #92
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

const regression_test tests_92[] = {
  { "EXISTS Filter sees named graph binding", DEFAULT_AND_NAMED_QUERY, "53.ttl",
    SELECT_QUERY("?s", "{ ?s :p ?v FILTER EXISTS { "
                 "GRAPH ?g { ?s :q ?w } FILTER(?w = 2) } }"),
    "?s\n<http://example.org/a>\n" },
  { "NOT EXISTS Filter sees named graph binding", DEFAULT_AND_NAMED_QUERY, "53.ttl",
    SELECT_QUERY("?s", "{ ?s :p ?v FILTER NOT EXISTS { "
                 "GRAPH ?g { ?s :q ?w } FILTER(?w = 2) } }"),
    "?s\n<http://example.org/b>\n" },
  { "Named and default graphs must agree on w", DEFAULT_AND_NAMED_QUERY, "53.ttl",
    SELECT_QUERY("?s", "{ ?s :p ?v FILTER EXISTS { "
                 "GRAPH ?g { ?s :q ?w } ?s :p ?w } }"),
    "?s\n" },
  { "Missing graph has no solutions", DEFAULT_AND_NAMED_QUERY, "53.ttl",
    SELECT_QUERY("?s", "{ ?s :p ?v FILTER EXISTS { GRAPH :missing { ?s :q ?w } } }"),
    "?s\n" },
  { "Both UNION branches inherit the outer graph", DEFAULT_AND_NAMED_QUERY, "53.ttl",
    SELECT_QUERY("?s", "{ GRAPH ?g { ?s :p ?v FILTER EXISTS { "
                 "{ ?s :zz ?w } UNION { ?s :r ?w } FILTER(?w = 3) } } }"),
    "?s\n<http://example.org/a>\n" },
  TEST_END
};
