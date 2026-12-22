/* -*- Mode: c; c-basic-offset: 2 -*-
 *
 * srj_benchmark.c - Measure SRJ reads on Linux (see SRJ-BENCHMARK.md)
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

#include <rasqal_config.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <time.h>
#include <raptor.h>
#include <rasqal.h>
#include <rasqal_internal.h>

static double
milliseconds(void)
{
  struct timespec ts;
  if(clock_gettime(CLOCK_MONOTONIC, &ts))
    exit(1);
  return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6;
}

static void
write_head(FILE* fh, int cols)
{
  int c;
  fputs("\"head\":{\"vars\":[", fh);
  for(c = 0; c < cols; c++)
    fprintf(fh, "%s\"v%d\"", c ? "," : "", c);
  fputs("]}", fh);
}

static FILE*
fixture(int rows, int cols, int stride, int head_first)
{
  FILE* fh = tmpfile();
  int r, c;
  if(!fh)
    exit(1);
  fputc('{', fh);
  if(head_first) {
    write_head(fh, cols);
    fputc(',', fh);
  }
  fputs("\"results\":{\"bindings\":[", fh);
  for(r = 0; r < rows; r++) {
    int comma = 0;
    fputs(r ? ",{" : "{", fh);
    /* Reverse key order so positional reads cannot pass validation. */
    for(c = cols - 1; c >= 0; c--)
      if(c % stride == r % stride)
        fprintf(fh, "%s\"v%d\":{\"type\":\"literal\",\"value\":\"%d-%d\"}",
                comma++ ? "," : "", c, r, c);
    fputc('}', fh);
  }
  fputs("]}", fh);
  if(!head_first) {
    fputc(',', fh);
    write_head(fh, cols);
  }
  fputc('}', fh);
  if(ferror(fh) || fseek(fh, 0, SEEK_SET))
    exit(1);
  return fh;
}

static int
positive(const char* arg)
{
  char* end;
  long n = strtol(arg, &end, 10);
  if(*end || n < 1 || n > 10000000)
    exit(1);
  return (int)n;
}

int
main(int argc, char** argv)
{
  int rows, cols, stride, r, c;
  double start, first, finish;
  struct rusage usage;
  FILE* fh;
  rasqal_world* world;
  raptor_world* rw;
  rasqal_query_results_formatter* format;
  rasqal_variables_table* vars;
  raptor_iostream* input;
  raptor_uri* base;
  rasqal_rowsource* rs;
  rasqal_row** data;
  char expected[64];

  if(argc != 5 || (strcmp(argv[4], "head") && strcmp(argv[4], "results"))) {
    fprintf(stderr, "Usage: %s rows columns stride head|results\n", argv[0]);
    return 1;
  }
  rows = positive(argv[1]);
  cols = positive(argv[2]);
  stride = positive(argv[3]);
  fh = fixture(rows, cols, stride, !strcmp(argv[4], "head"));
  world = rasqal_new_world();
  if(!world || rasqal_world_open(world))
    return 1;
  rw = rasqal_world_get_raptor(world);
  format = rasqal_new_query_results_formatter(world, "srj", NULL, NULL);
  vars = rasqal_new_variables_table(world);
  input = raptor_new_iostream_from_file_handle(rw, fh);
  base = raptor_new_uri(rw, (const unsigned char*)"urn:benchmark");
  data = RASQAL_CALLOC(rasqal_row**, rows, sizeof(*data));
  if(!format || !vars || !input || !base || !data)
    return 1;

  start = milliseconds();
  rs = rasqal_query_results_formatter_get_read_rowsource(world, input, format,
                                                        vars, base, 0);
  if(!rs)
    return 1;
  data[0] = rasqal_rowsource_read_row(rs);
  first = milliseconds();
  for(r = 1; r < rows; r++)
    data[r] = rasqal_rowsource_read_row(rs);
  if(rasqal_rowsource_read_row(rs) || rs->failed || rs->size != cols)
    return 1;
  finish = milliseconds();
  if(getrusage(RUSAGE_SELF, &usage))
    return 1;

  for(c = 0; c < cols; c++) {
    rasqal_variable* v = rasqal_rowsource_get_variable_by_offset(rs, c);
    snprintf(expected, sizeof(expected), "v%d", c);
    if(!v || strcmp((const char*)v->name, expected))
      return 1;
  }
  for(r = 0; r < rows; r++) {
    if(!data[r] || data[r]->size != cols)
      return 1;
    for(c = 0; c < cols; c++) {
      rasqal_literal* l = data[r]->values[c];
      snprintf(expected, sizeof(expected), "%d-%d", r, c);
      if(c % stride == r % stride ?
         (!l || l->type != RASQAL_LITERAL_STRING || !l->string ||
          strcmp((const char*)l->string, expected)) : l != NULL) {
        fprintf(stderr, "Unexpected binding at row %d column %d\n", r, c);
        return 1;
      }
    }
    rasqal_free_row(data[r]);
  }
  RASQAL_FREE(rasqal_row**, data);
  rasqal_free_rowsource(rs);
  raptor_free_uri(base);
  raptor_free_iostream(input);
  rasqal_free_variables_table(vars);
  rasqal_free_query_results_formatter(format);
  rasqal_free_world(world);
  fclose(fh);
  printf("%d,%d,%d,%s,%.3f,%.3f,%ld\n", rows, cols, stride, argv[4],
         first - start, finish - start, usage.ru_maxrss);
  return 0;
}
