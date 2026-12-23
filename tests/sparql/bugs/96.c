/* -*- Mode: c; c-basic-offset: 2 -*-
 *
 * 96.c - Regression tests for issue #96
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

const regression_test tests_96[] = {
  { "Anonymous subjects do not distinguish mappings", INLINE_QUERY, "53.ttl",
    SELECT_QUERY("(COUNT(DISTINCT *) AS ?d)", "{ [] :q ?w }"),
    "?d\n2\n" },
  { "Labelled blank nodes do not distinguish mappings", INLINE_QUERY, "53.ttl",
    SELECT_QUERY("(COUNT(DISTINCT *) AS ?d)", "{ _:s :q ?w }"),
    "?d\n2\n" },
  { "All anonymous matches share one empty mapping", INLINE_QUERY, "53.ttl",
    SELECT_QUERY("(COUNT(DISTINCT *) AS ?d) (COUNT(*) AS ?n)", "{ [] :q [] }"),
    "?d\t?n\n1\t3\n" },
  { "Named subjects distinguish mappings", INLINE_QUERY, "53.ttl",
    SELECT_QUERY("(COUNT(DISTINCT *) AS ?d)", "{ ?s :q ?w }"),
    "?d\n3\n" },
  { "Unbound named positions survive anonymous matches", INLINE_QUERY, "53.ttl",
    SELECT_QUERY("(COUNT(DISTINCT *) AS ?d)",
                 "{ [] :q ?w VALUES (?x ?y) { (1 UNDEF) (UNDEF 1) } }"),
    "?d\n4\n" },
  TEST_END
};
