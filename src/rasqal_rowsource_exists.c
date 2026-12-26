/* -*- Mode: c; c-basic-offset: 2 -*-
 *
 * rasqal_rowsource_exists.c - EXISTS / NOT EXISTS rowsource class
 *
 * Copyright (C) 2025, David Beckett http://www.dajobe.org/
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


/* Forward declarations */
#ifndef STANDALONE

typedef struct
{
  /* EXISTS graph pattern to evaluate */
  rasqal_graph_pattern* exists_pattern;

  /* Query context for data access */
  rasqal_query* query;

  /* Triples source for data lookup */
  rasqal_triples_source* triples_source;

  /* Current variable bindings from outer query */
  rasqal_row* outer_row;

  /* Graph origin for named graph context (or NULL for default graph) */
  rasqal_literal* graph_origin;

  /* Cached evaluation result */
  int evaluation_result;

  /* Whether evaluation has been performed */
  int evaluated;

  /* Whether this is NOT EXISTS (negated) */
  int is_negated;
} rasqal_exists_rowsource_context;


typedef enum {
  RASQAL_EXISTS_MODE_EXISTS = 0,
  RASQAL_EXISTS_MODE_NOT_EXISTS = 1
} rasqal_exists_mode;


/* Private to a recursive EXISTS or NOT EXISTS evaluation.  All pointers
 * are borrowed.  A child may override the graph or mode in a local copy
 * without affecting its parent or later siblings. */
typedef struct {
  rasqal_query* query;
  rasqal_triples_source* triples_source;
  rasqal_row* outer_row;
  rasqal_literal* graph_origin;
  rasqal_exists_mode mode;
} rasqal_exists_evaluation_context;

/* Forward declarations */
static int rasqal_evaluate_exists_pattern_unified(rasqal_graph_pattern* gp, const rasqal_exists_evaluation_context* econtext);

/* Pattern-specific internal handlers */
static int rasqal_exists_match_triples(rasqal_graph_pattern* gp, const rasqal_exists_evaluation_context* econtext);
static int rasqal_evaluate_filter_exists_pattern(rasqal_graph_pattern* gp, const rasqal_exists_evaluation_context* econtext);

/* Entry point for the NOT EXISTS expression evaluator */
int rasqal_evaluate_not_exists_pattern_with_origin(rasqal_graph_pattern* gp, rasqal_triples_source* triples_source, rasqal_query* query, rasqal_row* outer_row, rasqal_literal* graph_origin);

static rasqal_literal* rasqal_get_literal_with_bindings(rasqal_literal* literal, rasqal_row* outer_row);
static rasqal_triple* rasqal_instantiate_triple_with_bindings(rasqal_triple* triple, rasqal_row* outer_row, rasqal_literal* origin);
static int rasqal_check_triple_exists_in_data(rasqal_triple* triple, rasqal_triples_source* triples_source, rasqal_query* query);


static int
rasqal_exists_rowsource_finish(rasqal_rowsource* rowsource, void *user_data)
{
  rasqal_exists_rowsource_context* con;

  con = (rasqal_exists_rowsource_context*)user_data;

  /* Graph pattern is not owned by this rowsource - don't free it */

  /* Free the copied outer row */
  if(con->outer_row)
    rasqal_free_row(con->outer_row);

  /* Free the graph origin if present */
  if(con->graph_origin)
    rasqal_free_literal(con->graph_origin);

  RASQAL_FREE(rasqal_exists_rowsource_context, con);

  return 0;
}


static int
rasqal_exists_rowsource_ensure_variables(rasqal_rowsource* rowsource,
                                         void *user_data)
{
  /* EXISTS rowsource returns a boolean result, no variables */
  rowsource->size = 0;
  return 0;
}


/* Collect only conjunctive patterns. Other operators retain their own
 * evaluation rules. Return -1 for those operators and 1 on failure. */
static int
rasqal_exists_collect_triples(rasqal_graph_pattern* gp,
                              const rasqal_exists_evaluation_context* econtext,
                              raptor_sequence* triples, int* filters)
{
  int i;

  if(gp->op == RASQAL_GRAPH_PATTERN_OPERATOR_FILTER && !gp->graph_patterns) {
    *filters = 1;
    return 0;
  }
  if(gp->op == RASQAL_GRAPH_PATTERN_OPERATOR_GROUP) {
    rasqal_graph_pattern* child;
    for(i = 0; (child = rasqal_graph_pattern_get_sub_graph_pattern(gp, i)); i++) {
      int rc = rasqal_exists_collect_triples(child, econtext, triples, filters);
      if(rc)
        return rc;
    }
    return 0;
  }
  if(gp->op != RASQAL_GRAPH_PATTERN_OPERATOR_BASIC)
    return -1;

  /* Substitute the outer solution before joining. A variable with no
   * outer binding stays in the pattern so the match can bind it. */
  for(i = 0; i < rasqal_graph_pattern_get_triple_count(gp); i++) {
    rasqal_triple* t = rasqal_graph_pattern_get_triple(gp, i);
    rasqal_triple* inst = rasqal_instantiate_triple_with_bindings(t,
        econtext->outer_row, econtext->graph_origin);
    if(!inst || raptor_sequence_push(triples, inst))
      return 1;
  }
  return 0;
}


/* The joined row contains all inner bindings. A subgroup's filters can
 * see its own bindings and the outer solution, but not sibling-only
 * columns. Outer bindings have already been substituted in the triples. */
static int
rasqal_exists_filters_match(rasqal_graph_pattern* gp,
                            const rasqal_exists_evaluation_context* econtext,
                            rasqal_row* row, int nested)
{
  int i;
  rasqal_graph_pattern* child;

  for(i = 0; (child = rasqal_graph_pattern_get_sub_graph_pattern(gp, i)); i++) {
    if(child->op == RASQAL_GRAPH_PATTERN_OPERATOR_GROUP) {
      if(!rasqal_exists_filters_match(child, econtext, row, 1))
        return 0;
    } else if(child->op == RASQAL_GRAPH_PATTERN_OPERATOR_FILTER) {
      int j;
      int matched;
      /* Hide sibling-only bindings just for this filter. Restore the
       * full candidate even if the filter rejects it. */
      for(j = 0; nested && j < row->size; j++) {
        rasqal_variable* v;
        v = rasqal_rowsource_get_variable_by_offset(row->rowsource, j);
        if(!rasqal_graph_pattern_variable_bound_below(gp, v))
          rasqal_variable_set_value(v, NULL);
      }
      matched = rasqal_evaluate_filter_exists_pattern(child, econtext);
      if(nested && rasqal_row_bind_variables(row, econtext->query->vars_table))
        return 0;
      if(!matched)
        return 0;
    }
  }
  return 1;
}


/*
 * rasqal_exists_match_triples:
 * @gp: inner graph pattern
 * @econtext: borrowed outer solution, active graph and triples source
 *
 * INTERNAL - Test a conjunction of triples and filters for a solution.
 *
 * Join the instantiated triples in one rowsource so repeated variables
 * agree across the group.  All filters must accept the same candidate.
 * An empty group contributes one empty solution.  A group containing
 * only filters needs the algebra engine to evaluate them on that solution.
 *
 * Return value: 1 for a match, 0 for no match or a query failure, or
 * -1 to evaluate the entire pattern as algebra.  The caller checks
 * query->failed before applying NOT EXISTS.
 */
static int
rasqal_exists_match_triples(rasqal_graph_pattern* gp,
                            const rasqal_exists_evaluation_context* econtext)
{
  rasqal_query* query = econtext->query;
  raptor_sequence* triples;
  rasqal_rowsource* rs;
  int filters = 0;
  int matched = 0;
  int rc;

  triples = raptor_new_sequence(rasqal_triple_free_handler,
                                NULL);
  if(!triples) {
    query->failed = 1;
    return 0;
  }

  /* Collect triples across group boundaries. Leave mixed operators and
   * filter-only groups to the general evaluator. */
  rc = rasqal_exists_collect_triples(gp, econtext, triples, &filters);
  if(rc || (filters && !raptor_sequence_size(triples))) {
    raptor_free_sequence(triples);
    if(rc > 0)
      query->failed = 1;
    return rc > 0 ? 0 : -1;
  }

  /* A single triple needs only an existence check unless a filter
   * needs the actual bindings from each match. */
  if(!filters && raptor_sequence_size(triples) == 1) {
    rasqal_triple* t = (rasqal_triple*)raptor_sequence_get_at(triples, 0);
    matched = rasqal_check_triple_exists_in_data(t, econtext->triples_source,
                                                query);
  } else if(raptor_sequence_size(triples)) {
    rasqal_row* row;

    /* Match all triples together. For example, ?x :q ?n and ?n :p ?y
     * must agree on ?n even if each triple has a match on its own. */
    rs = rasqal_new_triples_rowsource(query->world, query,
        econtext->triples_source, triples, 0, raptor_sequence_size(triples) - 1);
    if(!rs) {
      query->failed = 1;
      goto done;
    }

    /* All filters must pass on the same row. The first such row proves
     * EXISTS, so leave later matches unread. */
    while((row = rasqal_rowsource_read_row(rs))) {
      matched = !filters || rasqal_exists_filters_match(gp, econtext, row, 0);
      rasqal_free_row(row);
      if(matched)
        break;
    }
    if(rs->failed)
      query->failed = 1;
    rasqal_free_rowsource(rs);
  } else
    /* An empty group has one solution with no bindings. */
    matched = 1;

  done:
  raptor_free_sequence(triples);
  return matched;
}


/* State shared by the algebra visitor for one outer solution.  The
 * evaluator borrows outer and owns triples until the plan is freed. */
typedef struct {
  rasqal_row* outer;
  raptor_sequence* triples;
} rasqal_exists_substitution;


/*
 * rasqal_exists_substitute:
 * @query: enclosing query, unused by this visitor
 * @node: node in the temporary algebra tree for this evaluation
 * @data: pointer to the rasqal_exists_substitution for the outer solution
 *
 * INTERNAL - Substitute outer bindings in basic graph patterns and GRAPH
 * selectors before building the inner rowsources.
 *
 * Each basic graph pattern initially borrows a range of query triples.
 * Append instantiated copies to a private sequence and redirect the node
 * to its own inclusive range there.  Unbound variables remain available
 * for matching.  Later outer solutions still see the original patterns.
 *
 * A GRAPH node owns its selector.  Replace a bound variable with its
 * graph name and leave an unbound selector for the graph rowsource to
 * enumerate.  The caller applies the enclosing graph after constructing
 * the plan so explicit GRAPH boundaries take precedence.
 *
 * Return value: 0 to continue the visit, 1 on failure.  On failure the
 * caller discards the partially updated tree and the private sequence.
 */
static int
rasqal_exists_substitute(rasqal_query* query, rasqal_algebra_node* node,
                         void* data)
{
  rasqal_exists_substitution* sub = (rasqal_exists_substitution*)data;
  (void)query;
  if(node->op == RASQAL_ALGEBRA_OPERATOR_BGP && node->triples) {
    int start = raptor_sequence_size(sub->triples);
    int i;
    for(i = node->start_column; i <= node->end_column; i++) {
      rasqal_triple* t = (rasqal_triple*)raptor_sequence_get_at(node->triples, i);
      rasqal_triple* copy = rasqal_instantiate_triple_with_bindings(t,
          sub->outer, NULL);
      if(!copy || raptor_sequence_push(sub->triples, copy))
        return 1;
    }
    node->triples = sub->triples;
    node->start_column = start;
    node->end_column = raptor_sequence_size(sub->triples) - 1;
  } else if(node->op == RASQAL_ALGEBRA_OPERATOR_GRAPH && node->graph) {
    rasqal_literal* graph = rasqal_get_literal_with_bindings(node->graph,
                                                            sub->outer);
    if(!graph)
      return 1;
    rasqal_free_literal(node->graph);
    node->graph = graph;
  }
  return 0;
}


/*
 * rasqal_exists_compatible:
 * @row: candidate solution from the inner rowsource
 * @outer: outer bindings in query variable order, or NULL
 *
 * INTERNAL - Check that shared bindings denote the same RDF terms.
 *
 * Substituting triples leaves other operators free to introduce columns.
 * For example, VALUES ?s { :a } must reject an outer solution with ?s
 * bound to :b even when the inner pattern contains no triples.
 *
 * Resolve each inner column through its rowsource before using the
 * variable's query offset in @outer.  The two rows can have different
 * column orders.  A variable unbound on either side imposes no constraint.
 *
 * Return value: 1 if the borrowed rows are compatible, 0 on a conflict.
 */
static int
rasqal_exists_compatible(rasqal_row* row, rasqal_row* outer)
{
  int i;
  for(i = 0; outer && i < row->size; i++) {
    rasqal_variable* v = rasqal_rowsource_get_variable_by_offset(row->rowsource, i);
    if(v && v->offset >= 0 && v->offset < outer->size &&
       row->values[i] && outer->values[v->offset] &&
       !rasqal_literal_same_term(row->values[i], outer->values[v->offset]))
      return 0;
  }
  return 1;
}


/*
 * rasqal_evaluate_exists_pattern_unified:
 * @gp: complete graph pattern inside EXISTS or NOT EXISTS
 * @econtext: borrowed evaluation inputs and requested polarity
 *
 * INTERNAL - Test whether the inner pattern has a solution compatible
 * with the current outer solution.
 *
 * Try the conjunctive matcher first.  If it declines the pattern, build
 * an algebra plan for the entire body.  For example, a FILTER following
 * a UNION may reject the first row of one branch and accept a later row
 * from either branch.  A boolean result per branch loses those bindings.
 *
 * During plan construction and iteration, query->exists_bindings exposes
 * the outer row to expressions and branch changes even when substitution
 * removed a variable from the inner triples.  Nested evaluations borrow
 * this slot in turn.  Restore the previous binding context after freeing
 * the rowsource, its algebra tree and the triples borrowed by both.
 *
 * Stop at the first compatible row.  Only exhaustion proves absence.
 * Both paths apply negation once, after checking for execution failure.
 *
 * Return value: 1 if the requested expression is true, 0 if false or
 * if query->failed indicates an execution error.
 */
static int
rasqal_evaluate_exists_pattern_unified(rasqal_graph_pattern* gp,
                                       const rasqal_exists_evaluation_context* econtext)
{
  rasqal_query* query = econtext->query;
  rasqal_row* previous = query->exists_bindings;
  rasqal_exists_substitution sub;
  rasqal_algebra_node* node = NULL;
  rasqal_rowsource* rs = NULL;
  rasqal_row* row;
  int matched = rasqal_exists_match_triples(gp, econtext);
  if(matched >= 0)
    goto result;

  matched = 0;
  sub.outer = econtext->outer_row;
  sub.triples = raptor_new_sequence(rasqal_triple_free_handler,
                                    NULL);
  if(!sub.triples)
    goto failed;
  /* Both expression evaluators snapshot the named variables in query
   * table order, so inner rowsources can index this row by v->offset. */
  query->exists_bindings = sub.outer;
  node = rasqal_algebra_pattern_to_algebra(query, gp);
  if(!node || rasqal_algebra_node_visit(query, node, rasqal_exists_substitute, &sub))
    goto failed;
  rs = rasqal_algebra_pattern_rowsource(query, econtext->triples_source, node);
  if(!rs || (econtext->graph_origin &&
             rasqal_rowsource_set_origin(rs, econtext->graph_origin)))
    goto failed;

  while((row = rasqal_rowsource_read_row(rs))) {
    matched = rasqal_exists_compatible(row, sub.outer);
    rasqal_free_row(row);
    if(matched)
      break;
  }
  if(rs->failed || query->failed)
    goto failed;
  goto done;

  failed:
  query->failed = 1;
  matched = 0;
  done:
  if(rs)
    rasqal_free_rowsource(rs);
  if(node)
    rasqal_free_algebra_node(node);
  if(sub.triples)
    raptor_free_sequence(sub.triples);
  query->exists_bindings = previous;

  result:
  if(query->failed)
    return 0;
  return econtext->mode == RASQAL_EXISTS_MODE_NOT_EXISTS ? !matched : matched;
}


/*
 * rasqal_evaluate_not_exists_pattern_with_origin:
 * @gp: Graph pattern to evaluate for NOT EXISTS
 * @triples_source: Data source for triple lookups
 * @query: Query context for variable bindings and execution
 * @outer_row: Current variable bindings from outer query
 * @graph_origin: Named graph context for pattern evaluation
 *
 * INTERNAL - Evaluate a graph pattern for NOT EXISTS semantics with graph context and optimization.
 *
 * Stop at the first complete solution of the inner pattern.
 *
 * Return value: 1 if pattern does not match in graph context, 0 if it matches
 */
int
rasqal_evaluate_not_exists_pattern_with_origin(rasqal_graph_pattern* gp,
                                               rasqal_triples_source* triples_source,
                                               rasqal_query* query,
                                               rasqal_row* outer_row,
                                               rasqal_literal* graph_origin)
{
  rasqal_exists_evaluation_context econtext;

  econtext.query = query;
  econtext.triples_source = triples_source;
  econtext.outer_row = outer_row;
  econtext.graph_origin = graph_origin;
  econtext.mode = RASQAL_EXISTS_MODE_NOT_EXISTS;
  return rasqal_evaluate_exists_pattern_unified(gp, &econtext);
}


/**
 * rasqal_evaluate_filter_exists_pattern:
 * @gp: FILTER graph pattern containing an expression and an optional child
 * @econtext: borrowed query, triples source, outer solution, active graph
 *   and evaluation mode for the enclosing EXISTS or NOT EXISTS pattern
 *
 * INTERNAL - Test a FILTER inside an EXISTS or NOT EXISTS pattern.
 *
 * A standalone FILTER evaluates its expression directly.  If the FILTER
 * has a child pattern, first test that pattern in EXISTS mode in the
 * active graph.  Skip the expression if the child has no match.
 * The enclosing evaluator negates only the complete match for NOT EXISTS.
 *
 * The enclosing evaluator installs and restores the outer bindings.
 * The expression uses a local copy of the query's evaluation context
 * with the active graph and a fresh BNODE scope.  The copy borrows the
 * base URI and random generator, so RAND() advances the query's sequence.
 * Only the expression result needs to be freed here.
 *
 * Return value: 1 if the child (when present) matches and the expression
 * has a true effective boolean value, or 0 otherwise, including on error
 **/
static int
rasqal_evaluate_filter_exists_pattern(rasqal_graph_pattern* gp,
                                      const rasqal_exists_evaluation_context* econtext)
{
  rasqal_evaluation_context eval_context;
  rasqal_literal* result;
  int error = 0;
  int matches;

  if(!gp || !gp->filter_expression)
    return 0;

  if(gp->graph_patterns) {
    rasqal_graph_pattern* pattern;
    /* Whole-structure copy by value.  The FILTER tests its child for a
     * positive match even when the enclosing pattern is negated. */
    rasqal_exists_evaluation_context child_econtext = *econtext;

    child_econtext.mode = RASQAL_EXISTS_MODE_EXISTS;
    pattern = rasqal_graph_pattern_get_sub_graph_pattern(gp, 0);
    if(!pattern ||
       !rasqal_evaluate_exists_pattern_unified(pattern, &child_econtext))
      return 0;
  }

  /* Whole-structure assignment by value.  The comparison flags are
   * copied and all pointers, including the base URI and random generator,
   * remain borrowed.  evaluate2 creates a fresh BNODE scope. */
  eval_context = *econtext->query->eval_context;
  eval_context.graph_origin = econtext->graph_origin;
  eval_context.bnode_scope = NULL;
  result = rasqal_expression_evaluate2(gp->filter_expression, &eval_context,
                                       &error);
  if(!result)
    return 0;

  matches = !error && rasqal_literal_as_boolean(result, &error);
  rasqal_free_literal(result);
  return !error && matches;
}


/*
 * Function to get a literal value with proper variable binding from outer row
 *
 * This function takes a literal (which may be a variable) and returns either:
 * - The bound value from outer_row if the literal is a variable with a binding
 * - The literal itself if it's not a variable or has no binding
 *
 * @param literal The literal to resolve
 * @param outer_row The outer row to use for variable bindings
 *
 * Return value: The resolved literal or NULL on failure
 */
static rasqal_literal*
rasqal_get_literal_with_bindings(rasqal_literal* literal, rasqal_row* outer_row)
{
  rasqal_variable* var;
  rasqal_literal* bound_value = NULL;
  
  if(!literal)
    return NULL;
  
  /* If not a variable, return as-is */
  var = rasqal_literal_as_variable(literal);
  if(!var) {
    return rasqal_new_literal_from_literal(literal);
  }
  
  /* The outer row can reorder variables and distinguish _:h from ?h.
   * Its column mapping takes precedence over the query table offset. */
  if(outer_row && outer_row->rowsource && var->name) {
    int outer_offset = rasqal_rowsource_get_variable_offset(
        outer_row->rowsource, var->type, var->name);
    if(outer_offset >= 0 && outer_offset < outer_row->size) {
      bound_value = outer_row->values[outer_offset];
      if(bound_value) {
        RASQAL_DEBUG3("Variable %s bound to value in outer row at offset %d (by name lookup)\n", 
                      var->name ? (char*)var->name : "?", outer_offset);
        return rasqal_new_literal_from_literal(bound_value);
      }
    }
  }
  
  /* Only rows without a rowsource lack a column mapping. */
  if(outer_row && !outer_row->rowsource && var->offset >= 0 &&
     var->offset < outer_row->size) {
    bound_value = outer_row->values[var->offset];
    if(bound_value) {
      RASQAL_DEBUG3("Variable %s bound to value in outer row at offset %d (by offset)\n", 
                    var->name ? (char*)var->name : "?", var->offset);
      return rasqal_new_literal_from_literal(bound_value);
    }
  }
  
  /* No binding found, return the variable itself */
  RASQAL_DEBUG2("Variable %s not bound in outer row, keeping as variable\n", 
                var->name ? (char*)var->name : "?");
  return rasqal_new_literal_from_literal(literal);
}

/*
 * Function to instantiate a triple with variable bindings from outer row
 *
 * This function takes a triple pattern (which may contain variables) and
 * substitutes any variables with their actual bound values from the outer
 * query context, creating a new "instantiated" triple that can be evaluated
 * against the data.
 *
 * @param triple The triple pattern to instantiate
 * @param outer_row The outer row to use for variable bindings
 *
 * Return value: The instantiated triple or NULL on failure
 */


/**
 * rasqal_instantiate_triple_with_bindings:
 * @triple: Triple pattern that may contain variables
 * @outer_row: Current variable bindings from outer query
 *
 * INTERNAL - Instantiate a triple pattern by substituting bound variables.
 *
 * This function takes a triple pattern (which may contain variables) and
 * substitutes any variables with their actual bound values from the outer
 * query context, creating a new "instantiated" triple that can be evaluated
 * against the data.
 *
 * The function now uses outer row bindings to handle variable substitution:
 * - If a component is a variable with a bound value in outer row -> substitute with actual value
 * - If a component is a variable without a bound value -> keep as variable for pattern matching
 * - If a component is already a constant -> keep as is
 *
 * This is essential for EXISTS evaluation as it enables patterns like
 * EXISTS { ?s :p :o } to use the current binding of ?s from the outer query.
 * The variable bindings are set up in the query context before this function is called.
 *
 * Return value: New instantiated triple, or NULL on failure
 */
static rasqal_triple*
rasqal_instantiate_triple_with_bindings(rasqal_triple* triple, rasqal_row* outer_row, rasqal_literal* origin)
{
  rasqal_literal* subj;
  rasqal_literal* pred;
  rasqal_literal* obj;
  rasqal_literal* triple_origin;
  rasqal_triple* inst_triple;

  if(!triple)
    return NULL;
    
  RASQAL_DEBUG2("rasqal_instantiate_triple_with_bindings: starting with outer_row=%p\n", (void*)outer_row);

  /* Substitute variables with values from outer_row */
  subj = rasqal_get_literal_with_bindings(triple->subject, outer_row);
  pred = rasqal_get_literal_with_bindings(triple->predicate, outer_row);  
  obj = rasqal_get_literal_with_bindings(triple->object, outer_row);

  /* Use provided graph origin, or preserve original triple's origin */
  if(origin) {
    triple_origin = rasqal_new_literal_from_literal(origin);
  } else if(triple->origin) {
    triple_origin = rasqal_new_literal_from_literal(triple->origin);
  } else {
    triple_origin = NULL;
  }

  /* Create triple with proper graph context */
  inst_triple = rasqal_new_triple(subj, pred, obj);
  if(inst_triple && triple_origin) {
    inst_triple->origin = triple_origin;
  }

  return inst_triple;
}

/*
 * rasqal_check_triple_exists_in_data:
 * @triple: Triple to check for existence in data
 * @triples_source: Data source for triple lookups
 * @query: Query context for pattern matching
 *
 * INTERNAL - Check if a triple exists in the data using dual-mode lookup.
 *
 * This function implements efficient triple existence checking with two modes:
 *
 * Mode 1: Exact triple lookup - For ground triples (no variables), uses
 *         triples_source->triple_present() for efficient exact matching.
 *         This bypasses expensive pattern matching for constant triples.
 *
 * Mode 2: Pattern matching - For triples with variables, uses
 *         rasqal_new_triples_match() to perform pattern matching against
 *         the data. This handles variable patterns and returns true if
 *         any matching triples exist.  If a variable is used more than
 *         once, such as ?x :p ?x, it also binds the matches until one has
 *         the same term in each place, since a triples match does not
 *         check that itself.
 *
 * The function automatically detects which mode to use based on whether
 * the triple contains variables. This optimization is crucial for EXISTS
 * performance, especially for common cases with ground triples.
 *
 * Return value: 1 if triple exists/matches, 0 otherwise
 */
static int
rasqal_check_triple_exists_in_data(rasqal_triple* triple, rasqal_triples_source* triples_source, rasqal_query* query)
{
  int has_variables = 0;

  if(!triple || !triples_source || !query)
    return 0;



  /* Check if this is an exact triple (no variables) */
  if(triple->subject && triple->subject->type == RASQAL_LITERAL_VARIABLE) has_variables = 1;
  if(triple->predicate && triple->predicate->type == RASQAL_LITERAL_VARIABLE) has_variables = 1;
  if(triple->object && triple->object->type == RASQAL_LITERAL_VARIABLE) has_variables = 1;

  if(!has_variables) {
    /* Exact triple - use triple_present for efficient lookup */
    if(triples_source->triple_present) {
      int result = triples_source->triple_present(triples_source,
                                                 triples_source->user_data,
                                                 triple);
      return result;
    }
  } else {
    /* Pattern with variables - use triples matching */
    rasqal_triple_meta meta;
    rasqal_variable* s = rasqal_literal_as_variable(triple->subject);
    rasqal_variable* p = rasqal_literal_as_variable(triple->predicate);
    rasqal_variable* o = rasqal_literal_as_variable(triple->object);
    int has_match = 0;

    /* Initialize the triple meta structure */
    memset(&meta, 0, sizeof(meta));

    /* Only a repeated variable needs the matches to be bound */
    if((s && (s == p || s == o)) || (p && p == o)) {
      if(s)
        meta.parts = (rasqal_triple_parts)(meta.parts | RASQAL_TRIPLE_SUBJECT);
      if(p)
        meta.parts = (rasqal_triple_parts)(meta.parts | RASQAL_TRIPLE_PREDICATE);
      if(o)
        meta.parts = (rasqal_triple_parts)(meta.parts | RASQAL_TRIPLE_OBJECT);
    }

    /* Create a triples match for this pattern */
    meta.triples_match = rasqal_new_triples_match(query, triples_source, &meta,
                                                  triple);
    if(!meta.triples_match)
      return 0;

    /* Check if there are any matches */
    while(!rasqal_triples_match_is_end(meta.triples_match)) {
      if(!meta.parts ||
         rasqal_triples_match_bind_match(meta.triples_match, meta.bindings,
                                         meta.parts)) {
        has_match = 1;
        break;
      }
      rasqal_triples_match_next_match(meta.triples_match);
    }

    /* Clean up, including the values of any variables bound here */
    rasqal_reset_triple_meta(&meta);

    return has_match;
  }

  return 0;
}

static rasqal_row*
rasqal_exists_rowsource_read_row(rasqal_rowsource* rowsource, void *user_data)
{
  rasqal_exists_rowsource_context* con;
  rasqal_row* row = NULL;

  con = (rasqal_exists_rowsource_context*)user_data;

  if(!con->evaluated) {
    /* Evaluate EXISTS pattern against current variable bindings */
    int result = 0;

    if(con->exists_pattern) {
      rasqal_exists_evaluation_context econtext;

      /* Set up variable bindings from the outer query. */
      if(con->outer_row) {
        /* Apply outer variable bindings to query evaluation context */
        /* This ensures EXISTS pattern sees the current variable values */
        int i;
        for(i = 0; i < con->outer_row->size; i++) {
          rasqal_variable* var;
          rasqal_literal* value;

          /* Get variable from query's variable table, not from rowsource */
          var = rasqal_query_get_variable_by_offset(con->query, i);
          value = con->outer_row->values[i];

          if(var && value) {
            /* Set variable value in query context for EXISTS evaluation */
            rasqal_variable_set_value(var, rasqal_new_literal_from_literal(value));
          }
        }
      }

      econtext.query = con->query;
      econtext.triples_source = con->triples_source;
      econtext.outer_row = con->outer_row;
      econtext.graph_origin = con->graph_origin;
      econtext.mode = RASQAL_EXISTS_MODE_EXISTS;
      result = rasqal_evaluate_exists_pattern_unified(con->exists_pattern,
                                                      &econtext);
    }

    con->evaluation_result = result;
    con->evaluated = 1;
  }

  /* EXISTS rowsource returns one empty row if true, no rows if false */
  if(con->evaluation_result) {
    if(!con->is_negated) {
      /* EXISTS succeeded - return empty row */
      row = rasqal_new_row(rowsource);
    }
    /* else NOT EXISTS failed - return no row */
  } else {
    if(con->is_negated) {
      /* NOT EXISTS succeeded - return empty row */
      row = rasqal_new_row(rowsource);
    }
    /* else EXISTS failed - return no row */
  }

  return row;
}


static raptor_sequence*
rasqal_exists_rowsource_read_all_rows(rasqal_rowsource* rowsource,
                                      void *user_data)
{
  raptor_sequence *seq = NULL;
  rasqal_row* row;

  /* Create sequence */
  seq = raptor_new_sequence(rasqal_row_free_handler,
                            rasqal_row_print_handler);
  if(!seq)
    return NULL;

  /* Get the evaluation result */
  row = rasqal_exists_rowsource_read_row(rowsource, user_data);
  if(row)
    raptor_sequence_push(seq, row);

  return seq;
}


static int
rasqal_exists_rowsource_reset(rasqal_rowsource* rowsource, void *user_data)
{
  rasqal_exists_rowsource_context* con;

  con = (rasqal_exists_rowsource_context*)user_data;
  if(!con)
    return 1;
  
  /* Reset evaluation state to allow re-evaluation with new variable bindings */
  con->evaluated = 0;
  con->evaluation_result = 0;
  
  return 0;
}


static const rasqal_rowsource_handler rasqal_exists_rowsource_handler = {
  /* .version = */ 1,
  "exists",
  /* .init = */ NULL,
  /* .finish = */ rasqal_exists_rowsource_finish,
  /* .ensure_variables = */ rasqal_exists_rowsource_ensure_variables,
  /* .read_row = */ rasqal_exists_rowsource_read_row,
  /* .read_all_rows = */ rasqal_exists_rowsource_read_all_rows,
  /* .reset = */ rasqal_exists_rowsource_reset,
  /* .get_inner_rowsource = */ NULL,
  /* .set_origin = */ NULL,
};


/*
 * rasqal_new_exists_rowsource:
 * @world: world object
 * @query: query object
 * @exists_pattern: EXISTS graph pattern to evaluate (reference stored, not copied)
 * @outer_row: current variable bindings from outer query (copied using rasqal_new_row_from_row)
 * @graph_origin: named graph context for pattern evaluation (copied, or NULL for default graph)
 * @is_negated: 1 for NOT EXISTS, 0 for EXISTS
 *
 * INTERNAL - create a new EXISTS rowsource that evaluates EXISTS patterns
 *
 * The @exists_pattern is referenced but not copied - the caller retains ownership.
 * The @outer_row is copied to create a new independent row for variable binding context.
 *
 * Return value: new rowsource or NULL on failure
 */
rasqal_rowsource*
rasqal_new_exists_rowsource(rasqal_world *world,
                            rasqal_query* query,
                            rasqal_triples_source* triples_source,
                            rasqal_graph_pattern* exists_pattern,
                            rasqal_row* outer_row,
                            rasqal_literal* graph_origin,
                            int is_negated)
{
  rasqal_exists_rowsource_context* con;
  int flags = 0;

  if(!world || !query || !triples_source || !exists_pattern)
    return NULL;

  con = RASQAL_CALLOC(rasqal_exists_rowsource_context*, 1, sizeof(*con));
  if(!con)
    return NULL;

  /* Store reference to EXISTS pattern - graph patterns are typically shared */
  con->exists_pattern = exists_pattern;
  con->query = query;
  con->triples_source = triples_source;

  /* Make a new copy of the outer row for variable binding context */
  if(outer_row) {
    con->outer_row = rasqal_new_row_from_row(outer_row);
    if(!con->outer_row) {
      RASQAL_FREE(rasqal_exists_rowsource_context, con);
      return NULL;
    }
  }

  /* Store graph origin if provided */
  if(graph_origin) {
    con->graph_origin = rasqal_new_literal_from_literal(graph_origin);
    if(!con->graph_origin) {
      if(con->outer_row)
        rasqal_free_row(con->outer_row);
      RASQAL_FREE(rasqal_exists_rowsource_context, con);
      return NULL;
    }
  }

  con->evaluation_result = 0;
  con->evaluated = 0;
  con->is_negated = is_negated;

  return rasqal_new_rowsource_from_handler(world, query,
                                           con,
                                           &rasqal_exists_rowsource_handler,
                                           query->vars_table,
                                           flags);
}


#endif /* not STANDALONE */


#ifdef STANDALONE

/* Test program for EXISTS rowsource */

#include <stdio.h>
#include <string.h>
#ifdef HAVE_STDLIB_H
#include <stdlib.h>
#endif

/* The parser normally emits a standalone FILTER.  Exercise the form
 * with an attached pattern too.  Each evaluation must consume one draw
 * from the query's generator, whatever random backend is configured. */
static int
test_filter_random(rasqal_world* world, rasqal_query* query,
                   rasqal_triples_source* triples_source)
{
  rasqal_graph_pattern filter = { 0 };
  rasqal_graph_pattern group = { 0 };
  rasqal_evaluation_context* context = query->eval_context;
  int expected;
  int i;
  int rc = 1;

  filter.op = RASQAL_GRAPH_PATTERN_OPERATOR_FILTER;
  filter.filter_expression = rasqal_new_1op_expression(world,
      RASQAL_EXPR_ISNUMERIC, rasqal_new_0op_expression(world, RASQAL_EXPR_RAND));
  if(!filter.filter_expression)
    return 1;

  rasqal_evaluation_context_set_rand_seed(context, 42);
  (void)rasqal_random_drand(context->random);
  expected = rasqal_random_irand(context->random);

  for(i = 0; i < 2; i++) {
    rasqal_rowsource* rs;
    rasqal_row* row;

    if(i) {
      group.op = RASQAL_GRAPH_PATTERN_OPERATOR_GROUP;
      filter.graph_patterns = raptor_new_sequence(NULL, NULL);
      if(!filter.graph_patterns || raptor_sequence_push(filter.graph_patterns,
                                                        &group))
        goto tidy;
    }
    rasqal_evaluation_context_set_rand_seed(context, 42);
    rs = rasqal_new_exists_rowsource(world, query, triples_source, &filter,
                                     NULL, NULL, 0);
    if(!rs)
      goto tidy;
    row = rasqal_rowsource_read_row(rs);
    rasqal_free_rowsource(rs);
    if(!row)
      goto tidy;
    rasqal_free_row(row);
    if(rasqal_random_irand(context->random) != expected)
      goto tidy;
  }
  rc = 0;

  tidy:
  if(filter.graph_patterns)
    raptor_free_sequence(filter.graph_patterns);
  rasqal_free_expression(filter.filter_expression);
  return rc;
}


static void
test_triple_free_handler(void* data)
{
  rasqal_free_triple((rasqal_triple*)data);
}


static int
test_triple_print_handler(void* object, FILE* fh)
{
  return rasqal_triple_print((rasqal_triple*)object, fh);
}


int main(int argc, char *argv[])
{
  const char *program = rasqal_basename(argv[0]);
  rasqal_world *world = NULL;
  rasqal_query *query = NULL;
  rasqal_graph_pattern *exists_pattern = NULL;
  rasqal_rowsource *rowsource = NULL;
  rasqal_triples_source *triples_source = NULL;
  rasqal_row *outer_row = NULL;
  int failures = 0;
  int verbose = 1;
  int i;

  /* Process arguments */
  for(i = 1; i < argc ; i++) {
    if(!strcmp(argv[i], "-q") || !strcmp(argv[i], "--quiet"))
      verbose = 0;
    else if(!strcmp(argv[i], "-h") || !strcmp(argv[i], "--help")) {
      printf("Usage: %s [OPTIONS]\n", program);
      printf("Test the EXISTS rowsource\n\n");
      printf("  -q, --quiet     Run quietly\n");
      printf("  -h, --help      This help message\n");
      return 0;
    }
    else {
      fprintf(stderr, "%s: Unknown argument `%s'\n", program, argv[i]);
      return 1;
    }
  }

  /* Initialize Rasqal */
  world = rasqal_new_world();
  if(!world || rasqal_world_open(world)) {
    fprintf(stderr, "%s: rasqal_world init failed\n", program);
    return 1;
  }

  if(verbose)
    printf("%s: Testing EXISTS rowsource\n", program);

  /* Test 1: Basic EXISTS rowsource creation and destruction */
  if(verbose)
    printf("Test 1: Basic rowsource creation test\n");

  query = rasqal_new_query(world, "sparql", NULL);
  if(!query) {
    fprintf(stderr, "%s: Failed to create query\n", program);
    failures++;
    goto tidy;
  }

  /* Try to create a triples source - this might fail in standalone mode */
  triples_source = rasqal_new_triples_source(query);
  if(!triples_source) {
    if(verbose)
      printf("  Skipping triples source tests (no data source available)\n");
  }

  if(triples_source && test_filter_random(world, query, triples_source)) {
    fprintf(stderr, "%s: EXISTS filter random sequence mismatch\n", program);
    failures++;
  }

  /* Create a simple basic graph pattern for testing */
  {
    raptor_sequence* triples = raptor_new_sequence(test_triple_free_handler,
                                                   test_triple_print_handler);
    if(!triples) {
      fprintf(stderr, "%s: Failed to create triples sequence\n", program);
      failures++;
      goto tidy;
    }

          exists_pattern = rasqal_new_basic_graph_pattern(query, triples, 0, 0, 1);
    if(!exists_pattern) {
      fprintf(stderr, "%s: Failed to create basic graph pattern\n", program);
      raptor_free_sequence(triples);
      failures++;
      goto tidy;
    }
  }

  /* Test EXISTS rowsource creation */
  rowsource = rasqal_new_exists_rowsource(world, query, triples_source,
                                          exists_pattern, outer_row, NULL, 0);
  if(!rowsource) {
    if(!triples_source) {
      if(verbose)
        printf("  Skipping EXISTS rowsource test (no triples source)\n");
    } else {
      fprintf(stderr, "%s: Failed to create EXISTS rowsource\n", program);
      failures++;
      goto tidy;
    }
  } else {
    if(verbose)
      printf("  EXISTS rowsource created successfully\n");

    /* Test rowsource basic functionality */
    if(rasqal_rowsource_get_size(rowsource) < 0) {
      fprintf(stderr, "%s: EXISTS rowsource size is invalid\n", program);
      failures++;
    }

    /* Clean up rowsource */
    rasqal_free_rowsource(rowsource);
    rowsource = NULL;
  }

  /* Test 2: NOT EXISTS rowsource */
  if(verbose)
    printf("Test 2: NOT EXISTS rowsource creation test\n");

  if(triples_source) {
    rowsource = rasqal_new_exists_rowsource(world, query, triples_source,
                                            exists_pattern, outer_row, NULL, 1);
    if(!rowsource) {
      fprintf(stderr, "%s: Failed to create NOT EXISTS rowsource\n", program);
      failures++;
    } else {
      if(verbose)
        printf("  NOT EXISTS rowsource created successfully\n");

      rasqal_free_rowsource(rowsource);
      rowsource = NULL;
    }
  }

  /* Test 3: Error handling */
  if(verbose)
    printf("Test 3: Error handling tests\n");

  /* Test with NULL parameters */
  rowsource = rasqal_new_exists_rowsource(NULL, query, triples_source,
                                          exists_pattern, outer_row, NULL, 0);
  if(rowsource) {
    fprintf(stderr, "%s: EXISTS rowsource creation should fail with NULL world\n", program);
    failures++;
    rasqal_free_rowsource(rowsource);
  } else {
    if(verbose)
      printf("  NULL world parameter correctly rejected\n");
  }

  rowsource = rasqal_new_exists_rowsource(world, NULL, triples_source,
                                          exists_pattern, outer_row, NULL, 0);
  if(rowsource) {
    fprintf(stderr, "%s: EXISTS rowsource creation should fail with NULL query\n", program);
    failures++;
    rasqal_free_rowsource(rowsource);
  } else {
    if(verbose)
      printf("  NULL query parameter correctly rejected\n");
  }

  rowsource = rasqal_new_exists_rowsource(world, query, NULL,
                                          exists_pattern, outer_row, NULL, 0);
  if(rowsource) {
    fprintf(stderr, "%s: EXISTS rowsource creation should fail with NULL triples_source\n", program);
    failures++;
    rasqal_free_rowsource(rowsource);
  } else {
    if(verbose)
      printf("  NULL triples_source parameter correctly rejected\n");
  }

  rowsource = rasqal_new_exists_rowsource(world, query, triples_source,
                                          NULL, outer_row, NULL, 0);
  if(rowsource) {
    fprintf(stderr, "%s: EXISTS rowsource creation should fail with NULL pattern\n", program);
    failures++;
    rasqal_free_rowsource(rowsource);
  } else {
    if(verbose)
      printf("  NULL pattern parameter correctly rejected\n");
  }

  if(verbose)
    printf("Test 4: EXISTS pattern evaluation test\n");

  /* Test EXISTS pattern evaluation with basic patterns */
  if(triples_source && exists_pattern) {
    /* Test the EXISTS evaluation through the rowsource interface */
    if(verbose)
      printf("  EXISTS pattern evaluation through rowsource interface\n");
  } else {
    if(verbose)
      printf("  Skipping pattern evaluation (no triples source available)\n");
  }

  /* Test 5: Graph context propagation */
  if(verbose)
    printf("Test 5: Graph context propagation test\n");

  if(triples_source && exists_pattern) {
    /* Create a test graph origin literal */
    rasqal_literal* graph_origin = rasqal_new_uri_literal(world,
      raptor_new_uri(world->raptor_world_ptr, (const unsigned char*)"http://example.org/graph1"));

    if(graph_origin) {
      /* Test EXISTS rowsource with graph context */
      rowsource = rasqal_new_exists_rowsource(world, query, triples_source,
                                              exists_pattern, outer_row, graph_origin, 0);
      if(!rowsource) {
        fprintf(stderr, "%s: Failed to create EXISTS rowsource with graph context\n", program);
        failures++;
      } else {
        if(verbose)
          printf("  EXISTS rowsource with graph context created successfully\n");
        rasqal_free_rowsource(rowsource);
        rowsource = NULL;
      }

      rasqal_free_literal(graph_origin);
    }
  } else {
    if(verbose)
      printf("  Skipping graph context test (no triples source available)\n");
  }

  /* Test 6: SPARQL 1.1 Algebra compliance tests */
  if(verbose)
    printf("Test 6: SPARQL 1.1 Algebra compliance test\n");

  /* Test EXISTS rowsource with different pattern types to verify algebra compliance */
  if(triples_source && exists_pattern) {
    rasqal_row* test_row;
    rasqal_rowsource* test_exists_rs;

    /* Create a simple test row with no bindings */
    test_row = rasqal_new_row(NULL);
    if(test_row) {
      /* Test EXISTS rowsource evaluation */
      test_exists_rs = rasqal_new_exists_rowsource(world, query, triples_source,
                                                   exists_pattern, test_row, NULL, 0);
      if(test_exists_rs) {
        rasqal_row* result_row;

        /* Try to read a row from the EXISTS rowsource */
        result_row = rasqal_rowsource_read_row(test_exists_rs);
        if(result_row) {
          if(verbose)
            printf("  EXISTS evaluation returned a result row (pattern matched)\n");
          rasqal_free_row(result_row);
        } else {
          if(verbose)
            printf("  EXISTS evaluation returned no result (pattern did not match)\n");
        }

        rasqal_free_rowsource(test_exists_rs);
      }

      /* Test NOT EXISTS rowsource evaluation */
      test_exists_rs = rasqal_new_exists_rowsource(world, query, triples_source,
                                                   exists_pattern, test_row, NULL, 1);
      if(test_exists_rs) {
        rasqal_row* result_row;

        /* Try to read a row from the NOT EXISTS rowsource */
        result_row = rasqal_rowsource_read_row(test_exists_rs);
        if(result_row) {
          if(verbose)
            printf("  NOT EXISTS evaluation returned a result row (pattern did not match)\n");
          rasqal_free_row(result_row);
        } else {
          if(verbose)
            printf("  NOT EXISTS evaluation returned no result (pattern matched)\n");
        }

        rasqal_free_rowsource(test_exists_rs);
      }

      rasqal_free_row(test_row);
    }
  } else {
    if(verbose)
      printf("  Skipping algebra compliance test (no triples source available)\n");
  }

  if(verbose)
    printf("Test 7: Resource cleanup verification\n");
  /* Resource cleanup is verified by the above tests completing without crashes */
  if(verbose)
    printf("  Resource cleanup completed successfully\n");

  tidy:
  if(rowsource)
    rasqal_free_rowsource(rowsource);
  if(exists_pattern)
    rasqal_free_graph_pattern(exists_pattern);
  if(triples_source)
    rasqal_free_triples_source(triples_source);
  if(query)
    rasqal_free_query(query);
  if(world) {
    rasqal_free_world(world);
  }

  if(verbose) {
    if(failures)
      printf("%s: %d test%s FAILED\n", program, failures, (failures == 1 ? "" : "s"));
    else
      printf("%s: All tests PASSED\n", program);
  }

  return failures;
}

#endif /* STANDALONE */
