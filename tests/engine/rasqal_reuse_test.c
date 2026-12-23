/* -*- Mode: c; c-basic-offset: 2 -*-
 *
 * rasqal_reuse_test.c - Reuse a prepared query across datasets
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
 *
 */

#ifdef HAVE_CONFIG_H
#include <rasqal_config.h>
#endif

#ifdef WIN32
#include <win32_rasqal_config.h>
#endif

#include "rasqal_reuse_fixture.h"

static const reuse_case count_case = {
  (const unsigned char*)"SELECT (COUNT(?s) AS ?n) WHERE { ?s <urn:p> <urn:o> }",
  1,
  { { "1" }, { "1" }, { "1" }, { "0" } }
};

/* The least frequent key changes with the dataset.  Only ORDER BY
 * references COUNT, so each execution needs its saved definition. */
static const reuse_case order_case = {
  (const unsigned char*)"SELECT ?key WHERE { ?s <urn:p> <urn:o> . "
                       "VALUES (?s ?key) { "
                       "(<urn:a> 1) (<urn:a> 1) (<urn:a> 2) "
                       "(<urn:b> 1) (<urn:b> 2) (<urn:b> 2) "
                       "(<urn:c> 1) (<urn:c> 1) (<urn:c> 2) } } "
                       "GROUP BY ?key ORDER BY ASC(COUNT(?s)) LIMIT 1",
  1,
  { { "2" }, { "1" }, { "2" }, { NULL } }
};

int
main(void)
{
  rasqal_world *world = rasqal_new_world();
  int rc = 1;

  if(!world)
    return 1;
  if(!rasqal_world_open(world))
    rc = run_queries(world, &graph_case, 8, 1, 1) ||
         run_queries(world, &count_case, 8, 1, 1) ||
         run_queries(world, &order_case, 8, 1, 1);
  rasqal_free_world(world);
  return rc;
}
