/* -*- Mode: c; c-basic-offset: 2 -*-
 *
 * rasqal_query_results_compare.h - Private query results comparison API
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

#ifndef RASQAL_QUERY_RESULTS_COMPARE_H
#define RASQAL_QUERY_RESULTS_COMPARE_H

#include <rasqal.h>

/**
 * rasqal_compare_blank_node_strategy:
 * @RASQAL_COMPARE_BLANK_NODE_MATCH_ANY: blank nodes match any other blank node
 * @RASQAL_COMPARE_BLANK_NODE_MATCH_ID: blank nodes must have same ID to match
 * @RASQAL_COMPARE_BLANK_NODE_MATCH_STRUCTURE: blank nodes match based on structural similarity
 *
 * Strategies for handling blank nodes in comparison
 */
typedef enum {
  RASQAL_COMPARE_BLANK_NODE_MATCH_ANY,
  RASQAL_COMPARE_BLANK_NODE_MATCH_ID,
  RASQAL_COMPARE_BLANK_NODE_MATCH_STRUCTURE
} rasqal_compare_blank_node_strategy;

/**
 * rasqal_graph_comparison_options:
 * @signature_threshold: signature complexity threshold for algorithm selection
 * @max_search_time: maximum search time in seconds (integer)
 * @incremental_mode: use incremental comparison for large graphs
 * @signature_cache_size: signature cache size
 *
 * Advanced options for graph comparison algorithms
 */
typedef struct {
  int signature_threshold;
  int max_search_time;
  int incremental_mode;
  size_t signature_cache_size;
} rasqal_graph_comparison_options;

/**
 * rasqal_query_results_compare_options:
 * @order_sensitive: whether to consider result order (default: false)
 * @blank_node_strategy: how to handle blank nodes (default: RASQAL_COMPARE_BLANK_NODE_MATCH_ANY)
 * @literal_comparison_flags: flags for literal comparison (default: RASQAL_COMPARE_XQUERY)
 * @max_differences: maximum number of differences to report (default: 10)
 * @custom_compare_user_data: user data for custom comparison functions
 * @graph_comparison_options: advanced graph comparison options
 * Options for query results comparison
 */
typedef struct {
  int order_sensitive;
  rasqal_compare_blank_node_strategy blank_node_strategy;
  int literal_comparison_flags;
  int max_differences;
  void* custom_compare_user_data;
  rasqal_graph_comparison_options* graph_comparison_options;
} rasqal_query_results_compare_options;


/**
 * rasqal_query_results_compare_difference:
 * @description: description of the difference
 * @expected: expected value (NULL if not applicable)
 * @actual: actual value (NULL if not applicable)
 *
 * Simple string difference structure
 */
typedef struct {
  char* description;
  char* expected;    /* NULL if not applicable */
  char* actual;      /* NULL if not applicable */
} rasqal_query_results_compare_difference;

/**
 * rasqal_query_results_compare_triple_difference:
 * @description: description of the difference
 * @expected_triple: expected triple (NULL if not applicable)
 * @actual_triple: actual triple (NULL if not applicable)
 *
 * Triple difference structure
 */
typedef struct {
  char* description;
  raptor_statement* expected_triple;  /* NULL if not applicable */
  raptor_statement* actual_triple;    /* NULL if not applicable */
} rasqal_query_results_compare_triple_difference;


/**
 * rasqal_query_results_compare_result:
 * @equal: whether the results are equal
 * @differences_count: number of string differences found
 * @triple_differences_count: number of triple differences found
 * @differences: array of string differences
 * @triple_differences: array of triple differences
 * @differences_size: size of differences array
 * @triple_differences_size: size of triple_differences array
 * @error_message: error message if comparison failed
 *
 * Result of query results comparison
 */
typedef struct {
  int equal;
  int differences_count;
  int triple_differences_count;
  rasqal_query_results_compare_difference* differences;
  rasqal_query_results_compare_triple_difference* triple_differences;
  int differences_size;
  int triple_differences_size;
  char* error_message;
} rasqal_query_results_compare_result;

/**
 * rasqal_query_results_compare:
 *
 * Query results comparison context
 */
typedef struct rasqal_query_results_compare_s rasqal_query_results_compare;

/* Constructor and destructor */
rasqal_query_results_compare*
rasqal_new_query_results_compare(rasqal_world* world,
                                 rasqal_query_results* first_results,
                                 rasqal_query_results* second_results);

void
rasqal_free_query_results_compare(rasqal_query_results_compare* compare);

/* Configuration */
int
rasqal_query_results_compare_set_options(rasqal_query_results_compare* compare,
                                         rasqal_query_results_compare_options* options);

/* Comparison execution */
rasqal_query_results_compare_result*
rasqal_query_results_compare_execute(rasqal_query_results_compare* compare);

void
rasqal_free_query_results_compare_result(rasqal_query_results_compare_result* result);

void
rasqal_query_results_compare_options_init(rasqal_query_results_compare_options* options);

int
rasqal_query_results_compare_add_difference(rasqal_query_results_compare* compare,
                                           const char* description,
                                           const char* expected,
                                           const char* actual);

int
rasqal_query_results_compare_add_triple_difference(rasqal_query_results_compare* compare,
                                                  const char* description,
                                                  raptor_statement* expected_triple,
                                                  raptor_statement* actual_triple);

void
rasqal_graph_comparison_options_init(rasqal_graph_comparison_options* options);

#endif /* RASQAL_QUERY_RESULTS_COMPARE_H */
