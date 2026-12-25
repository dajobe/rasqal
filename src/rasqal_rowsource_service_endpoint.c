/* -*- Mode: c; c-basic-offset: 2 -*-
 *
 * rasqal_rowsource_service_endpoint.c - Rasqal SERVICE ?var rowsource class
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


/* The solutions of one endpoint, in this rowsource's column order.  The
 * rows have no rowsource pointer, since that would be a reference cycle.
 * A NULL uri marks the solution used by SILENT for a binding that cannot
 * be an endpoint. */
typedef struct rasqal_service_endpoint_result_s {
  raptor_uri* uri;
  raptor_sequence* rows;
  struct rasqal_service_endpoint_result_s* next;
} rasqal_service_endpoint_result;


typedef struct
{
  rasqal_query* query;

  /* variable naming the endpoint */
  rasqal_variable* variable;

  /* variables that the service pattern can bind */
  raptor_sequence* columns;

  unsigned char* query_string;

  /* SERVICE graph pattern (borrowed) */
  rasqal_graph_pattern* gp;

  /* bit flags; currently using RASQAL_ENGINE_BITFLAG_SILENT */
  unsigned int flags;

  /* value of variable in the solution being joined or NULL if unbound */
  rasqal_literal* binding;

  /* one entry for each distinct endpoint evaluated so far */
  rasqal_service_endpoint_result* results;

  /* entry for binding or NULL if not looked up since the last reset */
  rasqal_service_endpoint_result* current;

  /* offset of next row in current */
  int offset;
} rasqal_service_endpoint_rowsource_context;


static int
rasqal_service_endpoint_rowsource_finish(rasqal_rowsource* rowsource,
                                         void *user_data)
{
  rasqal_service_endpoint_rowsource_context* con;

  con = (rasqal_service_endpoint_rowsource_context*)user_data;

  while(con->results) {
    rasqal_service_endpoint_result* result = con->results;

    con->results = result->next;
    if(result->uri)
      raptor_free_uri(result->uri);
    raptor_free_sequence(result->rows);
    RASQAL_FREE(rasqal_service_endpoint_result, result);
  }

  if(con->binding)
    rasqal_free_literal(con->binding);

  if(con->variable)
    rasqal_free_variable(con->variable);

  if(con->columns)
    raptor_free_sequence(con->columns);

  if(con->query_string)
    RASQAL_FREE(char*, con->query_string);

  RASQAL_FREE(rasqal_service_endpoint_rowsource_context, con);

  return 0;
}


/* The columns come from the pattern and not from a response, since the
 * responses arrive after the enclosing join has mapped its columns and
 * can differ between endpoints. */
static int
rasqal_service_endpoint_rowsource_ensure_variables(rasqal_rowsource* rowsource,
                                                   void *user_data)
{
  rasqal_service_endpoint_rowsource_context* con;
  rasqal_variable* v;
  int i;

  con = (rasqal_service_endpoint_rowsource_context*)user_data;

  for(i = 0; (v = (rasqal_variable*)raptor_sequence_get_at(con->columns, i)); i++) {
    if(rasqal_rowsource_add_variable(rowsource, v) < 0)
      return 1;
  }

  return 0;
}


/* Add a row with values from the service row, or with no bindings if
 * service_row is NULL. */
static int
rasqal_service_endpoint_add_row(rasqal_rowsource* rowsource,
                                raptor_sequence* rows,
                                rasqal_rowsource* service_rowsource,
                                rasqal_row* service_row)
{
  rasqal_row* row;
  int i;

  row = rasqal_new_row_for_size(rowsource->world, rowsource->size);
  if(!row)
    return 1;

  for(i = 0; service_row && i < row->size; i++) {
    rasqal_variable* v = rasqal_rowsource_get_variable_by_offset(rowsource, i);
    int offset = rasqal_rowsource_get_variable_offset(service_rowsource,
                                                      v->type, v->name);
    if(offset >= 0 && offset < service_row->size)
      row->values[i] = rasqal_new_literal_from_literal(service_row->values[offset]);
  }

  return raptor_sequence_push(rows, row);
}


/* Send the pattern to one endpoint and read the complete response.  The
 * constant endpoint rowsource makes the request so that its network
 * access check applies to every binding.  Returns NULL on failure. */
static raptor_sequence*
rasqal_service_endpoint_request(rasqal_rowsource* rowsource,
                                rasqal_service_endpoint_rowsource_context* con,
                                raptor_uri* uri)
{
  rasqal_rowsource* service_rowsource;
  raptor_sequence* service_rows = NULL;
  raptor_sequence* rows = NULL;
  int i;

  service_rowsource = rasqal_new_service_rowsource(rowsource->world, con->query,
                                                   uri, con->query_string,
                                                   /* data_graphs */ NULL,
                                                   con->flags);
  if(!service_rowsource)
    return NULL;

  service_rows = rasqal_rowsource_read_all_rows(service_rowsource);
  if(!service_rows)
    goto tidy;

  rows = raptor_new_sequence(rasqal_row_free_handler,
                             rasqal_row_print_handler);
  for(i = 0; rows && i < raptor_sequence_size(service_rows); i++) {
    rasqal_row* row = (rasqal_row*)raptor_sequence_get_at(service_rows, i);

    if(rasqal_service_endpoint_add_row(rowsource, rows, service_rowsource,
                                       row)) {
      raptor_free_sequence(rows);
      rows = NULL;
    }
  }

  tidy:
  if(service_rows)
    raptor_free_sequence(service_rows);
  rasqal_free_rowsource(service_rowsource);

  return rows;
}


/* A binding from the solution outside an EXISTS comes first, since it is
 * substituted into the whole pattern.  EXISTS rejects an inner solution
 * with another value, so that value must not cause a request.  Then comes
 * the solution being joined and last a value set before the query was
 * executed. */
static rasqal_literal*
rasqal_service_endpoint_get_value(rasqal_service_endpoint_rowsource_context* con)
{
  rasqal_query* query = con->query;
  rasqal_row* outer = query->exists_bindings;
  int offset = con->variable->offset;

  if(outer && offset >= 0 && offset < outer->size && outer->values[offset])
    return outer->values[offset];

  if(con->binding)
    return con->binding;

  if(query->initial_bindings) {
    rasqal_variable* initial;

    initial = rasqal_variables_table_get_by_name(query->initial_bindings,
                                                 con->variable->type,
                                                 con->variable->name);
    if(initial)
      return initial->value;
  }

  return NULL;
}


/* Find the solutions for the current binding, making a request only for
 * an endpoint that has not been seen before.  Returns non-0 on failure. */
static int
rasqal_service_endpoint_evaluate(rasqal_rowsource* rowsource,
                                 rasqal_service_endpoint_rowsource_context* con)
{
  rasqal_query* query = con->query;
  int silent = (con->flags & RASQAL_ENGINE_BITFLAG_SILENT);
  rasqal_service_endpoint_result* result;
  raptor_sequence* rows = NULL;
  rasqal_literal* value;
  raptor_uri* uri;

  value = rasqal_service_endpoint_get_value(con);
  uri = value ? rasqal_literal_as_uri(value) : NULL;

  if(!uri && !silent) {
    if(!value)
      rasqal_log_error_simple(query->world, RAPTOR_LOG_LEVEL_ERROR,
                              &query->locator,
                              "SERVICE endpoint variable ?%s is not bound",
                              con->variable->name);
    else {
      const unsigned char* str = rasqal_literal_as_string(value);

      rasqal_log_error_simple(query->world, RAPTOR_LOG_LEVEL_ERROR,
                              &query->locator,
                              "SERVICE endpoint variable ?%s is bound to '%s' which is not an IRI",
                              con->variable->name,
                              str ? RASQAL_GOOD_CAST(const char*, str) : "");
    }
    return 1;
  }

  /* Without this a misplaced SERVICE SILENT has no visible effect.  Warn
   * for the first of the solutions, which can be numerous. */
  if(!value && con->gp->endpoint_warning != query->execution_count) {
    con->gp->endpoint_warning = query->execution_count;
    rasqal_log_warning_simple(query->world, RASQAL_WARNING_LEVEL_MAYBE_ERROR,
                              &query->locator,
                              "SERVICE SILENT endpoint variable ?%s is not bound so no request was made",
                              con->variable->name);
  }

  for(result = con->results; result; result = result->next) {
    if(uri ? (result->uri && raptor_uri_equals(result->uri, uri)) :
       !result->uri) {
      con->current = result;
      return 0;
    }
  }

  if(uri)
    rows = rasqal_service_endpoint_request(rowsource, con, uri);

  if(!rows) {
    if(!silent) {
      rasqal_log_error_simple(query->world, RAPTOR_LOG_LEVEL_ERROR,
                              &query->locator,
                              "SERVICE ?%s failed for endpoint <%s>",
                              con->variable->name, raptor_uri_as_string(uri));
      return 1;
    }

    /* Reading only starts when the query has not failed, so any failure
     * recorded now is from this request.  Discard it and use a solution
     * with no bindings so that evaluation continues. */
    query->failed = 0;
    rows = raptor_new_sequence(rasqal_row_free_handler,
                               rasqal_row_print_handler);
    if(!rows)
      return 1;
    if(rasqal_service_endpoint_add_row(rowsource, rows, NULL, NULL)) {
      raptor_free_sequence(rows);
      return 1;
    }
  }

  result = RASQAL_CALLOC(rasqal_service_endpoint_result*, 1, sizeof(*result));
  if(!result) {
    raptor_free_sequence(rows);
    return 1;
  }

  result->uri = uri ? raptor_uri_copy(uri) : NULL;
  result->rows = rows;
  result->next = con->results;
  con->results = result;
  con->current = result;

  return 0;
}


static rasqal_row*
rasqal_service_endpoint_rowsource_read_row(rasqal_rowsource* rowsource,
                                           void *user_data)
{
  rasqal_service_endpoint_rowsource_context* con;
  rasqal_row* result_row;
  rasqal_row* row;
  int i;

  con = (rasqal_service_endpoint_rowsource_context*)user_data;

  if(!con->current && rasqal_service_endpoint_evaluate(rowsource, con)) {
    rowsource->failed = 1;
    return NULL;
  }

  result_row = (rasqal_row*)raptor_sequence_get_at(con->current->rows,
                                                   con->offset);
  if(!result_row)
    return NULL;

  row = rasqal_new_row(rowsource);
  if(!row) {
    rowsource->failed = 1;
    return NULL;
  }

  row->offset = con->offset++;
  for(i = 0; i < row->size; i++)
    row->values[i] = rasqal_new_literal_from_literal(result_row->values[i]);

  return row;
}


static int
rasqal_service_endpoint_rowsource_reset(rasqal_rowsource* rowsource,
                                        void *user_data)
{
  rasqal_service_endpoint_rowsource_context* con;

  con = (rasqal_service_endpoint_rowsource_context*)user_data;

  /* The results are kept: each endpoint is evaluated once per query */
  con->current = NULL;
  con->offset = 0;

  return 0;
}


static const rasqal_rowsource_handler rasqal_service_endpoint_rowsource_handler = {
  /* .version = */ 1,
  "service endpoint",
  /* .init = */ NULL,
  /* .finish = */ rasqal_service_endpoint_rowsource_finish,
  /* .ensure_variables = */ rasqal_service_endpoint_rowsource_ensure_variables,
  /* .read_row = */ rasqal_service_endpoint_rowsource_read_row,
  /* .read_all_rows = */ NULL,
  /* .reset = */ rasqal_service_endpoint_rowsource_reset,
  /* .get_inner_rowsource = */ NULL,
  /* .set_origin = */ NULL,
};


/**
 * rasqal_new_service_endpoint_rowsource:
 * @world: world object
 * @query: query object
 * @variable: variable naming the endpoint
 * @columns: sequence of #rasqal_variable that the service pattern can bind
 * @query_string: query to send to each endpoint
 * @gp: SERVICE graph pattern
 * @rs_flags: service rowsource flags
 *
 * INTERNAL - create a new rowsource over a service with a variable endpoint
 *
 * The endpoint is resolved when rows are read.  A join with this rowsource
 * on the right, directly or below rowsources that pass rows through, calls
 * rasqal_service_endpoint_rowsource_set_binding() then
 * rasqal_rowsource_reset() for each left row.
 *
 * All arguments are copied except @gp which is borrowed.
 *
 * Return value: new rowsource or NULL on failure
 */
rasqal_rowsource*
rasqal_new_service_endpoint_rowsource(rasqal_world *world, rasqal_query* query,
                                      rasqal_variable* variable,
                                      raptor_sequence* columns,
                                      const unsigned char* query_string,
                                      rasqal_graph_pattern* gp,
                                      unsigned int rs_flags)
{
  rasqal_service_endpoint_rowsource_context* con;
  rasqal_variable* v;
  size_t len;
  int i;

  if(!world || !query || !variable || !columns || !query_string || !gp)
    return NULL;

  con = RASQAL_CALLOC(rasqal_service_endpoint_rowsource_context*, 1,
                      sizeof(*con));
  if(!con)
    return NULL;

  con->query = query;
  con->gp = gp;
  con->flags = rs_flags;
  con->variable = rasqal_new_variable_from_variable(variable);

  len = strlen(RASQAL_GOOD_CAST(const char*, query_string));
  con->query_string = RASQAL_MALLOC(unsigned char*, len + 1);
  if(!con->query_string)
    goto fail;
  memcpy(con->query_string, query_string, len + 1);

  con->columns = raptor_new_sequence(rasqal_variable_free_handler,
                                     rasqal_variable_print_handler);
  if(!con->columns)
    goto fail;
  for(i = 0; (v = (rasqal_variable*)raptor_sequence_get_at(columns, i)); i++) {
    if(raptor_sequence_push(con->columns, rasqal_new_variable_from_variable(v)))
      goto fail;
  }

  return rasqal_new_rowsource_from_handler(world, query, con,
                                           &rasqal_service_endpoint_rowsource_handler,
                                           query->vars_table,
                                           /* flags */ 0);

  fail:
  rasqal_service_endpoint_rowsource_finish(NULL, con);

  return NULL;
}


/**
 * rasqal_rowsource_get_service_endpoint:
 * @rowsource: any rowsource
 *
 * INTERNAL - find the service endpoint rowsource that provides the rows
 *
 * This looks below rowsources that pass rows through, such as a FILTER.
 *
 * Return value: shared service endpoint rowsource or NULL if there is none
 */
rasqal_rowsource*
rasqal_rowsource_get_service_endpoint(rasqal_rowsource* rowsource)
{
  while(rowsource && (rowsource->flags & RASQAL_ROWSOURCE_FLAGS_PASS_THROUGH))
    rowsource = rasqal_rowsource_get_inner_rowsource(rowsource, 0);

  if(rowsource &&
     rowsource->handler == &rasqal_service_endpoint_rowsource_handler)
    return rowsource;

  return NULL;
}


/**
 * rasqal_service_endpoint_rowsource_get_variable:
 * @rowsource: service endpoint rowsource
 *
 * INTERNAL - get the endpoint variable that a rowsource needs a binding for
 *
 * Return value: shared variable
 */
rasqal_variable*
rasqal_service_endpoint_rowsource_get_variable(rasqal_rowsource* rowsource)
{
  rasqal_service_endpoint_rowsource_context* con;

  con = (rasqal_service_endpoint_rowsource_context*)rowsource->user_data;

  return con->variable;
}


/**
 * rasqal_service_endpoint_rowsource_set_binding:
 * @rowsource: service endpoint rowsource
 * @value: value of the endpoint variable or NULL if unbound
 *
 * INTERNAL - set the endpoint to use after the next reset
 */
void
rasqal_service_endpoint_rowsource_set_binding(rasqal_rowsource* rowsource,
                                              rasqal_literal* value)
{
  rasqal_service_endpoint_rowsource_context* con;

  con = (rasqal_service_endpoint_rowsource_context*)rowsource->user_data;

  if(con->binding)
    rasqal_free_literal(con->binding);
  con->binding = rasqal_new_literal_from_literal(value);
}
