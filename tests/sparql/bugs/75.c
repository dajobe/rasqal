/* -*- Mode: c; c-basic-offset: 2 -*-
 *
 * 75.c - Regression tests for issue #75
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

const regression_test tests_75[] = {
  EXPLICIT("Later MINUS cannot bind a NOT EXISTS variable", "?s",
           "{ ?s :p ?v MINUS { ?s :p ?v FILTER NOT EXISTS { ?s :q ?w } } "
           "MINUS { ?s :r ?w } }", "?s\n<http://example.org/a>\n"),
  EXPLICIT("Renaming the later MINUS variable preserves the result", "?s",
           "{ ?s :p ?v MINUS { ?s :p ?v FILTER NOT EXISTS { ?s :q ?w } } "
           "MINUS { ?s :r ?z } }", "?s\n<http://example.org/a>\n"),
  EXPLICIT("Later MINUS cannot bind an EXISTS variable", "?s",
           "{ ?s :p ?v MINUS { ?s :p ?v FILTER EXISTS { ?s :q ?w } } "
           "MINUS { ?s :r ?w } }", "?s\n"),
  EXPLICIT("NOT EXISTS retains bindings from its own input", "?s",
           "{ ?s :p ?v MINUS { ?s :p ?w FILTER NOT EXISTS { ?s :q ?w } } "
           "MINUS { ?s :r ?w } }", "?s\n"),
  TEST_END
};
