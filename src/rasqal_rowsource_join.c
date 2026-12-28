/* -*- Mode: c; c-basic-offset: 2 -*-
 *
 * rasqal_rowsource_join.c - Rasqal join rowsource class
 *
 * Copyright (C) 2008-2012, David Beckett http://www.dajobe.org/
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



#ifndef STANDALONE

typedef enum {
  JS_START,
  JS_INIT_RIGHT,
  JS_READ_RIGHT,
  JS_SAVE_RIGHT,
  JS_READ_INDEX,
  JS_FINISHED
} rasqal_join_state;

/* One slot per right row, in input order.  Each slot also stores the head
 * of one hash bucket.  Links are one-based row numbers, with zero for end. */
typedef struct {
  int next;
  int head;
} rasqal_join_entry;

typedef struct {
  rasqal_join_entry* entries;
  rasqal_literal** values; /* owned bindings in row order */
  rasqal_row view;         /* borrows one row of values during a probe */
  int capacity;
  int count;
  int unbound;  /* chain of rows missing at least one shared binding */
  int match;    /* next row in the matching bucket or full scan */
  int wildcard; /* next row in the unbound chain */
  int scan;
} rasqal_join_index;

/* Cache the variable and right input offset for each output column so
 * filters can use the joined bindings before a result row is allocated.
 * Left columns come first in their original order, so their output
 * offsets also index the left row. */
typedef struct {
  rasqal_variable* variable; /* borrowed from the join rowsource */
  int right_offset;         /* -1 for a left-only variable */
} rasqal_join_column;

typedef struct 
{
  rasqal_rowsource* left;

  rasqal_rowsource* right;

  /* current left row */
  rasqal_row *left_row;
  
  rasqal_join_column* columns;

  rasqal_join_state state;

  int failed;

  /* row offset for read_row() */
  int offset;

  /* row join type */
  rasqal_join_type join_type;
  
  /* join expression */
  rasqal_expression *expr;

  /* map for checking compatibility of rows */
  rasqal_row_compatible* rc_map;

  rasqal_join_index index;

  /* number of right rows joined per-left */
  int right_rows_joined_count;

  /* join expression constant boolean value or < 0 if not valid */
  int constant_join_condition;

  /* Scope context for variable resolution */
  rasqal_query_scope* evaluation_scope;

  /* SERVICE ?var rowsource that is, or provides, right (shared) or NULL */
  rasqal_rowsource* endpoint;

  /* offset of the endpoint variable in left or < 0 if left does not have it */
  int endpoint_offset;
} rasqal_join_rowsource_context;


static void
rasqal_join_index_clear(rasqal_join_index* index)
{
  size_t i;
  size_t size = RASQAL_GOOD_CAST(size_t, index->count) *
                RASQAL_GOOD_CAST(size_t, index->view.size);

  for(i = 0; i < size; i++)
    if(index->values[i])
      rasqal_free_literal(index->values[i]);
  if(index->values)
    RASQAL_FREE(rasqal_literal*, index->values);
  if(index->entries)
    RASQAL_FREE(rasqal_join_entry, index->entries);
  memset(index, 0, sizeof(*index));
}


/* Hash the same columns in the same order on both sides. A missing value
 * can match any term, so it cannot be restricted to a single bucket. */
static int
rasqal_join_bucket(rasqal_join_rowsource_context* con, rasqal_literal** values,
                   int right)
{
  rasqal_row_compatible* map = con->rc_map;
  size_t hash = 0;
  int i;

  for(i = 0; i < map->count; i++) {
    rasqal_literal* value = values[map->offsets[i][right]];

    if(!value)
      return -1;
    hash = (hash * 0x01000193U) ^ rasqal_literal_term_hash(value);
  }
  hash %= RASQAL_GOOD_CAST(size_t, con->index.count);
  return RASQAL_GOOD_CAST(int, hash);
}


static rasqal_literal**
rasqal_join_index_values(rasqal_join_index* index, int offset)
{
  return index->values + RASQAL_GOOD_CAST(size_t, offset) *
                         RASQAL_GOOD_CAST(size_t, index->view.size);
}


static void
rasqal_join_index_build(rasqal_join_rowsource_context* con)
{
  rasqal_join_index* index = &con->index;
  int i;

  /* Prepend in reverse order so each chain preserves input order. */
  for(i = index->count; i > 0; i--) {
    rasqal_join_entry* entry = &index->entries[i - 1];
    rasqal_literal** values = rasqal_join_index_values(index, i - 1);
    int bucket = rasqal_join_bucket(con, values, 1);
    int* head = bucket < 0 ? &index->unbound : &index->entries[bucket].head;
    entry->next = *head;
    *head = i;
  }
}


static rasqal_row*
rasqal_join_index_next(rasqal_join_index* index)
{
  int number = index->match;

  /* Merge the two chains in input order, including duplicates. */
  if(index->wildcard && (!number || index->wildcard < number)) {
    number = index->wildcard;
    index->wildcard = index->entries[number - 1].next;
  } else if(!number)
    return NULL;
  else if(index->scan)
    index->match = number < index->count ? number + 1 : 0;
  else
    index->match = index->entries[number - 1].next;

  index->view.values = rasqal_join_index_values(index, number - 1);
  return &index->view;
}


/* With only two or three left rows an index costs more than rescanning.
 * Save the fourth scan and hash it only if a fifth is needed. */
#define RASQAL_JOIN_SAVE_SCAN 4


static int
rasqal_join_start_right(rasqal_join_rowsource_context* con)
{
  rasqal_join_index* index = &con->index;

  if(index->entries) {
    int bucket;
    if(con->left->count == RASQAL_JOIN_SAVE_SCAN + 1)
      rasqal_join_index_build(con);
    bucket = rasqal_join_bucket(con, con->left_row->values, 0);
    index->scan = bucket < 0;
    index->match = index->scan ? 1 : index->entries[bucket].head;
    index->wildcard = index->scan ? 0 : index->unbound;
    con->state = JS_READ_INDEX;
    return 0;
  }

  con->state = JS_READ_RIGHT;
  if(con->endpoint) {
    /* A SERVICE ?var on the right is evaluated for each left row. */
    rasqal_service_endpoint_rowsource_set_binding(con->endpoint,
        con->endpoint_offset < 0 ? NULL :
        con->left_row->values[con->endpoint_offset]);
  } else if(con->left->count > 1 && con->rc_map->count &&
            (con->right->flags & RASQAL_ROWSOURCE_FLAGS_REPEATABLE)) {
    int count = con->right->count;

    /* Even an empty result can be expensive to reproduce after FILTER. */
    if(!count) {
      con->state = JS_READ_INDEX;
      return 0;
    }

    /* Store just the bindings. Keep scanning on allocation failure. */
    if(con->left->count == RASQAL_JOIN_SAVE_SCAN) {
      size_t rows = RASQAL_GOOD_CAST(size_t, count);
      size_t width = RASQAL_GOOD_CAST(size_t, con->right->size);
      size_t max = ~RASQAL_GOOD_CAST(size_t, 0);

      if(width && rows <= max / sizeof(*index->values) / width &&
         rows <= max / sizeof(*index->entries)) {
        index->values = RASQAL_CALLOC(rasqal_literal**, rows * width,
                                      sizeof(*index->values));
        index->entries = RASQAL_CALLOC(rasqal_join_entry*, rows,
                                       sizeof(*index->entries));
      }
      if(index->values && index->entries) {
        con->state = JS_SAVE_RIGHT;
        index->capacity = count;
        index->view.size = con->right->size;
      } else
        rasqal_join_index_clear(index);
    }
  }

  return rasqal_rowsource_reset(con->right);
}


/* Preserve streaming for LIMIT and ASK. Discard a partial or changed scan. */
static void
rasqal_join_save_right(rasqal_join_rowsource_context* con, rasqal_row* row)
{
  rasqal_join_index* index = &con->index;

  if(row && index->count < index->capacity && row->size == index->view.size) {
    rasqal_literal** values = rasqal_join_index_values(index, index->count++);
    int i;

    for(i = 0; i < row->size; i++)
      values[i] = rasqal_new_literal_from_literal(row->values[i]);
  } else if(row || con->right->failed || index->count != index->capacity) {
    rasqal_join_index_clear(index);
    con->state = JS_READ_RIGHT;
  }
}


static int
rasqal_join_rowsource_init(rasqal_rowsource* rowsource, void *user_data) 
{
  rasqal_join_rowsource_context* con;
  rasqal_variables_table* vars_table; 

  con = (rasqal_join_rowsource_context*)user_data;

  con->failed = 0;
  con->state = JS_START;
  con->constant_join_condition = -1;

  /* If join condition is a constant - optimize it away */
  if(con->expr && rasqal_expression_is_constant(con->expr)) {
    rasqal_query *query = rowsource->query;
    rasqal_literal* result;
    int bresult;
    int error = 0;

    /* Use scope-aware evaluation if scope is available */
    if(con->evaluation_scope) {
      rasqal_variable_lookup_context scope_context;
      memset(&scope_context, 0, sizeof(scope_context));
      scope_context.current_scope = con->evaluation_scope;
      scope_context.search_scope = con->evaluation_scope;
      scope_context.rowsource = rowsource;
      scope_context.query = query;

      /* Check if this is an isolated GROUP scope */
      if(con->evaluation_scope->scope_type == RASQAL_QUERY_SCOPE_TYPE_GROUP) {
        scope_context.search_flags = RASQAL_VAR_SEARCH_LOCAL_ONLY;
      } else {
        scope_context.search_flags = RASQAL_VAR_SEARCH_INHERIT_PARENT | RASQAL_VAR_SEARCH_LOCAL_FIRST;
      }
      scope_context.binding_precedence = RASQAL_VAR_PRECEDENCE_LOCAL_FIRST;

      result = rasqal_expression_evaluate_with_scope(con->expr, query->eval_context,
                                                      &scope_context, &error);
    } else {
      result = rasqal_expression_evaluate2(con->expr, query->eval_context, &error);
    }

#ifdef RASQAL_DEBUG
    if(rasqal_get_debug_level() >= 2) {
      RASQAL_DEBUG1("join expression condition is constant: ");
      if(error)
        fputs("type error", RASQAL_DEBUG_FH);
      else
        rasqal_literal_print(result, RASQAL_DEBUG_FH);
      fputc('\n', RASQAL_DEBUG_FH);
    }
#endif

    if(error) {
      bresult = 0;
    } else {
      error = 0;
      bresult = rasqal_literal_as_boolean(result, &error);
#ifdef RASQAL_DEBUG
      if(error)
        RASQAL_DEBUG1("join boolean expression returned error\n");
      else
        RASQAL_DEBUG2("join boolean expression result: %d\n", bresult);
#endif
      rasqal_free_literal(result);
    }

    /* free expression always */
    rasqal_free_expression(con->expr); con->expr = NULL;

    if(con->join_type == RASQAL_JOIN_TYPE_NATURAL) {
      if(!bresult) {
        /* Constraint is always false so row source is finished */
        con->state = JS_FINISHED;
      }
      /* otherwise always true so no need to evaluate on each row
       * and deleting con->expr will handle that
       */
    }

    con->constant_join_condition = bresult;
  }

  if(rasqal_rowsource_set_requirements(con->left,
                                       RASQAL_ROWSOURCE_REQUIRE_SAME_GRAPH_RESET) ||
     rasqal_rowsource_set_requirements(con->right,
                                       RASQAL_ROWSOURCE_REQUIRE_SAME_GRAPH_RESET))
    return 1;
  
  vars_table = con->left->vars_table;
  con->rc_map = rasqal_new_row_compatible(vars_table, con->left, con->right);
  if(!con->rc_map)
    return -1;

#ifdef RASQAL_DEBUG
  if(rasqal_get_debug_level() >= 2) {
    RASQAL_DEBUG2("rowsource %p ", rowsource);
    rasqal_print_row_compatible(stderr, con->rc_map);
  }
#endif

  return 0;
}


static int
rasqal_join_rowsource_finish(rasqal_rowsource* rowsource, void *user_data)
{
  rasqal_join_rowsource_context* con;
  con = (rasqal_join_rowsource_context*)user_data;

#ifdef RASQAL_DEBUG
  if(rasqal_get_debug_level() >= 2) {
    RASQAL_DEBUG2("join rowsource %p finish handler called\n", rowsource);
    if(con->left_row)
      RASQAL_DEBUG1("freeing con->left_row\n");
  }
#endif

  if(con->left_row)
    rasqal_free_row(con->left_row);
  rasqal_join_index_clear(&con->index);
  
  if(con->left)
    rasqal_free_rowsource(con->left);
  
  if(con->right)
    rasqal_free_rowsource(con->right);
  
  if(con->columns)
    RASQAL_FREE(rasqal_join_column, con->columns);
  
  if(con->expr)
    rasqal_free_expression(con->expr);
  
  if(con->rc_map)
    rasqal_free_row_compatible(con->rc_map);
  
  RASQAL_FREE(rasqal_join_rowsource_context, con);

  return 0;
}


static int
rasqal_join_rowsource_ensure_variables(rasqal_rowsource* rowsource,
                                        void *user_data)
{
  rasqal_join_rowsource_context* con;
  int right_size;
  int i;
  
  con = (rasqal_join_rowsource_context*)user_data;

  if(rasqal_rowsource_ensure_variables(con->left))
    return 1;

  if(rasqal_rowsource_ensure_variables(con->right))
    return 1;

  con->endpoint = rasqal_rowsource_get_service_endpoint(con->right);
  if(con->endpoint) {
    rasqal_variable* v;

    v = rasqal_service_endpoint_rowsource_get_variable(con->endpoint);
    con->endpoint_offset = rasqal_rowsource_get_variable_offset(con->left,
                                                                v->type,
                                                                v->name);
  }

  rowsource->size = 0;
  if(rasqal_rowsource_copy_variables(rowsource, con->left))
    return 1;

  right_size = rasqal_rowsource_get_size(con->right);
  if(!rowsource->size && !right_size)
    return rasqal_rowsource_prepare_expression(rowsource, rowsource, con->expr);

  con->columns = RASQAL_CALLOC(rasqal_join_column*,
                               RASQAL_GOOD_CAST(size_t, rowsource->size) +
                               RASQAL_GOOD_CAST(size_t, right_size),
                               sizeof(*con->columns));
  if(!con->columns)
    return 1;

  for(i = 0; i < rowsource->size; i++) {
    con->columns[i].variable =
      rasqal_rowsource_get_variable_by_offset(rowsource, i);
    con->columns[i].right_offset = -1;
  }
  for(i = 0; i < right_size; i++) {
    rasqal_variable* v = rasqal_rowsource_get_variable_by_offset(con->right, i);
    int offset = rasqal_rowsource_add_variable(rowsource, v);
    if(offset < 0)
      return 1;
    con->columns[offset].variable =
      rasqal_rowsource_get_variable_by_offset(rowsource, offset);
    con->columns[offset].right_offset = i;
  }

  /* The join condition can reference variables from either input.
   * Use the join rowsource's combined variable list to determine
   * which expression variables are in scope. */
  return rasqal_rowsource_prepare_expression(rowsource, rowsource, con->expr);
}


/* If output is NULL, bind the joined variables for filter evaluation
 * without allocating a result row.  If output is non-NULL, also store
 * a reference to each bound value in the caller-supplied row.
 * A shared variable takes its left value unless that is unbound. */
static void
rasqal_join_rowsource_bind_columns(rasqal_rowsource* rowsource,
                                    rasqal_join_rowsource_context* con,
                                    rasqal_row* right_row, rasqal_row* output)
{
  int i;
  rasqal_row* left = con->left_row;

  for(i = 0; i < rowsource->size; i++) {
    rasqal_join_column* column = &con->columns[i];
    rasqal_variable* v = column->variable;
    rasqal_literal* value = i < left->size ? left->values[i] : NULL;
    if(!value && right_row && column->right_offset >= 0 &&
       column->right_offset < right_row->size)
      value = right_row->values[column->right_offset];

    if(v->value != value)
      rasqal_variable_set_value(v, rasqal_new_literal_from_literal(value));
    if(output)
      output->values[i] = rasqal_new_literal_from_literal(value);
  }
}


static rasqal_row*
rasqal_join_rowsource_build_merged_row(rasqal_rowsource* rowsource,
                                       rasqal_join_rowsource_context* con,
                                       rasqal_row *right_row)
{
  rasqal_row *row;

  row = rasqal_new_row_for_size(rowsource->world, rowsource->size);
  if(!row)
    return NULL;

  rasqal_row_set_rowsource(row, rowsource);
  /* An unmatched OPTIONAL returns the original left solution. */
  if(!right_row)
    rasqal_row_share_bnodes(row, con->left_row);

#ifdef RASQAL_DEBUG
  if(rasqal_get_debug_level() >= 2) {
    RASQAL_DEBUG1("merge\n  left row   : ");
    rasqal_row_print(con->left_row, stderr);
    fputs("\n  right row  : ", stderr);
    if(right_row)
      rasqal_row_print(right_row, stderr);
    else
      fputs("NONE", stderr);
    fputs("\n", stderr);
  }
#endif

  rasqal_join_rowsource_bind_columns(rowsource, con, right_row, row);
  
#ifdef RASQAL_DEBUG
  if(rasqal_get_debug_level() >= 2) {
    fputs("  result row : ", stderr);
    rasqal_row_print(row, stderr);
    fputs("\n", stderr);
  }
#endif

  return row;
}


static rasqal_row*
rasqal_join_rowsource_read_row(rasqal_rowsource* rowsource, void *user_data)
{
  rasqal_join_rowsource_context* con;
  rasqal_row* row = NULL;
  rasqal_query *query = rowsource->query;

  con = (rasqal_join_rowsource_context*)user_data;

  if(con->failed || con->state == JS_FINISHED)
    return NULL;

  while(1) {
    rasqal_row *right_row;
    int bresult = 1;

    if(con->state == JS_START) {
      /* start / re-start left */
      if(con->left_row)
        rasqal_free_row(con->left_row);

      con->left_row  = rasqal_rowsource_read_row(con->left);
#ifdef RASQAL_DEBUG
      if(rasqal_get_debug_level() >= 2) {
        RASQAL_DEBUG2("rowsource %p read left row : ", rowsource);
        if(con->left_row)
          rasqal_row_print(con->left_row, stderr);
        else
          fputs("NONE", stderr);
        fputs("\n", stderr);
      }
#endif
      con->state = JS_INIT_RIGHT;
    }

    if(con->state == JS_INIT_RIGHT) {
      /* start right */

      if(!con->left_row) {
        con->state = JS_FINISHED;
        return NULL;
      }

      con->right_rows_joined_count = 0;

      if(rasqal_join_start_right(con)) {
        query->failed = 1;
        con->failed = 1;
        return NULL;
      }
    }

    /* Reject incompatible rows inside the scan. Neither the join state
     * nor the left row changes until we find a candidate or reach EOF. */
    if(con->state == JS_READ_INDEX) {
      do {
        right_row = rasqal_join_index_next(&con->index);
      } while(right_row &&
              !rasqal_row_compatible_check(con->rc_map, con->left_row, right_row));
    } else if(con->state == JS_SAVE_RIGHT) {
      right_row = rasqal_rowsource_read_row(con->right);
      rasqal_join_save_right(con, right_row);
      if(right_row &&
         !rasqal_row_compatible_check(con->rc_map, con->left_row, right_row)) {
        rasqal_free_row(right_row);
        continue;
      }
    } else if(con->rc_map->count == 1) {
      /* The left key stays fixed throughout this scan. */
      int* offsets = con->rc_map->offsets[0];
      rasqal_literal* left = con->left_row->values[offsets[0]];
      int offset = offsets[1];

      while((right_row = rasqal_rowsource_read_row(con->right))) {
        rasqal_literal* right = right_row->values[offset];
        if(!left || !right || rasqal_literal_same_term(left, right))
          break;
        rasqal_free_row(right_row);
      }
    } else {
      while((right_row = rasqal_rowsource_read_row(con->right))) {
        if(rasqal_row_compatible_check(con->rc_map, con->left_row, right_row))
          break;
        rasqal_free_row(right_row);
      }
    }
#ifdef RASQAL_DEBUG
    if(rasqal_get_debug_level() >= 2) {
      RASQAL_DEBUG2("rowsource %p read right row : ", rowsource);
      if(right_row)
        rasqal_row_print(right_row, stderr);
      else
        fputs("NONE", stderr);
      fputs("\n", stderr);
    }
#endif

    if(!right_row) {
      if(query->failed)
        return NULL;
      con->state = JS_START;
      /* An unmatched OPTIONAL contributes the left solution once. */
      if(con->join_type == RASQAL_JOIN_TYPE_LEFT &&
         !con->right_rows_joined_count) {
        row = rasqal_join_rowsource_build_merged_row(rowsource, con, NULL);
        break;
      }
      continue;
    }

    if(con->constant_join_condition == 0)
      bresult = 0;
    else if(con->expr) {
      rasqal_literal *result;
      rasqal_row_evaluation evaluation;
      int error = 0;

      /* Avoid allocating a result row for candidates the filter rejects. */
      rasqal_join_rowsource_bind_columns(rowsource, con, right_row, NULL);
      rasqal_row_evaluation_init(&evaluation, rowsource, NULL);

      /* Use scope-aware evaluation if scope is available */
      if(con->evaluation_scope) {
        rasqal_variable_lookup_context scope_context;
        memset(&scope_context, 0, sizeof(scope_context));
        scope_context.current_scope = con->evaluation_scope;
        scope_context.search_scope = con->evaluation_scope;
        scope_context.rowsource = rowsource;
        scope_context.query = query;

        /* Check if this is an isolated GROUP scope */
        if(con->evaluation_scope->scope_type == RASQAL_QUERY_SCOPE_TYPE_GROUP) {
          scope_context.search_flags = RASQAL_VAR_SEARCH_LOCAL_ONLY;
        } else {
          scope_context.search_flags = RASQAL_VAR_SEARCH_INHERIT_PARENT | RASQAL_VAR_SEARCH_LOCAL_FIRST;
        }
        scope_context.binding_precedence = RASQAL_VAR_PRECEDENCE_LOCAL_FIRST;

        result = rasqal_rowsource_evaluate_expression(rowsource, con->expr,
                                                      &scope_context,
                                                      &evaluation.context, &error);
      } else {
        result = rasqal_rowsource_evaluate_expression(rowsource, con->expr,
                                                      NULL, &evaluation.context,
                                                      &error);
      }
      rasqal_row_evaluation_finish(&evaluation);
#ifdef RASQAL_DEBUG
      if(rasqal_get_debug_level() >= 2) {
        RASQAL_DEBUG1("join expression result: ");
        if(error)
          fputs("type error", RASQAL_DEBUG_FH);
        else
          rasqal_literal_print(result, RASQAL_DEBUG_FH);
        fputc('\n', RASQAL_DEBUG_FH);
      }
#endif

      if(error) {
        bresult = 0;
        /* Set expression error on rowsource */
        rasqal_log_trace_simple(rowsource->world, NULL,
                             "Join expression evaluation failed (error: %d)", error);
      } else {
        error = 0;
        bresult = rasqal_literal_as_boolean(result, &error);
#ifdef RASQAL_DEBUG
        if(error)
          RASQAL_DEBUG1("filter boolean expression returned error\n");
        else
          RASQAL_DEBUG2("filter boolean expression result: %d\n", bresult);
#endif
        if(error) {
          /* Set boolean conversion error on rowsource */
          rasqal_log_trace_simple(rowsource->world, NULL,
                             "Join expression boolean conversion failed (error: %d)", error);
        }
        rasqal_free_literal(result);
      }
    }

    if(bresult) {
      con->right_rows_joined_count++;
      row = rasqal_join_rowsource_build_merged_row(rowsource, con, right_row);
    }
    /* The index lends its view. A streamed row belongs to this caller. */
    if(con->state != JS_READ_INDEX)
      rasqal_free_row(right_row);
    if(bresult)
      break;
  }

  if(row)
    row->offset = con->offset++;
  
  return row;
}


static int
rasqal_join_rowsource_reset(rasqal_rowsource* rowsource, void *user_data)
{
  rasqal_join_rowsource_context* con;
  int rc;
  
  con = (rasqal_join_rowsource_context*)user_data;

  con->state = JS_START;
  con->failed = 0;
  rasqal_join_index_clear(&con->index);
  
  rc = rasqal_rowsource_reset(con->left);
  if(rc)
    return rc;

  return rasqal_rowsource_reset(con->right);
}


static rasqal_rowsource*
rasqal_join_rowsource_get_inner_rowsource(rasqal_rowsource* rowsource,
                                          void *user_data, int offset)
{
  rasqal_join_rowsource_context *con;
  con = (rasqal_join_rowsource_context*)user_data;

  if(offset == 0)
    return con->left;
  else if(offset == 1)
    return con->right;
  else
    return NULL;
}


static const rasqal_rowsource_handler rasqal_join_rowsource_handler = {
  /* .version = */ 1,
  "join",
  /* .init = */ rasqal_join_rowsource_init,
  /* .finish = */ rasqal_join_rowsource_finish,
  /* .ensure_variables = */ rasqal_join_rowsource_ensure_variables,
  /* .read_row = */ rasqal_join_rowsource_read_row,
  /* .read_all_rows = */ NULL,
  /* .reset = */ rasqal_join_rowsource_reset,
  /* .get_inner_rowsource = */ rasqal_join_rowsource_get_inner_rowsource,
  /* .set_origin = */ NULL,
};


/**
 * rasqal_new_join_rowsource:
 * @world: world object
 * @query: query object
 * @left: input left (first) rowsource
 * @right: input right (second) rowsource
 * @join_type: join type
 * @expr: join expression to filter result rows
 * @scope: scope context for variable resolution
 *
 * INTERNAL - create a new JOIN over two rowsources
 *
 * This uses the number of variables in @vt to set the rowsource size
 * (order size is always 0) and then checks that all the rows in the
 * sequence are the same.  If not, construction fails and NULL is
 * returned.
 *
 * The @left and @right rowsources become owned by the rowsource.
 *
 * Return value: new rowsource or NULL on failure
 */
rasqal_rowsource*
rasqal_new_join_rowsource(rasqal_world *world,
                          rasqal_query* query,
                          rasqal_rowsource* left,
                          rasqal_rowsource* right,
                          rasqal_join_type join_type,
                          rasqal_expression *expr,
                          rasqal_query_scope *scope)
{
  rasqal_join_rowsource_context* con;
  int flags = 0;

  if(!world || !query || !left || !right)
    goto fail;

  /* only left outer join and cross join supported */
  if(join_type != RASQAL_JOIN_TYPE_LEFT &&
     join_type != RASQAL_JOIN_TYPE_NATURAL)
    goto fail;
  
  con = RASQAL_CALLOC(rasqal_join_rowsource_context*, 1, sizeof(*con));
  if(!con)
    goto fail;

  con->left = left;
  con->right = right;
  con->join_type = join_type;
  con->expr = rasqal_new_expression_from_expression(expr);
  con->evaluation_scope = scope;
  
  return rasqal_new_rowsource_from_handler(world, query,
                                           con,
                                           &rasqal_join_rowsource_handler,
                                           query->vars_table,
                                           flags);

  fail:
  if(left)
    rasqal_free_rowsource(left);
  if(right)
    rasqal_free_rowsource(right);
  return NULL;
}


#endif /* not STANDALONE */



#ifdef STANDALONE

/* one more prototype */
int main(int argc, char *argv[]);


const char* const join_1_data_2x3_rows[] =
{
  /* 2 variable names and 3 rows */
  "a",   NULL, "b",   NULL,
  /* row 1 data */
  "foo", NULL, "red", NULL,
  /* row 2 data */
  "baz", NULL, "blue", NULL,
  /* row 3 data */
  "bob", NULL, "green", NULL,
  /* end of data */
  NULL, NULL, NULL, NULL
};
  

/* join on b */

const char* const join_2_data_3x2_rows[] =
{
  /* 3 variable names and 4 rows */
  "b",     NULL, "c",      NULL, "d",      NULL,
  /* row 1 data */
  "red",   NULL, "orange", NULL, "yellow", NULL,
  /* row 2 data */
  "blue",  NULL, "indigo", NULL, "violet", NULL,
  /* end of data */
  NULL, NULL, NULL, NULL, NULL, NULL
};


typedef struct {
  rasqal_join_type join_type;
  int expected;
  int constant_error;
} join_test_config_type;

#define JOIN_TESTS_COUNT 4
const join_test_config_type join_test_config[JOIN_TESTS_COUNT] = { 
  { RASQAL_JOIN_TYPE_NATURAL, 2, 0 },
  { RASQAL_JOIN_TYPE_LEFT, 3, 0 },
  { RASQAL_JOIN_TYPE_NATURAL, 0, 1 },
  { RASQAL_JOIN_TYPE_LEFT, 3, 1 },
};


/* there is one variable 'b' that is joined on */
#define EXPECTED_COLUMNS_COUNT (2 + 3 - 1)
const char* const join_result_vars[] = { "a" , "b" , "c", "d" };


/* Count right rows read, independent of the speed of the test machine. */
static rasqal_row*
read_join_input(rasqal_rowsource* rs, void* user_data)
{
  rasqal_row* row;
  if(rs->count == 8)
    return NULL;
  if(user_data)
    (*(int*)user_data)++;
  row = rasqal_new_row(rs);
  if(row)
    row->values[0] = rasqal_new_integer_literal(rs->world,
                                                RASQAL_LITERAL_INTEGER,
                                                rs->count);
  return row;
}


static int
reset_join_input(rasqal_rowsource* rs, void* user_data)
{
  /* The rowsource resets rs->count. */
  return 0;
}


static int
test_join_reads(rasqal_query* query, int flags, int expected)
{
  static const rasqal_rowsource_handler handler = {
    .version = 1, .name = "join-test", .read_row = read_join_input,
    .reset = reset_join_input
  };
  rasqal_world* world = query->world;
  rasqal_variables_table* vt = query->vars_table;
  rasqal_variable* key = rasqal_variables_table_get(vt, 0);
  rasqal_rowsource *left, *right, *join;
  int reads = 0;
  int pass;
  int failed = 1;

  left = rasqal_new_rowsource_from_handler(world, query, NULL, &handler, vt, 0);
  right = rasqal_new_rowsource_from_handler(world, query, &reads, &handler, vt,
                                           flags);
  if(!left || !right || rasqal_rowsource_add_variable(left, key) < 0 ||
     rasqal_rowsource_add_variable(right, key) < 0) {
    if(left)
      rasqal_free_rowsource(left);
    if(right)
      rasqal_free_rowsource(right);
    return 1;
  }
  join = rasqal_new_join_rowsource(world, query, left, right,
                                   RASQAL_JOIN_TYPE_NATURAL, NULL, NULL);
  if(!join)
    return 1;

  /* Stop partway through the fourth scan, then reset after both a
   * partial and a complete result. Neither may reuse stale rows. */
  for(pass = 0; pass < 3; pass++) {
    int i;
    if(pass && rasqal_rowsource_reset(join))
      goto tidy;
    reads = 0;
    for(i = 0; i < (pass ? 8 : 4); i++) {
      rasqal_row* row = rasqal_rowsource_read_row(join);
      int ok = row && row->values[0] && row->values[0]->value.integer == i;
      if(row)
        rasqal_free_row(row);
      if(!ok || (!i && reads != 1))
        goto tidy;
    }
    if(pass) {
      rasqal_row* extra = rasqal_rowsource_read_row(join);
      if(extra) {
        rasqal_free_row(extra);
        goto tidy;
      }
    }
    if(reads != (pass ? expected : 28))
      goto tidy;
  }
  failed = 0;

  tidy:
  if(failed)
    fprintf(stderr, "Join pass %d failed after %d right reads\n", pass, reads);
  rasqal_free_rowsource(join);
  return failed;
}


int
main(int argc, char *argv[]) 
{
  const char *program = rasqal_basename(argv[0]);
  rasqal_rowsource *rowsource = NULL;
  rasqal_rowsource *left_rs = NULL;
  rasqal_rowsource *right_rs = NULL;
  rasqal_world* world = NULL;
  rasqal_query* query = NULL;
  int count;
  raptor_sequence* seq = NULL;
  int failures = 0;
  rasqal_variables_table* vt;
  int size;
  int expected_size = EXPECTED_COLUMNS_COUNT;
  int i;
  raptor_sequence* vars_seq = NULL;
  int test_count;
  
  world = rasqal_new_world(); rasqal_world_open(world);
  
  query = rasqal_new_query(world, "sparql", NULL);
  
  vt = query->vars_table;

  for(test_count = 0; test_count < JOIN_TESTS_COUNT; test_count++) {
    rasqal_join_type join_type = join_test_config[test_count].join_type;
    int expected_count = join_test_config[test_count].expected;
    rasqal_query_scope scope = { 0 };
    rasqal_expression* condition = NULL;
    int vars_count;

    fprintf(stderr, "%s: test #%d  join type %d\n", program, test_count,
            RASQAL_GOOD_CAST(int, join_type));

    /* 2 variables and 3 rows */
    vars_count = 2;
    seq = rasqal_new_row_sequence(world, vt, join_1_data_2x3_rows, vars_count,
                                  &vars_seq);
    if(!seq) {
      fprintf(stderr,
              "%s: failed to create left sequence of %d vars\n", program,
              vars_count);
      failures++;
      goto tidy;
    }

    left_rs = rasqal_new_rowsequence_rowsource(world, query, vt, seq, vars_seq);
    if(!left_rs) {
      fprintf(stderr, "%s: failed to create left rowsource\n", program);
      failures++;
      goto tidy;
    }
    /* vars_seq and seq are now owned by left_rs */
    vars_seq = seq = NULL;

    /* 3 variables and 2 rows */
    vars_count = 3;
    seq = rasqal_new_row_sequence(world, vt, join_2_data_3x2_rows, vars_count,
                                  &vars_seq);
    if(!seq) {
      fprintf(stderr,
              "%s: failed to create right sequence of %d rows\n", program,
              vars_count);
      failures++;
      goto tidy;
    }

    right_rs = rasqal_new_rowsequence_rowsource(world, query, vt, seq, vars_seq);
    if(!right_rs) {
      fprintf(stderr, "%s: failed to create right rowsource\n", program);
      failures++;
      goto tidy;
    }
    /* vars_seq and seq are now owned by right_rs */
    vars_seq = seq = NULL;

    /* A constant evaluation error rejects every candidate.  A left
     * join must still emit each left row with no right bindings. */
    if(join_test_config[test_count].constant_error) {
      rasqal_literal* result;
      rasqal_variable_lookup_context context = { 0 };
      int error = 0;

      condition = rasqal_new_2op_expression(world, RASQAL_EXPR_SLASH,
          rasqal_new_literal_expression(world,
              rasqal_new_integer_literal(world, RASQAL_LITERAL_INTEGER, 1)),
          rasqal_new_literal_expression(world,
              rasqal_new_integer_literal(world, RASQAL_LITERAL_INTEGER, 0)));
      if(!condition) {
        failures++;
        goto tidy;
      }
      context.query = query;
      context.current_scope = context.search_scope = &scope;
      result = rasqal_expression_evaluate_with_scope(condition,
                    query->eval_context, &context, &error);
      if(result || !error) {
        fprintf(stderr, "%s: expected a division by zero error\n", program);
        if(result)
          rasqal_free_literal(result);
        rasqal_free_expression(condition);
        failures++;
        goto tidy;
      }
    }
    rowsource = rasqal_new_join_rowsource(world, query, left_rs, right_rs,
                                          join_type, condition,
                                          condition ? &scope : NULL);
    if(condition)
      rasqal_free_expression(condition);
    /* The constructor consumes both inputs even on failure. */
    left_rs = right_rs = NULL;
    if(!rowsource) {
      fprintf(stderr, "%s: failed to create join rowsource\n", program);
      failures++;
      goto tidy;
    }

    seq = rasqal_rowsource_read_all_rows(rowsource);
    if(!seq) {
      fprintf(stderr,
              "%s: read_rows returned a NULL seq for a join rowsource\n",
              program);
      failures++;
      goto tidy;
    }
    count = raptor_sequence_size(seq);
    if(count != expected_count) {
      fprintf(stderr,
              "%s: read_rows returned %d rows for a join rowsource, expected %d\n",
              program, count, expected_count);
      failures++;
      goto tidy;
    }

    if(join_test_config[test_count].constant_error) {
      for(i = 0; i < count; i++) {
        rasqal_row* row = (rasqal_row*)raptor_sequence_get_at(seq, i);
        if(row->size != expected_size || row->values[2] || row->values[3]) {
          fprintf(stderr, "%s: unexpected right binding on row %d\n", program, i);
          failures++;
          goto tidy;
        }
      }
    }

    size = rasqal_rowsource_get_size(rowsource);
    if(size != expected_size) {
      fprintf(stderr,
              "%s: read_rows returned %d columns (variables) for a join rowsource, expected %d\n",
              program, size, expected_size);
      failures++;
      goto tidy;
    }
    for(i = 0; i < expected_size; i++) {
      rasqal_variable* v;
      const char* name = NULL;
      const char *expected_name = join_result_vars[i];

      v = rasqal_rowsource_get_variable_by_offset(rowsource, i);
      if(!v) {
        fprintf(stderr,
              "%s: read_rows had NULL column (variable) #%d expected %s\n",
                program, i, expected_name);
        failures++;
        goto tidy;
      }
      name = RASQAL_GOOD_CAST(const char*, v->name);
      if(strcmp(name, expected_name)) {
        fprintf(stderr,
              "%s: read_rows returned column (variable) #%d %s but expected %s\n",
                program, i, name, expected_name);
        failures++;
        goto tidy;
      }
    }

#ifdef RASQAL_DEBUG
  if(rasqal_get_debug_level() >= 2) {
    rasqal_rowsource_print_row_sequence(rowsource, seq, RASQAL_DEBUG_FH);
  }
#endif

    raptor_free_sequence(seq); seq = NULL;
    rasqal_free_rowsource(rowsource); rowsource = NULL;
    
    /* end test_count loop */
  }

  failures += test_join_reads(query, 0, 64);
  failures += test_join_reads(query, RASQAL_ROWSOURCE_FLAGS_REPEATABLE, 32);
  
  tidy:
  if(seq)
    raptor_free_sequence(seq);
  if(left_rs)
    rasqal_free_rowsource(left_rs);
  if(right_rs)
    rasqal_free_rowsource(right_rs);
  if(rowsource)
    rasqal_free_rowsource(rowsource);
  if(query)
    rasqal_free_query(query);
  if(world)
    rasqal_free_world(world);

  return failures;
}

#endif /* STANDALONE */
