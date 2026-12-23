/* -*- Mode: c; c-basic-offset: 2 -*-
 *
 * rasqal_reuse_fixture.h - Shared SELECT reuse workload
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

#ifndef RASQAL_REUSE_FIXTURE_H
#define RASQAL_REUSE_FIXTURE_H

#include <stdio.h>
#include <string.h>
#include <rasqal.h>

static char datasets[][2][64] = {
  { "<urn:a> <urn:p> <urn:o> .\n", "<urn:a> <urn:q> <urn:x> .\n" },
  { "<urn:b> <urn:p> <urn:o> .\n", "" },
  { "<urn:c> <urn:p> <urn:o> .\n", "<urn:c> <urn:q> <urn:y> .\n" },
  { "<urn:d> <urn:q> <urn:o> .\n", "<urn:d> <urn:p> <urn:o> .\n" }
};

/* A NULL first value denotes a dataset with no matching row. */
typedef struct {
  const unsigned char *text;
  int columns;
  const char *expected[4][3];
} reuse_case;

static const reuse_case graph_case = {
  (const unsigned char*)"SELECT ?s ?g ?v WHERE { ?s <urn:p> <urn:o> . "
                       "OPTIONAL { GRAPH ?g { ?s <urn:q> ?v } } }",
  3,
  {
    { "urn:a", "urn:first", "urn:x" },
    { "urn:b", NULL, NULL },
    { "urn:c", "urn:second", "urn:y" },
    { NULL, NULL, NULL }
  }
};

static int
execute_set(rasqal_world *world, rasqal_query *query, int set, int early,
            const reuse_case *test)
{
  raptor_world *rw = rasqal_world_get_raptor(world);
  raptor_sequence *graphs = rasqal_query_get_data_graph_sequence(query);
  raptor_iostream *streams[2] = { NULL, NULL };
  rasqal_query_results *results = NULL;
  rasqal_data_graph *dg;
  int i;
  int rc = 1;

  for(i = 0; i < 2 && datasets[set][i][0]; i++) {
    char *data = datasets[set][i];
    raptor_uri *base = raptor_new_uri(rw, (const unsigned char*)
                                      (set ? "urn:second" : "urn:first"));
    if(!base)
      goto done;
    streams[i] = raptor_new_iostream_from_string(rw, data, strlen(data));
    dg = streams[i] ? rasqal_new_data_graph_from_iostream(
        world, streams[i], base, i ? base : NULL,
        i ? RASQAL_DATA_GRAPH_NAMED : RASQAL_DATA_GRAPH_BACKGROUND,
        NULL, "ntriples", NULL) : NULL;
    raptor_free_uri(base);
    if(!dg || rasqal_query_add_data_graph(query, dg))
      goto done;
  }

  results = rasqal_query_execute(query);
  if(!results || rasqal_query_results_get_bindings_count(results) != test->columns)
    goto done;
  if(test->expected[set][0]) {
    if(rasqal_query_results_finished(results))
      goto done;
    for(i = 0; i < test->columns; i++) {
      rasqal_literal *value = rasqal_query_results_get_binding_value(results, i);
      const char *actual = value ? (const char*)rasqal_literal_as_string(value) : NULL;
      const char *want = test->expected[set][i];
      if(want ? (!actual || strcmp(actual, want)) : !!value) {
        fprintf(stderr, "Set %d column %d expected %s, got %s\n",
                set, i, want ? want : "-", actual ? actual : "-");
        goto done;
      }
    }
    if(early) {
      rc = 0;
      goto done;
    }
    rasqal_query_results_next(results);
  }
  rc = !rasqal_query_results_finished(results) ||
       rasqal_query_results_get_count(results) < 0;

  done:
  if(results)
    rasqal_free_query_results(results);
  while((dg = (rasqal_data_graph*)raptor_sequence_pop(graphs)))
    rasqal_free_data_graph(dg);
  for(i = 0; i < 2; i++)
    if(streams[i])
      raptor_free_iostream(streams[i]);
  return rc;
}

static int
run_queries(rasqal_world *world, const reuse_case *test, int count,
            int reuse, int early)
{
  rasqal_query *query = NULL;
  int i;

  for(i = 0; i < count; i++) {
    if(!query) {
      query = rasqal_new_query(world, "sparql", NULL);
      if(!query || rasqal_query_prepare(query, test->text, NULL))
        break;
    }
    if(execute_set(world, query, i % 4, early && !i, test)) {
      fprintf(stderr, "Execution %d failed\n", i);
      break;
    }
    if(!reuse) {
      rasqal_free_query(query);
      query = NULL;
    }
  }
  if(query)
    rasqal_free_query(query);
  return i != count;
}

#endif
