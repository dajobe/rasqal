/* -*- Mode: c; c-basic-offset: 2 -*-
 *
 * rasqal_algebra.c - Rasqal algebra class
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


#ifndef STANDALONE

rasqal_algebra_node* rasqal_algebra_graph_pattern_to_algebra(rasqal_query* query, rasqal_graph_pattern* gp);


/*
 * rasqal_new_algebra_node:
 * @query: #rasqal_algebra_node query object
 * @op: enum #rasqal_algebra_operator operator
 *
 * INTERNAL - Create a new algebra object.
 * 
 * Return value: a new #rasqal_algebra object or NULL on failure
 **/
static rasqal_algebra_node*
rasqal_new_algebra_node(rasqal_query* query, rasqal_algebra_node_operator op)
{
  rasqal_algebra_node* node;

  if(!query)
    return NULL;
  
  node = RASQAL_CALLOC(rasqal_algebra_node*, 1, sizeof(*node));
  if(!node)
    return NULL;

  node->op = op;
  node->query = query;
  return node;
}


/*
 * rasqal_new_filter_algebra_node:
 * @query: #rasqal_query query object
 * @expr: FILTER expression
 * @node: algebra node being filtered (or NULL)
 * @execution_scope: scope for variable resolution (may be NULL)
 *
 * INTERNAL - Create a new algebra node for an expression over a node
 *
 * expr and node become owned by the new node.  The @node may be NULL
 * which means that the logical input/output is a row with no bindings.
 * 
 * Return value: a new #rasqal_algebra_node object or NULL on failure
 **/
rasqal_algebra_node*
rasqal_new_filter_algebra_node(rasqal_query* query,
                               rasqal_expression* expr,
                               rasqal_algebra_node* node,
                               rasqal_query_scope* execution_scope)
{
  rasqal_algebra_node* new_node;

  if(!query || !expr)
    goto fail;
  

  
  new_node = rasqal_new_algebra_node(query, RASQAL_ALGEBRA_OPERATOR_FILTER);
  if(new_node) {
    new_node->expr = expr;
    new_node->node1 = node;
    new_node->execution_scope = execution_scope;
    return new_node;
  }
  
  fail:
  if(expr)
    rasqal_free_expression(expr);
  if(node)
    rasqal_free_algebra_node(node);
  return NULL;
}


/*
 * rasqal_new_triples_algebra_node:
 * @query: #rasqal_query query object
 * @triples: triples sequence (SHARED) (or NULL for empty BGP)
 * @start_column: first triple
 * @end_column: last triple
 *
 * INTERNAL - Create a new algebra node for Basic Graph Pattern
 * 
 * Return value: a new #rasqal_algebra_node object or NULL on failure
 **/
rasqal_algebra_node*
rasqal_new_triples_algebra_node(rasqal_query* query,
                                raptor_sequence* triples,
                                int start_column, int end_column)
{
  rasqal_algebra_node* node;

  if(!query)
    return NULL;
  
  node = rasqal_new_algebra_node(query, RASQAL_ALGEBRA_OPERATOR_BGP);
  if(!node)
    return NULL;

  node->triples = triples;
  if(!triples) {
    start_column= -1;
    end_column= -1;
  }
  node->start_column = start_column;
  node->end_column = end_column;

  return node;
}


/*
 * rasqal_new_empty_algebra_node:
 * @query: #rasqal_query query object
 *
 * INTERNAL - Create a new empty algebra node
 * 
 * Return value: a new #rasqal_algebra_node object or NULL on failure
 **/
rasqal_algebra_node*
rasqal_new_empty_algebra_node(rasqal_query* query)
{
  rasqal_algebra_node* node;

  if(!query)
    return NULL;
  
  node = rasqal_new_algebra_node(query, RASQAL_ALGEBRA_OPERATOR_BGP);
  if(!node)
    return NULL;

  node->triples = NULL;
  node->start_column= -1;
  node->end_column= -1;

  return node;
}


/*
 * rasqal_new_2op_algebra_node:
 * @query: #rasqal_query query object
 * @op: operator 
 * @node1: 1st algebra node
 * @node2: 2nd algebra node (pr NULL for #RASQAL_ALGEBRA_OPERATOR_TOLIST only)
 *
 * INTERNAL - Create a new algebra node for 1 or 2 graph patterns
 *
 * node1 and node2 become owned by the new node
 *
 * Return value: a new #rasqal_algebra_node object or NULL on failure
 **/
rasqal_algebra_node*
rasqal_new_2op_algebra_node(rasqal_query* query,
                            rasqal_algebra_node_operator op,
                            rasqal_algebra_node* node1,
                            rasqal_algebra_node* node2)
{
  rasqal_algebra_node* node;

  if(!query || !node1)
    goto fail;
  if(op != RASQAL_ALGEBRA_OPERATOR_TOLIST && !node2)
    goto fail;
  
  node = rasqal_new_algebra_node(query, op);
  if(node) {
    node->node1 = node1;
    node->node2 = node2;
    
    return node;
  }

  fail:
  if(node1)
    rasqal_free_algebra_node(node1);
  if(node2)
    rasqal_free_algebra_node(node2);
  return NULL;
}


/*
 * rasqal_new_leftjoin_algebra_node:
 * @query: #rasqal_query query object
 * @node1: 1st algebra node
 * @node2: 2nd algebra node
 * @expr: expression
 *
 * INTERNAL - Create a new LEFTJOIN algebra node for 2 graph patterns
 * 
 * node1, node2 and expr become owned by the new node
 *
 * Return value: a new #rasqal_algebra_node object or NULL on failure
 **/
rasqal_algebra_node*
rasqal_new_leftjoin_algebra_node(rasqal_query* query,
                                 rasqal_algebra_node* node1,
                                 rasqal_algebra_node* node2,
                                 rasqal_expression* expr)
{
  rasqal_algebra_node* node;

  if(!query || !node1 || !node2 || !expr)
    goto fail;

  node = rasqal_new_algebra_node(query, RASQAL_ALGEBRA_OPERATOR_LEFTJOIN);
  if(node) {
    node->node1 = node1;
    node->node2 = node2;
    node->expr = expr;
    
    return node;
  }

  fail:
  if(node1)
    rasqal_free_algebra_node(node1);
  if(node2)
    rasqal_free_algebra_node(node2);
  if(expr)
    rasqal_free_expression(expr);
  return NULL;
}


/*
 * rasqal_new_orderby_algebra_node:
 * @query: #rasqal_query query object
 * @node1: inner algebra node
 * @seq: sequence of order condition #rasqal_expression
 * @distinct: distinct flag
 *
 * INTERNAL - Create a new ORDERBY algebra node for a sequence of order conditions (with optional DISTINCTness)
 * 
 * #node and #seq become owned by the new node
 *
 * Return value: a new #rasqal_algebra_node object or NULL on failure
 **/
rasqal_algebra_node*
rasqal_new_orderby_algebra_node(rasqal_query* query,
                                rasqal_algebra_node* node1,
                                raptor_sequence* seq,
                                int distinct)
{
  rasqal_algebra_node* node;

  if(!query || !node1 || !seq || !raptor_sequence_size(seq))
    goto fail;

  node = rasqal_new_algebra_node(query, RASQAL_ALGEBRA_OPERATOR_ORDERBY);
  if(node) {
    node->node1 = node1;
    node->seq = seq;
    node->distinct = distinct;
    
    return node;
  }

  fail:
  if(node1)
    rasqal_free_algebra_node(node1);
  if(seq)
    raptor_free_sequence(seq);

  return NULL;
}


/*
 * rasqal_new_slice_algebra_node:
 * @query: #rasqal_query query object
 * @node1: inner algebra node
 * @limit: max rows limit (or <0 for no limit)
 * @offset: start row offset (or <0 for no offset)
 *
 * INTERNAL - Create a new SLICE algebra node for selecting a range of rows
 * 
 * #node and #seq become owned by the new node
 *
 * Return value: a new #rasqal_algebra_node object or NULL on failure
 **/
rasqal_algebra_node*
rasqal_new_slice_algebra_node(rasqal_query* query,
                              rasqal_algebra_node* node1,
                              int limit,
                              int offset)
{
  rasqal_algebra_node* node;

  if(!query || !node1)
    goto fail;

  node = rasqal_new_algebra_node(query, RASQAL_ALGEBRA_OPERATOR_SLICE);
  if(node) {
    node->node1 = node1;
    node->limit = limit;
    node->offset = offset;
    
    return node;
  }

  fail:
  if(node1)
    rasqal_free_algebra_node(node1);

  return NULL;
}


/*
 * rasqal_new_project_algebra_node:
 * @query: #rasqal_query query object
 * @node1: inner algebra node
 * @vars_seq: sequence of variables
 *
 * INTERNAL - Create a new PROJECT algebra node for a sequence of variables over an inner node
 * 
 * The inputs @node and @seq become owned by the new node
 *
 * Return value: a new #rasqal_algebra_node object or NULL on failure
 **/
rasqal_algebra_node*
rasqal_new_project_algebra_node(rasqal_query* query,
                                rasqal_algebra_node* node1,
                                raptor_sequence* vars_seq)
{
  rasqal_algebra_node* node;

  if(!query || !node1 || !vars_seq)
    goto fail;

  node = rasqal_new_algebra_node(query, RASQAL_ALGEBRA_OPERATOR_PROJECT);
  if(node) {
    node->node1 = node1;
    node->vars_seq = vars_seq;

    /* Inherit execution scope from input node so project rowsource can find variables.
     * If input node doesn't have a scope, use the root query graph pattern's scope. */
    if(node1->execution_scope) {
      node->execution_scope = node1->execution_scope;
    } else if(query && query->query_graph_pattern && query->query_graph_pattern->execution_scope) {
      /* Fallback to root scope if input node doesn't have one */
      node->execution_scope = query->query_graph_pattern->execution_scope;
    }

    return node;
  }

  fail:
  if(node1)
    rasqal_free_algebra_node(node1);
  if(vars_seq)
    raptor_free_sequence(vars_seq);

  return NULL;
}


/*
 * rasqal_new_distinct_algebra_node:
 * @query: #rasqal_query query object
 * @node1: inner algebra node
 *
 * INTERNAL - Create a new DISTINCT algebra node for an inner node
 * 
 * The input @node becomes owned by the new node
 *
 * Return value: a new #rasqal_algebra_node object or NULL on failure
 **/
rasqal_algebra_node*
rasqal_new_distinct_algebra_node(rasqal_query* query,
                                 rasqal_algebra_node* node1)
{
  rasqal_algebra_node* node;

  if(!query || !node1)
    goto fail;

  node = rasqal_new_algebra_node(query, RASQAL_ALGEBRA_OPERATOR_DISTINCT);
  if(node) {
    node->node1 = node1;
    return node;
  }

  fail:
  if(node1)
    rasqal_free_algebra_node(node1);

  return NULL;
}


/*
 * rasqal_new_graph_algebra_node:
 * @query: #rasqal_query query object
 * @node1: inner algebra node
 * @graph: graph literal
 *
 * INTERNAL - Create a new GRAPH algebra node over an inner node
 * 
 * The inputs @node1 and @graph become owned by the new node
 *
 * Return value: a new #rasqal_algebra_node object or NULL on failure
 **/
rasqal_algebra_node*
rasqal_new_graph_algebra_node(rasqal_query* query,
                              rasqal_algebra_node* node1,
                              rasqal_literal *graph)
{
  rasqal_algebra_node* node;

  if(!query || !node1 || !graph)
    goto fail;

  node = rasqal_new_algebra_node(query, RASQAL_ALGEBRA_OPERATOR_GRAPH);
  if(node) {
    node->node1 = node1;
    node->graph = graph;
    
    return node;
  }

  fail:
  if(node1)
    rasqal_free_algebra_node(node1);
  if(graph)
    rasqal_free_literal(graph);

  return NULL;
}


/* Assignment algebra node removed - replaced by Extend */


/*
 * rasqal_new_groupby_algebra_node:
 * @query: #rasqal_query query object
 * @node1: inner algebra node
 * @seq: sequence of order condition #rasqal_expression
 *
 * INTERNAL - Create a new GROUP algebra node for a sequence of GROUP BY conditions
 * 
 * #node and #seq become owned by the new node
 *
 * Return value: a new #rasqal_algebra_node object or NULL on failure
 **/
rasqal_algebra_node*
rasqal_new_groupby_algebra_node(rasqal_query* query,
                                rasqal_algebra_node* node1,
                                raptor_sequence* seq)
{
  rasqal_algebra_node* node;

  if(!query || !node1 || !seq || !raptor_sequence_size(seq))
    goto fail;

  node = rasqal_new_algebra_node(query, RASQAL_ALGEBRA_OPERATOR_GROUP);
  if(node) {
    node->node1 = node1;
    node->seq = seq;
    
    return node;
  }

  fail:
  if(node1)
    rasqal_free_algebra_node(node1);
  if(seq)
    raptor_free_sequence(seq);

  return NULL;
}


/*
 * rasqal_new_aggregation_algebra_node:
 * @query: #rasqal_query query object
 * @node1: inner algebra node
 * @exprs_seq: sequence of #rasqal_expression
 * @vars_seq: sequence of #rasqal_sequence
 *
 * INTERNAL - Create a new AGGREGATION algebra node for a query over a sequence of expressions to variables
 * 
 * On construction @node1, @exprs_seq and @vars_seq become owned by
 * the new node.
 *
 * Return value: a new #rasqal_algebra_node object or NULL on failure
 **/
rasqal_algebra_node*
rasqal_new_aggregation_algebra_node(rasqal_query* query,
                                    rasqal_algebra_node* node1,
                                    raptor_sequence* exprs_seq,
                                    raptor_sequence* vars_seq)
{
  rasqal_algebra_node* node;

  if(!query || !node1 || !exprs_seq || !vars_seq)
    goto fail;

  node = rasqal_new_algebra_node(query, RASQAL_ALGEBRA_OPERATOR_AGGREGATION);
  if(node) {
    node->node1 = node1;
    node->seq = exprs_seq;
    node->vars_seq = vars_seq;
    return node;
  }

  fail:
  if(node1)
    rasqal_free_algebra_node(node1);
  if(exprs_seq)
    raptor_free_sequence(exprs_seq);
  if(vars_seq)
    raptor_free_sequence(vars_seq);

  return NULL;
}


/*
 * rasqal_new_having_algebra_node:
 * @query: #rasqal_query query object
 * @node1: inner algebra node
 * @exprs_seq: sequence of variables
 *
 * INTERNAL - Create a new HAVING algebra node for a sequence of expressions over an inner node
 * 
 * The inputs @node and @exprs_seq become owned by the new node
 *
 * Return value: a new #rasqal_algebra_node object or NULL on failure
 **/
rasqal_algebra_node*
rasqal_new_having_algebra_node(rasqal_query* query,
                               rasqal_algebra_node* node1,
                               raptor_sequence* exprs_seq)
{
  rasqal_algebra_node* node;

  if(!query || !node1 || !exprs_seq)
    goto fail;

  node = rasqal_new_algebra_node(query, RASQAL_ALGEBRA_OPERATOR_HAVING);
  if(node) {
    node->node1 = node1;
    node->seq = exprs_seq;
    
    return node;
  }

  fail:
  if(node1)
    rasqal_free_algebra_node(node1);
  if(exprs_seq)
    raptor_free_sequence(exprs_seq);

  return NULL;
}


/*
 * rasqal_new_values_algebra_node:
 * @query: #rasqal_query query object
 * @bindings: variable bindings
 *
 * INTERNAL - Create a new VALUES algebra node for a binidngs
 *
 * The input @bindings become owned by the new node
 *
 * Return value: a new #rasqal_algebra_node object or NULL on failure
 **/
rasqal_algebra_node*
rasqal_new_values_algebra_node(rasqal_query* query,
                               rasqal_bindings* bindings)
{
  rasqal_algebra_node* node;

  if(!query || !bindings)
    goto fail;

  node = rasqal_new_algebra_node(query, RASQAL_ALGEBRA_OPERATOR_VALUES);
  if(node) {
    node->bindings = bindings;
    return node;
  }

  fail:
  if(bindings)
    rasqal_free_bindings(bindings);

  return NULL;
}


/*
 * rasqal_new_service_algebra_node:
 * @query: #rasqal_query query object
 * @service_uri: service URI
 * @query_string: query string to send to the service
 * @data_graphs: sequence of #rasqal_data_graph (or NULL)
 * @silent: silent flag
 *
 * INTERNAL - Create a new SERVICE algebra node for a sequence of expressions over an inner node
 * 
 * The inputs @service_uri, @query_string, and @data_graphs become owned by the new node
 *
 * Return value: a new #rasqal_algebra_node object or NULL on failure
 **/
rasqal_algebra_node*
rasqal_new_service_algebra_node(rasqal_query* query,
                                raptor_uri* service_uri,
                                const unsigned char* query_string,
                                raptor_sequence* data_graphs,
                                int silent)
{
  rasqal_algebra_node* node;

  if(!query || !service_uri || !query_string)
    goto fail;

  node = rasqal_new_algebra_node(query, RASQAL_ALGEBRA_OPERATOR_SERVICE);
  if(node) {
    node->service_uri = service_uri;
    node->query_string = query_string;
    node->data_graphs = data_graphs;
    node->flags = (silent ? RASQAL_ENGINE_BITFLAG_SILENT : 0);
    
    return node;
  }

  fail:
  if(service_uri)
    raptor_free_uri(service_uri);
  if(query_string)
    RASQAL_FREE(cstring, query_string);
  if(data_graphs)
    raptor_free_sequence(data_graphs);

  return NULL;
}


/*
 * rasqal_new_service_endpoint_algebra_node:
 * @query: #rasqal_query query object
 * @var: variable naming the service endpoint
 * @vars_seq: sequence of #rasqal_variable that the service pattern can bind
 * @query_string: query string to send to the service
 * @gp: SERVICE graph pattern
 *
 * INTERNAL - Create a new SERVICE algebra node with a variable endpoint
 *
 * The endpoint is resolved for each solution that the node is joined with.
 *
 * The inputs @vars_seq and @query_string become owned by the new node.
 * @gp is borrowed.
 *
 * Return value: a new #rasqal_algebra_node object or NULL on failure
 **/
rasqal_algebra_node*
rasqal_new_service_endpoint_algebra_node(rasqal_query* query,
                                         rasqal_variable* var,
                                         raptor_sequence* vars_seq,
                                         const unsigned char* query_string,
                                         rasqal_graph_pattern* gp)
{
  rasqal_algebra_node* node;

  if(!query || !var || !vars_seq || !query_string || !gp)
    goto fail;

  node = rasqal_new_algebra_node(query, RASQAL_ALGEBRA_OPERATOR_SERVICE);
  if(node) {
    node->var = rasqal_new_variable_from_variable(var);
    node->vars_seq = vars_seq;
    node->query_string = query_string;
    node->service_gp = gp;
    node->flags = (gp->silent ? RASQAL_ENGINE_BITFLAG_SILENT : 0);

    return node;
  }

  fail:
  if(vars_seq)
    raptor_free_sequence(vars_seq);
  if(query_string)
    RASQAL_FREE(cstring, query_string);

  return NULL;
}


/*
 * rasqal_new_extend_algebra_node:
 * @query: #rasqal_query query object
 * @input: input algebra node
 * @var: variable to bind
 * @expr: expression to evaluate
 *
 * INTERNAL - Create a new Extend algebra node for variable binding
 *
 * This implements SPARQL 1.2 Extend operator semantics:
 * Extend(μ, var, expr) = μ ∪ {(var, value) | var not in dom(μ) and value = expr(μ)}
 * Extend(μ, var, expr) = μ if var in dom(μ) or expr(μ) is an error
 *
 * The input @expr becomes owned by the new node; the node takes its
 * own reference to @var.
 *
 * Return value: a new #rasqal_algebra_node object or NULL on failure
 **/
rasqal_algebra_node*
rasqal_new_extend_algebra_node(rasqal_query* query,
                               rasqal_algebra_node* input,
                               rasqal_variable* var,
                               rasqal_expression* expr)
{
  rasqal_algebra_node* node;

  if(!query || !input || !var || !expr)
    goto fail;

  node = rasqal_new_algebra_node(query, RASQAL_ALGEBRA_OPERATOR_EXTEND);
  if(node) {
    node->node1 = input;
    /* the caller's variable belongs to a graph pattern so hold a
     * reference for the node to release in rasqal_free_algebra_node()
     */
    node->var = rasqal_new_variable_from_variable(var);
    node->expr = expr;

    return node;
  }

  fail:
  return NULL;
}



/*
 * rasqal_free_algebra_node:
 * @gp: #rasqal_algebra_node object
 *
 * INTERNAL - Free an algebra node object.
 * 
 **/
void
rasqal_free_algebra_node(rasqal_algebra_node* node)
{
  if(!node)
    return;

  /* node->triples is SHARED with the query - not freed here */

  if(node->node1)
    rasqal_free_algebra_node(node->node1);

  if(node->node2)
    rasqal_free_algebra_node(node->node2);

  if(node->expr)
    rasqal_free_expression(node->expr);

  if(node->seq)
    raptor_free_sequence(node->seq);

  if(node->vars_seq)
    raptor_free_sequence(node->vars_seq);

  if(node->graph)
    rasqal_free_literal(node->graph);

  if(node->var)
    rasqal_free_variable(node->var);

  if(node->bindings)
    rasqal_free_bindings(node->bindings);

  if(node->service_uri)
    raptor_free_uri(node->service_uri);
  if(node->query_string)
    RASQAL_FREE(cstring, node->query_string);
  if(node->data_graphs)
    raptor_free_sequence(node->data_graphs);

  RASQAL_FREE(rasqal_algebra, node);
}


static void
rasqal_algebra_node_free_handler(void* data)
{
  rasqal_free_algebra_node((rasqal_algebra_node*)data);
}


/**
 * rasqal_algebra_node_get_operator:
 * @algebra_node: #rasqal_algebra_node algebra node object
 *
 * Get the algebra node operator .
 * 
 * The operator for the given algebra node. See also
 * rasqal_algebra_node_operator_as_counted_string().
 *
 * Return value: algebra node operator
 **/
rasqal_algebra_node_operator
rasqal_algebra_node_get_operator(rasqal_algebra_node* node)
{
  return node->op;
}


static const struct {
  const char* const label;
  size_t length;
} rasqal_algebra_node_operator_labels[RASQAL_ALGEBRA_OPERATOR_LAST + 1] = {
  { "UNKNOWN", 7 },
  { "BGP" , 3 },
  { "Filter", 6 },
  { "Join", 4 },
  { "Diff", 4 },
  { "LeftJoin", 8 },
  { "Union", 5 },
  { "ToList", 6 },
  { "OrderBy", 7 },
  { "Project", 7 },
  { "Distinct", 8 },
  { "Reduced", 7 },
  { "Slice", 5 },
  { "Graph", 5 },
  { "Extend", 6 },
  { "Group", 5 },
  { "Aggregate", 9 },
  { "Having", 6 },
  { "Values", 6 },
  { "Service", 7 }
};


/**
 * rasqal_algebra_node_operator_as_counted_string:
 * @op: the #rasqal_algebra_node_operator verb of the query
 * @length_p: pointer to store the length (or NULL)
 *
 * INTERNAL - Get a counted string for the query verb.
 * 
 * Return value: pointer to a shared string label for the query verb
 **/
const char*
rasqal_algebra_node_operator_as_counted_string(rasqal_algebra_node_operator op,
                                               size_t* length_p)
{
  if(op <= RASQAL_ALGEBRA_OPERATOR_UNKNOWN || 
     op > RASQAL_ALGEBRA_OPERATOR_LAST)
    op = RASQAL_ALGEBRA_OPERATOR_UNKNOWN;

  if(length_p)
    *length_p = rasqal_algebra_node_operator_labels[RASQAL_GOOD_CAST(int, op)].length;

  return rasqal_algebra_node_operator_labels[RASQAL_GOOD_CAST(int, op)].label;
}
  


#define SPACES_LENGTH 80
static const char spaces[SPACES_LENGTH+1] = "                                                                                ";

static void
rasqal_algebra_write_indent(raptor_iostream *iostr, unsigned int indent)
{
  while(indent) {
    unsigned int sp = (indent > SPACES_LENGTH) ? SPACES_LENGTH : indent;
    raptor_iostream_write_bytes(spaces, sizeof(char), sp, iostr);
    indent -= sp;
  }
}

static int
rasqal_algebra_algebra_node_write_internal(rasqal_algebra_node *node, 
                                           raptor_iostream* iostr,
                                           unsigned int indent)
{
  const char* op_string;
  size_t op_length;
  int arg_count = 0;
  unsigned int indent_delta;

  op_string = rasqal_algebra_node_operator_as_counted_string(node->op,
                                                             &op_length);
  
  if(node->op == RASQAL_ALGEBRA_OPERATOR_BGP && !node->triples) {
    raptor_iostream_write_byte('Z', iostr);
    return 0;
  }

  raptor_iostream_counted_string_write(op_string, op_length, iostr);
  raptor_iostream_counted_string_write("(\n", 2, iostr);

  indent_delta = RASQAL_GOOD_CAST(unsigned int, op_length) + 1;
  
  indent += indent_delta;
  rasqal_algebra_write_indent(iostr, indent);

  if(node->op == RASQAL_ALGEBRA_OPERATOR_BGP) {
    int i;
    
    for(i = node->start_column; i <= node->end_column; i++) {
      rasqal_triple *t;
      t = (rasqal_triple*)raptor_sequence_get_at(node->triples, i);
      if(arg_count) {
        raptor_iostream_counted_string_write(" ,\n", 3, iostr);
        rasqal_algebra_write_indent(iostr, indent);
      }
      rasqal_triple_write(t, iostr);
      arg_count++;
    }
  }
  if(node->node1) {
    if(arg_count) {
      raptor_iostream_counted_string_write(" ,\n", 3, iostr);
      rasqal_algebra_write_indent(iostr, indent);
    }
    rasqal_algebra_algebra_node_write_internal(node->node1, iostr, indent);
    arg_count++;
    if(node->node2) {
      if(arg_count) {
        raptor_iostream_counted_string_write(" ,\n", 3, iostr);
        rasqal_algebra_write_indent(iostr, indent);
      }
      rasqal_algebra_algebra_node_write_internal(node->node2, iostr, indent);
      arg_count++;
    }
  }

  /* look for assignment var */
  if(node->var) {
    if(arg_count) {
      raptor_iostream_counted_string_write(" ,\n", 3, iostr);
      rasqal_algebra_write_indent(iostr, indent);
    }
    rasqal_variable_write(node->var, iostr);
    arg_count++;
  }

  /* look for FILTER expression */
  if(node->expr) {
    if(arg_count) {
      raptor_iostream_counted_string_write(" ,\n", 3, iostr);
      rasqal_algebra_write_indent(iostr, indent);
    }
    rasqal_expression_write(node->expr, iostr);
    arg_count++;
  }

  if(node->seq && node->op == RASQAL_ALGEBRA_OPERATOR_ORDERBY) {
    int order_size = raptor_sequence_size(node->seq);
    if(order_size) {
      int i;
      
      if(arg_count) {
        raptor_iostream_counted_string_write(" ,\n", 3, iostr);
        rasqal_algebra_write_indent(iostr, indent);
      }
      raptor_iostream_counted_string_write("Conditions([ ", 13, iostr);
      for(i = 0; i < order_size; i++) {
        rasqal_expression* e;
        e = (rasqal_expression*)raptor_sequence_get_at(node->seq, i);
        if(i > 0)
          raptor_iostream_counted_string_write(", ", 2, iostr);
        rasqal_expression_write(e, iostr);
        arg_count++;
      }
      raptor_iostream_counted_string_write(" ])", 3, iostr);
    }
  }

  if(node->vars_seq && node->op == RASQAL_ALGEBRA_OPERATOR_PROJECT) {
    if(arg_count) {
      raptor_iostream_counted_string_write(" ,\n", 3, iostr);
      rasqal_algebra_write_indent(iostr, indent);
    }
    raptor_iostream_counted_string_write("Variables([ ", 12, iostr);
    rasqal_variables_write(node->vars_seq, iostr);
    arg_count += raptor_sequence_size(node->vars_seq);
    raptor_iostream_counted_string_write(" ])", 3, iostr);
  }

  if(node->op == RASQAL_ALGEBRA_OPERATOR_SLICE) {
    if(arg_count) {
      raptor_iostream_counted_string_write(" ,\n", 3, iostr);
      rasqal_algebra_write_indent(iostr, indent);
    }
    raptor_iostream_string_write("slice limit ", iostr);
    raptor_iostream_decimal_write(RASQAL_GOOD_CAST(int, node->limit), iostr);
    raptor_iostream_string_write(" offset ", iostr);
    raptor_iostream_decimal_write(RASQAL_GOOD_CAST(int, node->offset), iostr);
    raptor_iostream_write_byte('\n', iostr);
    arg_count++;
  }

  if(node->op == RASQAL_ALGEBRA_OPERATOR_GRAPH) {
    if(arg_count) {
      raptor_iostream_counted_string_write(" ,\n", 3, iostr);
      rasqal_algebra_write_indent(iostr, indent);
    }
    raptor_iostream_string_write("origin ", iostr);
    rasqal_literal_write(node->graph, iostr);
    raptor_iostream_write_byte('\n', iostr);
  }

  if(node->op == RASQAL_ALGEBRA_OPERATOR_VALUES) {
    int i = 0;
    int rows_count;

    if(arg_count) {
      raptor_iostream_counted_string_write(" ,\n", 3, iostr);
      rasqal_algebra_write_indent(iostr, indent);
    }
    raptor_iostream_counted_string_write("Variables([ ", 12, iostr);
    rasqal_variables_write(node->bindings->variables, iostr);
    arg_count += raptor_sequence_size(node->bindings->variables);
    raptor_iostream_counted_string_write(" ]),\n", 5, iostr);
    rasqal_algebra_write_indent(iostr, indent);
    raptor_iostream_counted_string_write("Rows [\n", 7, iostr);
    indent += 2;
    rows_count = raptor_sequence_size(node->bindings->rows);
    for(i = 0; i < rows_count; i++) {
      rasqal_row* row;
      row = (rasqal_row*)raptor_sequence_get_at(node->bindings->rows, i);
      if(i > 0)
        raptor_iostream_counted_string_write(",\n", 2, iostr);
      rasqal_algebra_write_indent(iostr, indent);
      rasqal_row_write(row, iostr);
      arg_count++;
    }
    raptor_iostream_write_byte('\n', iostr);
    indent -= 2;
    rasqal_algebra_write_indent(iostr, indent);
    raptor_iostream_counted_string_write("])\n", 2, iostr);
  }
  
  raptor_iostream_write_byte('\n', iostr);
  indent-= indent_delta;

  rasqal_algebra_write_indent(iostr, indent);
  raptor_iostream_write_byte(')', iostr);

  return 0;
}


int
rasqal_algebra_algebra_node_write(rasqal_algebra_node *node, 
                                  raptor_iostream* iostr)
{
  return rasqal_algebra_algebra_node_write_internal(node, iostr, 0);
}
  

/**
 * rasqal_algebra_node_print:
 * @gp: the #rasqal_algebra_node object
 * @fh: the FILE* handle to print to
 *
 * Print a #rasqal_algebra_node in a debug format.
 * 
 * The print debug format may change in any release.
 * 
 * Return value: non-0 on failure
 **/
int
rasqal_algebra_node_print(rasqal_algebra_node* node, FILE* fh)
{
  raptor_iostream* iostr;

  iostr = raptor_new_iostream_to_file_handle(node->query->world->raptor_world_ptr, fh);
  rasqal_algebra_algebra_node_write(node, iostr);
  raptor_free_iostream(iostr);

  return 0;
}


/**
 * rasqal_algebra_node_visit:
 * @query: #rasqal_query to operate on
 * @node: root algebra node
 * @fn: function to call for each algebra node
 * @user_data: user data for applied function 
 * 
 * Visit @node and its children in depth-first order.
 *
 * A zero result from @fn continues the visit. A non-zero result stops it.
 *
 * Return value: the first non-zero result from @fn, or 0 on completion
 **/
int
rasqal_algebra_node_visit(rasqal_query *query,
                          rasqal_algebra_node* node,
                          rasqal_algebra_node_visit_fn fn,
                          void *user_data)
{
  int result;
  
  result = fn(query, node, user_data);
  if(result)
    return result;
  
  if(node->node1) {
    result = rasqal_algebra_node_visit(query, node->node1, fn, user_data);
    if(result)
      return result;
  }
  if(node->node2) {
    result = rasqal_algebra_node_visit(query, node->node2, fn, user_data);
    if(result)
      return result;
  }

  return 0;
}


static rasqal_algebra_node*
rasqal_algebra_basic_graph_pattern_to_algebra(rasqal_query* query,
                                              rasqal_graph_pattern* gp)
{
  rasqal_algebra_node* node = NULL;
  rasqal_expression* fs = NULL;
  
  node = rasqal_new_triples_algebra_node(query, 
                                         rasqal_query_get_triple_sequence(query),
                                         gp->start_column, gp->end_column);
  if(!node)
    goto fail;

  if(gp->filter_expression) {
    fs = rasqal_new_expression_from_expression(gp->filter_expression);
    if(!fs) {
      RASQAL_DEBUG1("rasqal_new_expression_from_expression() failed\n");
      goto fail;
    }


    
    node = rasqal_new_filter_algebra_node(query, fs, node, gp->execution_scope);
    fs = NULL; /* now owned by node */
    if(!node) {
      RASQAL_DEBUG1("rasqal_new_filter_algebra_node() failed\n");
      goto fail;
    }
  }

  return node;
  
  fail:
  if(node)
    rasqal_free_algebra_node(node);
  
  return NULL;
}


static rasqal_algebra_node*
rasqal_algebra_filter_graph_pattern_to_algebra(rasqal_query* query,
                                               rasqal_graph_pattern* gp)
{
  rasqal_algebra_node* node = NULL;
  rasqal_expression* e;

  e = rasqal_new_expression_from_expression(gp->filter_expression);
  if(!e) {
    RASQAL_DEBUG1("rasqal_new_expression_from_expression() failed\n");
    return NULL;
  }

      node = rasqal_new_filter_algebra_node(query, e, NULL, gp->execution_scope);
  e = NULL; /* now owned by node */
  if(!node) {
    RASQAL_DEBUG1("rasqal_new_filter_algebra_node() failed\n");
  }

  return node;
}


static rasqal_algebra_node*
rasqal_algebra_union_graph_pattern_to_algebra(rasqal_query* query,
                                              rasqal_graph_pattern* gp)
{
  int idx = 0;
  rasqal_algebra_node* node = NULL;

  while(1) {
    rasqal_graph_pattern* sgp;
    rasqal_algebra_node* gnode;
    
    sgp = rasqal_graph_pattern_get_sub_graph_pattern(gp, idx);
    if(!sgp)
      break;
    
    gnode = rasqal_algebra_graph_pattern_to_algebra(query, sgp);
    if(!gnode) {
      RASQAL_DEBUG1("rasqal_algebra_graph_pattern_to_algebra() failed\n");
      goto fail;
    }
    
    if(!node)
      node = gnode;
    else {
      node = rasqal_new_2op_algebra_node(query, RASQAL_ALGEBRA_OPERATOR_UNION,
                                         node, gnode);
      if(!node) {
        RASQAL_DEBUG1("rasqal_new_2op_algebra_node() failed\n");
        goto fail;
      }
    }
    
    idx++;
  }

  return node;

  fail:
  if(node)
    rasqal_free_algebra_node(node);

  return NULL;
}


/* Forward declarations for correlation detection */
static int rasqal_algebra_rhs_needs_lhs_context(rasqal_algebra_node* lhs_node, rasqal_algebra_node* rhs_node);
static int rasqal_algebra_has_correlated_not_exists(rasqal_algebra_node* node);
static void rasqal_algebra_extract_not_exists_variables(rasqal_algebra_node* node, raptor_sequence* vars);
static int rasqal_algebra_extract_not_exists_visitor(void *user_data, rasqal_expression *expr);
void rasqal_algebra_extract_bound_variables(rasqal_algebra_node* node, raptor_sequence* vars);
static void rasqal_algebra_extract_variables_from_graph_pattern(rasqal_graph_pattern* gp, raptor_sequence* vars);
static void rasqal_algebra_add_triple_variables(rasqal_triple* triple, raptor_sequence* vars);
static void rasqal_algebra_add_variable_if_new(rasqal_variable* var, raptor_sequence* vars);
static int rasqal_algebra_check_variable_dependency(raptor_sequence* not_exists_vars, raptor_sequence* rhs_bound_vars);

static rasqal_algebra_node*
rasqal_algebra_minus_graph_pattern_to_algebra(rasqal_query* query,
                                              rasqal_graph_pattern* gp)
{
  rasqal_algebra_node* node = NULL;
  rasqal_graph_pattern* rhs_gp = NULL;

  /* MINUS has exactly 1 sub-pattern: the RHS */
  if(!gp->graph_patterns || raptor_sequence_size(gp->graph_patterns) != 1) {
    RASQAL_DEBUG1("MINUS graph pattern must have exactly 1 sub-pattern\n");
    goto fail;
  }

  /* Get RHS graph pattern */
  rhs_gp = (rasqal_graph_pattern*)raptor_sequence_get_at(gp->graph_patterns, 0);
  if(!rhs_gp) {
    RASQAL_DEBUG1("MINUS graph pattern sub-pattern is NULL\n");
    goto fail;
  }

  /* Convert RHS to algebra - the GROUP pattern will handle the DIFF operation */
  node = rasqal_algebra_graph_pattern_to_algebra(query, rhs_gp);
  if(!node) {
    RASQAL_DEBUG1("Failed to convert MINUS RHS to algebra\n");
    goto fail;
  }

  return node;

  fail:
  if(node)
    rasqal_free_algebra_node(node);

  return NULL;
}


/*
 * Takes a reference to @bindings
 */
static rasqal_algebra_node*
rasqal_algebra_bindings_to_algebra(rasqal_query* query,
                                   rasqal_bindings* bindings)
{
  rasqal_algebra_node* node;

  bindings = rasqal_new_bindings_from_bindings(bindings);
  node = rasqal_new_values_algebra_node(query, bindings);

  return node;
}


static rasqal_algebra_node*
rasqal_algebra_values_graph_pattern_to_algebra(rasqal_query* query,
                                               rasqal_graph_pattern* gp)
{
  rasqal_algebra_node* node;

  node = rasqal_algebra_bindings_to_algebra(query, gp->bindings);

  return node;
}


/*
 * rasqal_algebra_new_boolean_constant_expr:
 * @query: query object
 * @value: boolean constant
 *
 * INTERNAL - Create a new expression for a boolean constant (true/false)
 *
 * Return value: new expression or NULL on failure
 */
static rasqal_expression*
rasqal_algebra_new_boolean_constant_expr(rasqal_query* query, int value)
{
  rasqal_literal *true_lit;
  
  true_lit = rasqal_new_boolean_literal(query->world, value);
  if(!true_lit) {
    RASQAL_DEBUG1("rasqal_new_boolean_literal() failed\n");
    return NULL;
  }
  
  return rasqal_new_literal_expression(query->world, true_lit);
}


/*
 * rasqal_algebra_get_service_endpoint:
 * @node: algebra node
 *
 * INTERNAL - Find a SERVICE with a variable endpoint that a join can bind
 *
 * The SERVICE may be below operators whose rowsources pass rows through.
 * It is not looked for below other joins, UNION or a sub-SELECT.
 *
 * Return value: shared SERVICE node or NULL if there is none
 */
static rasqal_algebra_node*
rasqal_algebra_get_service_endpoint(rasqal_algebra_node* node)
{
  while(node) {
    if(node->op == RASQAL_ALGEBRA_OPERATOR_SERVICE)
      return node->var ? node : NULL;

    if(node->op == RASQAL_ALGEBRA_OPERATOR_JOIN && !node->expr &&
       rasqal_algebra_node_is_empty(node->node1))
      /* Join(Z, A) is replaced by A */
      node = node->node2;
    else if(node->op == RASQAL_ALGEBRA_OPERATOR_FILTER ||
            node->op == RASQAL_ALGEBRA_OPERATOR_EXTEND ||
            node->op == RASQAL_ALGEBRA_OPERATOR_GRAPH)
      node = node->node1;
    else
      break;
  }

  return NULL;
}


/*
 * rasqal_algebra_node_can_bind:
 * @node: algebra node
 * @v: variable
 * @required: only count bindings guaranteed on every solution
 *
 * INTERNAL - Check if a variable can have a value in solutions of a node
 *
 * A possible binding is enough to identify a dependency. Only a guaranteed
 * binding allows a service to run ahead of another source of its endpoint.
 *
 * Return value: non-0 if the variable can be bound
 */
static int
rasqal_algebra_node_can_bind(rasqal_algebra_node* node, rasqal_variable* v,
                             int required)
{
  int i;

  if(!node)
    return 0;

  switch(node->op) {
    case RASQAL_ALGEBRA_OPERATOR_BGP:
      for(i = node->start_column; node->triples && i <= node->end_column; i++) {
        rasqal_triple* t = (rasqal_triple*)raptor_sequence_get_at(node->triples, i);
        if(rasqal_literal_as_variable(t->subject) == v ||
           rasqal_literal_as_variable(t->predicate) == v ||
           rasqal_literal_as_variable(t->object) == v)
          return 1;
      }
      return 0;

    case RASQAL_ALGEBRA_OPERATOR_VALUES:
      if(!required)
        return rasqal_bindings_has_variable(node->bindings, v);
      if(!node->bindings || !node->bindings->rows)
        return 0;
      for(i = 0; i < raptor_sequence_size(node->bindings->variables); i++) {
        int j;
        if(raptor_sequence_get_at(node->bindings->variables, i) != v)
          continue;
        for(j = 0; j < raptor_sequence_size(node->bindings->rows); j++) {
          rasqal_row* row;
          row = (rasqal_row*)raptor_sequence_get_at(node->bindings->rows, j);
          if(!row || i >= row->size || !row->values[i])
            return 0;
        }
        return 1;
      }
      return 0;

    case RASQAL_ALGEBRA_OPERATOR_SERVICE:
      if(required || !node->service_gp)
        return 0;
      return rasqal_graph_pattern_variable_bound_below(
               rasqal_graph_pattern_get_sub_graph_pattern(node->service_gp, 0),
               v);

    case RASQAL_ALGEBRA_OPERATOR_PROJECT:
      for(i = 0; node->vars_seq && i < raptor_sequence_size(node->vars_seq); i++)
        if(raptor_sequence_get_at(node->vars_seq, i) == v)
          return !required || rasqal_algebra_node_can_bind(node->node1, v, 1);
      return 0;

    case RASQAL_ALGEBRA_OPERATOR_LEFTJOIN:
      return rasqal_algebra_node_can_bind(node->node1, v, required) ||
             (!required && rasqal_algebra_node_can_bind(node->node2, v, 0));

    case RASQAL_ALGEBRA_OPERATOR_JOIN:
      return rasqal_algebra_node_can_bind(node->node1, v, required) ||
             rasqal_algebra_node_can_bind(node->node2, v, required);

    case RASQAL_ALGEBRA_OPERATOR_UNION:
      if(required)
        return rasqal_algebra_node_can_bind(node->node1, v, 1) &&
               rasqal_algebra_node_can_bind(node->node2, v, 1);
      return rasqal_algebra_node_can_bind(node->node1, v, 0) ||
             rasqal_algebra_node_can_bind(node->node2, v, 0);

    case RASQAL_ALGEBRA_OPERATOR_EXTEND:
      return (!required && node->var == v) ||
             rasqal_algebra_node_can_bind(node->node1, v, required);

    case RASQAL_ALGEBRA_OPERATOR_GRAPH:
      return rasqal_literal_as_variable(node->graph) == v ||
             rasqal_algebra_node_can_bind(node->node1, v, required);

    case RASQAL_ALGEBRA_OPERATOR_UNKNOWN:
    case RASQAL_ALGEBRA_OPERATOR_FILTER:
    case RASQAL_ALGEBRA_OPERATOR_DIFF:
    case RASQAL_ALGEBRA_OPERATOR_TOLIST:
    case RASQAL_ALGEBRA_OPERATOR_ORDERBY:
    case RASQAL_ALGEBRA_OPERATOR_DISTINCT:
    case RASQAL_ALGEBRA_OPERATOR_REDUCED:
    case RASQAL_ALGEBRA_OPERATOR_SLICE:
    case RASQAL_ALGEBRA_OPERATOR_GROUP:
    case RASQAL_ALGEBRA_OPERATOR_AGGREGATION:
    case RASQAL_ALGEBRA_OPERATOR_HAVING:
    default:
      return rasqal_algebra_node_can_bind(node->node1, v, required);
  }
}


/*
 * rasqal_algebra_next_service:
 * @node: algebra node that the service will be joined to
 * @services: sequence of nodes with variable endpoint services.  Those
 *   already taken out are NULL.
 *
 * INTERNAL - Choose the service to join next
 *
 * Prefer a guaranteed endpoint or one with no remaining dependency.
 * For cycles, try a possible binding before falling back to query order.
 *
 * Return value: index in @services or < 0 if there are none left
 */
static int
rasqal_algebra_next_service(rasqal_algebra_node* node,
                            raptor_sequence* services)
{
  int size = raptor_sequence_size(services);
  int first = -1;
  int independent = -1;
  int possible = -1;
  int i;

  for(i = 0; i < size; i++) {
    rasqal_algebra_node* service;
    rasqal_variable* v;
    int j;

    service = (rasqal_algebra_node*)raptor_sequence_get_at(services, i);
    if(!service)
      continue;

    v = rasqal_algebra_get_service_endpoint(service)->var;
    if(rasqal_algebra_node_can_bind(node, v, 1))
      return i;

    if(first < 0)
      first = i;

    for(j = 0; j < size; j++) {
      rasqal_algebra_node* other;

      other = (rasqal_algebra_node*)raptor_sequence_get_at(services, j);
      if(j != i && rasqal_algebra_node_can_bind(other, v, 0))
        break;
    }
    if(rasqal_algebra_node_can_bind(node, v, 0)) {
      if(j == size)
        return i;
      if(possible < 0)
        possible = i;
    }
    if(j == size && independent < 0)
      independent = i;
  }

  if(independent >= 0)
    return independent;
  return possible < 0 ? first : possible;
}


/*
 * rasqal_algebra_join_services:
 * @query: query object
 * @node: algebra node for the group so far
 * @services: nodes with variable endpoint services, or NULL
 *
 * INTERNAL - Join the held back SERVICE nodes to a group
 *
 * They are joined in query order except that a service that can bind the
 * endpoint of another comes before it.
 *
 * @node becomes owned by the result and @services is left with no nodes.
 *
 * Return value: new node or NULL on failure
 */
static rasqal_algebra_node*
rasqal_algebra_join_services(rasqal_query* query, rasqal_algebra_node* node,
                             raptor_sequence* services)
{
  int i;

  while(node && services &&
        (i = rasqal_algebra_next_service(node, services)) >= 0) {
    rasqal_algebra_node* service;

    /* This leaves a NULL in the sequence */
    service = (rasqal_algebra_node*)raptor_sequence_delete_at(services, i);
    node = rasqal_new_2op_algebra_node(query, RASQAL_ALGEBRA_OPERATOR_JOIN,
                                       node, service);
  }

  return node;
}


static rasqal_algebra_node*
rasqal_algebra_group_graph_pattern_to_algebra(rasqal_query* query,
                                              rasqal_graph_pattern* gp)
{
  /* SERVICE ?var nodes waiting for the patterns that may bind ?var.
   * Joins commute, so these can move after later joined patterns but
   * not after an OPTIONAL, MINUS or BIND. */
  raptor_sequence* services = NULL;
  int idx = 0;
  /* Let FS := the empty set */
  rasqal_expression* fs = NULL;
  /* Let G := the empty pattern, Z, a basic graph pattern which
   * is the empty set. */
  rasqal_algebra_node* gnode = NULL;

  gnode = rasqal_new_empty_algebra_node(query);
  if(!gnode) {
    RASQAL_DEBUG1("rasqal_new_empty_algebra_node() failed\n");
    goto fail;
  }

  for(idx = 0; 1; idx++) {
    rasqal_graph_pattern* egp;
    egp = rasqal_graph_pattern_get_sub_graph_pattern(gp, idx);
    if(!egp)
      break;

    if(egp->op == RASQAL_GRAPH_PATTERN_OPERATOR_FILTER &&
       egp->filter_expression) {
      /* If E is of the form FILTER(expr)
         FS := FS set-union {expr} 
      */
      rasqal_expression* e;

      /* add all gp->conditions_sequence to FS */
      e = rasqal_new_expression_from_expression(egp->filter_expression);
      if(!e) {
        RASQAL_DEBUG1("rasqal_new_expression_from_expression() failed\n");
        goto fail;
      }
      fs = fs ? rasqal_new_2op_expression(query->world, RASQAL_EXPR_AND, fs, e) : e;

      if(egp->op == RASQAL_GRAPH_PATTERN_OPERATOR_FILTER)
        continue;
    }

    if(egp->op == RASQAL_GRAPH_PATTERN_OPERATOR_OPTIONAL ||
       egp->op == RASQAL_GRAPH_PATTERN_OPERATOR_MINUS ||
       egp->op == RASQAL_GRAPH_PATTERN_OPERATOR_BIND) {
      gnode = rasqal_algebra_join_services(query, gnode, services);
      if(!gnode)
        goto fail;
    }

    if(egp->op == RASQAL_GRAPH_PATTERN_OPERATOR_OPTIONAL) {
      /*  If E is of the form OPTIONAL{P} */
      int sgp_idx = 0;
      int sgp_size = raptor_sequence_size(egp->graph_patterns);

      /* walk through all optionals */
      for(sgp_idx = 0; sgp_idx < sgp_size; sgp_idx++) {
        rasqal_graph_pattern* sgp;
        rasqal_algebra_node* anode;

        sgp = rasqal_graph_pattern_get_sub_graph_pattern(egp, sgp_idx);

        /* Let A := Transform(P) */
        anode = rasqal_algebra_graph_pattern_to_algebra(query, sgp);
        if(!anode) {
          RASQAL_DEBUG1("rasqal_algebra_graph_pattern_to_algebra() failed\n");
          goto fail;
        }
        
        if(anode->op == RASQAL_ALGEBRA_OPERATOR_FILTER) {
          rasqal_expression* f_expr = anode->expr;
          rasqal_algebra_node *a2node = anode->node1;
          /* If A is of the form Filter(F, A2)
             G := LeftJoin(G, A2, F)
          */
          gnode = rasqal_new_leftjoin_algebra_node(query, gnode, a2node,
                                                   f_expr);
          anode->expr = NULL;
          anode->node1 = NULL;
          rasqal_free_algebra_node(anode);
          if(!gnode) {
            RASQAL_DEBUG1("rasqal_new_leftjoin_algebra_node() failed\n");
            goto fail;
          }
        } else  {
          rasqal_expression *true_expr = NULL;

          true_expr = rasqal_algebra_new_boolean_constant_expr(query, 1);
          if(!true_expr) {
            rasqal_free_algebra_node(anode);
            goto fail;
          }
          
          /* G := LeftJoin(G, A, true) */
          gnode = rasqal_new_leftjoin_algebra_node(query, gnode, anode,
                                                   true_expr);
          if(!gnode) {
            RASQAL_DEBUG1("rasqal_new_leftjoin_algebra_node() failed\n");
            goto fail;
          }

          true_expr = NULL; /* now owned by gnode */
        }
      } /* end for all optional */
    } else if(egp->op == RASQAL_GRAPH_PATTERN_OPERATOR_MINUS) {
      /* If E is of the form MINUS{P} */
      rasqal_algebra_node* rhs_node;

      /* Let A := Transform(P) - convert the MINUS RHS */
      rhs_node = rasqal_algebra_graph_pattern_to_algebra(query, egp);
      if(!rhs_node) {
        RASQAL_DEBUG1("rasqal_algebra_graph_pattern_to_algebra() failed for MINUS RHS\n");
        goto fail;
      }

      /* G := Diff(G, A) - MINUS is set difference */
      gnode = rasqal_new_2op_algebra_node(query, RASQAL_ALGEBRA_OPERATOR_DIFF,
                                          gnode, rhs_node);
      if(!gnode) {
        RASQAL_DEBUG1("rasqal_new_2op_algebra_node() failed for MINUS\n");
        goto fail;
      }
      
      /* PHASE 4: Analyze RHS algebra for correlated NOT EXISTS patterns */
      /* SPARQL 1.2 specification-based variable dependency analysis */
      if(rasqal_algebra_rhs_needs_lhs_context(gnode->node1, rhs_node)) {
        gnode->flags |= RASQAL_ALGEBRA_DIFF_NEEDS_CORRELATION;
        RASQAL_DEBUG1("DIFF algebra marked as needing correlation\n");
      }
    } else if(egp->op == RASQAL_GRAPH_PATTERN_OPERATOR_BIND) {
      /* SPARQL 1.2 BIND processing: G := Extend(G, var, expr) */
      rasqal_expression* expr;

      expr = rasqal_new_expression_from_expression(egp->filter_expression);
      if(!expr) {
        RASQAL_DEBUG1("rasqal_new_expression_from_expression() failed for BIND\n");
        goto fail;
      }

      /* G := Extend(G, var, expr) */
      gnode = rasqal_new_extend_algebra_node(query, gnode, egp->var, expr);
      if(!gnode) {
        RASQAL_DEBUG1("rasqal_new_extend_algebra_node() failed\n");
        rasqal_free_expression(expr);
        goto fail;
      }

      /* BIND UNION FIX: Copy execution_scope from graph pattern to algebra node
       * so that the EXTEND rowsource can register variables in the correct scope */
      gnode->execution_scope = egp->execution_scope;
    } else {
      /* If E is any other form:*/
      rasqal_algebra_node* anode;

      /* Let A := Transform(E) */
      anode = rasqal_algebra_graph_pattern_to_algebra(query, egp);
      if(!anode) {
        RASQAL_DEBUG1("rasqal_algebra_graph_pattern_to_algebra() failed\n");
        goto fail;
      }

      if(rasqal_algebra_get_service_endpoint(anode)) {
        if(!services)
          services = raptor_new_sequence(rasqal_algebra_node_free_handler,
                                         NULL);
        if(!services) {
          rasqal_free_algebra_node(anode);
          goto fail;
        }
        if(raptor_sequence_push(services, anode))
          goto fail;
        continue;
      }

      /* G := Join(G, A) */
      gnode = rasqal_new_2op_algebra_node(query, RASQAL_ALGEBRA_OPERATOR_JOIN,
                                          gnode, anode);
      if(!gnode) {
        RASQAL_DEBUG1("rasqal_new_2op_algebra_node() failed\n");
        goto fail;
      }
    }

  }

  gnode = rasqal_algebra_join_services(query, gnode, services);
  if(!gnode)
    goto fail;

  /*
    If FS is not empty:
    Let X := Conjunction of expressions in FS
    G := Filter(X, G)
    
    The result is G.
  */
  if(fs) {
    gnode = rasqal_new_filter_algebra_node(query, fs, gnode, gp->execution_scope);
    fs = NULL; /* now owned by gnode */
    if(!gnode) {
      RASQAL_DEBUG1("rasqal_new_filter_algebra_node() failed\n");
      goto fail;
    }
  }

  if(gnode) {
    if(services)
      raptor_free_sequence(services);
    return gnode;
  }

  fail:

  if(services)
    raptor_free_sequence(services);
  if(gnode)
    rasqal_free_algebra_node(gnode);
  if(fs)
    rasqal_free_expression(fs);
  return NULL;
}


static rasqal_algebra_node*
rasqal_algebra_graph_graph_pattern_to_algebra(rasqal_query* query,
                                              rasqal_graph_pattern* gp)
{
  rasqal_literal *graph = NULL;
  rasqal_graph_pattern* sgp;
  rasqal_algebra_node* gnode;
    
  if(gp->origin)
    graph = rasqal_new_literal_from_literal(gp->origin);

  sgp = rasqal_graph_pattern_get_sub_graph_pattern(gp, 0);
  if(!sgp)
    goto fail;
  
  gnode = rasqal_algebra_graph_pattern_to_algebra(query, sgp);
  if(!gnode) {
    RASQAL_DEBUG1("rasqal_algebra_graph_graph_pattern_to_algebra() failed\n");
    goto fail;
  }
    
  return rasqal_new_graph_algebra_node(query, gnode, graph);
  
  fail:
  if(graph)
    rasqal_free_literal(graph);

  return NULL;
}


static rasqal_algebra_node*
rasqal_algebra_bind_graph_pattern_to_algebra(rasqal_query* query,
                                             rasqal_graph_pattern* gp)
{
  rasqal_expression *expr;
  rasqal_algebra_node *empty_node;
  rasqal_algebra_node *extend_node;

  expr = rasqal_new_expression_from_expression(gp->filter_expression);
  if(!expr)
    return NULL;

  /* Create empty algebra node as input to Extend per SPARQL 1.2 semantics */
  empty_node = rasqal_new_empty_algebra_node(query);
  if(!empty_node) {
    rasqal_free_expression(expr);
    return NULL;
  }

  /* Create Extend node: Extend(Empty, var, expr) */
  extend_node = rasqal_new_extend_algebra_node(query, empty_node, gp->var, expr);
  if(!extend_node) {
    rasqal_free_expression(expr);
    rasqal_free_algebra_node(empty_node);
    return NULL;
  }

  /* BIND UNION FIX: Copy execution_scope from graph pattern to algebra node
   * so that the EXTEND rowsource can register variables in the correct scope */
  extend_node->execution_scope = gp->execution_scope;

  return extend_node;
}


static rasqal_algebra_node*
rasqal_algebra_select_graph_pattern_to_algebra(rasqal_query* query,
                                               rasqal_graph_pattern* gp)
{
  rasqal_projection* projection;
  rasqal_solution_modifier* modifier;
  rasqal_graph_pattern* where_gp;
  rasqal_algebra_node* where_node;
  rasqal_algebra_node* node;
  rasqal_algebra_aggregate* ae;
  
  where_gp = rasqal_graph_pattern_get_sub_graph_pattern(gp, 0);
  projection = gp->projection;
  modifier = gp->modifier;

  where_node = rasqal_algebra_graph_pattern_to_algebra(query, where_gp);
  if(!where_node)
    goto fail;

  node = rasqal_algebra_query_add_group_by(query, where_node, modifier);
  where_node = NULL; /* now owned by node */
  if(!node)
    goto fail;

  ae = rasqal_algebra_query_prepare_aggregates(query, node, projection,
                                               modifier);
  if(!ae)
    goto fail;

  if(ae) {
    node = rasqal_algebra_query_add_aggregation(query, ae, node);
    ae = NULL;
    if(!node)
      goto fail;
  }

  node = rasqal_algebra_query_add_having(query, node, modifier);
  if(!node)
    goto fail;

  node = rasqal_algebra_query_add_values(query, node, gp->bindings);
  if(!node)
    goto fail;

  /* Expand SELECT * for subqueries before adding projection */
  if(projection && projection->wildcard) {
    int var_count = rasqal_variables_table_get_named_variables_count(query->vars_table);
    int j;
    for(j = 0; j < var_count; j++) {
      rasqal_variable* v = rasqal_variables_table_get(query->vars_table, j);
      /* rasqal_projection_add_variable() increments usage internally */
      rasqal_projection_add_variable(projection, v);
    }
    /* Clear the wildcard flag since we've expanded it */
    projection->wildcard = 0;
  }

  node = rasqal_algebra_query_add_projection(query, node, projection);
  if(!node)
    goto fail;

  node = rasqal_algebra_query_add_orderby(query, node, projection, modifier);
  if(!node)
    goto fail;

  node = rasqal_algebra_query_add_distinct(query, node, projection);
  if(!node)
    goto fail;

  node = rasqal_algebra_query_add_slice(query, node, modifier);
  if(!node)
    goto fail;

  node->is_subquery_result = 1;
  return node;

  fail:
  return NULL;
}


static void
rasqal_algebra_warn_service_file_uri(rasqal_query* query,
                                     rasqal_graph_pattern* gp,
                                     raptor_uri* file_uri)
{
  int is_variable = (gp->origin->type == RASQAL_LITERAL_VARIABLE);
  const char* name;

  if(is_variable)
    name = (const char*)gp->origin->value.variable->name;
  else
    name = (const char*)raptor_uri_as_string(rasqal_literal_as_uri(gp->origin));

  rasqal_log_warning_simple(query->world,
                            RASQAL_WARNING_LEVEL_SERVICE_FILE_URI,
                            &query->locator,
                            "SERVICE %s%s%s query contains local file IRI <%s>; add a BASE to the query or use absolute IRIs",
                            is_variable ? "?" : "<", name,
                            is_variable ? "" : ">",
                            raptor_uri_as_string(file_uri));
  gp->file_uri_reported = 1;
}


/*
 * rasqal_algebra_service_get_uri:
 * @query: query object
 * @origin: SERVICE endpoint literal
 *
 * INTERNAL - Get an endpoint that is known before the query is executed
 *
 * A variable has one only if it was set by rasqal_query_set_variable2().
 * The value field of the variable is not used since it can be left over
 * from the last solution of an earlier execution of the query.
 *
 * Return value: shared URI or NULL if the endpoint is not yet known
 */
static raptor_uri*
rasqal_algebra_service_get_uri(rasqal_query* query, rasqal_literal* origin)
{
  rasqal_variable* v = rasqal_literal_as_variable(origin);

  if(!v)
    return rasqal_literal_as_uri(origin);

  if(query->initial_bindings)
    v = rasqal_variables_table_get_by_name(query->initial_bindings,
                                           v->type, v->name);
  else
    v = NULL;

  return (v && v->value) ? rasqal_literal_as_uri(v->value) : NULL;
}


/*
 * rasqal_algebra_service_get_variables:
 * @query: query object
 * @gp: graph pattern inside a SERVICE
 *
 * INTERNAL - Get the named variables that a service can return for a pattern
 *
 * Return value: new sequence of #rasqal_variable or NULL on failure
 */
static raptor_sequence*
rasqal_algebra_service_get_variables(rasqal_query* query,
                                     rasqal_graph_pattern* gp)
{
  raptor_sequence* seq;
  int count;
  int i;

  seq = raptor_new_sequence(rasqal_variable_free_handler,
                            rasqal_variable_print_handler);
  if(!seq)
    return NULL;

  count = rasqal_variables_table_get_named_variables_count(query->vars_table);
  for(i = 0; i < count; i++) {
    rasqal_variable* v = rasqal_variables_table_get(query->vars_table, i);

    if(!rasqal_graph_pattern_variable_bound_below(gp, v))
      continue;

    if(raptor_sequence_push(seq, rasqal_new_variable_from_variable(v))) {
      raptor_free_sequence(seq);
      return NULL;
    }
  }

  return seq;
}


static rasqal_algebra_node*
rasqal_algebra_service_graph_pattern_to_algebra(rasqal_query* query,
                                                rasqal_graph_pattern* gp)
{
  rasqal_algebra_node* node = NULL;
  raptor_uri* service_uri = NULL;
  raptor_uri* file_uri = NULL;
  raptor_sequence* data_graphs = NULL;
  rasqal_graph_pattern* inner_gp;
  char* string = NULL;
  raptor_iostream *iostr = NULL;

  service_uri = rasqal_algebra_service_get_uri(query, gp->origin);
  if(!service_uri && !rasqal_literal_as_variable(gp->origin))
    goto fail;

  inner_gp = rasqal_graph_pattern_get_sub_graph_pattern(gp, 0);
  if(!inner_gp)
    goto fail;

  iostr = raptor_new_iostream_to_string(query->world->raptor_world_ptr,
                                        (void**)&string, NULL,
                                        rasqal_alloc_memory);
  if(!iostr)
    goto fail;

  /* A query is converted on each execution and the body of an EXISTS for
   * each row, so report a local file URI only the first time.
   */
  rasqal_query_write_sparql_20060406_graph_pattern(inner_gp, iostr,
                                                   gp->file_uri_reported ?
                                                   NULL : &file_uri);
  raptor_free_iostream(iostr); iostr = NULL;

  if(file_uri) {
    rasqal_algebra_warn_service_file_uri(query, gp, file_uri);
    raptor_free_uri(file_uri);
  }

  RASQAL_DEBUG2("Formatted query string is '%s'", string);


  if(!service_uri)
    return rasqal_new_service_endpoint_algebra_node(query,
             rasqal_literal_as_variable(gp->origin),
             rasqal_algebra_service_get_variables(query, inner_gp),
             (const unsigned char*)string, gp);

  node = rasqal_new_service_algebra_node(query,
                                         raptor_uri_copy(service_uri),
                                         (const unsigned char*)string,
                                         data_graphs, gp->silent);
  string = NULL;
  if(!node) {
    RASQAL_DEBUG1("rasqal_new_service_algebra_node() failed\n");
    goto fail;
  }
  node->service_gp = gp;

  return node;

  fail:
  if(string)
    RASQAL_FREE(char*, string);

  return node;
}


/*
 * Correlation detection: Check if RHS algebra tree contains NOT EXISTS expressions
 * that reference variables from the LHS algebra, requiring correlated evaluation
 */
static int
rasqal_algebra_rhs_needs_lhs_context(rasqal_algebra_node* lhs_node, rasqal_algebra_node* rhs_node)
{
  if(!lhs_node || !rhs_node)
    return 0;
    
  /* 
   * SPARQL 1.1/1.2 Correlation Analysis using scope-based variable dependency:
   * 
   * Per SPARQL specification, correlation is needed when:
   * 1. RHS contains NOT EXISTS expressions referencing LHS variables (Phase 1)
   * 2. RHS contains patterns (including OPTIONAL) that reference variables 
   *    provided by LHS but not defined within RHS scope (Phase 2)
   * 
   * This implements comprehensive variable dependency analysis according to 
   * SPARQL semantics using query scope analysis.
   */
  
  /* Phase 1: Check for NOT EXISTS patterns (existing logic) */
  if(rasqal_algebra_has_correlated_not_exists(rhs_node))
    return 1;
    
  /* Phase 2: Check for scope-based variable correlation using execution scopes */
  if(lhs_node->execution_scope && rhs_node->execution_scope) {
    /* Use scope-based correlation analysis for comprehensive variable dependency detection */
    rasqal_variable_correlation_map* correlation_map = 
      rasqal_algebra_analyze_direct_minus_correlation(lhs_node, rhs_node);
    
    if(correlation_map) {
      int needs_correlation = correlation_map->requires_lhs_context;
      rasqal_free_variable_correlation_map(correlation_map);
      return needs_correlation;
    }
  }
  
  /* Fallback to original logic */
  return rasqal_algebra_has_correlated_not_exists(rhs_node);
}

/*
 * Check if RHS algebra contains correlated NOT EXISTS patterns
 * 
 * Per SPARQL 1.2 specification:
 * - Section 8.1.1: "NOT EXISTS filter expression tests whether a graph pattern 
 *   does not match the dataset, given the values of variables in the group graph 
 *   pattern in which the filter occurs"
 * - Variable scoping: "variables from the group are in scope... the FILTER inside 
 *   the NOT EXISTS has access to the value of [outer variables]"
 * - Definition: substitute(pattern, μ) replaces variables with outer bindings
 *
 * Correlation is required when NOT EXISTS patterns reference variables that must
 * be substituted from the outer solution mapping (LHS context).
 */
static int
rasqal_algebra_has_correlated_not_exists(rasqal_algebra_node* node)
{
  raptor_sequence* not_exists_vars = NULL;
  raptor_sequence* rhs_bound_vars = NULL;
  int needs_correlation = 0;
  
  if(!node)
    return 0;
    
  /* Create sequences to collect variables */
  not_exists_vars = raptor_new_sequence(rasqal_variable_free_handler, NULL);
  rhs_bound_vars = raptor_new_sequence(rasqal_variable_free_handler, NULL);
  
  if(!not_exists_vars || !rhs_bound_vars) {
    if(not_exists_vars) raptor_free_sequence(not_exists_vars);
    if(rhs_bound_vars) raptor_free_sequence(rhs_bound_vars);
    return 0;
  }
  
  /* Extract variables from NOT EXISTS patterns in the RHS algebra tree */
  rasqal_algebra_extract_not_exists_variables(node, not_exists_vars);
  
  /* Extract variables bound by RHS algebra tree (excluding NOT EXISTS patterns) */
  rasqal_algebra_extract_bound_variables(node, rhs_bound_vars);
  
  

  /* Check for correlation with binding flow analysis:
   * Consider both variable names and binding dependencies */
  needs_correlation = rasqal_algebra_check_variable_dependency(not_exists_vars, rhs_bound_vars);
  
  raptor_free_sequence(not_exists_vars);
  raptor_free_sequence(rhs_bound_vars);
  
  return needs_correlation;
}


/*
 * Extract variables used in NOT EXISTS patterns within algebra tree
 * 
 * Per SPARQL 1.2 specification Section 8.1.1: NOT EXISTS patterns contain
 * variables that may need substitution from outer solution mapping.
 */
static void
rasqal_algebra_extract_not_exists_variables(rasqal_algebra_node* node, raptor_sequence* vars)
{
  if(!node || !vars)
    return;
  
  /* Check FILTER nodes for NOT EXISTS expressions */
  if(node->op == RASQAL_ALGEBRA_OPERATOR_FILTER && node->expr) {
    rasqal_expression_visit(node->expr, rasqal_algebra_extract_not_exists_visitor, vars);
  }
  
  /* Recursively check child nodes */
  if(node->node1) {
    rasqal_algebra_extract_not_exists_variables(node->node1, vars);
  }
  if(node->node2) {
    rasqal_algebra_extract_not_exists_variables(node->node2, vars);
  }
}

/*
 * Visitor function for extracting NOT EXISTS variables - used with rasqal_expression_visit
 */
static int
rasqal_algebra_extract_not_exists_visitor(void *user_data, rasqal_expression *expr)
{
  raptor_sequence* vars = (raptor_sequence*)user_data;
  
  if(!expr || !vars)
    return 0;
  
  if(expr->op == RASQAL_EXPR_NOT_EXISTS) {
    rasqal_graph_pattern* gp;
    
    if(expr->arg1) {
      gp = (rasqal_graph_pattern*)expr->arg1;
      rasqal_algebra_extract_variables_from_graph_pattern(gp, vars);
    } else if(expr->args && raptor_sequence_size(expr->args) > 0) {
      gp = (rasqal_graph_pattern*)raptor_sequence_get_at(expr->args, 0);
      rasqal_algebra_extract_variables_from_graph_pattern(gp, vars);
    }
    return 0; /* Continue visiting other expressions */
  }
  
  return 0; /* Continue visiting */
}

/*
 * Extract variables bound by RHS algebra tree (excluding NOT EXISTS patterns)
 * 
 * Per SPARQL specification: Variables bound by BGP and other algebra operations
 * are available for local use and don't require outer scope substitution.
 */
void
rasqal_algebra_extract_bound_variables(rasqal_algebra_node* node, raptor_sequence* vars)
{
  if(!node || !vars)
    return;
  
  /* Extract variables from BGP (Basic Graph Pattern) nodes */
  if(node->op == RASQAL_ALGEBRA_OPERATOR_BGP && node->triples) {
    int i;
    for(i = 0; i < raptor_sequence_size(node->triples); i++) {
      rasqal_triple* triple = (rasqal_triple*)raptor_sequence_get_at(node->triples, i);
      if(triple) {
        rasqal_algebra_add_triple_variables(triple, vars);
      }
    }
  }
  
  /* Recursively check child nodes
   * For FILTER nodes with NOT EXISTS, we still process children
   * (they contain the BGP that binds variables) but skip the filter expression */
  if(node->node1) {
    rasqal_algebra_extract_bound_variables(node->node1, vars);
  }
  if(node->node2) {
    rasqal_algebra_extract_bound_variables(node->node2, vars);
  }
}

/*
 * Check variable dependency according to SPARQL 1.2 substitute operation
 *
 * Per SPARQL 1.2: substitute(pattern, μ) replaces variables in NOT EXISTS
 * patterns with their bound values from the outer solution mapping.
 * Correlation is needed when NOT EXISTS variables require outer context.
 *
 * This function analyzes whether NOT EXISTS patterns can be evaluated using
 * simple RHS caching or require correlated evaluation with outer context.
 *
 * SPARQL 1.2 Specification Note: The substitute operation is applied to ensure
 * that variables in NOT EXISTS patterns have the correct values from the
 * current solution mapping, even if those variables are technically "bound"
 * by the RHS BGP patterns.
 */
static int
rasqal_algebra_check_variable_dependency(raptor_sequence* not_exists_vars, raptor_sequence* rhs_bound_vars)
{
  /* SPARQL 1.2 Specification Compliance Analysis for MINUS Correlation Detection
   *
   * SPARQL 1.2 Section 8.1.1: "NOT EXISTS filter expression tests whether a graph 
   * pattern does not match the dataset, given the values of variables in the group 
   * graph pattern in which the filter occurs."
   *
   * SPARQL 1.2 Variable Scoping: "variables from the group are in scope... the 
   * FILTER inside the NOT EXISTS has access to the value of [outer variables]"
   *
   * SPARQL 1.2 Definition: Substitute
   * substitute(pattern, μ) = the pattern formed by replacing every occurrence of 
   * a variable v in pattern by μ(v) for each v in dom(μ)
   *
   * SPARQL 1.2 Definition: Evaluation of Exists
   * The value exists(P), given D(G) is true if and only if 
   * eval(D(G), substitute(P, μ)) is a non-empty sequence
   *
   * SPARQL 1.2 Definition: Minus (Section 18.4.1)
   * Minus(Ω1, Ω2) = { μ | μ in Ω1 . ∀ μ' in Ω2, either μ and μ' are not 
   * compatible or dom(μ) and dom(μ') are disjoint }
   *
   * CRITICAL INSIGHT: The substitute(pattern, μ) operation MUST be applied whenever 
   * NOT EXISTS patterns exist within MINUS RHS patterns. This is mandated by SPARQL 1.2 
   * semantics for proper variable scoping, not a performance optimization.
   *
   * Implementation: When NOT EXISTS appears in MINUS RHS, correlation is required 
   * to provide the LHS solution mapping μ to the substitute operation during 
   * NOT EXISTS evaluation.
   */
  
  if(!not_exists_vars || raptor_sequence_size(not_exists_vars) == 0)
    return 0;  /* No NOT EXISTS patterns - no substitute operation needed */

  /* SPARQL 1.2 Mandatory Correlation: 
   * ANY NOT EXISTS pattern in MINUS RHS requires correlated evaluation to correctly
   * implement substitute(pattern, μ) with LHS solution mapping per specification.
   * This ensures proper variable scoping as required by SPARQL 1.2 Section 8.1.1.
   */
  return 1;  /* NOT EXISTS found - correlation mandated by SPARQL 1.2 specification */
}

/*
 * Extract variables from graph patterns (used for NOT EXISTS analysis)
 */
static void
rasqal_algebra_extract_variables_from_graph_pattern(rasqal_graph_pattern* gp, raptor_sequence* vars)
{
  int i;
  
  if(!gp || !vars)
    return;
    
  /* Extract variables from triples in the graph pattern */
  if(gp->triples) {
    for(i = 0; i < raptor_sequence_size(gp->triples); i++) {
      rasqal_triple* triple = (rasqal_triple*)raptor_sequence_get_at(gp->triples, i);
      if(triple) {
        rasqal_algebra_add_triple_variables(triple, vars);
      }
    }
  }
  
  /* Recursively extract from sub-patterns */
  if(gp->graph_patterns) {
    for(i = 0; i < raptor_sequence_size(gp->graph_patterns); i++) {
      rasqal_graph_pattern* sub_gp = (rasqal_graph_pattern*)raptor_sequence_get_at(gp->graph_patterns, i);
      if(sub_gp) {
        rasqal_algebra_extract_variables_from_graph_pattern(sub_gp, vars);
      }
    }
  }
}

/*
 * Add variables from a triple to the variable sequence (avoiding duplicates)
 */
static void
rasqal_algebra_add_triple_variables(rasqal_triple* triple, raptor_sequence* vars)
{
  if(!triple || !vars)
    return;
    
  /* Check subject */
  if(triple->subject && triple->subject->type == RASQAL_LITERAL_VARIABLE) {
    rasqal_algebra_add_variable_if_new(triple->subject->value.variable, vars);
  }
  
  /* Check predicate */
  if(triple->predicate && triple->predicate->type == RASQAL_LITERAL_VARIABLE) {
    rasqal_algebra_add_variable_if_new(triple->predicate->value.variable, vars);
  }
  
  /* Check object */
  if(triple->object && triple->object->type == RASQAL_LITERAL_VARIABLE) {
    rasqal_algebra_add_variable_if_new(triple->object->value.variable, vars);
  }
}

/*
 * Add variable to sequence if not already present
 */
static void
rasqal_algebra_add_variable_if_new(rasqal_variable* var, raptor_sequence* vars)
{
  int i;
  
  if(!var || !vars)
    return;
    
  /* Check if variable already in sequence */
  for(i = 0; i < raptor_sequence_size(vars); i++) {
    rasqal_variable* existing_var = (rasqal_variable*)raptor_sequence_get_at(vars, i);
    if(existing_var && var->name && existing_var->name &&
       !strcmp(RASQAL_GOOD_CAST(const char*, var->name), 
               RASQAL_GOOD_CAST(const char*, existing_var->name))) {
      return;  /* Already present */
    }
  }
  
  /* Add new variable */
  raptor_sequence_push(vars, rasqal_new_variable_from_variable(var));
}

rasqal_algebra_node*
rasqal_algebra_graph_pattern_to_algebra(rasqal_query* query,
                                        rasqal_graph_pattern* gp)
{
  rasqal_algebra_node* node = NULL;
  
  switch(gp->op) {
    case RASQAL_GRAPH_PATTERN_OPERATOR_BASIC:
      node = rasqal_algebra_basic_graph_pattern_to_algebra(query, gp);
      break;

    case RASQAL_GRAPH_PATTERN_OPERATOR_UNION:
      node = rasqal_algebra_union_graph_pattern_to_algebra(query, gp);
      break;
      
    case RASQAL_GRAPH_PATTERN_OPERATOR_OPTIONAL:
    case RASQAL_GRAPH_PATTERN_OPERATOR_GROUP:
      node = rasqal_algebra_group_graph_pattern_to_algebra(query, gp);
      break;
      
    case RASQAL_GRAPH_PATTERN_OPERATOR_GRAPH:
      node = rasqal_algebra_graph_graph_pattern_to_algebra(query, gp);
      break;

    case RASQAL_GRAPH_PATTERN_OPERATOR_BIND:
      node = rasqal_algebra_bind_graph_pattern_to_algebra(query, gp);
      break;

    case RASQAL_GRAPH_PATTERN_OPERATOR_SELECT:
      node = rasqal_algebra_select_graph_pattern_to_algebra(query, gp);
      break;

    case RASQAL_GRAPH_PATTERN_OPERATOR_FILTER:
      node = rasqal_algebra_filter_graph_pattern_to_algebra(query, gp);
      break;

    case RASQAL_GRAPH_PATTERN_OPERATOR_VALUES:
      node = rasqal_algebra_values_graph_pattern_to_algebra(query, gp);
      break;

    case RASQAL_GRAPH_PATTERN_OPERATOR_SERVICE:
      node = rasqal_algebra_service_graph_pattern_to_algebra(query, gp);
      break;

    case RASQAL_GRAPH_PATTERN_OPERATOR_EXISTS:
      /* EXISTS patterns are handled as expressions, not standalone
       * algebra nodes */
      RASQAL_DEBUG1("EXISTS graph pattern should be wrapped in expression\n");
      break;

    case RASQAL_GRAPH_PATTERN_OPERATOR_NOT_EXISTS:
      /* NOT EXISTS patterns are handled as expressions, not
       * standalone algebra nodes */
      RASQAL_DEBUG1("NOT EXISTS graph pattern should be wrapped in expression\n");
      break;

    case RASQAL_GRAPH_PATTERN_OPERATOR_MINUS:
      node = rasqal_algebra_minus_graph_pattern_to_algebra(query, gp);
      break;

    case RASQAL_GRAPH_PATTERN_OPERATOR_UNKNOWN:
    default:
      RASQAL_DEBUG3("Unsupported graph pattern operator %s (%u)\n",
                    rasqal_graph_pattern_operator_as_string(gp->op),
                    gp->op);
      break;
  }

#ifdef RASQAL_DEBUG
  if(rasqal_get_debug_level() >= 2) {
    if(gp) {
      RASQAL_DEBUG1("Input gp:\n");
      rasqal_graph_pattern_print(gp, stderr);
      fputc('\n', stderr);
    }

    if(node) {
      RASQAL_DEBUG1("Resulting node:\n");
      rasqal_algebra_node_print(node, stderr);
      fputc('\n', stderr);
    }
  }
#endif

  return node;
}


/*
 * rasqal_algebra_node_is_empty:
 * @node: #rasqal_algebra_node node
 *
 * INTERNAL - Check if a an algebra node is empty
 * 
 * Return value: non-0 if empty
 **/
int
rasqal_algebra_node_is_empty(rasqal_algebra_node* node)
{
  return (node->op == RASQAL_ALGEBRA_OPERATOR_BGP && !node->triples);
}


static int
rasqal_algebra_remove_znodes(rasqal_query* query, rasqal_algebra_node* node,
                             void* data)
{
  int* modified = (int*)data;
  int is_z1;
  int is_z2;
  rasqal_algebra_node *anode;

  if(!node)
    return 1;

  /* Look for join operations with no variable join conditions and see if they
   * can be merged, when one of node1 or node2 is an empty graph pattern.
   */
  if(node->op != RASQAL_ALGEBRA_OPERATOR_JOIN &&
     node->op != RASQAL_ALGEBRA_OPERATOR_LEFTJOIN)
    return 0;

  /* Evaluate if the join condition expression is constant TRUE */
  if(node->expr) {
    rasqal_literal* result;
    int bresult;
    int error = 0;
    
    if(!rasqal_expression_is_constant(node->expr))
       return 0;

    result = rasqal_expression_evaluate2(node->expr, query->eval_context,
                                         &error);
    if(error)
      return 0;
    
    bresult = rasqal_literal_as_boolean(result, &error);
    rasqal_free_literal(result);
    if(error)
      return 0;
    
    if(!bresult) {
      /* join condition is always FALSE - can never merge - this join
       * is useless and should be replaced with an empty graph
       * pattern - FIXME  */
      return 0;
    }
    
    /* conclusion: join condition is always TRUE - so can merge nodes */
    rasqal_free_expression(node->expr);
    node->expr = NULL;
  }
  

  if(!node->node1 || !node->node2)
    return 0;

  /* Look for empty graph patterns */
  is_z1 = rasqal_algebra_node_is_empty(node->node1);
  is_z2 = rasqal_algebra_node_is_empty(node->node2);
  
#ifdef RASQAL_DEBUG
  if(rasqal_get_debug_level() >= 2) {
    RASQAL_DEBUG1("Checking node\n");
    rasqal_algebra_node_print(node, stderr);
    fprintf(stderr, "\nNode 1 (%s): %s\n",
            is_z1 ? "empty" : "not empty",
            rasqal_algebra_node_operator_as_counted_string(node->node1->op, NULL));
    fprintf(stderr, "Node 2 (%s): %s\n",
            is_z2 ? "empty" : "not empty",
            rasqal_algebra_node_operator_as_counted_string(node->node2->op, NULL));
  }
#endif
  /* LeftJoin(Z, A) still yields the empty mapping when A has no match. */
  if(is_z1 && !is_z2 && node->op == RASQAL_ALGEBRA_OPERATOR_JOIN) {
    /* Replace join(Z, A) by A */
    
    anode = node->node2;
    /* an empty node has no extra things to free */
    RASQAL_FREE(rasqal_algebra_node, node->node1);
    memcpy(node, anode, sizeof(rasqal_algebra_node));
    /* free the node struct memory - contained pointers now owned by node */
    RASQAL_FREE(rasqal_algebra_node, anode);
    *modified = 1;
  } else if(!is_z1 && is_z2) {
    /* Replace join(A, Z) by A */
    
    anode = node->node1;
    /* ditto */
    RASQAL_FREE(rasqal_algebra_node, node->node2);
    memcpy(node, anode, sizeof(rasqal_algebra_node));
    RASQAL_FREE(rasqal_algebra_node, anode);
    *modified = 1;
  }

  return 0;
}


/* Collect bound variables in variables table order for CONSTRUCT.
 * GROUP BY aliases are bound outside the graph pattern. */
static raptor_sequence*
rasqal_algebra_get_bound_variables(rasqal_query* query)
{
  raptor_sequence* seq; /* sequence of rasqal_variable* */
  int i;
  int size;
  
  seq = raptor_new_sequence(rasqal_variable_free_handler,
                            rasqal_variable_print_handler);
  if(!seq)
    return NULL;

  size = rasqal_variables_table_get_total_variables_count(query->vars_table);

  rasqal_query_begin_bound_variables_index(query);
  for(i = 0; i < size; i++) {
    rasqal_variable* v;

    v = rasqal_variables_table_get(query->vars_table, i);
    if(!v || (!rasqal_query_variable_is_bound(query, v) &&
              !rasqal_solution_modifier_binds_group_alias(query->modifier, v)))
      continue;

    if(raptor_sequence_push(seq, rasqal_new_variable_from_variable(v))) {
      raptor_free_sequence(seq);
      seq = NULL;
      break;
    }
  }
  rasqal_query_end_bound_variables_index(query);

  return seq;
}


/**
 * rasqal_agg_expr_var_compare:
 * @user_data: unused map comparison context
 * @a: first #rasqal_expression key
 * @b: second #rasqal_expression key
 *
 * INTERNAL - Compare two aggregate expressions for the #rasqal_map.
 *
 * During planning, different variables may both be unbound.  Compare
 * variables by type and name throughout the expression tree and compare
 * constants as RDF terms.  Expression flags distinguish COUNT(?x) from
 * COUNT(DISTINCT ?x) even though their arguments are identical.
 *
 * Return value: negative, zero or positive according to the key ordering
 */
static int
rasqal_agg_expr_var_compare(void* user_data, const void* a, const void* b)
{
  (void)user_data;
  return rasqal_expression_compare((rasqal_expression*)a, (rasqal_expression*)b,
                                   RASQAL_COMPARE_STRUCTURE |
                                   RASQAL_COMPARE_RDF | RASQAL_COMPARE_URI,
                                   NULL);
}


/**
 * rasqal_algebra_extract_aggregate_expression_visit:
 * @user_data: #rasqal_algebra_aggregate for the current SELECT
 * @e: expression node visited in SELECT, HAVING or ORDER BY
 *
 * INTERNAL - Replace an aggregate in place with its result variable.
 *
 * For each aggregate encountered during the recursive walk:
 *   1. If it can be shared, look it up in the expression map.  On a
 *      hit, rewrite @e using a new reference to the existing variable.
 *   2. Otherwise allocate a fresh $$agg$$N variable.  Move the aggregate
 *      out of @e and record it and its result variable at matching
 *      positions in agg_exprs and agg_vars_seq.
 *   3. Index the pair for subsequent lookups only if it can be shared.
 *
 * The visitor examines the rewritten node before descending, so the
 * walk stops at the variable literal and leaves the aggregate arguments
 * for the aggregation rowsource to evaluate.
 *
 * Return value: zero to continue the visit, non-zero on failure
 */
static int
rasqal_algebra_extract_aggregate_expression_visit(void *user_data,
                                                  rasqal_expression *e)
{
  rasqal_algebra_aggregate* ae = (rasqal_algebra_aggregate*)user_data;
  rasqal_variable* v;
  rasqal_expression* aggregate = NULL;
  char var_name[20];
  int share;

  if(!rasqal_expression_is_aggregate(e))
    return 0;

  share = rasqal_expression_is_repeatable(e);
  if(share) {
    v = (rasqal_variable*)rasqal_map_search(ae->agg_vars, e);
    if(v)
      return rasqal_expression_convert_aggregate_to_variable(
        e, rasqal_new_variable_from_variable(v), NULL);
  }

  sprintf(var_name, "$$agg$$%d", ae->counter++);
  v = rasqal_variables_table_add2(ae->query->vars_table,
                                  RASQAL_VARIABLE_TYPE_ANONYMOUS,
                                  RASQAL_GOOD_CAST(const unsigned char*, var_name),
                                  0, NULL);
  if(!v)
    return 1;

  /* The rewritten expression owns v. Transfer the original expression
   * and a second reference to v to the parallel sequences. */
  if(rasqal_expression_convert_aggregate_to_variable(e, v, &aggregate))
    return 1;
  if(raptor_sequence_push(ae->agg_exprs, aggregate))
    return 1;

  if(raptor_sequence_push(ae->agg_vars_seq, rasqal_new_variable_from_variable(v)))
    return 1;

  return share ? rasqal_map_add_kv(ae->agg_vars, aggregate, v) : 0;
}


/**
 * rasqal_algebra_extract_condition_aggregates:
 * @ae: aggregate state shared by the current SELECT and its modifiers
 * @conditions: HAVING or ORDER BY expressions, or NULL
 *
 * INTERNAL - Replace aggregates in each condition with result variables.
 *
 * Return value: zero on success, non-zero on failure
 */
static int
rasqal_algebra_extract_condition_aggregates(rasqal_algebra_aggregate* ae,
                                            raptor_sequence* conditions)
{
  int i;
  rasqal_expression* expr;

  if(!conditions)
    return 0;

  for(i = 0;
      (expr = (rasqal_expression*)raptor_sequence_get_at(conditions, i));
      i++) {
    if(rasqal_expression_visit(expr,
                               rasqal_algebra_extract_aggregate_expression_visit,
                               ae))
      return 1;
  }
  return 0;
}


/**
 * rasqal_algebra_extract_aggregate_expressions:
 * @query: query supplying the variables table
 * @node: algebra node being prepared (unused)
 * @ae: aggregate state to initialise
 * @projection: SELECT projection, or NULL for the other query forms
 * @modifier: solution modifier containing HAVING and ORDER BY conditions
 *
 * INTERNAL - Collect aggregates for one SELECT, HAVING and ORDER BY.
 *
 * Walk all three clauses with the same map.  Aggregates used only for
 * filtering or sorting get internal result variables without adding
 * columns to the projection.
 *
 * Return value: zero on success, non-zero on failure
 */
static int
rasqal_algebra_extract_aggregate_expressions(rasqal_query* query,
                                             rasqal_algebra_node* node,
                                             rasqal_algebra_aggregate* ae,
                                             rasqal_projection* projection,
                                             rasqal_solution_modifier* modifier)
{
  raptor_sequence* seq;
  int i;
  rasqal_variable* v;
  rasqal_expression* expr;
  (void)node; /* unused parameter */
  
  ae->query = query;
  /* The map borrows expression keys and variable values from the two
   * owning sequences, so it needs no key or value destructors. */
  ae->agg_vars = rasqal_new_map(rasqal_agg_expr_var_compare, NULL, NULL,
                                NULL, NULL, NULL, NULL, 0);
  if(!ae->agg_vars)
    return 1;

  /* Sequence to hold list of aggregate expressions */
  seq = raptor_new_sequence(rasqal_expression_free_handler,
                            rasqal_expression_print_handler);
  ae->agg_exprs = seq;

  seq = raptor_new_sequence(rasqal_variable_free_handler,
                            rasqal_variable_print_handler);
  ae->agg_vars_seq = seq;

  if(!ae->agg_exprs || !ae->agg_vars_seq)
    return 1;

  if(projection && (seq = projection->variables)) {
    for(i = 0;
	(v = (rasqal_variable*)raptor_sequence_get_at(seq, i));
	i++) {
      expr = v->expression;

      if(!expr)
	continue;

      if(rasqal_expression_visit(expr,
                                 rasqal_algebra_extract_aggregate_expression_visit,
                                 ae))
        return 1;
    }
  }

  if(modifier)
    return rasqal_algebra_extract_condition_aggregates(ae, modifier->having_conditions) ||
           rasqal_algebra_extract_condition_aggregates(ae, modifier->order_conditions);

  return 0;
}


/**
 * rasqal_algebra_query_to_algebra:
 * @query: #rasqal_query to operate on
 *
 * Turn a graph pattern into query algebra structure
 *
 * Return value: algebra expression or NULL on failure
 */
rasqal_algebra_node*
rasqal_algebra_query_to_algebra(rasqal_query* query)
{
  return rasqal_algebra_pattern_to_algebra(query,
      rasqal_query_get_query_graph_pattern(query));
}


/* Apply the same join simplification to a query or an EXISTS body. */
rasqal_algebra_node*
rasqal_algebra_pattern_to_algebra(rasqal_query* query, rasqal_graph_pattern* gp)
{
  rasqal_algebra_node* node;
  int modified = 0;

  if(!gp)
    return NULL;

  node = rasqal_algebra_graph_pattern_to_algebra(query, gp);
  if(!node)
    return NULL;

  rasqal_algebra_node_visit(query, node, 
                            rasqal_algebra_remove_znodes,
                            &modified);

#ifdef RASQAL_DEBUG
  if(rasqal_get_debug_level() >= 2) {
    RASQAL_DEBUG1("modified after remove zones, algebra node now:\n  ");
    rasqal_algebra_node_print(node, stderr);
    fputs("\n", stderr);
  }
#endif

  return node;
}


/**
 * rasqal_free_algebra_aggregate:
 * @ae: aggregate preparation state, or NULL
 *
 * INTERNAL - Free the lookup map and any sequences still owned by @ae.
 *
 * rasqal_algebra_query_add_aggregation() detaches both sequences before
 * calling this function.  On preparation failure they remain here for
 * cleanup, including any partially collected expression and variable pairs.
 */
void
rasqal_free_algebra_aggregate(rasqal_algebra_aggregate* ae)
{
  if(!ae)
    return;
  
  if(ae->agg_vars)
    rasqal_free_map(ae->agg_vars);
  if(ae->agg_exprs)
    raptor_free_sequence(ae->agg_exprs);
  
  if(ae->agg_vars_seq)
    raptor_free_sequence(ae->agg_vars_seq);
  
  RASQAL_FREE(rasqal_algebra_aggregate, ae);
}

  
/**
 * rasqal_algebra_query_prepare_aggregates:
 * @query: #rasqal_query to read from
 * @node: algebra node to prepare
 * @projection: variable projection to use, or NULL if the query is not a SELECT
 * @modifier: solution modifier to use
 *
 * INTERNAL - prepare query aggregates
 *
 * The extracted aggregates are saved in @projection, or in @modifier if
 * there is no projection.
 *
 * Return value: aggregate expression data or NULL on failure
 */
rasqal_algebra_aggregate*
rasqal_algebra_query_prepare_aggregates(rasqal_query* query,
                                        rasqal_algebra_node* node,
                                        rasqal_projection* projection,
                                        rasqal_solution_modifier* modifier)
{
  rasqal_algebra_aggregate* ae;
  raptor_sequence** exprs_p = NULL;
  raptor_sequence** vars_p = NULL;
  
  ae = RASQAL_CALLOC(rasqal_algebra_aggregate*, 1, sizeof(*ae));
  if(!ae)
    return NULL;

  if(projection) {
    exprs_p = &projection->aggregate_expressions;
    vars_p = &projection->aggregate_variables;
  } else if(modifier) {
    exprs_p = &modifier->aggregate_expressions;
    vars_p = &modifier->aggregate_variables;
  }

  if(exprs_p && *exprs_p)
    goto copy_aggregates;

  if(rasqal_algebra_extract_aggregate_expressions(query, node, ae, projection,
                                                  modifier)) {
    RASQAL_DEBUG1("rasqal_algebra_extract_aggregate_expressions() failed\n");
    rasqal_free_algebra_aggregate(ae);
    rasqal_free_algebra_node(node);
    return NULL;
  }

#ifdef RASQAL_DEBUG
  if(rasqal_get_debug_level() >= 2) {
    if(ae->counter) {
      raptor_sequence* seq = projection ? projection->variables : NULL;

      if(seq) {
        RASQAL_DEBUG1("after aggregate expressions extracted:\n");
        raptor_sequence_print(seq, stderr);
        fputs("\n", stderr);

        RASQAL_DEBUG1("aggregate expressions:\n");
        raptor_sequence_print(ae->agg_exprs, stderr);
        fputs("\n", stderr);
      }
    } else {
      RASQAL_DEBUG1("found no aggregate expressions in SELECT, HAVING or ORDER BY\n");
    }
  }
#endif

  /* There is nowhere for an aggregate to be without either of these */
  if(!ae->counter || !exprs_p)
    return ae;

  /* Save the extracted definitions for subsequent execution plans.
   * Preparation already diagnosed variable use in the original clauses.
   * The new variables are internal and need no user-facing diagnostics. */
  *exprs_p = ae->agg_exprs;
  *vars_p = ae->agg_vars_seq;

  copy_aggregates:
  ae->counter = raptor_sequence_size(*exprs_p);
  ae->agg_exprs = rasqal_expression_copy_expression_sequence(*exprs_p);
  ae->agg_vars_seq = rasqal_variable_copy_variable_sequence(*vars_p);
  if(!ae->agg_exprs || !ae->agg_vars_seq ||
     raptor_sequence_size(ae->agg_exprs) != ae->counter ||
     raptor_sequence_size(ae->agg_vars_seq) != ae->counter) {
    rasqal_free_algebra_aggregate(ae);
    rasqal_free_algebra_node(node);
    return NULL;
  }
  return ae;
}


/**
 * rasqal_algebra_query_add_group_by:
 * @query: #rasqal_query to read from
 * @node: node to apply modifiers to
 * @modifier: solution modifier to use
 *
 * Apply any needed GROUP BY to query algebra structure
 *
 * Return value: non-0 on failure
 */
rasqal_algebra_node*
rasqal_algebra_query_add_group_by(rasqal_query* query,
                                  rasqal_algebra_node* node,
                                  rasqal_solution_modifier* modifier)
{
  raptor_sequence* modifier_seq;
  
  if(!modifier)
    return node;
  
  /* GROUP BY */
  modifier_seq = modifier->group_conditions;

  if(modifier_seq) {
    raptor_sequence* seq;
    int i;

    /* Keep the parsed aliases intact for subsequent executions.  EXTEND
     * evaluates each local expression and GROUP reads its bound column. */
    seq = rasqal_expression_copy_expression_sequence(modifier_seq);
    if(!seq)
      goto failed;

    for(i = 0; i < raptor_sequence_size(modifier_seq); i++) {
      rasqal_expression* key;
      rasqal_variable* alias;
      rasqal_variable* target;
      rasqal_literal* literal;
      rasqal_expression* expr;
      rasqal_algebra_node* extend;

      key = (rasqal_expression*)raptor_sequence_get_at(modifier_seq, i);
      if(!(key->flags & RASQAL_EXPR_FLAG_GROUP_ALIAS))
        continue;
      alias = rasqal_literal_as_variable(key->literal);
      if(!alias || !alias->expression)
        goto failed;
      target = rasqal_query_get_variable_by_offset(query, alias->offset);
      if(!target)
        goto failed;
      expr = rasqal_new_expression_from_expression(alias->expression);
      extend = rasqal_new_extend_algebra_node(query, node, target, expr);
      if(!extend) {
        if(expr)
          rasqal_free_expression(expr);
        goto failed;
      }
      node = extend;

      literal = rasqal_new_variable_literal(query->world,
                    rasqal_new_variable_from_variable(target));
      key = rasqal_new_literal_expression(query->world, literal);
      if(!key || raptor_sequence_set_at(seq, i, key))
        goto failed;
    }
    
    node = rasqal_new_groupby_algebra_node(query, node, seq);
    
#ifdef RASQAL_DEBUG
    if(rasqal_get_debug_level() >= 2) {
      RASQAL_DEBUG1("modified after adding group node, algebra node now:\n  ");
      rasqal_algebra_node_print(node, stderr);
      fputs("\n", stderr);
    }
#endif
    return node;

    failed:
    if(seq)
      raptor_free_sequence(seq);
    rasqal_free_algebra_node(node);
    return NULL;
  }
  
  return node;
}
  

/**
 * rasqal_algebra_query_add_orderby:
 * @query: #rasqal_query to read from
 * @node: node to apply modifiers to
 * @projection: variable projection to use
 * @modifier: solution modifier to use
 *
 * Apply any needed modifiers to query algebra structure
 *
 * Return value: non-0 on failure
 */
rasqal_algebra_node*
rasqal_algebra_query_add_orderby(rasqal_query* query,
                                 rasqal_algebra_node* node,
                                 rasqal_projection* projection,
                                 rasqal_solution_modifier* modifier)
{
  raptor_sequence* modifier_seq;
  int distinct = 0;

  if(!modifier)
    return node;
  
  /* ORDER BY */
  modifier_seq = modifier->order_conditions;
  if(modifier_seq) {
    raptor_sequence* seq;
    
    /* Make a deep copy of the query order conditions sequence for
     * the ORDERBY algebra node
     */
    seq = rasqal_expression_copy_expression_sequence(modifier_seq);
    if(!seq) {
      rasqal_free_algebra_node(node);
      return NULL;
    }

    if(projection)
      distinct = projection->distinct;

    node = rasqal_new_orderby_algebra_node(query, node, seq, distinct);
    
#ifdef RASQAL_DEBUG
    if(rasqal_get_debug_level() >= 2) {
      RASQAL_DEBUG1("modified after adding orderby node, algebra node now:\n  ");
      rasqal_algebra_node_print(node, stderr);
      fputs("\n", stderr);
    }
#endif
  }

  return node;
}


/**
 * rasqal_algebra_query_add_slice:
 * @query: #rasqal_query to read from
 * @node: node to apply modifiers to
 * @modifier: solution modifier to use
 *
 * Apply any needed slice (LIMIT, OFFSET) modifiers to query algebra structure
 *
 * This is separate from rasqal_algebra_query_add_orderby() since currently
 * the query results module implements that for the outer result rows.
 *
 * Return value: non-0 on failure
 */
rasqal_algebra_node*
rasqal_algebra_query_add_slice(rasqal_query* query,
                               rasqal_algebra_node* node,
                               rasqal_solution_modifier* modifier)
{
  if(!modifier)
    return node;
  
  /* LIMIT and OFFSET */
  if(modifier->limit >= 0 || modifier->offset > 0) {
    node = rasqal_new_slice_algebra_node(query, node, modifier->limit, modifier->offset);

#ifdef RASQAL_DEBUG
    if(rasqal_get_debug_level() >= 2) {
      RASQAL_DEBUG1("modified after adding slice node, algebra node now:\n  ");
      rasqal_algebra_node_print(node, stderr);
      fputs("\n", stderr);
    }
#endif
  }

  return node;
}


/**
 * rasqal_algebra_query_add_aggregation:
 * @query: #rasqal_query to read from
 * @ae: aggregation structure
 * @node: node to apply aggregation to
 *
 * Apply any aggregation step needed to query algebra structure
 *
 * Becomes the owner of @ae
 *
 * Return value: non-0 on failure
 */
rasqal_algebra_node*
rasqal_algebra_query_add_aggregation(rasqal_query* query,
                                     rasqal_algebra_aggregate* ae,
                                     rasqal_algebra_node* node)
{
  raptor_sequence* exprs_seq;
  raptor_sequence* vars_seq;
  
  if(!query || !ae || !node)
    goto tidy;
  
  /* GROUP labels each input row. Aggregation emits one row per group
   * even when there are no aggregate expressions to evaluate. */
  if(!ae->counter && node->op != RASQAL_ALGEBRA_OPERATOR_GROUP) {
    rasqal_free_algebra_aggregate(ae);
    return node;
  }

  /* Move ownership of sequences inside ae to here */
  exprs_seq = ae->agg_exprs; ae->agg_exprs = NULL;
  vars_seq = ae->agg_vars_seq; ae->agg_vars_seq = NULL;

  rasqal_free_algebra_aggregate(ae); ae = NULL;
  
  node = rasqal_new_aggregation_algebra_node(query, node, exprs_seq, vars_seq);
  exprs_seq = NULL; vars_seq = NULL;
  if(!node) {
    RASQAL_DEBUG1("rasqal_new_aggregation_algebra_node() failed\n");
    goto tidy;
  }
  
#ifdef RASQAL_DEBUG
    if(rasqal_get_debug_level() >= 2) {
      RASQAL_DEBUG1("modified after adding aggregation node, algebra node now:\n  ");
      rasqal_algebra_node_print(node, stderr);
      fputs("\n", stderr);
    }
#endif
    return node;


  tidy:
  if(ae)
    rasqal_free_algebra_aggregate(ae);
  if(node)
    rasqal_free_algebra_node(node);

  return NULL;
}


/*
 * rasqal_algebra_detach_services:
 * @query: query object
 * @node: algebra node
 * @services: sequence to add the detached nodes to
 *
 * INTERNAL - Take the variable endpoint services off the end of a join
 *
 * Joining @services to the result again gives a node equivalent to @node,
 * since joins are associative and commute.  Any other operator, such as a
 * FILTER over the whole join, GROUP BY or HAVING, stops the search so
 * that nothing is moved into or out of it.
 *
 * @node becomes owned by the result and @services.
 *
 * Return value: remaining node, which can be empty, or NULL on failure
 */
static rasqal_algebra_node*
rasqal_algebra_detach_services(rasqal_query* query, rasqal_algebra_node* node,
                               raptor_sequence* services)
{
  while(1) {
    rasqal_algebra_node* rest;
    rasqal_algebra_node* service;

    if(rasqal_algebra_get_service_endpoint(node)) {
      /* No join is left */
      service = node;
      rest = rasqal_new_empty_algebra_node(query);
    } else if(node->op == RASQAL_ALGEBRA_OPERATOR_JOIN && !node->expr &&
              rasqal_algebra_get_service_endpoint(node->node2)) {
      service = node->node2;
      rest = node->node1;
      node->node1 = NULL;
      node->node2 = NULL;
      rasqal_free_algebra_node(node);
    } else
      return node;

    /* The search is from the end so add to the start.  This always takes
     * ownership of service. */
    if(raptor_sequence_shift(services, service)) {
      if(rest)
        rasqal_free_algebra_node(rest);
      return NULL;
    }
    if(!rest)
      return NULL;
    node = rest;
  }
}


/* Join trailing VALUES after HAVING and before SELECT expressions
 * (SPARQL 1.1 section 18.2.4.3).  Takes ownership of node.
 *
 * VALUES is joined before any variable endpoint services at the end of
 * the pattern so that it can bind their endpoints. */
rasqal_algebra_node*
rasqal_algebra_query_add_values(rasqal_query* query, rasqal_algebra_node* node,
                                rasqal_bindings* bindings)
{
  rasqal_algebra_node* values;
  raptor_sequence* services;

  if(!bindings)
    return node;

  services = raptor_new_sequence(rasqal_algebra_node_free_handler,
                                 NULL);
  if(!services) {
    rasqal_free_algebra_node(node);
    return NULL;
  }

  node = rasqal_algebra_detach_services(query, node, services);
  if(!node)
    goto tidy;

  values = rasqal_algebra_bindings_to_algebra(query, bindings);
  /* An empty graph pattern is the identity for a join. */
  if(!values || rasqal_algebra_node_is_empty(node)) {
    rasqal_free_algebra_node(node);
    node = values;
  } else
    node = rasqal_new_2op_algebra_node(query, RASQAL_ALGEBRA_OPERATOR_JOIN,
                                       node, values);

  node = rasqal_algebra_join_services(query, node, services);

  tidy:
  raptor_free_sequence(services);

  return node;
}


/**
 * rasqal_algebra_query_add_projection:
 * @query: #rasqal_query to read from
 * @node: node to apply projection to
 * @projection: variable projection to use
 *
 * Add a projection to the query algebra structure
 *
 * Return value: non-0 on failure
 */
rasqal_algebra_node*
rasqal_algebra_query_add_projection(rasqal_query* query,
                                    rasqal_algebra_node* node,
                                    rasqal_projection* projection)
{
  int vars_size = 0;
  raptor_sequence* seq = NULL;  /* sequence of rasqal_variable* */
  raptor_sequence* vars_seq;
  int i;

  if(!projection)
    return NULL;
  
  /* FIXME Optimization: do not always need a PROJECT node when the
   * variables at the top level node are the same as the projection
   * list.
   */

  /* project all projection variables (may be an empty sequence) */
  seq = projection->variables;
  if(seq)
    vars_size = raptor_sequence_size(seq);
  
  vars_seq = raptor_new_sequence(rasqal_variable_free_handler,
                                 rasqal_variable_print_handler);
  if(!vars_seq) {
    rasqal_free_algebra_node(node);
    return NULL;
  }
  
  for(i = 0; i < vars_size; i++) {
    rasqal_variable* v;

    v = (rasqal_variable*)raptor_sequence_get_at(seq, i);
    v = rasqal_new_variable_from_variable(v);
    raptor_sequence_push(vars_seq, v);
  }
  
  node = rasqal_new_project_algebra_node(query, node, vars_seq);
  
#ifdef RASQAL_DEBUG
  if(rasqal_get_debug_level() >= 2) {
    RASQAL_DEBUG1("modified after adding project node, algebra node now:\n  ");
    rasqal_algebra_node_print(node, stderr);
    fputs("\n", stderr);
  }
#endif
  return node;
}


/**
 * rasqal_algebra_query_add_construct_projection:
 * @query: #rasqal_query to read from
 * @node: node to apply projection to
 *
 * Project all variables bound in the query for CONSTRUCT.
 *
 * Return value: new project node or NULL on failure
 */
rasqal_algebra_node*
rasqal_algebra_query_add_construct_projection(rasqal_query* query,
                                              rasqal_algebra_node* node)
{
  raptor_sequence* seq = rasqal_algebra_get_bound_variables(query);

  if(!seq) {
    rasqal_free_algebra_node(node);
    return NULL;
  }

  node = rasqal_new_project_algebra_node(query, node, seq);

#ifdef RASQAL_DEBUG
  if(node && rasqal_get_debug_level() >= 2) {
    RASQAL_DEBUG1("modified after adding construct project node, algebra node now:\n  ");
    rasqal_algebra_node_print(node, stderr);
    fputs("\n", stderr);
  }
#endif

  return node;
}


/**
 * rasqal_algebra_query_add_group_projection:
 * @query: #rasqal_query to read from
 * @node: node to apply projection to
 * @modifier: solution modifier to use
 *
 * Project only the variables with one value for each group, if the query
 * makes groups.
 *
 * Aggregation samples the other variables for use in HAVING.  SELECT lists
 * the variables it returns but the other query forms do not, so this
 * removes the samples before they can join with a trailing VALUES or get
 * into a CONSTRUCT template.
 *
 * Return value: node or NULL on failure
 */
rasqal_algebra_node*
rasqal_algebra_query_add_group_projection(rasqal_query* query,
                                          rasqal_algebra_node* node,
                                          rasqal_solution_modifier* modifier)
{
  raptor_sequence* seq;
  int size;
  int i;

  if(!rasqal_solution_modifier_is_grouped(modifier))
    return node;

  seq = raptor_new_sequence(rasqal_variable_free_handler,
                            rasqal_variable_print_handler);
  if(!seq)
    goto failed;

  size = rasqal_variables_table_get_total_variables_count(query->vars_table);
  for(i = 0; i < size; i++) {
    rasqal_variable* v = rasqal_variables_table_get(query->vars_table, i);

    if(v && rasqal_solution_modifier_binds_group_variable(modifier, v) &&
       raptor_sequence_push(seq, rasqal_new_variable_from_variable(v)))
      goto failed;
  }

  return rasqal_new_project_algebra_node(query, node, seq);

  failed:
  if(seq)
    raptor_free_sequence(seq);
  rasqal_free_algebra_node(node);
  return NULL;
}


/**
 * rasqal_algebra_query_add_distinct:
 * @query: #rasqal_query to read from
 * @node: node to apply distinct to
 * @projection: variable projection to use
 *
 * Apply distinctness to query algebra structure
 *
 * Return value: non-0 on failure
 */
rasqal_algebra_node*
rasqal_algebra_query_add_distinct(rasqal_query* query,
                                  rasqal_algebra_node* node,
                                  rasqal_projection* projection)
{
  if(!projection)
    return node;

  if(projection->distinct) {
    node = rasqal_new_distinct_algebra_node(query, node);

#ifdef RASQAL_DEBUG
    if(rasqal_get_debug_level() >= 2) {
      RASQAL_DEBUG1("modified after adding distinct node, algebra node now:\n  ");
      rasqal_algebra_node_print(node, stderr);
      fputs("\n", stderr);
    }
#endif
  }

  return node;
}


/**
 * rasqal_algebra_query_add_having:
 * @query: #rasqal_query to read from
 * @node: node to apply having to
 * @modifier: solution modifier to use
 *
 * Apply any needed HAVING expressions to query algebra structure
 *
 * Return value: non-0 on failure
 */
rasqal_algebra_node*
rasqal_algebra_query_add_having(rasqal_query* query,
                                rasqal_algebra_node* node,
                                rasqal_solution_modifier* modifier)
{
  raptor_sequence* modifier_seq;
  
  if(!modifier)
    return node;
  
  /* HAVING */
  modifier_seq = modifier->having_conditions;
  if(modifier_seq) {
    raptor_sequence* exprs_seq;
    
    /* Make a deep copy of the query order conditions sequence for
     * the ORDERBY algebra node
     */
    exprs_seq = rasqal_expression_copy_expression_sequence(modifier_seq);
    if(!exprs_seq) {
      rasqal_free_algebra_node(node);
      return NULL;
    }
    
    node = rasqal_new_having_algebra_node(query, node, exprs_seq);
    
#ifdef RASQAL_DEBUG
    if(rasqal_get_debug_level() >= 2) {
      RASQAL_DEBUG1("modified after adding having node, algebra node now:\n  ");
      rasqal_algebra_node_print(node, stderr);
      fputs("\n", stderr);
    }
#endif
  }

  return node;
}


#endif

#ifdef STANDALONE
#include <stdio.h>

#define QUERY_LANGUAGE "sparql"
#define QUERY_FORMAT "\
         PREFIX ex: <http://example.org/ns#/> \
         SELECT $subject \
         FROM <http://librdf.org/rasqal/rasqal.rdf> \
         WHERE \
         { $subject ex:predicate $value . \
           FILTER (($value + 1) < 10) \
         }"


int main(int argc, char *argv[]);

/**
 * count_aggregate_index_entry:
 * @key: unused expression key
 * @value: unused result variable
 * @user_data: pointer to the entry count
 *
 * Count the expressions entered in the aggregate sharing map.
 */
static void
count_aggregate_index_entry(void* key, void* value, void* user_data)
{
  int* count = (int*)user_data;

  (void)key;
  (void)value;
  (*count)++;
}


/**
 * check_aggregate_count:
 * @world: Rasqal world
 * @text: query to prepare
 * @expected: expected number of allocated aggregate slots
 * @expected_indexed: expected number of aggregates in the sharing map
 *
 * Check the slots and the sharing map. An entry can be indexed even
 * when the comparator never finds an equal expression for it.
 *
 * Return value: non-zero on failure
 */
static int
check_aggregate_count(rasqal_world* world, const char* text, int expected,
                      int expected_indexed)
{
  rasqal_query* query = rasqal_new_query(world, QUERY_LANGUAGE, NULL);
  rasqal_algebra_aggregate* ae = NULL;
  int failed = 1;

  if(!query)
    return 1;
  if(!rasqal_query_prepare(query, (const unsigned char*)text, NULL))
    ae = rasqal_algebra_query_prepare_aggregates(
      query, NULL, rasqal_query_get_projection(query), query->modifier);
  if(ae) {
    int indexed = 0;
    int expressions = raptor_sequence_size(ae->agg_exprs);
    int variables = raptor_sequence_size(ae->agg_vars_seq);

    rasqal_map_visit(ae->agg_vars, count_aggregate_index_entry, &indexed);
    failed = ae->counter != expected || expressions != expected ||
             variables != expected || indexed != expected_indexed;
    if(failed)
      fprintf(stderr, "Expected %d aggregate slots and %d index entries, "
              "got %d slots, %d expressions, %d variables and %d index entries "
              "for %s\n", expected, expected_indexed, ae->counter,
              expressions, variables, indexed, text);
    rasqal_free_algebra_aggregate(ae);
  } else
    fprintf(stderr, "Could not prepare aggregates for %s\n", text);
  rasqal_free_query(query);
  return failed;
}


static void
test_expression_free_handler(void* data)
{
  rasqal_free_expression((rasqal_expression*)data);
}


static int
test_expression_print_handler(void* object, FILE* fh)
{
  return rasqal_expression_print((rasqal_expression*)object, fh);
}
int
main(int argc, char *argv[]) {
  char const *program = rasqal_basename(*argv);
  const char *query_language_name = QUERY_LANGUAGE;
  const unsigned char *query_format = (const unsigned char *)QUERY_FORMAT;
  int failures = 0;
#define FAIL do { failures++; goto tidy; } while(0)
  rasqal_world *world;
  rasqal_query* query = NULL;
  rasqal_literal *lit1 = NULL, *lit2 = NULL;
  rasqal_expression *expr1 = NULL, *expr2 = NULL;
  rasqal_expression* expr = NULL;
  rasqal_expression* expr3 = NULL;
  rasqal_expression* expr4 = NULL;
  rasqal_algebra_node* node0 = NULL;
  rasqal_algebra_node* node1 = NULL;
  rasqal_algebra_node* node2 = NULL;
  rasqal_algebra_node* node3 = NULL;
  rasqal_algebra_node* node4 = NULL;
  rasqal_algebra_node* node5 = NULL;
  rasqal_algebra_node* node6 = NULL;
  rasqal_algebra_node* node7 = NULL;
  rasqal_algebra_node* node8 = NULL;
  rasqal_algebra_node* node9 = NULL;
  raptor_uri *base_uri = NULL;
  unsigned char *uri_string;
  rasqal_graph_pattern* query_gp;
  rasqal_graph_pattern* sgp;
  raptor_sequence* triples;
  raptor_sequence* conditions = NULL;
  rasqal_literal* lit3 = NULL;
  rasqal_literal* lit4 = NULL;
  rasqal_variable_correlation_map* test_map = NULL;

  world = rasqal_new_world();
  if(!world || rasqal_world_open(world))
    FAIL;

  failures += check_aggregate_count(world,
    "SELECT (SUM(?x + 1) AS ?a) (SUM(?x + 1) AS ?b) WHERE { ?x ?p ?y } "
    "HAVING (SUM(?x + 1) > 0) ORDER BY DESC(SUM(?x + 1))", 1, 1);
  failures += check_aggregate_count(world,
    "SELECT ?y WHERE { ?x ?p ?y } GROUP BY ?y "
    "ORDER BY ASC(COUNT(?x)) DESC(COUNT(DISTINCT ?x))", 2, 2);
  failures += check_aggregate_count(world,
    "SELECT (COUNT(?x) AS ?a) (COUNT(DISTINCT ?x) AS ?b) "
    "(COUNT(?y) AS ?c) (COUNT(1) AS ?d) WHERE { ?x ?p ?y } "
    "HAVING (COUNT(DISTINCT ?x) > 0)", 4, 4);
  failures += check_aggregate_count(world,
    "SELECT (SUM(?x + RAND()) AS ?a) (SUM(?x + RAND()) AS ?b) "
    "WHERE { ?s ?p ?x } HAVING (SUM(?x + RAND()) > 0)", 3, 0);
  failures += check_aggregate_count(world,
    "SELECT (GROUP_CONCAT(STR(BNODE())) AS ?a) "
    "(GROUP_CONCAT(STR(BNODE())) AS ?b) WHERE { ?s ?p ?x } "
    "HAVING (STRLEN(GROUP_CONCAT(STR(BNODE()))) > 0)", 3, 0);
  failures += check_aggregate_count(world,
    "SELECT (COUNT(<urn:extension>(?x)) AS ?a) WHERE { ?s ?p ?x } "
    "HAVING (COUNT(<urn:extension>(?x)) > 0)", 2, 0);
  failures += check_aggregate_count(world,
    "SELECT (COUNT(EXISTS { ?s ?p ?x }) AS ?a) "
    "(COUNT(NOT EXISTS { ?s ?p ?x }) AS ?b) WHERE { ?s ?p ?x } "
    "HAVING (COUNT(EXISTS { ?s ?p ?x }) > 0 && "
    "COUNT(NOT EXISTS { ?s ?p ?x }) > 0)", 4, 0);
  failures += check_aggregate_count(world,
    "SELECT (GROUP_CONCAT(?x) AS ?a) (GROUP_CONCAT(?x) AS ?b) "
    "(GROUP_CONCAT(?x; SEPARATOR=',') AS ?c) WHERE { ?s ?p ?x }", 2, 2);
  
  uri_string = raptor_uri_filename_to_uri_string("");
  if(!uri_string)
    FAIL;
  base_uri = raptor_new_uri(world->raptor_world_ptr, uri_string);
  if(!base_uri)
    FAIL;
  raptor_free_memory(uri_string);
  
  query = rasqal_new_query(world, query_language_name, NULL);
  if(!query) {
    fprintf(stderr, "%s: creating query in language %s FAILED\n", program,
            query_language_name);
    FAIL;
  }

  if(rasqal_query_prepare(query, query_format, base_uri)) {
    fprintf(stderr, "%s: %s query prepare FAILED\n", program, 
            query_language_name);
    FAIL;
  }

  lit1 = rasqal_new_integer_literal(world, RASQAL_LITERAL_INTEGER, 1);
  if(!lit1)
    FAIL;
  expr1 = rasqal_new_literal_expression(world, lit1);
  if(!expr1)
    FAIL;
  lit1 = NULL; /* now owned by expr1 */

  lit2 = rasqal_new_integer_literal(world, RASQAL_LITERAL_INTEGER, 1);
  if(!lit2)
    FAIL;
  expr2 = rasqal_new_literal_expression(world, lit2);
  if(!expr2)
    FAIL;
  lit2 = NULL; /* now owned by expr2 */

  expr = rasqal_new_2op_expression(world, RASQAL_EXPR_PLUS, expr1, expr2);
  if(!expr)
    FAIL;
  expr1 = NULL; expr2 = NULL; /* now owned by expr */
  
  node0 = rasqal_new_empty_algebra_node(query);
  if(!node0)
    FAIL;

      node1 = rasqal_new_filter_algebra_node(query, expr, node0, NULL);
  if(!node1) {
    fprintf(stderr, "%s: rasqal_new_filter_algebra_node() failed\n", program);
    FAIL;
  }
  node0 = NULL; expr = NULL; /* now owned by node1 */
  
  fprintf(stderr, "%s: node result: \n", program);
  rasqal_algebra_node_print(node1, stderr);
  fputc('\n', stderr);

  rasqal_free_algebra_node(node1);


  /* construct abstract nodes from query structures */
  query_gp = rasqal_query_get_query_graph_pattern(query);

#ifdef RASQAL_DEBUG
  fprintf(stderr, "%s: query graph pattern: \n", program);
  rasqal_graph_pattern_print(query_gp, stderr);
  fputc('\n', stderr);
#endif

  /* make a filter node around 2nd GP - a FILTER gp */
  sgp = rasqal_graph_pattern_get_sub_graph_pattern(query_gp, 1);
  expr = rasqal_graph_pattern_get_filter_expression(sgp);
  if(!expr) {
    fprintf(stderr, "%s: rasqal_graph_pattern_get_filter_expression() failed\n", program);
    FAIL;
  }
  expr = rasqal_new_expression_from_expression(expr);
  if(!expr) {
    fprintf(stderr, "%s: rasqal_new_expression_from_expression() failed\n", program);
    FAIL;
  }

  node8 = rasqal_new_empty_algebra_node(query);
  if(!node8)
    FAIL;
      node1 = rasqal_new_filter_algebra_node(query, expr, node8, NULL);
  if(!node1) {
    fprintf(stderr, "%s: rasqal_new_filter_algebra_node() failed\n", program);
    FAIL;
  }
  /* these are now owned by node1 */
  node8 = NULL;
  expr = NULL;

  fprintf(stderr, "%s: node1 result: \n", program);
  rasqal_algebra_node_print(node1, stderr);
  fputc('\n', stderr);


  /* make an triples node around first (and only) triple pattern */
  triples = rasqal_query_get_triple_sequence(query);
  node2 = rasqal_new_triples_algebra_node(query, triples, 0, 0);
  if(!node2)
    FAIL;

  fprintf(stderr, "%s: node2 result: \n", program);
  rasqal_algebra_node_print(node2, stderr);
  fputc('\n', stderr);


  node3 = rasqal_new_2op_algebra_node(query,
                                      RASQAL_ALGEBRA_OPERATOR_JOIN,
                                      node1, node2);

  if(!node3)
    FAIL;
  
  /* these become owned by node3 */
  node1 = node2 = NULL;
  
  fprintf(stderr, "%s: node3 result: \n", program);
  rasqal_algebra_node_print(node3, stderr);
  fputc('\n', stderr);

  node4 = rasqal_new_empty_algebra_node(query);
  if(!node4)
    FAIL;

  fprintf(stderr, "%s: node4 result: \n", program);
  rasqal_algebra_node_print(node4, stderr);
  fputc('\n', stderr);

  node5 = rasqal_new_2op_algebra_node(query,
                                      RASQAL_ALGEBRA_OPERATOR_UNION,
                                      node3, node4);

  if(!node5)
    FAIL;
  
  /* these become owned by node5 */
  node3 = node4 = NULL;
  
  fprintf(stderr, "%s: node5 result: \n", program);
  rasqal_algebra_node_print(node5, stderr);
  fputc('\n', stderr);



  lit1 = rasqal_new_boolean_literal(world, 1);
  if(!lit1)
    FAIL;
  expr1 = rasqal_new_literal_expression(world, lit1);
  if(!expr1)
    FAIL;
  lit1 = NULL; /* now owned by expr1 */

  node6 = rasqal_new_empty_algebra_node(query);
  if(!node6)
    FAIL;

  node7 = rasqal_new_leftjoin_algebra_node(query, node5, node6, expr1);
  if(!node7)
    FAIL;
  /* these become owned by node7 */
  node5 = node6 = NULL;
  expr1 = NULL;
  
  fprintf(stderr, "%s: node7 result: \n", program);
  rasqal_algebra_node_print(node7, stderr);
  fputc('\n', stderr);

  /* This is an artificial order conditions sequence equivalent to
   * ORDER BY 1, 2 which would probably never appear in a query.
   */
  conditions = raptor_new_sequence(test_expression_free_handler,
                                   test_expression_print_handler);
  if(!conditions)
    FAIL;
  lit3 = rasqal_new_integer_literal(world, RASQAL_LITERAL_INTEGER, 1);
  if(!lit3)
    FAIL;
  expr3 = rasqal_new_literal_expression(world, lit3);
  if(!expr3)
    FAIL;
  lit3 = NULL; /* now owned by expr3 */

  raptor_sequence_push(conditions, expr3);
  expr3 = NULL; /* now owned by conditions */
  
  lit4 = rasqal_new_integer_literal(world, RASQAL_LITERAL_INTEGER, 2);
  if(!lit4)
    FAIL;
  expr4 = rasqal_new_literal_expression(world, lit4);
  if(!expr4)
    FAIL;
  lit4 = NULL; /* now owned by expr4 */

  raptor_sequence_push(conditions, expr4);
  expr4 = NULL; /* now owned by conditions */
  
  node9 = rasqal_new_orderby_algebra_node(query, node7, conditions, 0);
  if(!node9)
    FAIL;
  /* these become owned by node9 */
  node7 = NULL;
  conditions = NULL;
  
  fprintf(stderr, "%s: node9 result: \n", program);
  rasqal_algebra_node_print(node9, stderr);
  fputc('\n', stderr);

  /* Test SPARQL 1.2 Correlation Analysis */
  fprintf(stderr, "%s: Testing SPARQL 1.2 correlation analysis\n", program);
  
  /* Test correlation analysis with NULL inputs */
  test_map = rasqal_algebra_analyze_direct_minus_correlation(NULL, NULL);
  if(test_map != NULL) {
    fprintf(stderr, "%s: ERROR - rasqal_algebra_analyze_direct_minus_correlation should return NULL for NULL inputs\n", program);
    failures++;
    if(test_map)
      rasqal_free_variable_correlation_map(test_map);
  }
  
  /* Test scope helper functions */
  if(rasqal_scope_provides_variable(NULL, NULL)) {
    fprintf(stderr, "%s: ERROR - rasqal_scope_provides_variable should return 0 for NULL inputs\n", program);
    failures++;
  }
  
  if(rasqal_scope_defines_variable(NULL, NULL)) {
    fprintf(stderr, "%s: ERROR - rasqal_scope_defines_variable should return 0 for NULL inputs\n", program);
    failures++;
  }
  
  if(rasqal_scope_provides_variable(NULL, "testVar")) {
    fprintf(stderr, "%s: ERROR - rasqal_scope_provides_variable should return 0 for NULL scope\n", program);
    failures++;
  }
  
  if(rasqal_scope_defines_variable(NULL, "testVar")) {
    fprintf(stderr, "%s: ERROR - rasqal_scope_defines_variable should return 0 for NULL scope\n", program);
    failures++;
  }
  
  fprintf(stderr, "%s: Correlation analysis tests completed\n", program);


  tidy:
  if(lit1)
    rasqal_free_literal(lit1);
  if(lit2)
    rasqal_free_literal(lit2);
  if(lit3)
    rasqal_free_literal(lit3);
  if(expr1)
    rasqal_free_expression(expr1);
  if(expr2)
    rasqal_free_expression(expr2);
  if(expr3)
    rasqal_free_expression(expr3);

  if(node9)
    rasqal_free_algebra_node(node9);
  if(node8)
    rasqal_free_algebra_node(node8);
  if(node7)
    rasqal_free_algebra_node(node7);
  if(node6)
    rasqal_free_algebra_node(node6);
  if(node5)
    rasqal_free_algebra_node(node5);
  if(node4)
    rasqal_free_algebra_node(node4);
  if(node3)
    rasqal_free_algebra_node(node3);
  if(node2)
    rasqal_free_algebra_node(node2);
  if(node1)
    rasqal_free_algebra_node(node1);
  if(node0)
    rasqal_free_algebra_node(node0);

  if(query)
    rasqal_free_query(query);
  if(base_uri)
    raptor_free_uri(base_uri);
  if(world)
    rasqal_free_world(world);
  
  return failures;
}

#endif /* STANDALONE */

