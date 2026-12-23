/* -*- Mode: c; c-basic-offset: 2 -*-
 *
 * rasqal_rowsource.c - Rasqal query rowsource (row generator) class
 *
 * Copyright (C) 2008-2009, David Beckett http://www.dajobe.org/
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
#include <stdarg.h>

#include <raptor.h>

#include "rasqal.h"
#include "rasqal_internal.h"


#ifndef STANDALONE

static void rasqal_rowsource_print_header(rasqal_rowsource* rowsource, FILE* fh);

/**
 * rasqal_new_rowsource_from_handler:
 * @world: rasqal world
 * @query: query object
 * @user_data: pointer to context information to pass in to calls
 * @handler: pointer to handler methods
 * @vars_table: variables table to use for rows (or NULL)
 * @flags: initial RASQAL_ROWSOURCE_FLAGS_* bits, or 0
 *
 * Create a new rowsource over a user-defined handler.
 *
 * Return value: new #rasqal_rowsource object or NULL on failure
 **/
rasqal_rowsource*
rasqal_new_rowsource_from_handler(rasqal_world* world,
                                  rasqal_query* query,
                                  void *user_data,
                                  const rasqal_rowsource_handler *handler,
                                  rasqal_variables_table* vars_table,
                                  int flags)
{
  rasqal_rowsource* rowsource;

  if(!world || !handler)
    return NULL;

  if(handler->version < 1 || handler->version > 1)
    return NULL;

  rowsource = RASQAL_CALLOC(rasqal_rowsource*, 1, sizeof(*rowsource));
  if(!rowsource) {
    if(handler->finish)
      handler->finish(NULL, user_data);
    return NULL;
  }

  rowsource->usage = 1;
  rowsource->world = world;
  rowsource->query = query;
  rowsource->user_data = (void*)user_data;
  rowsource->handler = handler;
  rowsource->flags = flags;
  rowsource->cache_state = RASQAL_ROWSOURCE_CACHE_DISABLED;

  rowsource->size = 0;

  rowsource->generate_group = 0;
  
  if(vars_table)
    rowsource->vars_table = rasqal_new_variables_table_from_variables_table(vars_table);
  else
    rowsource->vars_table = NULL;

  rowsource->variables_sequence = raptor_new_sequence((raptor_data_free_handler)rasqal_free_variable,
                                                      (raptor_data_print_handler)rasqal_variable_print);
  if(!rowsource->variables_sequence) {
    rasqal_free_rowsource(rowsource);
    return NULL;
  }
  
  if(rowsource->handler->init && 
     rowsource->handler->init(rowsource, rowsource->user_data)) {
    RASQAL_DEBUG2("rowsource %s init failed\n", rowsource->handler->name);
    rasqal_free_rowsource(rowsource);
    return NULL;
  }

  return rowsource;
}


/**
 * rasqal_new_rowsource_from_rowsource:
 * @row: query result row
 *
 * INTERNAL - Copy a rowsource.
 *
 * Return value: a copy of the rowsource or NULL
 */
rasqal_rowsource*
rasqal_new_rowsource_from_rowsource(rasqal_rowsource* rowsource)
{
  if(!rowsource)
    return NULL;

  rowsource->usage++;
  return rowsource;
}


/* An expression variable absent from the input rowsource may still
 * hold a value assigned by another rowsource.  Saving transfers the
 * reference from variable->value to this entry's value field until
 * the rowsource restores it. */
typedef struct rasqal_saved_variable_s {
  rasqal_variable* variable;
  rasqal_variable* initial; /* borrowed from query->initial_bindings */
  rasqal_literal* value;
  struct rasqal_saved_variable_s* next;
} rasqal_saved_variable;

typedef struct {
  rasqal_rowsource* rowsource;
  rasqal_rowsource* input;
} rasqal_expression_input;


static int
rasqal_rowsource_prepare_variable(rasqal_expression_input* input,
                                 rasqal_variable* v)
{
  rasqal_saved_variable* saved;

  if(!v || rasqal_rowsource_get_variable_offset(input->input, v->type,
                                                v->name) >= 0)
    return 0;

  for(saved = input->rowsource->saved_variables; saved; saved = saved->next)
    if(saved->variable == v)
      return 0;

  saved = RASQAL_CALLOC(rasqal_saved_variable*, 1, sizeof(*saved));
  if(!saved)
    return 1;
  saved->variable = rasqal_new_variable_from_variable(v);
  if(input->rowsource->query && input->rowsource->query->initial_bindings)
    saved->initial = rasqal_variables_table_get_by_name(
        input->rowsource->query->initial_bindings, v->type, v->name);
  saved->next = input->rowsource->saved_variables;
  input->rowsource->saved_variables = saved;
  return 0;
}


static int
rasqal_rowsource_check_expression_variable(void* data, rasqal_expression* expr)
{
  rasqal_expression_input* input = (rasqal_expression_input*)data;
  rasqal_query* query = input->rowsource->query;

  if(expr->op == RASQAL_EXPR_LITERAL)
    return rasqal_rowsource_prepare_variable(input,
                                            rasqal_literal_as_variable(expr->literal));

  /* The expression visitor skips graph patterns.  Both EXISTS evaluators
   * snapshot every named variable, including values left by a sibling
   * MINUS.  Apply the same input scope to that snapshot as to literals. */
  if(query && (expr->op == RASQAL_EXPR_EXISTS ||
               expr->op == RASQAL_EXPR_NOT_EXISTS)) {
    int i;
    int count = rasqal_variables_table_get_named_variables_count(query->vars_table);
    for(i = 0; i < count; i++)
      if(rasqal_rowsource_prepare_variable(input,
                                          rasqal_query_get_variable_by_offset(query, i)))
        return 1;
  }
  return 0;
}


/* Find out-of-scope references once, before reading any rows. */
int
rasqal_rowsource_prepare_expression(rasqal_rowsource* rowsource,
                                    rasqal_rowsource* input,
                                    rasqal_expression* expr)
{
  rasqal_expression_input context = { rowsource, input };
  if(!expr)
    return 0;
  return rasqal_expression_visit(expr, rasqal_rowsource_check_expression_variable,
                                 &context);
}


int
rasqal_rowsource_prepare_expression_sequence(rasqal_rowsource* rowsource,
                                             rasqal_rowsource* input,
                                             raptor_sequence* expressions)
{
  int i;
  int size = raptor_sequence_size(expressions);

  for(i = 0; i < size; i++) {
    rasqal_expression* expr;

    expr = (rasqal_expression*)raptor_sequence_get_at(expressions, i);
    if(rasqal_rowsource_prepare_expression(rowsource, input, expr))
      return 1;
  }
  return 0;
}


/* Expose the current outer solution or the caller's initial bindings.
 * Pair every call with rasqal_rowsource_restore_variables() on all exit
 * paths, including errors.  Each variable has only one saved value, so
 * restore before saving again on the same rowsource. */
void
rasqal_rowsource_save_variables(rasqal_rowsource* rowsource)
{
  rasqal_saved_variable* saved;

  for(saved = rowsource->saved_variables; saved; saved = saved->next) {
    rasqal_row* outer = rowsource->query ? rowsource->query->exists_bindings : NULL;
    int offset = saved->variable->offset;
    rasqal_literal* value = saved->initial ? saved->initial->value : NULL;
    if(outer && offset >= 0 && offset < outer->size && outer->values[offset])
      value = outer->values[offset];
    saved->value = saved->variable->value;
    saved->variable->value = value ? rasqal_new_literal_from_literal(value) : NULL;
  }
  rowsource->variables_saved = 1;
}


void
rasqal_rowsource_restore_variables(rasqal_rowsource* rowsource)
{
  rasqal_saved_variable* saved;

  for(saved = rowsource->saved_variables; saved; saved = saved->next) {
    rasqal_variable_set_value(saved->variable, saved->value);
    saved->value = NULL;
  }
  rowsource->variables_saved = 0;
}


/**
 * rasqal_rowsource_init_evaluation_context:
 * @rowsource: rowsource evaluating the expression
 * @context: OUT: caller-provided storage for a temporary evaluation context
 *
 * INTERNAL - Initialise a local context for the current graph.
 *
 * The caller's storage need not be initialised.  This shallow copy
 * borrows the query's pointers, including its random generator.
 * The rowsource selects the active graph.  NULL selects the default
 * graph even if the query context has a named graph.
 *
 * Use the context only while the query and rowsource are alive and
 * before the graph changes.  Do not call the context setters or
 * rasqal_free_evaluation_context() on it.  No cleanup is required.
 */
void
rasqal_rowsource_init_evaluation_context(rasqal_rowsource* rowsource,
                                         rasqal_evaluation_context* context)
{
  /* Whole-structure assignment by value.  Pointer fields remain borrowed. */
  *context = *rowsource->query->eval_context;
  context->graph_origin = rowsource->graph_origin;
}


rasqal_literal*
rasqal_rowsource_evaluate_expression(rasqal_rowsource* rowsource,
                                     rasqal_expression* expr,
                                     rasqal_variable_lookup_context* scope,
                                     rasqal_evaluation_context* context,
                                     int* error_p)
{
  rasqal_literal* result;

  RASQAL_ASSERT_OBJECT_POINTER_RETURN_VALUE(error_p, intp, NULL);
  if(!rowsource->query || !context) {
    *error_p = 1;
    return NULL;
  }
  rasqal_rowsource_save_variables(rowsource);
  if(scope)
    result = rasqal_expression_evaluate_with_scope(expr, context, scope, error_p);
  else
    result = rasqal_expression_evaluate2(expr, context, error_p);
  rasqal_rowsource_restore_variables(rowsource);
  return result;
}


/**
 * rasqal_free_rowsource:
 * @rowsource: rowsource object
 *
 * INTERNAL - Destructor - destroy an rowsource.
 **/
void
rasqal_free_rowsource(rasqal_rowsource *rowsource)
{
  if(!rowsource)
    return;

  if(--rowsource->usage)
    return;

  if(rowsource->variables_saved)
    rasqal_rowsource_restore_variables(rowsource);

  if(rowsource->handler->finish)
    rowsource->handler->finish(rowsource, rowsource->user_data);

  if(rowsource->graph_origin)
    rasqal_free_literal(rowsource->graph_origin);

  if(rowsource->vars_table)
    rasqal_free_variables_table(rowsource->vars_table);

  if(rowsource->variables_sequence)
    raptor_free_sequence(rowsource->variables_sequence);

  if(rowsource->rows_sequence)
    raptor_free_sequence(rowsource->rows_sequence);

  while(rowsource->saved_variables) {
    rasqal_saved_variable* saved = rowsource->saved_variables;
    rowsource->saved_variables = saved->next;
    rasqal_free_variable(saved->variable);
    RASQAL_FREE(rasqal_saved_variable, saved);
  }

  RASQAL_FREE(rasqal_rowsource, rowsource);
}



/**
 * rasqal_rowsource_add_variable:
 * @rowsource: rasqal rowsource
 * @v: variable
 *
 * Add a variable to the rowsource if the variable is not already present
 *
 * Return value: variable offset or < 0 on failure
 **/
int
rasqal_rowsource_add_variable(rasqal_rowsource *rowsource, rasqal_variable* v)
{
  int offset;

  if(!rowsource || !v)
    return -1;

  offset = rasqal_rowsource_get_variable_offset(rowsource, v->type, v->name);
  if(offset >= 0)
    return offset;

  v = rasqal_new_variable_from_variable(v);
  if(raptor_sequence_push(rowsource->variables_sequence, v))
    return -1;

  offset = rowsource->size;
  
  rowsource->size++;

  return offset;
}


/**
 * rasqal_rowsource_ensure_variables:
 * @rowsource: rasqal rowsource
 *
 * INTERNAL - Ensure that the variables in the rowsource are defined
 *
 * Return value: non-0 on failure
 */
int
rasqal_rowsource_ensure_variables(rasqal_rowsource *rowsource)
{
  int rc = 0;
  
  if(rowsource->updated_variables)
    return 0;

  rowsource->updated_variables++;
  
  if(rowsource->handler->ensure_variables)
    rc = rowsource->handler->ensure_variables(rowsource, rowsource->user_data);

#ifdef RASQAL_DEBUG
  if(rasqal_get_debug_level() >= 2) {
    if(!rc) {
      RASQAL_DEBUG4("%s rowsource %p usage %d header: ", rowsource->handler->name,
                    rowsource, rowsource->usage);
      rasqal_rowsource_print_header(rowsource, stderr);
    }
  }
#endif

  return rc;
}


/* A failed read must not look like exhaustion to a bulk reader or a
 * subsequent reset. Format readers can run without an owning query. */
static void
rasqal_rowsource_fail_read(rasqal_rowsource* rowsource)
{
  rowsource->failed = 1;
  rowsource->finished = 1;
  if(rowsource->query)
    rowsource->query->failed = 1;
  if(rowsource->cache_state == RASQAL_ROWSOURCE_CACHE_COLLECTING &&
     rowsource->rows_sequence) {
    raptor_free_sequence(rowsource->rows_sequence);
    rowsource->rows_sequence = NULL;
  }
}


/* A subquery exports values, including blank nodes, but its BNODE keys
 * are private. Leave shared inputs intact. The caller owns the original
 * row and must release it if a different row is returned. */
static rasqal_row*
rasqal_rowsource_export_row(rasqal_rowsource* rowsource, rasqal_row* row)
{
  if(row && row->bnodes) {
    if(row->usage > 1) {
      rasqal_row* copy = rasqal_new_row_from_row_deep(row);
      if(!copy)
        return NULL;
      if(row->rowsource)
        rasqal_row_set_rowsource(copy, row->rowsource);
      row = copy;
    }
    rasqal_row_clear_bnodes(row);
  }
  return row;
}


/**
 * rasqal_rowsource_read_row:
 * @rowsource: rasqal rowsource
 *
 * Read a query result row from the rowsource.
 *
 * If a row is returned, it is owned by the caller.
 *
 * Return value: row or NULL on exhaustion or query failure
 **/
rasqal_row*
rasqal_rowsource_read_row(rasqal_rowsource *rowsource)
{
  rasqal_row* row = NULL;
  
  if(!rowsource || rowsource->finished ||
     (rowsource->query && rowsource->query->failed))
    return NULL;

  if(rowsource->cache_state == RASQAL_ROWSOURCE_CACHE_COMPLETE) {
    /* return row from saved rows sequence at offset */
    row = (rasqal_row*)raptor_sequence_get_at(rowsource->rows_sequence,
                                              rowsource->offset++);
#ifdef RASQAL_DEBUG
    if(rasqal_get_debug_level() >= 2) {
      RASQAL_DEBUG3("%s rowsource %p returned saved row:  ",
                    rowsource->handler->name, rowsource);
      if(row)
        rasqal_row_print(row, stderr);
      else
        fputs("NONE", stderr);
      fputs("\n", stderr);
    }
#endif      
    if(row) {
      row = rasqal_new_row_from_row(row);
      if(!row)
        goto failed;
    }
    /* row is owned by us */
    goto cleanup;
  } 
  
  if(rasqal_rowsource_ensure_variables(rowsource))
    goto failed;

  if(rowsource->handler->read_row) {
    row = rowsource->handler->read_row(rowsource, rowsource->user_data);
    /* row is owned by us */

    /* A nested failure is not EOF. Do not emit a fallback row or mark
     * a partial cache complete as the failure unwinds. */
    if(rowsource->failed || (rowsource->query && rowsource->query->failed))
      goto failed;

    /* Strip keys before caching so every replay sees the exported row. */
    if(row && (rowsource->flags & RASQAL_ROWSOURCE_FLAGS_SUBQUERY)) {
      rasqal_row* exported = rasqal_rowsource_export_row(rowsource, row);
      if(exported != row) {
        rasqal_free_row(row);
        row = exported;
      }
      if(!row)
        goto failed;
    }

    if(rowsource->cache_state == RASQAL_ROWSOURCE_CACHE_COLLECTING) {
      /* Replay needs a sequence even when the first read returns no row. */
      if(!rowsource->rows_sequence) {
        rowsource->rows_sequence = raptor_new_sequence((raptor_data_free_handler)rasqal_free_row,
                                                       (raptor_data_print_handler)rasqal_row_print);
        if(!rowsource->rows_sequence)
          goto failed;
        rowsource->offset = 0;
      }
      if(!row)
        rowsource->cache_state = RASQAL_ROWSOURCE_CACHE_COMPLETE;
      else {
        rasqal_row* saved;
        /* Only the private copy may borrow its own rowsource. */
        if(row->rowsource == rowsource) {
          saved = rasqal_new_row_from_row_deep(row);
          if(saved)
            rasqal_row_set_weak_rowsource(saved, rowsource);
        } else
          saved = rasqal_new_row_from_row(row);
        /* push consumes saved even on failure. We still own row. */
        if(!saved || raptor_sequence_push(rowsource->rows_sequence, saved))
          goto failed;
      }
    }
  } else {
    /* No read_row handler - falling back to read_all_rows approach */
    if(!rowsource->rows_sequence) {
      raptor_sequence* seq;
      
      seq = rasqal_rowsource_read_all_rows(rowsource);
      if(!seq)
        goto failed;
      if(rowsource->rows_sequence)
        raptor_free_sequence(rowsource->rows_sequence);
      /* rows_sequence now owns all rows */
      rowsource->rows_sequence = seq;
      rowsource->offset = 0;
    }
    
    if(rowsource->rows_sequence) {
      /* return row from sequence at offset */
      row = (rasqal_row*)raptor_sequence_get_at(rowsource->rows_sequence,
                                                rowsource->offset++);
      if(row) {
        row = rasqal_new_row_from_row(row);
        if(!row)
          goto failed;
      }
      /* row is owned by us */
    }
  }

cleanup:
  if(!row)
    rowsource->finished = 1;
  else {
    rowsource->count++;

    /* Generate a group around all rows if there are no groups returned */
    if(rowsource->generate_group && row->group_id < 0)
      row->group_id = 0;
  }

#ifdef RASQAL_DEBUG
  if(rasqal_get_debug_level() >= 2) {
    if(rowsource) {
      RASQAL_DEBUG4("%s rowsource %p usage %d returned row:  ", rowsource->handler->name, 
                    rowsource, rowsource->usage);
      if(row)
        rasqal_row_print(row, stderr);
      else
        fputs("NONE", stderr);
      fputs("\n", stderr);
    }
  }
#endif

  return row;

  failed:
  if(row)
    rasqal_free_row(row);
  rasqal_rowsource_fail_read(rowsource);
  return NULL;
}


/**
 * rasqal_rowsource_get_row_count:
 * @rowsource: rasqal rowsource
 *
 * Get number of rows seen from a rowsource.
 *
 * Return value: row count or < 0 on failure
 **/
int
rasqal_rowsource_get_rows_count(rasqal_rowsource *rowsource)
{
  if(!rowsource)
    return -1;

  return rowsource->count;
}


/**
 * rasqal_rowsource_read_all_rows:
 * @rowsource: rasqal rowsource
 *
 * Read all rows from a rowsource
 *
 * After calling this, the rowsource will be empty of rows and finished
 * and if a sequence is returned, it is owned by the caller.
 *
 * Return value: new sequence of all rows (may be size 0) or NULL on failure
 **/
raptor_sequence*
rasqal_rowsource_read_all_rows(rasqal_rowsource *rowsource)
{
  raptor_sequence* seq = NULL;

  if(!rowsource || rowsource->failed ||
     (rowsource->query && rowsource->query->failed))
    return NULL;

  if(rowsource->cache_state == RASQAL_ROWSOURCE_CACHE_COMPLETE) {
    raptor_sequence* new_seq;

    /* Return a complete copy of all previously saved rows */
    new_seq = rasqal_row_sequence_copy(rowsource->rows_sequence);
    if(!new_seq)
      goto failed;
    RASQAL_DEBUG5("%s rowsource %p usage %d returning a sequence of %d saved rows\n",
                  rowsource->handler->name, rowsource, rowsource->usage,
                  raptor_sequence_size(new_seq));
    return new_seq;
  }

  /* Execute */
  if(rasqal_rowsource_ensure_variables(rowsource))
    goto failed;

  if(rowsource->handler->read_all_rows) {
    seq = rowsource->handler->read_all_rows(rowsource, rowsource->user_data);
    if(seq && rowsource->generate_group) {
      int i;
      rasqal_row* row;
      
      /* Set group for all rows if there are no groups returned */

      for(i = 0; (row = (rasqal_row*)raptor_sequence_get_at(seq, i)); i++) {
        /* if first row has a group ID, end */
        if(!i && row->group_id >= 0)
          break;
        
        row->group_id = 0;
      }
    }

    goto done;
  }

  seq = raptor_new_sequence((raptor_data_free_handler)rasqal_free_row,
                            (raptor_data_print_handler)rasqal_row_print);
  if(!seq)
    goto failed;

  while(1) {
    rasqal_row* row = rasqal_rowsource_read_row(rowsource);
    if(!row)
      break;

    /* Generate a group around all rows if there are no groups returned */
    if(rowsource->generate_group && row->group_id < 0)
      row->group_id = 0;

    if(raptor_sequence_push(seq, row))
      goto failed;
  }

  done:
  if(rowsource->failed || (rowsource->query && rowsource->query->failed))
    goto failed;

  /* A bulk handler may return NULL for normal exhaustion. */
  if(!seq) {
    seq = raptor_new_sequence((raptor_data_free_handler)rasqal_free_row,
                              (raptor_data_print_handler)rasqal_row_print);
    if(!seq)
      goto failed;
  }

  if(rowsource->handler->read_all_rows &&
     (rowsource->flags & RASQAL_ROWSOURCE_FLAGS_SUBQUERY)) {
    int i;
    for(i = 0; i < raptor_sequence_size(seq); i++) {
      rasqal_row* row = (rasqal_row*)raptor_sequence_get_at(seq, i);
      rasqal_row* exported;
      if(!row)
        goto failed;
      exported = rasqal_rowsource_export_row(rowsource, row);
      /* Replacing an entry releases the sequence's original reference. */
      if(!exported || (exported != row && raptor_sequence_set_at(seq, i, exported)))
        goto failed;
    }
  }
  /* The read_row loop has already cached its rows individually. */
  if(rowsource->handler->read_all_rows &&
     rowsource->cache_state == RASQAL_ROWSOURCE_CACHE_COLLECTING) {
    raptor_sequence* new_seq;

    /* Save a complete copy of all rows */
    new_seq = rasqal_row_sequence_copy(seq);
    if(!new_seq)
      goto failed;
    RASQAL_DEBUG4("%s rowsource %p saving a sequence of %d rows\n",
                  rowsource->handler->name, rowsource,
                  raptor_sequence_size(new_seq));
    rowsource->rows_sequence = new_seq;
    rowsource->cache_state = RASQAL_ROWSOURCE_CACHE_COMPLETE;
  }
  
  RASQAL_DEBUG4("%s rowsource %p returning a sequence of %d rows\n",
                rowsource->handler->name, rowsource,
                raptor_sequence_size(seq));
  return seq;

  failed:
  if(seq)
    raptor_free_sequence(seq);
  rasqal_rowsource_fail_read(rowsource);
  return NULL;
}


/**
 * rasqal_rowsource_get_size:
 * @rowsource: rasqal rowsource
 *
 * Get rowsource row width or <0 on failure
 **/
int
rasqal_rowsource_get_size(rasqal_rowsource *rowsource)
{
  if(!rowsource)
    return -1;

  rasqal_rowsource_ensure_variables(rowsource);

  return rowsource->size;
}


/**
 * rasqal_rowsource_get_variable_by_offset:
 * @rowsource: rasqal rowsource
 * @offset: integer offset into array of variables
 *
 * Get the variable associated with the given offset
 *
 * Return value: pointer to shared #rasqal_variable or NULL if out of range
 **/
rasqal_variable*
rasqal_rowsource_get_variable_by_offset(rasqal_rowsource *rowsource, int offset)
{
  if(!rowsource)
    return NULL;

  rasqal_rowsource_ensure_variables(rowsource);

  if(!rowsource->variables_sequence)
    return NULL;
  
  return (rasqal_variable*)raptor_sequence_get_at(rowsource->variables_sequence,
                                                  offset);
}


/**
 * rasqal_rowsource_get_variable_offset_by_name:
 * @rowsource: rasqal rowsource
 * @name: variable name
 *
 * Get the offset of a named (non-anonymous) variable.
 *
 * Return value: offset or <0 if not present or on failure
 **/
int
rasqal_rowsource_get_variable_offset_by_name(rasqal_rowsource *rowsource,
                                             const unsigned char* name)
{
  return rasqal_rowsource_get_variable_offset(rowsource,
                                              RASQAL_VARIABLE_TYPE_NORMAL, name);
}


/* Match the query variable table's key.  A blank node _:h and a named
 * variable ?h must occupy separate columns regardless of input order. */
int
rasqal_rowsource_get_variable_offset(rasqal_rowsource* rowsource,
                                     rasqal_variable_type type,
                                     const unsigned char* name)
{
  int i;
  
  if(!rowsource)
    return -1;

  rasqal_rowsource_ensure_variables(rowsource);

  if(!rowsource->variables_sequence || !name)
    return -1;
  
  for(i=0; i < raptor_sequence_size(rowsource->variables_sequence); i++) {
    rasqal_variable* v;
    v = (rasqal_variable*)raptor_sequence_get_at(rowsource->variables_sequence, i);
    if(!v || v->type != type || !v->name)
      continue;
    if(!strcmp(RASQAL_GOOD_CAST(const char*, v->name),
               RASQAL_GOOD_CAST(const char*, name)))
      return i;
  }

  return -1;
}


/**
 * rasqal_rowsource_copy_variables:
 * @dest_rowsource: destination rowsource to copy into
 * @src_rowsource: source rowsource to copy from
 *
 * INTERNAL - Copy a variables projection from one rowsource to another
 *
 * This adds new variables from @src_rowsource to the
 * @dest_rowsource, it does not add duplicates.
 * 
 * Return value: 0 on success, non-0 on failure
 **/
int
rasqal_rowsource_copy_variables(rasqal_rowsource *dest_rowsource,
                                rasqal_rowsource *src_rowsource)
{
  int i;
  
  for(i = 0; i < src_rowsource->size; i++) {
    rasqal_variable* v;
    v = rasqal_rowsource_get_variable_by_offset(src_rowsource, i);
    if(!v) {
      RASQAL_DEBUG5("%s src rowsource %p failed to return variable at offset %d, size %d\n",
                    src_rowsource->handler->name, src_rowsource,
                    i, src_rowsource->size);
      return 1;
    }
    if(rasqal_rowsource_add_variable(dest_rowsource, v) < 0)
      return 1;
  }
  
  return 0;
}


static void 
rasqal_rowsource_print_header(rasqal_rowsource* rowsource, FILE* fh)
{
  int i;
  
  fputs("variables: ", fh);
  for(i = 0; i < rowsource->size; i++) {
    rasqal_variable* v;
    const unsigned char *name = NULL;

    v = rasqal_rowsource_get_variable_by_offset(rowsource, i);
    if(v)
      name = v->name;
    if(i > 0)
      fputs(", ", fh);
    if(name)
      fputs(RASQAL_GOOD_CAST(const char*, name), fh);
    else
      fputs("NULL", fh);
  }
  fputs("\n", fh);
}


/**
 * rasqal_rowsource_print_row_sequence:
 * @rowsource: rowsource associated with rows
 * @seq: query result sequence of #rasqal_row
 * @fp: FILE* handle to print to
 *
 * INTERNAL - Print a result set header with row values from a sequence
 */
void 
rasqal_rowsource_print_row_sequence(rasqal_rowsource* rowsource,
                                    raptor_sequence* seq,
                                    FILE* fh)
{
  int size = raptor_sequence_size(seq);
  int i;

  rasqal_rowsource_print_header(rowsource, fh);
  
  for(i = 0; i < size; i++) {
    rasqal_row *row = (rasqal_row*)raptor_sequence_get_at(seq, i);
    rasqal_row_print(row, fh);
    fputs("\n", fh);
  }
}


/**
 * rasqal_rowsource_reset:
 * @rowsource: rasqal rowsource
 *
 * INTERNAL - Rewind a complete saved result or reset the handler.
 * A partially read input without a reset handler must finish saving
 * its output before replay. This can read past a consumer's LIMIT.
 * When switching graphs, call rasqal_rowsource_set_origin() first to
 * invalidate results before resetting the input tree.
 *
 * Reset handlers propagate child errors to their caller. A read handler
 * that encounters a reset error must set query->failed before returning
 * NULL so the engine can distinguish the failure from exhaustion.
 *
 * Return value: non-0 on failure
 **/
int
rasqal_rowsource_reset(rasqal_rowsource* rowsource)
{
  if(rowsource->failed || (rowsource->query && rowsource->query->failed))
    return 1;

  if(!rowsource->handler->reset &&
     rowsource->cache_state != RASQAL_ROWSOURCE_CACHE_COMPLETE) {
    rasqal_row* row;

    /* JOIN can request a rewind before the first read. */
    if(!rowsource->count)
      return 0;

    /* The input cannot reproduce a prefix that was never saved. */
    if(rowsource->cache_state != RASQAL_ROWSOURCE_CACHE_COLLECTING ||
       !rowsource->rows_sequence ||
       raptor_sequence_size(rowsource->rows_sequence) != rowsource->count)
      return 1;

    /* Continue from the current position. read_row saves the remaining
     * rows and marks the sequence complete only on normal exhaustion. */
    while((row = rasqal_rowsource_read_row(rowsource)))
      rasqal_free_row(row);
    if(rowsource->cache_state != RASQAL_ROWSOURCE_CACHE_COMPLETE)
      return 1;
  }

  rowsource->finished = 0;
  rowsource->count = 0;

  if(rowsource->cache_state == RASQAL_ROWSOURCE_CACHE_COMPLETE) {
    RASQAL_DEBUG3("%s rowsource %p resetting to use saved rows\n", 
                  rowsource->handler->name, rowsource);
    rowsource->offset = 0;
  } else {
    /* Drop materialized rows, including partial results left by LIMIT. */
    if((rowsource->flags & RASQAL_ROWSOURCE_FLAGS_REPLAY_ON_RESET) &&
       rowsource->rows_sequence) {
      raptor_free_sequence(rowsource->rows_sequence);
      rowsource->rows_sequence = NULL;
      rowsource->offset = 0;
    }
    return rowsource->handler->reset(rowsource, rowsource->user_data);
  }
  return 0;
}


rasqal_rowsource*
rasqal_rowsource_get_inner_rowsource(rasqal_rowsource* rowsource, int offset)
{
  if(rowsource->handler->get_inner_rowsource)
    return rowsource->handler->get_inner_rowsource(rowsource,
                                                   rowsource->user_data,
                                                   offset);
  return NULL;
}


/**
 * rasqal_rowsource_visit:
 * @rowsource: #rasqal_rowsource row source
 * @fn: pointer to function to apply that takes user data and rowsource parameters
 * @user_data: user data for applied function 
 * 
 * Visit a user function over a #rasqal_rowsource
 *
 * The callback can continue into the children, skip them and continue
 * with the next sibling, or abort the entire traversal.
 *
 * Return value: 0 on success, non-0 on failure.
 **/
int
rasqal_rowsource_visit(rasqal_rowsource* rowsource,
                       rasqal_rowsource_visit_fn fn,
                       void *user_data)
{
  rasqal_rowsource_visit_result result;
  int offset;
  rasqal_rowsource* inner_rs;
  
  if(!rowsource || !fn)
    return 1;

  result = fn(rowsource, user_data);
  if(result == RASQAL_ROWSOURCE_VISIT_SKIP_CHILDREN)
    return 0;
  if(result != RASQAL_ROWSOURCE_VISIT_CONTINUE)
    return 1;

  for(offset = 0;
      (inner_rs = rasqal_rowsource_get_inner_rowsource(rowsource, offset));
      offset++) {
    if(rasqal_rowsource_visit(inner_rs, fn, user_data))
      return 1;
  }

  return 0;
}


static rasqal_rowsource_visit_result
rasqal_rowsource_visitor_set_origin(rasqal_rowsource* rowsource,
                                    void *user_data)
{
  rasqal_literal *literal = (rasqal_literal*)user_data;
  rasqal_literal* origin;

  if(rowsource->flags & RASQAL_ROWSOURCE_FLAGS_GRAPH_BOUNDARY)
    return RASQAL_ROWSOURCE_VISIT_SKIP_CHILDREN;

  /* The next reset must rebuild even a complete (possibly empty) result. */
  if((rowsource->flags & RASQAL_ROWSOURCE_FLAGS_REPLAY_ON_RESET) &&
     rowsource->cache_state == RASQAL_ROWSOURCE_CACHE_COMPLETE)
    rowsource->cache_state = RASQAL_ROWSOURCE_CACHE_COLLECTING;

  origin = literal ? rasqal_new_literal_from_literal(literal) : NULL;
  if(rowsource->graph_origin)
    rasqal_free_literal(rowsource->graph_origin);
  rowsource->graph_origin = origin;

  if(rowsource->handler->set_origin &&
     rowsource->handler->set_origin(rowsource, rowsource->user_data, literal))
    return RASQAL_ROWSOURCE_VISIT_ABORT;
  return RASQAL_ROWSOURCE_VISIT_CONTINUE;
}


/**
 * rasqal_rowsource_set_origin:
 * @rowsource: root of the rowsource tree
 * @literal: graph name, or NULL for the default graph
 *
 * INTERNAL - Apply the origin up to any nested GRAPH boundaries.
 * On failure some children may already have changed origin, so the
 * caller must stop evaluating the query.
 *
 * Return value: 0 on success, non-zero on failure
 **/
int
rasqal_rowsource_set_origin(rasqal_rowsource* rowsource,
                            rasqal_literal *literal)
{
  return rasqal_rowsource_visit(rowsource, rasqal_rowsource_visitor_set_origin,
                                literal);
}


static rasqal_rowsource_visit_result
rasqal_rowsource_visitor_set_requirements(rasqal_rowsource* rowsource,
                                          void *user_data)
{
  unsigned int flags = *(unsigned int*)user_data;

  if(!(flags & (RASQAL_ROWSOURCE_REQUIRE_SAME_GRAPH_RESET |
                RASQAL_ROWSOURCE_REQUIRE_DIFFERENT_GRAPH_RESET)))
    return RASQAL_ROWSOURCE_VISIT_CONTINUE;

  /* SORT and AGGREGATION can replay within a graph, but must rebuild
   * on an origin change. Reach one-pass inputs below them as well. */
  if(rowsource->handler->reset &&
     ((flags & RASQAL_ROWSOURCE_REQUIRE_DIFFERENT_GRAPH_RESET) ||
      !(rowsource->flags & RASQAL_ROWSOURCE_FLAGS_REPLAY_ON_RESET)))
    return RASQAL_ROWSOURCE_VISIT_CONTINUE;

  /* Replaying this rowsource satisfies the request for its subtree. */
  if(rowsource->cache_state == RASQAL_ROWSOURCE_CACHE_DISABLED) {
    RASQAL_DEBUG3("setting %s rowsource %p to save rows\n",
                  rowsource->handler->name, rowsource);
    rowsource->cache_state = RASQAL_ROWSOURCE_CACHE_COLLECTING;
  }
  return RASQAL_ROWSOURCE_VISIT_SKIP_CHILDREN;
}


int
rasqal_rowsource_set_requirements(rasqal_rowsource* rowsource, unsigned int flags)
{
  return rasqal_rowsource_visit(rowsource, 
                                rasqal_rowsource_visitor_set_requirements,
                                &flags);
}


int
rasqal_rowsource_request_grouping(rasqal_rowsource* rowsource)
{
  rowsource->generate_group = 1;

  return 0;
}


#define SPACES_LENGTH 80
static const char spaces[SPACES_LENGTH+1] = "                                                                                ";

static void
rasqal_rowsource_write_indent(raptor_iostream *iostr, unsigned int indent) 
{
  while(indent > 0) {
    unsigned int sp = (indent > SPACES_LENGTH) ? SPACES_LENGTH : indent;
    raptor_iostream_write_bytes(spaces, sizeof(char), RASQAL_GOOD_CAST(size_t, sp), iostr);
    indent -= sp;
  }
}


static int
rasqal_rowsource_write_internal(rasqal_rowsource *rowsource, 
                                raptor_iostream* iostr, unsigned int indent)
{
  const char* rs_name = rowsource->handler->name;
  int arg_count = 0;
  unsigned int indent_delta;
  int offset;
  rasqal_rowsource* inner_rowsource;
  
  indent_delta = RASQAL_GOOD_CAST(unsigned int, strlen(rs_name));

  raptor_iostream_counted_string_write(rs_name, indent_delta, iostr);
  raptor_iostream_write_byte('(', iostr);
#ifdef RASQAL_DEBUG
  if(rasqal_get_debug_level() >= 2) {
    raptor_iostream_counted_string_write("usage=", 6, iostr);
    raptor_iostream_decimal_write(rowsource->usage, iostr);
  }
#endif
  raptor_iostream_write_byte('\n', iostr);
  indent_delta++;
  
  indent += indent_delta;
  rasqal_rowsource_write_indent(iostr, indent);


  for(offset = 0;
      (inner_rowsource = rasqal_rowsource_get_inner_rowsource(rowsource, offset));
      offset++) {
      if(arg_count) {
        raptor_iostream_counted_string_write(" ,\n", 3, iostr);
        rasqal_rowsource_write_indent(iostr, indent);
      }
      rasqal_rowsource_write_internal(inner_rowsource, iostr, indent);
      arg_count++;
  }

  raptor_iostream_write_byte('\n', iostr);
  indent-= indent_delta;

  rasqal_rowsource_write_indent(iostr, indent);
  raptor_iostream_write_byte(')', iostr);

  return 0;
}


int
rasqal_rowsource_write(rasqal_rowsource *rowsource, raptor_iostream *iostr)
{
  return rasqal_rowsource_write_internal(rowsource, iostr, 0);
}
  

/**
 * rasqal_rowsource_print:
 * @rs: the #rasqal_rowsource object
 * @fh: the FILE* handle to print to
 *
 * Print a #rasqal_rowsource in a debug format.
 * 
 * The print debug format may change in any release.
 * 
 **/
void
rasqal_rowsource_print(rasqal_rowsource *rowsource, FILE* fh)
{
  raptor_iostream *iostr;

  if(!rowsource || !fh)
    return;

  iostr = raptor_new_iostream_to_file_handle(rowsource->world->raptor_world_ptr, fh);
  rasqal_rowsource_write(rowsource, iostr);
  raptor_free_iostream(iostr);
}


/*
 * rasqal_rowsource_remove_all_variables:
 * @rowsource: rasqal rowsource
 *
 * INTERNAL - Remove all variables from a rowsource
 */
void
rasqal_rowsource_remove_all_variables(rasqal_rowsource *rowsource)
{
  while(1) {
    rasqal_variable* v;
    v = (rasqal_variable*)raptor_sequence_pop(rowsource->variables_sequence);
    if(!v)
      break;
    rasqal_free_variable(v);
  }
  rowsource->size = 0;
}

#endif /* not STANDALONE */



#ifdef STANDALONE

/* one more prototype */
int main(int argc, char *argv[]);


#define IN_FILENAME "in.bin"
#define OUT_BYTES_COUNT 14


int
main(int argc, char *argv[]) 
{
  const char *program = rasqal_basename(argv[0]);
#define TEST_ITEMS_COUNT 9
  int i;

  for(i = 0; i < 4; i++) {
    rasqal_rowsource *rowsource;
    int count;

    /* for _from_file */
    FILE *handle = NULL;
    /* for _from_string */
    void *string;
    size_t string_len;

    switch(i) {
      case 0:
#ifdef RASQAL_DEBUG
        fprintf(stderr, "%s: Creating rowsource from a filename '%s'\n",
                program, OUT_FILENAME);
#endif
        rowsource = rasqal_new_rowsource_from_filename(RASQAL_GOOD_CAST(const char*, IN_FILENAME));
        if(!rowsource) {
          fprintf(stderr, "%s: Failed to create rowsource to filename '%s'\n",
                  program, OUT_FILENAME);
          exit(1);
        }
        break;

      case 1:
#ifdef RASQAL_DEBUG
        fprintf(stderr, "%s: Creating rowsource from file handle\n", program);
#endif
        handle = fopen(RASQAL_GOOD_CAST(const char*, OUT_FILENAME), "wb");
        rowsource = rasqal_new_rowsource_from_file_handle(handle);
        if(!rowsource) {
          fprintf(stderr, "%s: Failed to create rowsource from a file handle\n", program);
          exit(1);
        }
        break;

      case 2:
#ifdef RASQAL_DEBUG
        fprintf(stderr, "%s: Creating rowsource from a string\n", program);
#endif
        rowsource = rasqal_new_rowsource_from_string(&string, &string_len, NULL);
        if(!rowsource) {
          fprintf(stderr, "%s: Failed to create rowsource from a string\n", program);
          exit(1);
        }
        break;

      case 3:
#ifdef RASQAL_DEBUG
        fprintf(stderr, "%s: Creating rowsource from a sink\n", program);
#endif
        rowsource = rasqal_new_rowsource_from_sink();
        if(!rowsource) {
          fprintf(stderr, "%s: Failed to create rowsource from a sink\n", program);
          exit(1);
        }
        break;

      default:
        fprintf(stderr, "%s: Unknown test case %d init\n", program, i);
        exit(1);
    }
    

    count = rasqal_rowsource_get_rows_count(rowsource);
    if(count != OUT_BYTES_COUNT) {
      fprintf(stderr, "%s: I/O stream wrote %d bytes, expected %d\n", program,
              count, RASQAL_GOOD_CAST(int, OUT_BYTES_COUNT));
      return 1;
    }
    
#ifdef RASQAL_DEBUG
    fprintf(stderr, "%s: Freeing rowsource\n", program);
#endif
    rasqal_free_rowsource(rowsource);

    switch(i) {
      case 0:
        remove(OUT_FILENAME);
        break;

      case 1:
        fclose(handle);
        remove(OUT_FILENAME);
        break;

      case 2:
        if(!string) {
          fprintf(stderr, "%s: I/O stream failed to create a string\n", program);
          return 1;
        }
        if(string_len != count) {
          fprintf(stderr, "%s: I/O stream created a string length %d, expected %d\n", program, RASQAL_BAD_CAST(int, string_len), count);
          return 1;
        }
        rasqal_free_memory(string);
        break;

      case 3:
        break;

      default:
        fprintf(stderr, "%s: Unknown test case %d tidy\n", program, i);
        exit(1);
    }
    
  }
  
  /* keep gcc -Wall happy */
  return(0);
}

#endif /* STANDALONE */
