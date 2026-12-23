/* -*- Mode: c; c-basic-offset: 2 -*-
 *
 * reuse_benchmark.c - Compare repeated and one-time SELECT preparation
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

#include <errno.h>
#include <limits.h>
#include <stdlib.h>
#include <time.h>
#include "../engine/rasqal_reuse_fixture.h"

int
main(int argc, char **argv)
{
  rasqal_world *world;
  char *end;
  long count;
  double seconds[2];
  int reuse;
  int rc = 1;

  errno = 0;
  count = argc == 2 ? strtol(argv[1], &end, 10) : 0;
  if(errno || count <= 0 || count > INT_MAX || *end) {
    fprintf(stderr, "Usage: %s EXECUTIONS\n", argv[0]);
    return 1;
  }

  world = rasqal_new_world();
  if(!world)
    return 1;
  if(rasqal_world_open(world))
    goto done;

  for(reuse = 0; reuse <= 1; reuse++) {
    clock_t start = clock();
    clock_t finish;

    if(start == (clock_t)-1 ||
       run_queries(world, &graph_case, (int)count, reuse, 0))
      goto done;
    finish = clock();
    if(finish == (clock_t)-1 || finish < start)
      goto done;
    seconds[reuse] = (double)(finish - start) / CLOCKS_PER_SEC;
  }

  for(reuse = 0; reuse <= 1; reuse++)
    printf("%s: %ld executions in %.6f CPU seconds\n",
           reuse ? "prepare once" : "prepare each", count, seconds[reuse]);
  rc = 0;

  done:
  rasqal_free_world(world);
  return rc;
}
