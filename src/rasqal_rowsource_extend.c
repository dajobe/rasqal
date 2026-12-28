/* -*- Mode: c; c-basic-offset: 2 -*-
 *
 * rasqal_rowsource_extend.c - Rasqal extend rowsource class
 *
 * Copyright (C) 2009, David Beckett http://www.dajobe.org/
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

/*

SPARQL 1.2 Extend algebra operation:

Algebra Translation:
  If E is of the form BIND(expr AS var)
      G := Extend(G, var, expr)
      End

Extend Definition:

  Extend(μ, var, expr) = μ ∪ { (var,value) | var not in dom(μ) and value = expr(μ) }
  Extend(μ, var, expr) = μ if var not in dom(μ) and expr(μ) is an error
  Extend is undefined when var in dom(μ).
  Extend(Ω, var, expr) = { Extend(μ, var, expr) | μ in Ω }

Evaluation Semantics:

  eval(D(G), Extend(P, var, expr)) = Extend(eval(D(G), P), var, expr)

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
  /* input rowsource */
  rasqal_rowsource* input_rs;

  /* extend variable */
  rasqal_variable *var;

  /* output column of var.  This is an input column if the input declares
   * var without binding it, such as ?g inside GRAPH ?g */
  int var_offset;

  /* extend expression */
  rasqal_expression *expr;

  /* optional filter expression */
  rasqal_expression *filter_expr;

  /* NEW: Scope integration */
  rasqal_query_scope* extend_scope;
  rasqal_variable_lookup_context* lookup_context;

  /* Variable resolution cache */
  rasqal_variable** resolved_variables;
  int resolved_variables_count;

} rasqal_extend_rowsource_context;


static int
rasqal_extend_rowsource_init(rasqal_rowsource* rowsource, void *user_data)
{
  return 0;
}


/* Extend the input columns with the BIND target.  EXISTS indexes the
 * outer solution by query variable offset.  Adding the same variable to
 * the scope table would overwrite that offset with its local position,
 * so register a separate variable there for visibility checks. */
static int
rasqal_extend_rowsource_ensure_variables(rasqal_rowsource* rowsource,
                                         void *user_data)
{
  rasqal_extend_rowsource_context *con;
  rasqal_query* query;
  con = (rasqal_extend_rowsource_context*)user_data;
  query = rowsource->query;

  /* Ensure input rowsource variables are available */
  if(con->input_rs && rasqal_rowsource_ensure_variables(con->input_rs))
    return 1;

  /* Copy all variables from input rowsource */
  if(rasqal_rowsource_copy_variables(rowsource, con->input_rs))
    return 1;

  /* Add the extend variable to our variable table */
  con->var_offset = rasqal_rowsource_add_variable(rowsource, con->var);
  if(con->var_offset < 0)
    return 1;

  /* CRITICAL FIX: Also add the variable to the query's vars_table
   * so that scope-aware evaluation can find it */
  if(!rasqal_variables_table_contains(query->vars_table, con->var->type, con->var->name)) {
    if(rasqal_variables_table_add_variable(query->vars_table, con->var))
      return 1;
  }

  if(con->extend_scope && con->extend_scope->local_vars) {
    rasqal_variable* local = rasqal_variables_table_add2(
        con->extend_scope->local_vars, con->var->type, con->var->name, 0, NULL);
    if(!local)
      return 1;
    rasqal_free_variable(local);
  }

  return rasqal_rowsource_prepare_expression(rowsource, con->input_rs, con->expr);
}


static int
rasqal_extend_rowsource_finish(rasqal_rowsource* rowsource, void *user_data)
{
  rasqal_extend_rowsource_context *con;
  con = (rasqal_extend_rowsource_context*)user_data;

  if(con->input_rs)
    rasqal_free_rowsource(con->input_rs);

  if(con->var)
    rasqal_free_variable(con->var);

  if(con->expr)
    rasqal_free_expression(con->expr);

  if(con->filter_expr)
    rasqal_free_expression(con->filter_expr);

  RASQAL_FREE(rasqal_extend_rowsource_context, con);

  return 0;
}


static rasqal_literal*
evaluate_extend_expression(rasqal_rowsource* rowsource,
                          rasqal_extend_rowsource_context* con,
                          rasqal_row* input_row,
                          rasqal_evaluation_context* context)
{
  rasqal_query* query = con->input_rs->query;

  rasqal_literal* result;
  int error = 0;

  if(rasqal_row_bind_variables(input_row, query->vars_table))
    return NULL;

  result = rasqal_rowsource_evaluate_expression(rowsource, con->expr, NULL,
                                                context, &error);

  if(error || !result)
    return NULL;

  return result;
}


static rasqal_row*
rasqal_extend_rowsource_read_row(rasqal_rowsource* rowsource, void *user_data)
{
  rasqal_extend_rowsource_context *con;
  rasqal_row* input_row = NULL;
  rasqal_row* output_row = NULL;
  rasqal_literal* result = NULL;
  int extend_var_offset;
  int output_size;

  con = (rasqal_extend_rowsource_context*)user_data;

  /* Get next row from input rowsource */
  input_row = rasqal_rowsource_read_row(con->input_rs);
  if(!input_row)
    return NULL;

  /* SPARQL 1.2 Extend semantics: Check for variable conflict
   * "Extend is undefined when var in dom(μ)" */
  extend_var_offset = rasqal_rowsource_get_variable_offset_by_name(con->input_rs, 
                                                                   con->var->name);
  if(extend_var_offset >= 0 && extend_var_offset < input_row->size && 
     input_row->values[extend_var_offset] != NULL) {
    /* Variable already bound in input solution - Extend is undefined */
    RASQAL_DEBUG2("EXTEND: Variable %s already bound in input solution - skipping row per SPARQL 1.2 semantics\n", 
                  con->var->name);
    rasqal_free_row(input_row);
    return NULL; /* Skip this solution as Extend is undefined */
  }

  /* SPARQL 1.2 Extend semantics: Create extended row regardless of success/failure
   * - On success: Extend(μ, var, expr) = μ ∪ { (var,value) | value = expr(μ) }
   * - On error: Extend(μ, var, expr) = μ (with var unbound/NULL)
   * In both cases the row must match the rowsource size, otherwise downstream
   * operations will access out-of-bounds memory.  That is N+1, or N when var
   * is already an unbound input column.
   */
  output_size = rowsource->size;

  output_row = rasqal_new_row_for_size(con->input_rs->world, output_size);
  if(output_row) {
    int i;
    rasqal_row_evaluation evaluation;

    /* Extend continues the input solution, including earlier BINDs. */
    rasqal_row_evaluation_init(&evaluation, rowsource, input_row);
    result = evaluate_extend_expression(rowsource, con, input_row,
                                        &evaluation.context);
    rasqal_row_evaluation_set_output_bindings(&evaluation, output_row);
    rasqal_row_evaluation_finish(&evaluation);

    /* Set the rowsource for proper variable resolution */
    rasqal_row_set_rowsource(output_row, rowsource);

    /* Copy all values from input row */
    for(i = 0; i < input_row->size; i++) {
      output_row->values[i] = rasqal_new_literal_from_literal(input_row->values[i]);
    }

    /* Set the extend variable value, or leave it NULL (unbound) if the
     * expression evaluation failed.  Any input value here is NULL. */
    if(result) {
      output_row->values[con->var_offset] = rasqal_new_literal_from_literal(result);
      rasqal_free_literal(result);
    }

#ifdef RASQAL_DEBUG
    if(rasqal_get_debug_level() >= 2) {
      int j;

      /* Debug: Verify the variable binding */
      RASQAL_DEBUG2("EXTEND: Variable %s bound to: ", con->var->name);
      if(result) {
        rasqal_literal_print(result, RASQAL_DEBUG_FH);
      } else {
        fputs("NULL (expression error)", RASQAL_DEBUG_FH);
      }
      fputc('\n', RASQAL_DEBUG_FH);

      /* Debug: Print the full row */
      RASQAL_DEBUG1("EXTEND: Output row values:\n");
      for(j = 0; j < output_row->size; j++) {
        rasqal_variable* var = rasqal_rowsource_get_variable_by_offset(rowsource, j);
        if(var) {
          fprintf(RASQAL_DEBUG_FH, "  %s = ", var->name);
          if(output_row->values[j]) {
            rasqal_literal_print(output_row->values[j], RASQAL_DEBUG_FH);
          } else {
            fputs("NULL", RASQAL_DEBUG_FH);
          }
          fputc('\n', RASQAL_DEBUG_FH);
        }
      }
    }
#endif
  }

  /* Clean up input row if we created a new output row */
  if(input_row)
    rasqal_free_row(input_row);

  return output_row;
}


static int
rasqal_extend_rowsource_reset(rasqal_rowsource* rowsource, void *user_data)
{
  rasqal_extend_rowsource_context *con;
  con = (rasqal_extend_rowsource_context*)user_data;

  /* Reset input rowsource */
  if(con->input_rs)
    return rasqal_rowsource_reset(con->input_rs);

  return 0;
}


static rasqal_rowsource*
rasqal_extend_rowsource_get_inner_rowsource(rasqal_rowsource* rowsource,
                                            void *user_data, int offset)
{
  rasqal_extend_rowsource_context *con;
  con = (rasqal_extend_rowsource_context*)user_data;

  if(offset == 0)
    return con->input_rs;
  return NULL;
}


static rasqal_rowsource_handler rasqal_extend_rowsource_handler = {
  /* .version = */ 1,
  "extend",
  /* .init = */ rasqal_extend_rowsource_init,
  /* .finish = */ rasqal_extend_rowsource_finish,
  /* .ensure_variables = */ rasqal_extend_rowsource_ensure_variables,
  /* .read_row = */ rasqal_extend_rowsource_read_row,
  /* .read_all_rows = */ NULL,
  /* .reset = */ rasqal_extend_rowsource_reset,
  /* .get_inner_rowsource = */ rasqal_extend_rowsource_get_inner_rowsource,
  /* .set_origin = */ NULL
};


/* Forward declaration */
rasqal_rowsource*
rasqal_new_extend_rowsource_with_filter(rasqal_world *world,
                                        rasqal_query *query,
                                        rasqal_rowsource* input_rs,
                                        rasqal_variable* var,
                                        rasqal_expression* expr,
                                        rasqal_expression* filter_expr,
                                        rasqal_query_scope* execution_scope);

rasqal_rowsource*
rasqal_new_extend_rowsource(rasqal_world *world,
                            rasqal_query *query,
                            rasqal_rowsource* input_rs,
                            rasqal_variable* var,
                            rasqal_expression* expr,
                            rasqal_query_scope* execution_scope)
{
  return rasqal_new_extend_rowsource_with_filter(world, query, input_rs, var, expr, NULL, execution_scope);
}

rasqal_rowsource*
rasqal_new_extend_rowsource_with_filter(rasqal_world *world,
                                        rasqal_query *query,
                                        rasqal_rowsource* input_rs,
                                        rasqal_variable* var,
                                        rasqal_expression* expr,
                                        rasqal_expression* filter_expr,
                                        rasqal_query_scope* execution_scope)
{
  rasqal_extend_rowsource_context *con;
  int flags = RASQAL_ROWSOURCE_FLAGS_PASS_THROUGH;

  if(!world || !query || !input_rs || !var || !expr)
    return NULL;

  con = RASQAL_CALLOC(rasqal_extend_rowsource_context*, 1, sizeof(*con));
  if(!con)
    return NULL;

  con->input_rs = input_rs;
  con->var = rasqal_new_variable_from_variable(var);
  con->expr = rasqal_new_expression_from_expression(expr);

  /* Store optional filter expression */
  if(filter_expr) {
    con->filter_expr = rasqal_new_expression_from_expression(filter_expr);
  } else {
    con->filter_expr = NULL;
  }

  /* Store execution scope for variable registration */
  con->extend_scope = execution_scope;

  return rasqal_new_rowsource_from_handler(world, query,
                                           con,
                                           &rasqal_extend_rowsource_handler,
                                           query->vars_table,
                                           flags);
}
