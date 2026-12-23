/* -*- Mode: c; c-basic-offset: 2 -*-
 *
 * 86.c - Regression tests for issue #86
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

#define TYPED_ABC "'abc'^^<http://www.w3.org/2001/XMLSchema#string>"

const regression_test tests_86[] = {
  EXPLICIT("DISTINCT merges plain and explicitly typed strings",
           "DISTINCT ?v", "{ VALUES ?v { 'abc' " TYPED_ABC " } }",
           "?v\n\"abc\"\n"),
  EXPLICIT("DISTINCT retains the first binding when typed comes first",
           "DISTINCT ?v", "{ VALUES ?v { " TYPED_ABC " 'abc' } }",
           "?v\n\"abc\"^^<http://www.w3.org/2001/XMLSchema#string>\n"),
  EXPLICIT("GROUP BY merges equivalent strings", "?v (COUNT(*) AS ?n)",
           "{ VALUES ?v { 'abc' " TYPED_ABC " 'abc' } } GROUP BY ?v",
           "?v\t?n\n\"abc\"\t3\n"),
  EXPLICIT("COUNT DISTINCT preserves lexical, language and datatype differences",
           "(COUNT(DISTINCT ?v) AS ?n)",
           "{ VALUES ?v { 'abc' 'abc'^^<urn:custom> " TYPED_ABC
           " 'ABC' 'abc'@en 'abc'@fr } }", "?n\n5\n"),
  { "Triple patterns share a string binding", INLINE_QUERY, "86.ttl",
    SELECT_QUERY("?v", "{ ?a <urn:s> ?v . ?b <urn:t> ?v }"),
    "?v\n\"abc\"\n" },
  { "Separate groups join equivalent string bindings", INLINE_QUERY, "86.ttl",
    SELECT_QUERY("?v", "{ { ?a <urn:s> ?v } { ?b <urn:t> ?v } }"),
    "?v\n\"abc\"\n" },
  { "Plain constant matches only the equivalent typed string",
    INLINE_QUERY, "86.ttl", SELECT_QUERY("?s", "{ ?s <urn:t> 'abc' }"),
    "?s\n<urn:b>\n" },
  { "Typed constant matches a plain string", INLINE_QUERY, "86.ttl",
    SELECT_QUERY("?s", "{ ?s <urn:s> " TYPED_ABC " }"),
    "?s\n<urn:a>\n" },
  TEST_END
};
