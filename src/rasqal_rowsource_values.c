/* -*- Mode: c; c-basic-offset: 2 -*-
 *
 * rasqal_rowsource_values.c - Rasqal VALUES rowsource class
 *
 * Copyright (C) 2024, David Beckett http://www.dajobe.org/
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


#ifdef HAVE_CONFIG_H
#include <rasqal_config.h>
#endif

#ifdef WIN32
#include <win32_rasqal_config.h>
#endif

#include <stdio.h>
#include <string.h>
#ifdef HAVE_STDLIB_H
#include <stdlib.h>
#endif

#include <raptor.h>

#include "rasqal.h"
#include "rasqal_internal.h"


typedef struct
{
  /* VALUES bindings object */
  rasqal_bindings* bindings;

  /* current row offset in VALUES bindings */
  int offset;

  /* number of rows in VALUES bindings */
  int rows_size;
} rasqal_values_rowsource_context;


static int
rasqal_values_rowsource_init(rasqal_rowsource* rowsource, void *user_data)
{
  rasqal_values_rowsource_context *con;

  con = (rasqal_values_rowsource_context*)user_data;

  con->offset = 0;
  con->rows_size = 0;

  if(con->bindings && con->bindings->rows)
    con->rows_size = raptor_sequence_size(con->bindings->rows);

  return 0;
}


static int
rasqal_values_rowsource_ensure_variables(rasqal_rowsource* rowsource,
                                         void *user_data)
{
  rasqal_values_rowsource_context* con;
  raptor_sequence* vars_seq;
  int i;

  con = (rasqal_values_rowsource_context*)user_data;

  rowsource->size = 0;

  vars_seq = con->bindings->variables;
  if(!vars_seq)
    return 0;

  for(i = 0; 1; i++) {
    rasqal_variable* v;
    v = (rasqal_variable*)raptor_sequence_get_at(vars_seq, i);
    if(!v)
      break;

    if(rasqal_rowsource_add_variable(rowsource, v) < 0)
      return 1;
  }

  return 0;
}


static int
rasqal_values_rowsource_finish(rasqal_rowsource* rowsource, void *user_data)
{
  rasqal_values_rowsource_context *con;

  con = (rasqal_values_rowsource_context*)user_data;

  if(con->bindings)
    rasqal_free_bindings(con->bindings);

  RASQAL_FREE(rasqal_values_rowsource_context, con);

  return 0;
}


static rasqal_row*
rasqal_values_rowsource_read_row(rasqal_rowsource* rowsource, void *user_data)
{
  rasqal_values_rowsource_context *con;
  const rasqal_row* source;
  rasqal_row *row;
  int i;

  con = (rasqal_values_rowsource_context*)user_data;

  /* Check if we've exhausted all VALUES rows */
  if(con->offset >= con->rows_size)
    return NULL;

  /* The bindings own the stored rows.  Give expressions a rowsource for
   * variable lookup without creating a reference cycle or letting filters
   * modify the stored rows when the scan is reset. */
  source = (const rasqal_row*)raptor_sequence_get_at(con->bindings->rows,
                                                     con->offset);
  if(!source)
    return NULL;

  row = rasqal_new_row(rowsource);
  if(!row)
    return NULL;

  row->offset = con->offset++;
  for(i = 0; i < row->size && i < source->size; i++) {
    rasqal_literal* value = source->values[i];
    rasqal_row* outer = rowsource->query->exists_bindings;
    /* UNDEF adds no constraint to an already bound outer variable. */
    if(!value && outer) {
      rasqal_variable* v = rasqal_rowsource_get_variable_by_offset(rowsource, i);
      if(v && v->offset >= 0 && v->offset < outer->size)
        value = outer->values[v->offset];
    }
    row->values[i] = rasqal_new_literal_from_literal(value);
  }

  return row;
}


static int
rasqal_values_rowsource_reset(rasqal_rowsource* rowsource, void *user_data)
{
  rasqal_values_rowsource_context *con;

  con = (rasqal_values_rowsource_context*)user_data;

  con->offset = 0;

  return 0;
}


static const rasqal_rowsource_handler rasqal_values_rowsource_handler = {
  /* .version =          */ 1,
  "values",
  /* .init =             */ rasqal_values_rowsource_init,
  /* .finish =           */ rasqal_values_rowsource_finish,
  /* .ensure_variables = */ rasqal_values_rowsource_ensure_variables,
  /* .read_row =         */ rasqal_values_rowsource_read_row,
  /* .read_all_rows =    */ NULL,
  /* .reset =            */ rasqal_values_rowsource_reset,
  /* .get_inner_rowsource = */ NULL,
  /* .set_origin =       */ NULL,
};


/**
 * rasqal_new_values_rowsource:
 * @world: world object
 * @query: query object
 * @bindings: VALUES bindings object
 *
 * INTERNAL - create a new VALUES rowsource
 *
 * The @bindings becomes owned by the new rowsource
 *
 * Return value: new rowsource or NULL on failure
 */
rasqal_rowsource*
rasqal_new_values_rowsource(rasqal_world *world,
                            rasqal_query *query,
                            rasqal_bindings* bindings)
{
  rasqal_values_rowsource_context *con;
  int flags = RASQAL_ROWSOURCE_FLAGS_REPEATABLE;

  if(!world || !query || !bindings)
    goto fail;

  con = RASQAL_CALLOC(rasqal_values_rowsource_context*, 1, sizeof(*con));
  if(!con)
    goto fail;

  con->bindings = bindings;
  con->offset = 0;
  con->rows_size = 0;

  return rasqal_new_rowsource_from_handler(world, query,
                                           con,
                                           &rasqal_values_rowsource_handler,
                                           query->vars_table,
                                           flags);

  fail:
  if(bindings)
    rasqal_free_bindings(bindings);

  return NULL;
}
