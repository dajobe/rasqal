/* -*- Mode: c; c-basic-offset: 2 -*-
 *
 * query-model.c - Run SELECT queries on one Redland model (see README.html)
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

#include <stdio.h>
#include <string.h>
#include <redland.h>

/* Inline queries have no source file location to print. */
static int
log_message(void* user_data, librdf_log_message* message)
{
  (void)user_data;
  fprintf(stderr, "%s\n", librdf_log_message_message(message));
  return 1;
}

static int
run_select(librdf_world* world, librdf_model* model, librdf_uri* base_uri,
           const char* text)
{
  librdf_query* query;
  librdf_query_results* results;
  int count;
  int rc = 1;

  query = librdf_new_query(world, "sparql", NULL,
                           (const unsigned char*)text, base_uri);
  if(!query)
    return 1;

  results = librdf_model_query_execute(model, query);
  if(!results || !librdf_query_results_is_bindings(results))
    goto done;

  count = librdf_query_results_get_bindings_count(results);
  if(count < 0)
    goto done;
  while(!librdf_query_results_finished(results)) {
    int i;
    for(i = 0; i < count; i++) {
      librdf_node* value = librdf_query_results_get_binding_value(results, i);
      if(i)
        putchar('\t');
      if(value) {
        librdf_node_print(value, stdout);
        librdf_free_node(value);
      }
    }
    putchar('\n');
    librdf_query_results_next(results);
  }
  rc = 0;

  done:
  if(results)
    librdf_free_query_results(results);
  librdf_free_query(query);
  return rc;
}

int
main(int argc, char** argv)
{
  librdf_world* world;
  librdf_uri* uri;
  librdf_storage* storage = NULL;
  librdf_model* model = NULL;
  int reload = argc > 1 && !strcmp(argv[1], "--reload");
  int first = reload ? 3 : 2;
  int i;
  int rc = 1;

  if(argc <= first) {
    fprintf(stderr, "Usage: %s [--reload] FILE SELECT [SELECT ...]\n", argv[0]);
    return 1;
  }
  world = librdf_new_world();
  if(!world)
    return 1;
  librdf_world_set_logger(world, NULL, log_message);
  librdf_world_open(world);
  uri = librdf_new_uri_from_filename(world, argv[first - 1]);
  if(!uri)
    goto done;

  for(i = first; i < argc; i++) {
    if(!model) {
      storage = librdf_new_storage(world, "hashes", NULL, "hash-type='memory'");
      if(!storage)
        goto done;
      model = librdf_new_model(world, storage, NULL);
      if(!model || librdf_model_load(model, uri, "turtle", NULL, NULL)) {
        fprintf(stderr, "Could not load %s\n", argv[first - 1]);
        goto done;
      }
    }

    printf("Query %d\n", i - first + 1);
    if(run_select(world, model, uri, argv[i])) {
      fprintf(stderr, "SELECT query %d failed\n", i - first + 1);
      goto done;
    }

    /* For timing comparisons only, discard the model after each query. */
    if(reload) {
      librdf_free_model(model);
      librdf_free_storage(storage);
      model = NULL;
      storage = NULL;
    }
  }
  rc = fflush(stdout) || ferror(stdout);

  done:
  if(model)
    librdf_free_model(model);
  if(storage)
    librdf_free_storage(storage);
  if(uri)
    librdf_free_uri(uri);
  librdf_free_world(world);
  return rc;
}
