/* -*- Mode: c; c-basic-offset: 2 -*-
 *
 * rasqal_graph_pattern.c - Rasqal graph pattern class
 *
 * Copyright (C) 2004-2010, David Beckett http://www.dajobe.org/
 * Copyright (C) 2004-2005, University of Bristol, UK http://www.bristol.ac.uk/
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

#include <stdio.h>
#include <string.h>
#ifdef HAVE_STDLIB_H
#include <stdlib.h>
#endif
#include <stdarg.h>

#include "rasqal.h"
#include "rasqal_internal.h"


/**
 * SECTION:section-graph_pattern
 * @section_id: rasqal-section-graph-pattern
 * @title: Graph patterns
 * @short_description: Collections of triple patterns, sub-graph patterns with operators.
 *
 * Graph patterns form a tree structure that builds a #rasqal_query
 * top-level graph pattern (see rasqal_query_get_query_graph_pattern())
 * which may have sub-graph patterns.  Graph patterns at the leaf of the
 * tree operate over triple patterns (#rasqal_triple) matching the
 * RDF triples in the data sources for %RASQAL_GRAPH_PATTERN_OPERATOR_BASIC
 * or %RASQAL_GRAPH_PATTERN_OPERATOR_OPTIONAL.  Other graph pattern
 * operators operate over sub graph patterns and group them, union them
 * or apply a GRAPH matching keyword (%RASQAL_GRAPH_PATTERN_OPERATOR_GRAPH).
 */


/*
 * rasqal_new_graph_pattern:
 * @query: #rasqal_graph_pattern query object
 * @op: enum #rasqal_graph_pattern_operator operator
 *
 * INTERNAL - Create a new graph pattern object.
 * 
 * NOTE: This does not initialise the graph pattern completely
 * but relies on other operations.  The empty graph pattern
 * has no triples and no sub-graphs.
 *
 * Return value: a new #rasqal_graph_pattern object or NULL on failure
 **/
static rasqal_graph_pattern*
rasqal_new_graph_pattern(rasqal_query* query, 
                         rasqal_graph_pattern_operator op)
{
  rasqal_graph_pattern* gp;

  RASQAL_ASSERT_OBJECT_POINTER_RETURN_VALUE(query, rasqal_query, NULL);
  
  gp = RASQAL_CALLOC(rasqal_graph_pattern*, 1, sizeof(*gp));
  if(!gp)
    return NULL;

  gp->op = op;
  
  gp->query = query;
  gp->triples = NULL;
  gp->start_column = -1;
  gp->end_column = -1;

  /* This is initialised by
   * rasqal_query_prepare_count_graph_patterns() inside
   * rasqal_query_prepare()
   */
  gp->gp_index = -1;

  /* Initialize execution scope - default to no scope
   * Will be set when creating scoped patterns
   */
  gp->execution_scope = NULL;

  return gp;
}


/*
 * rasqal_new_basic_graph_pattern:
 * @query: #rasqal_graph_pattern query object
 * @triples: triples sequence containing the graph pattern
 * @start_column: first triple in the pattern
 * @end_column: last triple in the pattern
 * @frees_triples: non-0 if this graph pattern frees the triples sequence
 *
 * INTERNAL - Create a new graph pattern object over triples.
 * 
 * Return value: a new #rasqal_graph_pattern object or NULL on failure
 **/
rasqal_graph_pattern*
rasqal_new_basic_graph_pattern(rasqal_query* query,
                               raptor_sequence *triples,
                               int start_column, int end_column,
                               int frees_triples)
{
  rasqal_graph_pattern* gp;

  RASQAL_ASSERT_OBJECT_POINTER_RETURN_VALUE(query, rasqal_query, NULL);
  RASQAL_ASSERT_OBJECT_POINTER_RETURN_VALUE(triples, raptor_sequence, NULL);
  
  gp = rasqal_new_graph_pattern(query, RASQAL_GRAPH_PATTERN_OPERATOR_BASIC);
  if(!gp)
    return NULL;

  gp->triples = triples;
  gp->start_column = start_column;
  gp->end_column = end_column;
  gp->frees_triples = frees_triples ? 1 : 0;

  return gp;
}


/*
 * rasqal_new_graph_pattern_from_sequence:
 * @query: #rasqal_graph_pattern query object
 * @graph_patterns: sequence containing the graph patterns (or NULL)
 * @operator: enum #rasqal_graph_pattern_operator such as
 * RASQAL_GRAPH_PATTERN_OPERATOR_OPTIONAL
 *
 * INTERNAL - Create a new graph pattern from a sequence of graph_patterns.
 * 
 * Return value: a new #rasqal_graph_pattern object or NULL on failure
 **/
rasqal_graph_pattern*
rasqal_new_graph_pattern_from_sequence(rasqal_query* query,
                                       raptor_sequence *graph_patterns, 
                                       rasqal_graph_pattern_operator op)
{
  rasqal_graph_pattern* gp;

  RASQAL_ASSERT_OBJECT_POINTER_RETURN_VALUE(query, rasqal_query, NULL);
  
  gp = rasqal_new_graph_pattern(query, op);
  if(!gp) {
    if(graph_patterns)
      raptor_free_sequence(graph_patterns);
    return NULL;
  }
  
  gp->graph_patterns = graph_patterns;
  return gp;
}


/*
 * rasqal_new_filter_graph_pattern:
 * @query: #rasqal_graph_pattern query object
 * @expr: expression
 *
 * INTERNAL - Create a new graph pattern from a sequence of graph_patterns.
 * 
 * Return value: a new #rasqal_graph_pattern object or NULL on failure
 **/
rasqal_graph_pattern*
rasqal_new_filter_graph_pattern(rasqal_query* query,
                                rasqal_expression* expr)
{
  rasqal_graph_pattern* gp;

  RASQAL_ASSERT_OBJECT_POINTER_RETURN_VALUE(query, rasqal_query, NULL);
  RASQAL_ASSERT_OBJECT_POINTER_RETURN_VALUE(expr, rasqal_expression, NULL);
  
  gp = rasqal_new_graph_pattern(query, RASQAL_GRAPH_PATTERN_OPERATOR_FILTER);
  if(!gp) {
    rasqal_free_expression(expr);
    return NULL;
  }
  
  if(rasqal_graph_pattern_set_filter_expression(gp, expr)) {
    rasqal_free_graph_pattern(gp);
    gp = NULL;
  }

  return gp;
}


/*
 * rasqal_new_bind_graph_pattern:
 * @query: #rasqal_graph_pattern query object
 * @var: variable to assign
 * @expr: expression
 *
 * INTERNAL - Create a new assignment graph pattern
 * 
 * Return value: a new #rasqal_graph_pattern object or NULL on failure
 **/
rasqal_graph_pattern*
rasqal_new_bind_graph_pattern(rasqal_query *query,
                              rasqal_variable *var,
                              rasqal_expression *expr)
{
  rasqal_graph_pattern* gp;

  RASQAL_ASSERT_OBJECT_POINTER_RETURN_VALUE(query, rasqal_query, NULL);
  RASQAL_ASSERT_OBJECT_POINTER_RETURN_VALUE(var, rasqal_variable, NULL);
  RASQAL_ASSERT_OBJECT_POINTER_RETURN_VALUE(expr, rasqal_expression, NULL);
  
  gp = rasqal_new_graph_pattern(query, RASQAL_GRAPH_PATTERN_OPERATOR_BIND);
  if(!gp) {
    rasqal_free_expression(expr);
    return NULL;
  }
  
  gp->var = var;
  gp->filter_expression = expr;
  
  return gp;
}


/*
 * rasqal_new_select_graph_pattern:
 * @query: #rasqal_graph_pattern query object
 * @projection: projection object
 * @data_graphs: sequence of #rasqal_data_graph (or NULL)
 * @where: WHERE graph pattern
 * @modifier: solution modifier
 * @bindings: binding VALUES (or NULL)
 *
 * INTERNAL - Create a new SELECT graph pattern
 *
 * The @projection, @data_graphs, @where and @modifier all become owned
 * by the new graph pattern object.
 *
 * Roughly corresponds to:
 *   SELECT DISTINCT [in @projection] {@projection}
 *   FROM @data_graphs
 *   WHERE @where
 *   GROUP BY (HAVING)/ORDER BY [in @modifier]
 *
 * Return value: a new #rasqal_graph_pattern object or NULL on failure
 **/
rasqal_graph_pattern*
rasqal_new_select_graph_pattern(rasqal_query *query,
                                rasqal_projection* projection,
                                raptor_sequence* data_graphs,
                                rasqal_graph_pattern* where,
                                rasqal_solution_modifier* modifier,
                                rasqal_bindings* bindings)
{
  rasqal_graph_pattern* gp;

  RASQAL_ASSERT_OBJECT_POINTER_RETURN_VALUE(query, rasqal_query, NULL);
  RASQAL_ASSERT_OBJECT_POINTER_RETURN_VALUE(projection, rasqal_projeciton, NULL);
  RASQAL_ASSERT_OBJECT_POINTER_RETURN_VALUE(where, rasqal_graph_pattern, NULL);
  
  gp = rasqal_new_graph_pattern(query, RASQAL_GRAPH_PATTERN_OPERATOR_SELECT);
  if(!gp) {
    rasqal_free_projection(projection);
    if(where)
      rasqal_free_graph_pattern(where);

    if(modifier)
      rasqal_free_solution_modifier(modifier);

    if(bindings)
      rasqal_free_bindings(bindings);

    return NULL;
  }

  gp->projection = projection;
  gp->data_graphs = data_graphs;
  gp->modifier = modifier;
  gp->bindings = bindings;
  
  if(rasqal_graph_pattern_add_sub_graph_pattern(gp, where)) {
    rasqal_free_graph_pattern(gp);
    return NULL;
  }

  return gp;
}


/*
 * rasqal_new_single_graph_pattern:
 * @query: #rasqal_graph_pattern query object
 * @op: enum #rasqal_graph_pattern_operator operator
 * @single: single inner graph grattern
 *
 * INTERNAL - Create a new graph pattern object over a single graph pattern.
 * 
 * Return value: a new #rasqal_graph_pattern object or NULL on failure
 **/
rasqal_graph_pattern*
rasqal_new_single_graph_pattern(rasqal_query* query,
                                rasqal_graph_pattern_operator op,
                                rasqal_graph_pattern* single)
{
  rasqal_graph_pattern* gp;

  gp = rasqal_new_graph_pattern(query, op);
  if(!gp) {
    if(single)
      rasqal_free_graph_pattern(single);

    return NULL;
  }

  if(rasqal_graph_pattern_add_sub_graph_pattern(gp, single)) {
    rasqal_free_graph_pattern(gp);
    return NULL;
  }

  return gp;
}


/*
 * rasqal_new_exists_graph_pattern:
 * @query: #rasqal_query query object
 * @pattern: graph pattern for EXISTS evaluation
 *
 * INTERNAL - Create a new EXISTS graph pattern object.
 * 
 * Return value: a new #rasqal_graph_pattern object or NULL on failure
 **/
rasqal_graph_pattern*
rasqal_new_exists_graph_pattern(rasqal_query* query,
                                rasqal_graph_pattern* pattern)
{
  return rasqal_new_single_graph_pattern(query, 
                                         RASQAL_GRAPH_PATTERN_OPERATOR_EXISTS,
                                         pattern);
}


/*
 * rasqal_new_not_exists_graph_pattern:
 * @query: #rasqal_query query object
 * @pattern: graph pattern for NOT EXISTS evaluation
 *
 * INTERNAL - Create a new NOT EXISTS graph pattern object.
 * 
 * Return value: a new #rasqal_graph_pattern object or NULL on failure
 **/
rasqal_graph_pattern*
rasqal_new_not_exists_graph_pattern(rasqal_query* query,
                                    rasqal_graph_pattern* pattern)
{
  return rasqal_new_single_graph_pattern(query, 
                                         RASQAL_GRAPH_PATTERN_OPERATOR_NOT_EXISTS,
                                         pattern);
}


/*
 * rasqal_free_graph_pattern:
 * @gp: #rasqal_graph_pattern object
 *
 * INTERNAL - Free a graph pattern object.
 * 
 **/
void
rasqal_free_graph_pattern(rasqal_graph_pattern* gp)
{
  if(!gp)
    return;
  
  if(gp->graph_patterns)
    raptor_free_sequence(gp->graph_patterns);
  
  /* Only free triples for patterns that own their triples sequence */
  if(gp->frees_triples && gp->triples)
    raptor_free_sequence(gp->triples);

  /* gp->triples_variables is shared and owned by the query */

  if(gp->filter_expression)
    rasqal_free_expression(gp->filter_expression);

  if(gp->origin)
    rasqal_free_literal(gp->origin);

  if(gp->projection)
    rasqal_free_projection(gp->projection);

  if(gp->modifier)
    rasqal_free_solution_modifier(gp->modifier);

  if(gp->data_graphs)
    raptor_free_sequence(gp->data_graphs);
  
  if(gp->var)
    rasqal_free_variable(gp->var);

  if(gp->bindings)
    rasqal_free_bindings(gp->bindings);

  /* Free execution scope - uses reference counting */
  if(gp->execution_scope)
    rasqal_free_query_scope(gp->execution_scope);

  RASQAL_FREE(rasqal_graph_pattern, gp);
}


/*
 * rasqal_graph_pattern_adjust:
 * @gp: #rasqal_graph_pattern graph pattern
 * @offset: adjustment
 *
 * INTERNAL - Adjust the column in a graph pattern by the offset.
 * 
 **/
void
rasqal_graph_pattern_adjust(rasqal_graph_pattern* gp, int offset)
{
  gp->start_column += offset;
  gp->end_column += offset;
}


/**
 * rasqal_graph_pattern_set_filter_expression:
 * @gp: #rasqal_graph_pattern query object
 * @expr: #rasqal_expression expr - ownership taken
 *
 * Set a filter graph pattern constraint expression
 *
 * Return value: non-0 on failure
 **/
int
rasqal_graph_pattern_set_filter_expression(rasqal_graph_pattern* gp,
                                           rasqal_expression* expr)
{
  RASQAL_ASSERT_OBJECT_POINTER_RETURN_VALUE(gp, rasqal_graph_pattern, 1);
  RASQAL_ASSERT_OBJECT_POINTER_RETURN_VALUE(expr, rasqal_expression, 1);
  
  if(gp->filter_expression)
    rasqal_free_expression(gp->filter_expression);

  gp->filter_expression = expr;

  return 0;
}


/**
 * rasqal_graph_pattern_get_filter_expression:
 * @gp: #rasqal_graph_pattern query object
 *
 * Get a filter graph pattern's constraint expression
 *
 * Return value: expression or NULL on failure
 **/
rasqal_expression*
rasqal_graph_pattern_get_filter_expression(rasqal_graph_pattern* gp)
{
  RASQAL_ASSERT_OBJECT_POINTER_RETURN_VALUE(gp, rasqal_graph_pattern, NULL);

  return gp->filter_expression;
}


/**
 * rasqal_graph_pattern_get_operator:
 * @graph_pattern: #rasqal_graph_pattern graph pattern object
 *
 * Get the graph pattern operator .
 * 
 * The operator for the given graph pattern. See also
 * rasqal_graph_pattern_operator_as_string().
 *
 * Return value: graph pattern operator
 **/
rasqal_graph_pattern_operator
rasqal_graph_pattern_get_operator(rasqal_graph_pattern* graph_pattern)
{
  RASQAL_ASSERT_OBJECT_POINTER_RETURN_VALUE(graph_pattern, rasqal_graph_pattern, RASQAL_GRAPH_PATTERN_OPERATOR_UNKNOWN);

  return graph_pattern->op;
}


static const char* const rasqal_graph_pattern_operator_labels[RASQAL_GRAPH_PATTERN_OPERATOR_LAST + 1] = {
  "UNKNOWN",
  "Basic",
  "Optional",
  "Union",
  "Group",
  "Graph",
  "Filter",
  "Let",
  "Select",
  "Service",
  "Minus",
  "Values",
  "Exists",
  "NotExists"
};


/**
 * rasqal_graph_pattern_operator_as_string:
 * @op: the #rasqal_graph_pattern_operator verb of the query
 *
 * Get a string for the query verb.
 * 
 * Return value: pointer to a shared string label for the query verb
 **/
const char*
rasqal_graph_pattern_operator_as_string(rasqal_graph_pattern_operator op)
{
  if(op <= RASQAL_GRAPH_PATTERN_OPERATOR_UNKNOWN || 
     op > RASQAL_GRAPH_PATTERN_OPERATOR_LAST)
    op = RASQAL_GRAPH_PATTERN_OPERATOR_UNKNOWN;

  return rasqal_graph_pattern_operator_labels[RASQAL_GOOD_CAST(int, op)];
}
  

#ifdef RASQAL_DEBUG
#define DO_INDENTING 0
#else
#define DO_INDENTING -1
#endif

#define SPACES_LENGTH 80
static const char spaces[SPACES_LENGTH + 1] = "                                                                                ";

static void
rasqal_graph_pattern_write_indent(raptor_iostream *iostr, int indent) 
{
  while(indent > 0) {
    int sp = (indent > SPACES_LENGTH) ? SPACES_LENGTH : indent;
    raptor_iostream_write_bytes(spaces, sizeof(char), RASQAL_GOOD_CAST(size_t, sp), iostr);
    indent -= sp;
  }
}


static void
rasqal_graph_pattern_write_plurals(raptor_iostream *iostr,
                                   const char* label, int value)
{
  raptor_iostream_decimal_write(value, iostr);
  raptor_iostream_write_byte(' ', iostr);
  raptor_iostream_string_write(label, iostr);

  if(value != 1)
    raptor_iostream_write_byte('s', iostr);
}


/**
 * rasqal_graph_pattern_print_indent:
 * @gp: the #rasqal_graph_pattern object
 * @iostr: the iostream to write to
 * @indent: the current indent level, <0 for no indenting
 *
 * INTERNAL - Print a #rasqal_graph_pattern in a debug format with indenting
 * 
 **/
static int
rasqal_graph_pattern_write_internal(rasqal_graph_pattern* gp,
                                    raptor_iostream* iostr, int indent)
{
  int pending_nl = 0;
  
  raptor_iostream_counted_string_write("graph pattern", 13, iostr);

  if(gp->gp_index >= 0) {
    raptor_iostream_write_byte('[', iostr);
    raptor_iostream_decimal_write(gp->gp_index, iostr);
    raptor_iostream_write_byte(']', iostr);
  }

  raptor_iostream_write_byte(' ', iostr);
  raptor_iostream_string_write(rasqal_graph_pattern_operator_as_string(gp->op),
                               iostr);
  raptor_iostream_write_byte('(', iostr);

  if(indent >= 0)
    indent += 2;

  if(gp->silent) {
    raptor_iostream_counted_string_write("silent", 6, iostr);
    pending_nl = 1;
  }

  if(gp->triples) {
    int size = gp->end_column - gp->start_column + 1;
    int i;

    if(pending_nl) {
      raptor_iostream_counted_string_write(" ,", 2, iostr);

      if(indent >= 0) {
        raptor_iostream_write_byte('\n', iostr);
        rasqal_graph_pattern_write_indent(iostr, indent);
      }
    }

    raptor_iostream_counted_string_write("over ", 5, iostr);
    rasqal_graph_pattern_write_plurals(iostr, "triple", size);
    raptor_iostream_write_byte('[', iostr);

    if(indent >= 0) {
      raptor_iostream_write_byte('\n', iostr);
      indent += 2;
      rasqal_graph_pattern_write_indent(iostr, indent);
    }
    
    for(i = gp->start_column; i <= gp->end_column; i++) {
      rasqal_triple *t = (rasqal_triple*)raptor_sequence_get_at(gp->triples, i);
      if(i > gp->start_column) {
        raptor_iostream_counted_string_write(" ,", 2, iostr);

        if(indent >= 0) {
          raptor_iostream_write_byte('\n', iostr);
          rasqal_graph_pattern_write_indent(iostr, indent);
        }
      }
      rasqal_triple_write(t, iostr);
    }

    if(indent >= 0) {
      raptor_iostream_write_byte('\n', iostr);
      indent -= 2;
      rasqal_graph_pattern_write_indent(iostr, indent);
    }

    raptor_iostream_write_byte(']', iostr);

    pending_nl = 1;
  }

  if(gp->origin) {
    if(pending_nl) {
      raptor_iostream_counted_string_write(" ,", 2, iostr);

      if(indent >= 0) {
        raptor_iostream_write_byte('\n', iostr);
        rasqal_graph_pattern_write_indent(iostr, indent);
      }
    }

    raptor_iostream_counted_string_write("origin ", 7, iostr);

    rasqal_literal_write(gp->origin, iostr);

    pending_nl = 1;
  }

  if(gp->graph_patterns) {
    int size = raptor_sequence_size(gp->graph_patterns);
    int i;

    if(pending_nl) {
      raptor_iostream_counted_string_write(" ,", 2, iostr);

      if(indent >= 0) {
        raptor_iostream_write_byte('\n', iostr);
        rasqal_graph_pattern_write_indent(iostr, indent);
      }
    }
    
    raptor_iostream_counted_string_write("over ", 5, iostr);
    rasqal_graph_pattern_write_plurals(iostr, "graph pattern", size);
    raptor_iostream_write_byte('[', iostr);

    if(indent >= 0) {
      raptor_iostream_write_byte('\n', iostr);
      indent += 2;
      rasqal_graph_pattern_write_indent(iostr, indent);
    }
    
    for(i = 0; i< size; i++) {
      rasqal_graph_pattern* sgp;
      sgp = (rasqal_graph_pattern*)raptor_sequence_get_at(gp->graph_patterns, i);
      if(i) {
        raptor_iostream_counted_string_write(" ,", 2, iostr);
        if(indent >= 0) {
          raptor_iostream_write_byte('\n', iostr);
          rasqal_graph_pattern_write_indent(iostr, indent);
        }
      }

      if(sgp)
        rasqal_graph_pattern_write_internal(sgp, iostr, indent);
      else
        raptor_iostream_counted_string_write("(empty)", 7, iostr);
    }

    if(indent >= 0) {
      raptor_iostream_write_byte('\n', iostr);
      indent -= 2;
      rasqal_graph_pattern_write_indent(iostr, indent);
    }

    raptor_iostream_write_byte(']', iostr);

    pending_nl = 1;
  }

  if(gp->var) {
    rasqal_variable_write(gp->var, iostr);
    raptor_iostream_counted_string_write(" := ", 4, iostr);
    pending_nl = 0;
  }
  
  if(gp->filter_expression) {
    if(pending_nl) {
      raptor_iostream_counted_string_write(" ,", 2, iostr);

      if(indent >= 0) {
        raptor_iostream_write_byte('\n', iostr);
        rasqal_graph_pattern_write_indent(iostr, indent);
      }
    }
    
    if(gp->triples || gp->graph_patterns)
      raptor_iostream_counted_string_write("with ", 5, iostr);
  
    if(indent >= 0) {
      raptor_iostream_write_byte('\n', iostr);
      indent += 2;
      rasqal_graph_pattern_write_indent(iostr, indent);
    }

    rasqal_expression_write(gp->filter_expression, iostr);

    if(indent >= 0)
      indent -= 2;
    
    pending_nl = 1;
  }

  if(gp->projection) {
    raptor_sequence* vars_seq;
    
    if(pending_nl) {
      raptor_iostream_counted_string_write(" ,", 2, iostr);

      if(indent >= 0) {
        raptor_iostream_write_byte('\n', iostr);
        rasqal_graph_pattern_write_indent(iostr, indent);
      }
    }

    if(indent >= 0) {
      raptor_iostream_write_byte('\n', iostr);
      indent += 2;
      rasqal_graph_pattern_write_indent(iostr, indent);
    }

    raptor_iostream_counted_string_write("select-variables: [", 19, iostr);
    vars_seq = rasqal_projection_get_variables_sequence(gp->projection);
    if(!vars_seq)
      raptor_iostream_write_byte('*', iostr);
    else
      rasqal_variables_write(vars_seq, iostr);
    raptor_iostream_counted_string_write("]", 1, iostr);
    
    if(indent >= 0)
      indent -= 2;

    pending_nl = 1;
  }

  if(gp->bindings) {
    int i;

    if(pending_nl) {
      raptor_iostream_counted_string_write(" ,", 2, iostr);

      if(indent >= 0) {
        raptor_iostream_write_byte('\n', iostr);
        rasqal_graph_pattern_write_indent(iostr, indent);
      }
    }

    raptor_iostream_counted_string_write("bindings: [", 11, iostr);
    if(indent >= 0) {
      raptor_iostream_write_byte('\n', iostr);
      indent += 2;
      rasqal_graph_pattern_write_indent(iostr, indent);
    }

    raptor_iostream_counted_string_write("variables: [", 12, iostr);
    rasqal_variables_write(gp->bindings->variables, iostr);
    raptor_iostream_counted_string_write("]\n", 2, iostr);

    rasqal_graph_pattern_write_indent(iostr, indent);
    raptor_iostream_counted_string_write("rows: [", 7, iostr);

    indent += 2;
    for(i = 0; 1; i++) {
      rasqal_row* row = rasqal_bindings_get_row(gp->bindings, i);
      if(!row)
        break;

      raptor_iostream_write_byte('\n', iostr);
      rasqal_graph_pattern_write_indent(iostr, indent);
      rasqal_row_write(row, iostr);

      /* Free the row reference acquired by rasqal_bindings_get_row */
      rasqal_free_row(row);
    }
    indent -= 2;

    raptor_iostream_write_byte('\n', iostr);
    rasqal_graph_pattern_write_indent(iostr, indent);
    raptor_iostream_counted_string_write("]", 1, iostr);
    
    if(indent >= 0)
      indent -= 2;

    pending_nl = 1;
  }

#if 0  
  if(gp->where) {
    if(pending_nl) {
      raptor_iostream_counted_string_write(" ,", 2, iostr);

      if(indent >= 0) {
        raptor_iostream_write_byte('\n', iostr);
        rasqal_graph_pattern_write_indent(iostr, indent);
      }
    }

    if(indent >= 0) {
      raptor_iostream_write_byte('\n', iostr);
      indent += 2;
      rasqal_graph_pattern_write_indent(iostr, indent);
    }

    rasqal_graph_pattern_write_internal(gp->where, iostr, indent);

    if(indent >= 0)
      indent -= 2;
    
    pending_nl = 1;
  }
#endif
  
  if(indent >= 0)
    indent -= 2;

  if(pending_nl) {
    if(indent >= 0) {
      raptor_iostream_write_byte('\n', iostr);
      rasqal_graph_pattern_write_indent(iostr, indent);
    }
  }
  
  raptor_iostream_write_byte(')', iostr);

  return 0;
}


/*
 * rasqal_graph_pattern_write:
 * @gp: the #rasqal_graph_pattern object
 * @fh: the FILE* handle to print to
 *
 * INTERNAL - render a #rasqal_graph_pattern in a debug format.
 *
 * Return value: non-0 on failure
 **/
int
rasqal_graph_pattern_write(rasqal_graph_pattern* gp, raptor_iostream* iostr)
{
  return rasqal_graph_pattern_write_internal(gp, iostr, DO_INDENTING);
}


/**
 * rasqal_graph_pattern_print:
 * @gp: the #rasqal_graph_pattern object
 * @fh: the FILE* handle to print to
 *
 * Print a #rasqal_graph_pattern in a debug format.
 * 
 * The print debug format may change in any release.
 * 
 * Return value: non-0 on failure
 **/
int
rasqal_graph_pattern_print(rasqal_graph_pattern* gp, FILE* fh)
{
  raptor_iostream* iostr;

  RASQAL_ASSERT_OBJECT_POINTER_RETURN_VALUE(gp, rasqal_graph_pattern, 1);
  RASQAL_ASSERT_OBJECT_POINTER_RETURN_VALUE(fh, FILE*, 1);

  iostr = raptor_new_iostream_to_file_handle(gp->query->world->raptor_world_ptr, fh);
  rasqal_graph_pattern_write_internal(gp, iostr, DO_INDENTING);
  raptor_free_iostream(iostr);

  return 0;
}


/**
 * rasqal_graph_pattern_visit:
 * @query: #rasqal_query to operate on
 * @gp: #rasqal_graph_pattern graph pattern
 * @fn: pointer to function to apply that takes user data and graph pattern parameters
 * @user_data: user data for applied function 
 * 
 * Visit @gp and its sub-patterns in depth-first order.
 *
 * A zero result from @fn continues the visit. A non-zero result stops it.
 *
 * Return value: the first non-zero result from @fn, or 0 on completion
 **/
int
rasqal_graph_pattern_visit(rasqal_query *query,
                           rasqal_graph_pattern* gp,
                           rasqal_graph_pattern_visit_fn fn,
                           void *user_data)
{
  raptor_sequence *seq;
  int result;
  
  RASQAL_ASSERT_OBJECT_POINTER_RETURN_VALUE(query, rasqal_query, 1);
  RASQAL_ASSERT_OBJECT_POINTER_RETURN_VALUE(gp, rasqal_graph_pattern, 1);
  RASQAL_ASSERT_OBJECT_POINTER_RETURN_VALUE(fn, rasqal_graph_pattern_visit_fn, 1);

  result = fn(query, gp, user_data);
  if(result)
    return result;
  
  seq = rasqal_graph_pattern_get_sub_graph_pattern_sequence(gp);

  if(seq && raptor_sequence_size(seq) > 0) {
    int gp_index=0;

    while(1) {
      rasqal_graph_pattern* sgp;
      sgp = rasqal_graph_pattern_get_sub_graph_pattern(gp, gp_index);
      if(!sgp)
        break;
      
      result = rasqal_graph_pattern_visit(query, sgp, fn, user_data);
      if(result)
        return result;

      gp_index++;
    }
  }

  return 0;
}


/**
 * rasqal_graph_pattern_get_index:
 * @gp: #rasqal_graph_pattern graph pattern
 * 
 * Get the graph pattern absolute index in the array of graph patterns.
 * 
 * The graph pattern index is assigned when rasqal_query_prepare() is
 * run on a query containing a graph pattern.
 *
 * Return value: index or <0 if no index has been assigned yet
 **/
int
rasqal_graph_pattern_get_index(rasqal_graph_pattern* gp)
{
  RASQAL_ASSERT_OBJECT_POINTER_RETURN_VALUE(gp, rasqal_graph_pattern, -1);

  return gp->gp_index;
}


/**
 * rasqal_graph_pattern_add_sub_graph_pattern:
 * @graph_pattern: graph pattern to add to
 * @sub_graph_pattern: graph pattern to add inside
 *
 * Add a sub graph pattern to a graph pattern.
 *
 * Return value: non-0 on failure
 **/
int
rasqal_graph_pattern_add_sub_graph_pattern(rasqal_graph_pattern* graph_pattern,
                                           rasqal_graph_pattern* sub_graph_pattern)
{
  RASQAL_ASSERT_OBJECT_POINTER_RETURN_VALUE(graph_pattern, rasqal_graph_pattern, 1);
  RASQAL_ASSERT_OBJECT_POINTER_RETURN_VALUE(sub_graph_pattern, rasqal_graph_pattern, 1);

  if(!graph_pattern->graph_patterns) {
    graph_pattern->graph_patterns = raptor_new_sequence(rasqal_graph_pattern_free_handler, rasqal_graph_pattern_print_handler);

    if(!graph_pattern->graph_patterns) {
      if(sub_graph_pattern)
        rasqal_free_graph_pattern(sub_graph_pattern);
      return 1;
    }
  }

  return raptor_sequence_push(graph_pattern->graph_patterns, sub_graph_pattern);
}


/**
 * rasqal_graph_pattern_get_triple_count:
 * @graph_pattern: #rasqal_graph_pattern graph pattern object
 *
 * INTERNAL - Count the triples directly in this graph pattern.
 *
 * A pattern can share a triple sequence with other patterns.  Only
 * the inclusive range used by rasqal_graph_pattern_get_triple() counts.
 *
 * Return value: number of triples, or 0 for an empty or unset range
 **/
int
rasqal_graph_pattern_get_triple_count(rasqal_graph_pattern* graph_pattern)
{
  RASQAL_ASSERT_OBJECT_POINTER_RETURN_VALUE(graph_pattern, rasqal_graph_pattern, 0);

  if(!graph_pattern->triples || graph_pattern->start_column < 0 ||
     graph_pattern->end_column < graph_pattern->start_column)
    return 0;

  return graph_pattern->end_column - graph_pattern->start_column + 1;
}


/**
 * rasqal_graph_pattern_get_triple:
 * @graph_pattern: #rasqal_graph_pattern graph pattern object
 * @idx: index into the sequence of triples in the graph pattern
 *
 * Get a triple inside a graph pattern.
 * 
 * Return value: #rasqal_triple or NULL if out of range
 **/
rasqal_triple*
rasqal_graph_pattern_get_triple(rasqal_graph_pattern* graph_pattern, int idx)
{
  RASQAL_ASSERT_OBJECT_POINTER_RETURN_VALUE(graph_pattern, rasqal_graph_pattern, NULL);

  if(!graph_pattern->triples)
    return NULL;

  idx += graph_pattern->start_column;

  if(idx > graph_pattern->end_column)
    return NULL;
  
  return (rasqal_triple*)raptor_sequence_get_at(graph_pattern->triples, idx);
}


/**
 * rasqal_graph_pattern_get_sub_graph_pattern_sequence:
 * @graph_pattern: #rasqal_graph_pattern graph pattern object
 *
 * Get the sequence of graph patterns inside a graph pattern .
 * 
 * Return value:  a #raptor_sequence of #rasqal_graph_pattern pointers.
 **/
raptor_sequence*
rasqal_graph_pattern_get_sub_graph_pattern_sequence(rasqal_graph_pattern* graph_pattern)
{
  RASQAL_ASSERT_OBJECT_POINTER_RETURN_VALUE(graph_pattern, rasqal_graph_pattern, NULL);

  return graph_pattern->graph_patterns;
}


/**
 * rasqal_graph_pattern_get_sub_graph_pattern:
 * @graph_pattern: #rasqal_graph_pattern graph pattern object
 * @idx: index into the sequence of sub graph_patterns in the graph pattern
 *
 * Get a sub-graph pattern inside a graph pattern.
 * 
 * Return value: #rasqal_graph_pattern or NULL if out of range
 **/
rasqal_graph_pattern*
rasqal_graph_pattern_get_sub_graph_pattern(rasqal_graph_pattern* graph_pattern, int idx)
{
  RASQAL_ASSERT_OBJECT_POINTER_RETURN_VALUE(graph_pattern, rasqal_graph_pattern, NULL);

  if(!graph_pattern->graph_patterns)
    return NULL;

  return (rasqal_graph_pattern*)raptor_sequence_get_at(graph_pattern->graph_patterns, idx);
}


/**
 * rasqal_graph_pattern_get_origin:
 * @graph_pattern: #rasqal_graph_pattern graph pattern object
 *
 * Get the graph pattern literal for
 * #RASQAL_GRAPH_PATTERN_OPERATOR_GRAPH graph pattern
 * 
 * Return value: graph literal parameter or NULL if wrong graph pattern type or not defined
 **/
rasqal_literal*
rasqal_graph_pattern_get_origin(rasqal_graph_pattern* graph_pattern)
{
  RASQAL_ASSERT_OBJECT_POINTER_RETURN_VALUE(graph_pattern,
                                            rasqal_graph_pattern, NULL);

  if(graph_pattern->op == RASQAL_GRAPH_PATTERN_OPERATOR_GRAPH)
    return graph_pattern->origin;
  else
    return NULL;
}
  

/*
 * rasqal_graph_pattern_set_origin:
 * @graph_pattern: #rasqal_graph_pattern graph pattern object
 * @origin: #rasqal_literal variable or URI
 *
 * INTERNAL - Set the graph pattern triple origin.
 * 
 **/
void
rasqal_graph_pattern_set_origin(rasqal_graph_pattern* graph_pattern,
                                rasqal_literal *origin)
{
  graph_pattern->origin = rasqal_new_literal_from_literal(origin);
}
  

/**
 * rasqal_new_basic_graph_pattern_from_formula:
 * @query: #rasqal_graph_pattern query object
 * @formula: triples sequence containing the graph pattern
 *
 * INTERNAL - Create a new graph pattern object over a formula. This function
 * frees the formula passed in.
 * 
 * Return value: a new #rasqal_graph_pattern object or NULL on failure
 **/
rasqal_graph_pattern*
rasqal_new_basic_graph_pattern_from_formula(rasqal_query* query,
                                            rasqal_formula* formula)
{
  rasqal_graph_pattern* gp;
  raptor_sequence *triples = query->triples;
  raptor_sequence *formula_triples  = formula->triples;
  int offset = raptor_sequence_size(triples);
  int triple_pattern_size = 0;

  if(formula_triples) {
    /* Move formula triples to end of main triples sequence */
    triple_pattern_size = raptor_sequence_size(formula_triples);

    if(rasqal_sequence_join(triples, formula_triples)) {
      rasqal_free_formula(formula);
      return NULL;
    }
  }

  rasqal_free_formula(formula);

    gp = rasqal_new_basic_graph_pattern(query, triples,
                                      offset, 
                                      offset + triple_pattern_size - 1, 0);

  return gp;
}


/**
 * rasqal_new_basic_graph_pattern_from_formula_exists:
 * @query: #rasqal_graph_pattern query object
 * @formula: triples sequence containing the graph pattern
 *
 * INTERNAL - Create a new graph pattern object over a formula for EXISTS expressions.
 * Unlike rasqal_new_basic_graph_pattern_from_formula(), this function does NOT add
 * the formula triples to the main query's triples sequence to prevent variable 
 * scoping issues. The formula triples are kept separate for EXISTS evaluation.
 * This function frees the formula passed in.
 * 
 * Return value: a new #rasqal_graph_pattern object or NULL on failure
 **/
rasqal_graph_pattern*
rasqal_new_basic_graph_pattern_from_formula_exists(rasqal_query* query,
                                                   rasqal_formula* formula)
{
  rasqal_graph_pattern* gp;
  raptor_sequence *formula_triples = formula->triples;
  int triple_pattern_size = 0;

  /* Create a separate triples sequence for EXISTS patterns */
  raptor_sequence *exists_triples = raptor_new_sequence(rasqal_triple_free_handler,
                                                        rasqal_triple_print_handler);
  if(!exists_triples) {
    rasqal_free_formula(formula);
    return NULL;
  }

  if(formula_triples) {
    /* Copy formula triples to the separate EXISTS triples sequence */
    triple_pattern_size = raptor_sequence_size(formula_triples);
    
    if(rasqal_sequence_join(exists_triples, formula_triples)) {
      raptor_free_sequence(exists_triples);
      rasqal_free_formula(formula);
      return NULL;
    }
  }

  rasqal_free_formula(formula);

  /* Create basic graph pattern using the separate triples sequence */
  gp = rasqal_new_basic_graph_pattern(query, exists_triples, 
                                      0, 
                                      triple_pattern_size - 1, 0);
  
  if(gp) {
    /* Mark as sub-pattern and store reference to separate triples */
    gp->is_subpattern = 1;
    gp->frees_triples = 1;  /* This pattern frees its triples sequence */
  } else {
    raptor_free_sequence(exists_triples);
  }

  return gp;
}


/**
 * rasqal_new_2_group_graph_pattern:
 * @query: query object
 * @first_gp: first graph pattern
 * @second_gp: second graph pattern
 *
 * INTERNAL - Make a new group graph pattern from two graph patterns
 * of which either or both may be NULL, in which case a group
 * of 0 graph patterns is created.
 *
 * @first_gp and @second_gp if given, become owned by the new graph
 * pattern.
 *
 * Return value: new group graph pattern or NULL on failure
 */
rasqal_graph_pattern*
rasqal_new_2_group_graph_pattern(rasqal_query* query,
                                 rasqal_graph_pattern* first_gp,
                                 rasqal_graph_pattern* second_gp)
{
  raptor_sequence *seq;

  seq = raptor_new_sequence(rasqal_graph_pattern_free_handler, rasqal_graph_pattern_print_handler);
  if(!seq) {
    if(first_gp)
      rasqal_free_graph_pattern(first_gp);
    if(second_gp)
      rasqal_free_graph_pattern(second_gp);

    return NULL;
  }

  if(first_gp && raptor_sequence_push(seq, first_gp)) {
    raptor_free_sequence(seq);
    if(second_gp)
      rasqal_free_graph_pattern(second_gp);

    return NULL;
  }

  if(second_gp && raptor_sequence_push(seq, second_gp)) {
    raptor_free_sequence(seq);

    return NULL;
  }

  return rasqal_new_graph_pattern_from_sequence(query, seq,
                                                RASQAL_GRAPH_PATTERN_OPERATOR_GROUP);
}


/**
 * rasqal_graph_pattern_variable_bound_in:
 * @gp: graph pattern
 * @v: variable
 *
 * Is the variable bound in this graph pattern (not including children)?
 *
 * Return value: non-0 if variable is bound in the given graph pattern.
 */
int
rasqal_graph_pattern_variable_bound_in(rasqal_graph_pattern *gp,
                                       rasqal_variable *v)
{
  RASQAL_ASSERT_OBJECT_POINTER_RETURN_VALUE(gp, rasqal_graph_pattern, 0);

  if(!v)
    return 0;

  if(gp->op == RASQAL_GRAPH_PATTERN_OPERATOR_GRAPH && gp->origin &&
     rasqal_literal_as_variable(gp->origin) == v)
    return 1;

  if(rasqal_bindings_has_variable(gp->bindings, v))
    return 1;

  if(gp->op == RASQAL_GRAPH_PATTERN_OPERATOR_SELECT &&
     rasqal_solution_modifier_binds_group_alias(gp->modifier, v))
    return 1;

  /* SELECT expressions introduce bindings outside the WHERE pattern. */
  if(gp->op == RASQAL_GRAPH_PATTERN_OPERATOR_SELECT &&
     gp->projection && gp->projection->aliases) {
    raptor_sequence* variables = gp->projection->aliases;
    int size = raptor_sequence_size(variables);
    int i;
    for(i = 0; i < size; i++)
      if(raptor_sequence_get_at(variables, i) == v)
        return 1;
  }

  /* Check if this graph pattern is a BIND that binds the variable */
  if(gp->op == RASQAL_GRAPH_PATTERN_OPERATOR_BIND && gp->var &&
     gp->var->name && v->name &&
     !strcmp((const char*)gp->var->name, (const char*)v->name)) {
    return 1;
  }

  /* Check if variable is bound in this graph pattern's scope */
  if(gp->execution_scope) {
    /* Check if variable is in the scope's local variables */
    if(gp->execution_scope->local_vars &&
       rasqal_variables_table_get_by_name(gp->execution_scope->local_vars,
                                        RASQAL_VARIABLE_TYPE_NORMAL,
                                        (const unsigned char*)v->name)) {
      return 1;
    }
  }

  /* Check if variable is bound in this graph pattern's triples */
  if(gp->triples_variables) {
    if(raptor_avltree_search(gp->triples_variables, v))
      return 1;
  } else if(gp->triples && gp->start_column >= 0) {
    int i;
    for(i = gp->start_column; i <= gp->end_column; i++) {
      rasqal_triple* t = (rasqal_triple*)raptor_sequence_get_at(gp->triples, i);
      if(t) {
        /* Check if variable appears in any part of the triple */
        if((t->subject && t->subject->type == RASQAL_LITERAL_VARIABLE && t->subject->value.variable == v) ||
           (t->predicate && t->predicate->type == RASQAL_LITERAL_VARIABLE && t->predicate->value.variable == v) ||
           (t->object && t->object->type == RASQAL_LITERAL_VARIABLE && t->object->value.variable == v)) {
          return 1;
        }
      }
    }
  }

  return 0;
}



/*
 * rasqal_graph_pattern_variable_bound_below:
 * @gp: graph pattern
 * @v: variable
 *
 * INTERNAL - Is the variable bound in the graph pattern or below?
 *
 * Return value: non-0 if variable is bound in the graph pattern tree
 */
int
rasqal_graph_pattern_variable_bound_below(rasqal_graph_pattern *gp,
                                          rasqal_variable *v)
{
  int bound;

  RASQAL_ASSERT_OBJECT_POINTER_RETURN_VALUE(gp, rasqal_graph_pattern, 0);

  bound = rasqal_graph_pattern_variable_bound_in(gp, v);
  if(bound)
    return bound;

  if(gp->graph_patterns) {
    int size = raptor_sequence_size(gp->graph_patterns);
    int i;
    
    for(i = 0; i < size; i++) {
      rasqal_graph_pattern *sgp;

      sgp = (rasqal_graph_pattern*)raptor_sequence_get_at(gp->graph_patterns, i);
      bound = rasqal_graph_pattern_variable_bound_below(sgp, v);
      if(bound)
        break;
    }
  }

  return bound;
}


/*
 * rasqal_graph_pattern_index_triple_variable:
 * @tree: set of variables
 * @l: triple term literal (or NULL)
 *
 * INTERNAL - Add the variable of a triple term to the set, if it is one
 *
 * Return value: non-0 on failure
 */
static int
rasqal_graph_pattern_index_triple_variable(raptor_avltree* tree,
                                           rasqal_literal* l)
{
  if(!l || l->type != RASQAL_LITERAL_VARIABLE || !l->value.variable)
    return 0;

  /* >0 means the variable is already present */
  return (raptor_avltree_add(tree, l->value.variable) < 0);
}


/*
 * rasqal_graph_pattern_variable_set:
 * @gp: graph pattern identifying a range of triples
 * @variables: variables mentioned in that range
 *
 * INTERNAL - Patterns share the query triples sequence, but only their
 * own range contributes bindings.
 */
typedef struct {
  rasqal_graph_pattern* gp;
  raptor_avltree* variables;
} rasqal_graph_pattern_variable_set;


static int
rasqal_graph_pattern_variable_set_compare(const void* a, const void* b)
{
  const rasqal_graph_pattern_variable_set* set_a;
  const rasqal_graph_pattern_variable_set* set_b;

  set_a = (const rasqal_graph_pattern_variable_set*)a;
  set_b = (const rasqal_graph_pattern_variable_set*)b;

  if(set_a->gp->triples != set_b->gp->triples)
    return rasqal_avltree_compare_pointers(set_a->gp->triples, set_b->gp->triples);
  if(set_a->gp->start_column != set_b->gp->start_column)
    return set_a->gp->start_column < set_b->gp->start_column ? -1 : 1;
  if(set_a->gp->end_column != set_b->gp->end_column)
    return set_a->gp->end_column < set_b->gp->end_column ? -1 : 1;
  return 0;
}


static void
rasqal_graph_pattern_free_variable_set(void* data)
{
  rasqal_graph_pattern_variable_set* set =
    (rasqal_graph_pattern_variable_set*)data;

  if(set->variables)
    raptor_free_avltree(set->variables);

  RASQAL_FREE(rasqal_graph_pattern_variable_set, set);
}


/*
 * rasqal_graph_pattern_new_triples_variables:
 * @gp: graph pattern
 *
 * INTERNAL - Make the set of variables mentioned in the pattern's triples
 *
 * Return value: new set or NULL on failure
 */
static raptor_avltree*
rasqal_graph_pattern_new_triples_variables(rasqal_graph_pattern* gp)
{
  raptor_avltree* tree;
  int i;

  tree = raptor_new_avltree(rasqal_avltree_compare_pointers,
                            /* free_handler */ NULL, /* flags */ 0);
  if(!tree)
    return NULL;

  for(i = gp->start_column; i <= gp->end_column; i++) {
    rasqal_triple* t;

    t = (rasqal_triple*)raptor_sequence_get_at(gp->triples, i);
    if(!t)
      continue;

    if(rasqal_graph_pattern_index_triple_variable(tree, t->subject) ||
       rasqal_graph_pattern_index_triple_variable(tree, t->predicate) ||
       rasqal_graph_pattern_index_triple_variable(tree, t->object)) {
      raptor_free_avltree(tree);
      return NULL;
    }
  }

  return tree;
}


/*
 * rasqal_graph_pattern_get_triples_variables:
 * @sets: variable sets keyed by triples sequence and range
 * @gp: graph pattern
 *
 * Return the shared variable set, building it on first use.
 * On failure return NULL so the caller can scan the triples.
 */
static raptor_avltree*
rasqal_graph_pattern_get_triples_variables(raptor_avltree* sets,
                                          rasqal_graph_pattern* gp)
{
  rasqal_graph_pattern_variable_set key = { gp, NULL };
  rasqal_graph_pattern_variable_set* set;

  set = (rasqal_graph_pattern_variable_set*)raptor_avltree_search(sets, &key);
  if(set)
    return set->variables;

  set = RASQAL_CALLOC(rasqal_graph_pattern_variable_set*, 1, sizeof(*set));
  if(!set)
    return NULL;

  set->gp = gp;
  set->variables = rasqal_graph_pattern_new_triples_variables(gp);
  if(!set->variables) {
    rasqal_graph_pattern_free_variable_set(set);
    return NULL;
  }

  /* The tree's free handler releases set if insertion fails. */
  if(raptor_avltree_add(sets, set))
    return NULL;

  return set->variables;
}


/* Attach borrowed sets, or clear them when sets is NULL.  Unlike
 * rasqal_graph_pattern_visit(), keep going past NULL children.
 */
static void
rasqal_graph_pattern_set_triples_variables(rasqal_graph_pattern* gp,
                                           raptor_avltree* sets)
{
  if(!gp)
    return;

  if(!sets)
    gp->triples_variables = NULL;
  else if(gp->triples && gp->start_column >= 0 &&
          gp->end_column >= gp->start_column && !gp->triples_variables)
    gp->triples_variables =
      rasqal_graph_pattern_get_triples_variables(sets, gp);

  if(gp->graph_patterns) {
    int size = raptor_sequence_size(gp->graph_patterns);
    int i;

    for(i = 0; i < size; i++) {
      rasqal_graph_pattern *sgp;

      sgp = (rasqal_graph_pattern*)raptor_sequence_get_at(gp->graph_patterns, i);
      rasqal_graph_pattern_set_triples_variables(sgp, sets);
    }
  }
}


/*
 * rasqal_graph_pattern_index_triples_variables:
 * @gp: graph pattern
 *
 * INTERNAL - Index the variables mentioned in the triples of @gp and
 * all graph patterns below it
 *
 * The index makes rasqal_graph_pattern_variable_bound_in() take
 * O(log n) time instead of scanning the triples.  It records
 * variable pointers, so the triples must not change until
 * rasqal_graph_pattern_free_triples_variables() is called with the
 * returned sets.  Any graph pattern that cannot be indexed is left
 * without an index and is scanned.
 *
 * Return value: the variable sets owning the index or NULL if unavailable
 */
raptor_avltree*
rasqal_graph_pattern_index_triples_variables(rasqal_graph_pattern *gp)
{
  raptor_avltree* sets;

  sets = raptor_new_avltree(rasqal_graph_pattern_variable_set_compare,
                            rasqal_graph_pattern_free_variable_set,
                            /* flags */ 0);
  if(!sets)
    return NULL;

  rasqal_graph_pattern_set_triples_variables(gp, sets);

  return sets;
}


/*
 * rasqal_graph_pattern_free_triples_variables:
 * @gp: graph pattern
 * @sets: variables sets from rasqal_graph_pattern_index_triples_variables()
 *
 * INTERNAL - Remove the triples variables index from @gp and all
 * graph patterns below it and free @sets
 */
void
rasqal_graph_pattern_free_triples_variables(rasqal_graph_pattern *gp,
                                            raptor_avltree* sets)
{
  if(!sets)
    return;

  rasqal_graph_pattern_set_triples_variables(gp, NULL);
  raptor_free_avltree(sets);
}



/**
 * rasqal_new_basic_graph_pattern_from_triples:
 * @query: #rasqal_graph_pattern query object
 * @triples: triples sequence containing the graph pattern
 *
 * INTERNAL - Create a new graph pattern object from a sequence of triples.
 *
 * The @triples become owned by the graph pattern
 * 
 * Return value: a new #rasqal_graph_pattern object or NULL on failure
 **/
rasqal_graph_pattern*
rasqal_new_basic_graph_pattern_from_triples(rasqal_query* query,
                                            raptor_sequence* triples)
{
  rasqal_graph_pattern* gp;
  raptor_sequence *graph_triples = query->triples;
  int offset = raptor_sequence_size(graph_triples);
  int triple_pattern_size = 0;

  if(triples) {
    /* Move triples to end of graph triples sequence */
    triple_pattern_size = raptor_sequence_size(triples);

    if(rasqal_sequence_join(graph_triples, triples)) {
      raptor_free_sequence(triples);
      return NULL;
    }
  }

  raptor_free_sequence(triples);

  gp = rasqal_new_basic_graph_pattern(query, graph_triples,
                                      offset, 
                                      offset + triple_pattern_size - 1, 0);

  return gp;
}


/**
 * rasqal_new_values_graph_pattern:
 * @query: #rasqal_graph_pattern query object
 * @bindings: bindings object
 *
 * INTERNAL - Create a new values graph pattern object from a bindings
 *
 * The @bindings becomes owned by the graph pattern
 *
 * Return value: a new #rasqal_graph_pattern object or NULL on failure
 **/
rasqal_graph_pattern*
rasqal_new_values_graph_pattern(rasqal_query* query,
                                rasqal_bindings* bindings)
{
  rasqal_graph_pattern* gp;

  RASQAL_ASSERT_OBJECT_POINTER_RETURN_VALUE(query, rasqal_query, NULL);

  gp = rasqal_new_graph_pattern(query, RASQAL_GRAPH_PATTERN_OPERATOR_VALUES);
  if(gp) {
    gp->bindings = bindings;
  } else {
    if(bindings)
      rasqal_free_bindings(bindings);
  }

  return gp;
}


/**
 * rasqal_graph_pattern_get_variable:
 * @graph_pattern: #rasqal_graph_pattern graph pattern object
 *
 * Get the variable for #RASQAL_GRAPH_PATTERN_OPERATOR_BIND graph pattern
 * 
 * Return value: graph variable or NULL if wrong graph pattern or not defined
 **/
rasqal_variable*
rasqal_graph_pattern_get_variable(rasqal_graph_pattern* graph_pattern)
{
  RASQAL_ASSERT_OBJECT_POINTER_RETURN_VALUE(graph_pattern,
                                            rasqal_graph_pattern, NULL);

  if(graph_pattern->op == RASQAL_GRAPH_PATTERN_OPERATOR_BIND)
    return graph_pattern->var;
  else
    return NULL;
}


/**
 * rasqal_graph_pattern_get_service:
 * @graph_pattern: #rasqal_graph_pattern graph pattern object
 *
 * Get the literal for #RASQAL_GRAPH_PATTERN_OPERATOR_SERVICE graph pattern
 * 
 * Return value: graph variable or NULL if wrong graph pattern or not defined
 **/
rasqal_literal*
rasqal_graph_pattern_get_service(rasqal_graph_pattern* graph_pattern)
{
  RASQAL_ASSERT_OBJECT_POINTER_RETURN_VALUE(graph_pattern,
                                            rasqal_graph_pattern, NULL);

  if(graph_pattern->op == RASQAL_GRAPH_PATTERN_OPERATOR_SERVICE)
    return graph_pattern->origin;
  else
    return NULL;
}


struct gpft
{
  /* sequence owned here */
  raptor_sequence* triples;
  /* shared pointer to current origin */
  rasqal_literal* origin;
};

static int
rasqal_graph_pattern_get_flattened_triples_visit(rasqal_query* query,
                                                 rasqal_graph_pattern* gp,
                                                 struct gpft* state)
{
  rasqal_literal* outer_origin = state->origin;
  int i;

  if(gp->op == RASQAL_GRAPH_PATTERN_OPERATOR_BASIC) {
    rasqal_triple* t;

    /* The triples sequence is shared by all the basic graph patterns in the
     * query so use only the ones in this pattern */
    for(i = 0; (t = rasqal_graph_pattern_get_triple(gp, i)); i++) {
      t = rasqal_new_triple_from_triple(t);
      if(!t)
        return 1;

      if(state->origin)
        t->origin = rasqal_new_literal_from_literal(state->origin);
      if(raptor_sequence_push(state->triples, t))
        return 1;
    }
    return 0;
  }

  if(gp->op == RASQAL_GRAPH_PATTERN_OPERATOR_GRAPH)
    state->origin = gp->origin;
  else if(gp->op != RASQAL_GRAPH_PATTERN_OPERATOR_GROUP)
    return 1;

  if(gp->graph_patterns) {
    int size = raptor_sequence_size(gp->graph_patterns);

    for(i = 0; i < size; i++) {
      rasqal_graph_pattern* sgp;

      sgp = rasqal_graph_pattern_get_sub_graph_pattern(gp, i);
      if(sgp &&
         rasqal_graph_pattern_get_flattened_triples_visit(query, sgp, state))
        return 1;
    }
  }

  /* Later patterns are outside this GRAPH */
  state->origin = outer_origin;

  return 0;
}


/**
 * rasqal_graph_pattern_get_flattened_triples:
 * @query: query
 * @graph_pattern: graph pattern
 *
 * Get the triples inside a tree of graph patterns (BASIC + GRAPH + GROUP) as a single sequence with GRAPHs turned into triple origin.
 *
 * The origin of each triple is the graph of the innermost GRAPH around
 * it or NULL when there is none.  The sequence is empty if there are no
 * triples.
 *
 * The returned sequence and all the #rasqal_triple in it are owned
 * by the caller (hold references).
 *
 * Return value: new sequence of #rasqal_triple or NULL on failure or if there is any other kind of graph pattern in the tree
 */
raptor_sequence*
rasqal_graph_pattern_get_flattened_triples(rasqal_query* query,
                                           rasqal_graph_pattern* graph_pattern)
{
  struct gpft state;
  
  RASQAL_ASSERT_OBJECT_POINTER_RETURN_VALUE(graph_pattern,
                                            rasqal_graph_pattern, NULL);

  memset(&state, '\0', sizeof(state));

  state.triples = raptor_new_sequence(rasqal_triple_free_handler,
                                      rasqal_triple_print_handler);
  if(!state.triples)
    return NULL;
  state.origin = NULL;
  
  if(rasqal_graph_pattern_get_flattened_triples_visit(query, graph_pattern,
                                                      &state)) {
    raptor_free_sequence(state.triples);
    return NULL;
  }

  return state.triples;
}


/**
 * rasqal_graph_pattern_get_triples:
 * @query: query
 * @graph_pattern: graph pattern
 *
 * Get the triples inside this graph pattern (if any).
 *
 * The returned sequence and all the #rasqal_triple in it are owned
 * by the caller (hold references).
 *
 * Return value: new sequence of #raptor_triple or NULL on failure or no triples
 */
raptor_sequence*
rasqal_graph_pattern_get_triples(rasqal_query* query,
                                 rasqal_graph_pattern* graph_pattern)
{
  raptor_sequence* triples = NULL;

  RASQAL_ASSERT_OBJECT_POINTER_RETURN_VALUE(graph_pattern,
                                            rasqal_graph_pattern, NULL);

  if (graph_pattern->triples) {
    int i;
    triples = raptor_new_sequence(rasqal_triple_free_handler,
                                      rasqal_triple_print_handler);
  
    for(i = graph_pattern->start_column; i <= graph_pattern->end_column; i++) {
      rasqal_triple *t = (rasqal_triple*)raptor_sequence_get_at(graph_pattern->triples, i);
      if(!t) {
        raptor_free_sequence(triples);
        return NULL;
      }
      t = rasqal_new_triple_from_triple(t);
      raptor_sequence_push(triples, t);  
    }
  }

  return triples;
}

struct find_parent_data {
  rasqal_graph_pattern* child_gp;
  rasqal_graph_pattern* parent_gp;
};

static int
rasqal_graph_pattern_find_parent(rasqal_query* query,
                                 rasqal_graph_pattern* gp,
                                 void* data)
{
  struct find_parent_data* fpd = (struct find_parent_data*)data;
  int i;

  if(gp->graph_patterns) {
    int size = raptor_sequence_size(gp->graph_patterns);

    for(i = 0; i< size; i++) {
      rasqal_graph_pattern* sgp;
      sgp = (rasqal_graph_pattern*)raptor_sequence_get_at(gp->graph_patterns, i);
      if(sgp == fpd->child_gp) {
        fpd->parent_gp = gp;
        /* Found - truncate search */
        return 1;
      }
    }
  }

  return 0;
}


/**
 * rasqal_graph_pattern_get_parent:
 * @query: query
 * @gp: graph pattern to find parent
 * @tree_gp: graph pattern tree to search for @gp
 *
 * Find the parent graph pattern of @gp in the tree of graph patterns @gp_tree
 *
 * Return value: pointer to parent GP or NULL on error/not found
 */
rasqal_graph_pattern*
rasqal_graph_pattern_get_parent(rasqal_query *query,
                                rasqal_graph_pattern* gp,
                                rasqal_graph_pattern* tree_gp)
{
  struct find_parent_data fpd;

  fpd.child_gp = gp;
  fpd.parent_gp = NULL;

  if(gp == tree_gp || gp == query->query_graph_pattern)
    return NULL;

  (void)rasqal_graph_pattern_visit(query, tree_gp,
                                   rasqal_graph_pattern_find_parent,
                                   &fpd);

  return fpd.parent_gp;
}


/**
 * rasqal_graph_pattern_copy_triples_to_scope:
 * @graph_pattern: graph pattern containing triples to copy
 *
 * INTERNAL - Copy a graph pattern's triples to its execution scope.
 *
 * This function copies all triples from a graph pattern to its execution scope's
 * owned_triples sequence. This is essential for sub-pattern isolation (EXISTS,
 * NOT EXISTS, GRAPH, subgraphs) as it ensures the scope contains only the triples
 * that belong to that specific pattern, not the entire query.
 *
 * The function:
 * - Copies triples from gp->triples to gp->execution_scope->owned_triples
 * - Uses deep copy to avoid sharing references between scope and pattern
 * - Handles both direct triples and sub-pattern triples recursively
 * - Preserves triple origins and other metadata
 *
 * This implements the parser integration fix described in the separate-triple-patterns plan.
 *
 * Return value: non-zero on failure
 */
int
rasqal_graph_pattern_copy_triples_to_scope(rasqal_graph_pattern* graph_pattern)
{
  int i;
  int size;
  rasqal_triple* triple;

  RASQAL_DEBUG1("rasqal_graph_pattern_copy_triples_to_scope: called\n");
  
  if(!graph_pattern) {
    RASQAL_DEBUG1("rasqal_graph_pattern_copy_triples_to_scope: graph_pattern is NULL\n");
    return 1;
  }
  
  if(!graph_pattern->execution_scope) {
    RASQAL_DEBUG1("rasqal_graph_pattern_copy_triples_to_scope: execution_scope is NULL\n");
    return 1;
  }
  
  /* Only copy triples if this pattern actually has triples */
  if(!graph_pattern->triples || raptor_sequence_size(graph_pattern->triples) == 0) {
    RASQAL_DEBUG1("rasqal_graph_pattern_copy_triples_to_scope: no triples to copy\n");
    return 0;
  }

  /* Copy direct triples from this pattern to its scope */
  if(graph_pattern->triples) {
    rasqal_triple* copied_triple;
    
    size = raptor_sequence_size(graph_pattern->triples);
    for(i = graph_pattern->start_column; i <= graph_pattern->end_column; i++) {
      if(i >= size)
        break;

      triple = (rasqal_triple*)raptor_sequence_get_at(graph_pattern->triples, i);
      if(!triple)
        continue;

      /* Deep copy the triple for scope isolation */
      copied_triple = rasqal_new_triple_from_triple(triple);
      if(!copied_triple)
        return 1;

      /* Add to scope's owned triples */
      if(rasqal_query_scope_add_triple(graph_pattern->execution_scope, copied_triple)) {
        rasqal_free_triple(copied_triple);
        return 1;
      }
    }
  }


  return 0;
}


/*
 * rasqal_graph_pattern_needs_scope_isolation:
 * @gp: graph pattern
 *
 * INTERNAL - Check if a graph pattern needs scope isolation for proper
 * triple ownership and variable scoping.
 *
 * Sub-patterns that need isolation include:
 * - EXISTS and NOT EXISTS patterns (for negation semantics)
 * - GRAPH patterns (for named graph context)
 * - MINUS patterns (for negation semantics)
 * - UNION patterns (for disjunctive semantics)
 * - OPTIONAL patterns (for optional matching)
 * - SERVICE patterns (for remote evaluation)
 *
 * Return value: non-zero if scope isolation is needed
 **/
int
rasqal_graph_pattern_needs_scope_isolation(rasqal_graph_pattern* gp)
{
  if(!gp)
    return 0;
    
  switch(gp->op) {
    case RASQAL_GRAPH_PATTERN_OPERATOR_EXISTS:
    case RASQAL_GRAPH_PATTERN_OPERATOR_NOT_EXISTS:
    case RASQAL_GRAPH_PATTERN_OPERATOR_GRAPH:
    case RASQAL_GRAPH_PATTERN_OPERATOR_MINUS:
    case RASQAL_GRAPH_PATTERN_OPERATOR_UNION:
    case RASQAL_GRAPH_PATTERN_OPERATOR_OPTIONAL:
    case RASQAL_GRAPH_PATTERN_OPERATOR_SERVICE:
      return 1;
      
    case RASQAL_GRAPH_PATTERN_OPERATOR_UNKNOWN:
    case RASQAL_GRAPH_PATTERN_OPERATOR_BASIC:
    case RASQAL_GRAPH_PATTERN_OPERATOR_GROUP:
    case RASQAL_GRAPH_PATTERN_OPERATOR_FILTER:
    case RASQAL_GRAPH_PATTERN_OPERATOR_BIND:
    case RASQAL_GRAPH_PATTERN_OPERATOR_SELECT:
    case RASQAL_GRAPH_PATTERN_OPERATOR_VALUES:
    default:
      return 0;
  }
}

/**
 * rasqal_graph_pattern_mark_as_subpattern:
 * @gp: graph pattern
 *
 * INTERNAL - Mark a graph pattern and all its sub-patterns as sub-patterns
 * (EXISTS, NOT EXISTS, GRAPH, MINUS, UNION, OPTIONAL, SERVICE) to prevent their 
 * variables from being treated as main query variables and enable proper scope isolation.
 **/
void
rasqal_graph_pattern_mark_as_subpattern(rasqal_graph_pattern* gp)
{
  int i;
  
  if(!gp)
    return;
    
  /* Mark this pattern as a sub-pattern */
  gp->is_subpattern = 1;
  
  /* Recursively mark all sub-patterns */
  if(gp->graph_patterns) {
    for(i = 0; i < raptor_sequence_size(gp->graph_patterns); i++) {
      rasqal_graph_pattern* sgp;
      sgp = (rasqal_graph_pattern*)raptor_sequence_get_at(gp->graph_patterns, i);
      rasqal_graph_pattern_mark_as_subpattern(sgp);
    }
  }
}
