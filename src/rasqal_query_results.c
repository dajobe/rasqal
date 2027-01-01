/* -*- Mode: c; c-basic-offset: 2 -*-
 *
 * rasqal_query_results.c - Rasqal RDF Query Results
 *
 * Copyright (C) 2003-2009, David Beckett http://www.dajobe.org/
 * Copyright (C) 2003-2005, University of Bristol, UK http://www.bristol.ac.uk/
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
 * SECTION:section-query_results
 * @section_id: rasqal-section-query-results
 * @title: Query Results
 * @short_description: Query results as variable bindings, boolean or RDF graphs.
 *
 * A query results object is only ever constructed by the internal
 * query engine evaluating a #rasqal_query with rasqal_query_execute().
 * It provides interface to the multiple types of result supported.
 *
 * There are a large set of methods for returning all or parts of a
 * variable binding query result including the names, values or
 * individuals.  A boolean result is straightforward to get with
 * rasqal_query_results_get_boolean() and an RDF graph returns a
 * sequence of raptor triples that can be easily passed to the Raptor
 * library for serializing to a syntax.
 */

#ifdef RASQAL_SERVICE_ALLOC_TEST
raptor_sequence* rasqal_result_sequence_new(raptor_data_free_handler,
                                            raptor_data_print_handler);
int rasqal_result_sequence_push(raptor_sequence*, rasqal_row*);
#else
#define rasqal_result_sequence_new raptor_new_sequence
#define rasqal_result_sequence_push raptor_sequence_push
#endif

#if !defined(STANDALONE) || defined(RASQAL_INTERNAL_FUNCTIONS)
static void
rasqal_raptor_statement_free_handler(void* data)
{
  raptor_free_statement((raptor_statement*)data);
}


static int
rasqal_raptor_statement_print_handler(void* object, FILE* fh)
{
  return raptor_statement_print((const raptor_statement*)object, fh);
}
#endif

#ifndef STANDALONE

/*
 *
 * Query Results Class Internals
 *
 * This class provides the abstraction for query results in different
 * forms.  The forms can be either a sequence of variable bindings,
 * set of RDF triples, boolean value or a syntax.
 *
 * Query results can be created as a result of a #rasqal_query
 * execution using rasqal_query_execute() or as an independent result
 * set constructed from a query results syntax such as the SPARQL XML
 * results format via the #rasqal_query_results_formatter class.
 *
 * The query results constructor rasqal_new_query_results() takes
 * a world to use, an optional query, the type of result as well
 * as a variable table to operate on.  If the query is given, then
 * that is used to handle limit, offset and triple construction,
 * otherwise the result set is standalone and not associated with
 * a query.
 *
 * The variables table is used for the variables that will appear in
 * the result rows in the result set.  The query results module does
 * not own any variable information, all API calls are delegated to
 * the variables table.
 * 
 * If the rasqal_new_query_results_from_query_execution() is used to
 * make a query results from a query structure via executing the
 * query, it initialises a execution engine via the
 * #rasqal_query_execution_factory 'execute_init' factory method.
 * This method also determines whether the entire results need to be
 * (or a requested to be) obtained in one go, and if so, they are
 * done during construction.
 *
 * The user API to getting query results is primarily to get variable
 * bindings - a sequence of variable:value (also called #rasqal_row
 * internally), RDF triples, a boolean value or a syntax.  
 *
 * The variable bindings are generated from the execution engine by
 * retrieving #rasqal_row either one-by-one using the get_row method
 * or getting the entire result at once with the get_all_rows method.
 *
 * In the case of getting the entire result the rows are stored as a
 * sqeuence inside the #rasqal_query_results and returned one-by-one
 * from there, respecting any limit and offset.
 *
 * The RDF triples and boolean value results are generated from the
 * variable bindings (#rasqal_row) inside this class.  The underlying
 * execution engine only knows about rows.
 *
 * The class also handles several other results-specific methods such
 * as getting variable binding names, values by name, counts of
 * number of results, writing a query results as a syntax (in a
 * simple fashion), read a query results from a syntax.
 */

static int rasqal_query_results_execute_and_store_results(rasqal_query_results* query_results);
static void rasqal_query_results_update_query_bindings(rasqal_query_results* query_results, rasqal_query *query);


/*
 * A query result for some query
 */
struct rasqal_query_results_s {
  rasqal_world* world;

  /* type of query result (bindings, boolean, graph or syntax) */
  rasqal_query_results_type type;
  
  /* non-0 if have read all (variable binding) results */
  int finished;

  /* non-0 if query has been executed */
  int executed;

  /* non 0 if query had fatal error and cannot return results */
  int failed;

  /* query that this was executed over */
  rasqal_query* query;

  /* how many (variable bindings) results found so far */
  int result_count;

  /* execution data for execution engine. owned by this object */
  void* execution_data;

  /* current row of results */
  rasqal_row* row;

  /* boolean ASK result >0 true, 0 false or -1 uninitialised */
  int ask_result;

  /* boolean: non-0 to store query results rather than lazy eval */
  int store_results;

  /* current triple in the sequence of triples 'constructs' or -1 */
  int current_triple_result;

  /* constructed triple result - shared and updated for each triple */
  raptor_statement result_triple;

  /* sequence of raptor_statement* if @has_triples is set, otherwise of
   * rasqal_row*.  The stored results of executing any query are rows, also
   * for CONSTRUCT and DESCRIBE, so the result type does not tell which. */
  raptor_sequence* results_sequence;

  /* non-0 if @results_sequence is the triples of a loaded graph */
  int has_triples;

  /* size of result row fields:
   * row->results, row->values
   */
  int size;

  /* Execution engine used here */
  const rasqal_query_execution_factory* execution_factory;

  /* Variables table for variables in result rows */
  rasqal_variables_table* vars_table;

  /* non-0 if @vars_table has been initialized from first row */
  int vars_table_init;

  /* NOW() value for all of this execution.  Rows may be evaluated after
   * other executions start, so each call into the execution engine that
   * can evaluate expressions sets world->execution_now to this and
   * restores the previous value afterwards. */
  struct timeval now;
};
    

int
rasqal_init_query_results(void)
{
  return 0;
}


void
rasqal_finish_query_results(void)
{
}


/**
 * rasqal_new_query_results2:
 * @world: rasqal world object
 * @query: query object (or NULL)
 * @type: query results (expected) type
 * 
 * Constructor - create a new query results set
 *
 * The @query may be NULL for result set objects that are standalone
 * and not attached to any particular query
 *
 * Return value: a new query result object or NULL on failure
 **/
rasqal_query_results*  
rasqal_new_query_results2(rasqal_world* world,
                          rasqal_query* query,
                          rasqal_query_results_type type)
{
  rasqal_query_results* query_results;
    
  RASQAL_ASSERT_OBJECT_POINTER_RETURN_VALUE(world, rasqal_world, NULL);

  query_results = RASQAL_CALLOC(rasqal_query_results*, 1, sizeof(*query_results));
  if(!query_results)
    return NULL;
  
  query_results->vars_table = rasqal_new_variables_table(world);
  if(!query_results->vars_table) {
    RASQAL_FREE(rasqal_query_results, query_results);
    return NULL;
  }

  query_results->world = world;
  query_results->type = type;
  query_results->finished = 0;
  query_results->executed = 0;
  query_results->failed = 0;
  query_results->query = query;
  query_results->result_count = 0;
  query_results->execution_data = NULL;
  query_results->row = NULL;
  query_results->ask_result = -1; 
  query_results->store_results = 0; 
  query_results->current_triple_result = -1;

  /* initialize static query_results->result_triple */
  raptor_statement_init(&query_results->result_triple, world->raptor_world_ptr);

  query_results->results_sequence = NULL;
  query_results->size = 0;

  return query_results;
}


/**
 * rasqal_new_query_results:
 * @world: rasqal world object
 * @query: query object (or NULL)
 * @type: query results (expected) type
 * @vars_table: This parameter is *IGNORED*
 *
 * Constructor - create a new query results set
 *
 * @Deprecated for rasqal_new_query_results2() that loses the unused argument.
 *
 * The @query may be NULL for result set objects that are standalone
 * and not attached to any particular query
 *
 * Return value: a new query result object or NULL on failure
 **/
rasqal_query_results*
rasqal_new_query_results(rasqal_world* world,
                         rasqal_query* query,
                         rasqal_query_results_type type,
                         rasqal_variables_table* vars_table)
{
  return rasqal_new_query_results2(world, query, type);
}


/* Get the sequence to add the triples of a loaded graph to, or NULL on
 * failure or if there are stored rows, which cannot be mixed with triples. */
static raptor_sequence*
rasqal_query_results_get_triple_sequence(rasqal_query_results* query_results)
{
  if(!query_results->results_sequence) {
    query_results->results_sequence = raptor_new_sequence(rasqal_raptor_statement_free_handler,
                                                         rasqal_raptor_statement_print_handler);
    query_results->has_triples = (query_results->results_sequence != NULL);
  }

  return query_results->has_triples ? query_results->results_sequence : NULL;
}


/* Statement handler for loading graphs into query results */
static void
rasqal_query_results_statement_handler(void *user_data,
                                       raptor_statement *statement)
{
  rasqal_query_results* query_results = (rasqal_query_results*)user_data;
  raptor_sequence* triples;
  raptor_statement* copied_triple;

  if(!query_results || !statement)
    return;

  if(query_results->type != RASQAL_QUERY_RESULTS_GRAPH)
    return;

  triples = rasqal_query_results_get_triple_sequence(query_results);
  if(!triples)
    return;

  copied_triple = raptor_statement_copy(statement);
  if(copied_triple)
    raptor_sequence_push(triples, copied_triple);
}


/**
 * rasqal_new_query_results_from_string:
 * @world: rasqal world object
 * @type: query results (expected) type; typically #RASQAL_QUERY_RESULTS_BINDINGS
 * @base_uri: base URI of query results format (or NULL)
 * @string: query results string
 * @string_len: length of @string (or 0 to calculate it here)
 *
 * Constructor - create a new query results set from a results format string
 *
 * Return value: a new query result object or NULL on failure
 **/
rasqal_query_results*
rasqal_new_query_results_from_string(rasqal_world* world,
                                     rasqal_query_results_type type,
                                     raptor_uri* base_uri,
                                     const char* string,
                                     size_t string_len)
{
  int rc;
  raptor_iostream* iostr = NULL;
  rasqal_query_results_formatter* formatter = NULL;
  rasqal_query_results* results = NULL;
  raptor_world *raptor_world_ptr;
  const char* formatter_name;
  const unsigned char* id = NULL;

  RASQAL_ASSERT_OBJECT_POINTER_RETURN_VALUE(world, rasqal_world, NULL);
  RASQAL_ASSERT_OBJECT_POINTER_RETURN_VALUE(string, const char*, NULL);

  if(!string_len)
    string_len = strlen(string);

  raptor_world_ptr = rasqal_world_get_raptor(world);

  results = rasqal_new_query_results2(world, NULL, type);
  if(!results)
    goto failed;

  iostr = raptor_new_iostream_from_string(raptor_world_ptr,
                                          RASQAL_GOOD_CAST(void*, string),
                                          string_len);
  if(!iostr)
    goto failed;

  if(type == RASQAL_QUERY_RESULTS_GRAPH) {
    if(rasqal_query_results_load_graph_iostream(results, "turtle", iostr,
                                                base_uri))
      goto failed;
  } else {
    /* For bindings and other result types, use query results formatters */
    if(base_uri)
      id = raptor_uri_as_string(base_uri);

    formatter_name =
      rasqal_world_guess_query_results_format_name(world,
                                                   base_uri,
                                                   NULL /* mime_type */,
                                                   RASQAL_GOOD_CAST(const unsigned char*, string),
                                                   string_len,
                                                   id);
    
    formatter = rasqal_new_query_results_formatter(world,
                                                   formatter_name,
                                                   NULL /* mime type */,
                                                   NULL /* uri */);
    if(!formatter)
      goto failed;

    rc = rasqal_query_results_formatter_read(world, iostr, formatter,
                                             results, base_uri);
    if(rc)
      goto failed;
  }

  /* success */
  goto tidy;

  failed:
  if(results)
    rasqal_free_query_results(results);
  results = NULL;

  tidy:
  if(formatter)
    rasqal_free_query_results_formatter(formatter);

  if(iostr)
    raptor_free_iostream(iostr);

  return results;
}


/**
 * rasqal_query_results_execute_with_engine:
 * @query_results: the #rasqal_query_results object
 * @engine: execution factory
 * @store_results: non-0 to store query results
 *
 * INTERNAL - Create a new query results set executing a prepared query with the given execution engine
 *
 * return value: non-0 on failure
 **/
int
rasqal_query_results_execute_with_engine(rasqal_query_results* query_results,
                                         const rasqal_query_execution_factory* engine,
                                         int store_results)
{
  int rc = 0;
  size_t ex_data_size;
  rasqal_query* query;
  struct timeval* previous_now;
  struct timeval* now;
  

  RASQAL_ASSERT_OBJECT_POINTER_RETURN_VALUE(query_results, rasqal_query_results, 1);
  
  query = query_results->query;
  
  if(!query) {
    /* No query associated - this can happen for results created from string parsing */
    return 0;
  }
  
  if(query->prepare_failed)
    return 1;

  /* Earlier results keep their own failed flag, so an error in a previous
   * execution must not stop this one. */
  query->failed = 0;
  query->execution_count++;

  query_results->execution_factory = engine;
  
  /* set executed flag early to enable cleanup on error */
  query_results->executed = 1;

  /* DISTINCT filters rows incrementally, so LIMIT can stop the input. */
  query_results->store_results = (store_results ||
                                  rasqal_query_get_order_conditions_sequence(query));
  
  ex_data_size = query_results->execution_factory->execution_data_size;
  if(ex_data_size > 0) {
    query_results->execution_data = RASQAL_CALLOC(void*, 1, ex_data_size);

    if(!query_results->execution_data)
      return 1;
  } else
    query_results->execution_data = NULL;

  /* Update the current datetime once per query execution.  This may be
   * called while another execution is being evaluated. */
  previous_now = query->world->execution_now;
  query->world->execution_now = NULL;
  rasqal_world_reset_now(query->world);
  now = rasqal_world_get_now_timeval(query->world);
  if(now)
    query_results->now = *now;
  query->world->execution_now = previous_now;
  if(!now) {
    query_results->failed = 1;
    return 1;
  }
  
  if(query_results->execution_factory->execute_init) {
    rasqal_engine_error execution_error = RASQAL_ENGINE_OK;
    int execution_flags = 0;

    if(query_results->store_results)
      execution_flags |= 1;

    query->world->execution_now = &query_results->now;
    rc = query_results->execution_factory->execute_init(query_results->execution_data, query, query_results, execution_flags, &execution_error);
    query->world->execution_now = previous_now;

    if(rc || execution_error != RASQAL_ENGINE_OK) {
      query_results->failed = 1;
      return 1;
    }
  }

#ifdef RASQAL_DEBUG
  if(rasqal_get_debug_level() >= 2) {
    RASQAL_DEBUG1("After execute_init, query is now:\n");
    rasqal_query_print(query, stderr);
  }
#endif

  /* Choose either to execute all now and store OR do it on demand (lazy) */
  if(query_results->store_results)
    rc = rasqal_query_results_execute_and_store_results(query_results);

  return rc;
}


/**
 * rasqal_free_query_results:
 * @query_results: #rasqal_query_results object
 *
 * Destructor - destroy a rasqal_query_results.
 *
 **/
void
rasqal_free_query_results(rasqal_query_results* query_results)
{
  rasqal_query* query;

  if(!query_results)
    return;

  query = query_results->query;

  if(query_results->executed) {
    if(query_results->execution_factory->execute_finish) {
      rasqal_engine_error execution_error = RASQAL_ENGINE_OK;

      query_results->execution_factory->execute_finish(query_results->execution_data, &execution_error);
      /* ignoring failure of execute_finish */
    }
  }

  if(query_results->execution_data)
    RASQAL_FREE(rasqal_engine_execution_data, query_results->execution_data);

  if(query_results->row)
    rasqal_free_row(query_results->row);

  if(query_results->results_sequence)
    raptor_free_sequence(query_results->results_sequence);

  /* free terms owned by static query_results->result_triple */
  raptor_free_statement(&query_results->result_triple);

  if(query_results->vars_table)
    rasqal_free_variables_table(query_results->vars_table);

  if(query)
    rasqal_query_remove_query_result(query, query_results);

  RASQAL_FREE(rasqal_query_results, query_results);
}


/**
 * rasqal_query_results_get_query:
 * @query_results: #rasqal_query_results object
 *
 * Get thq query associated with this query result
 * 
 * Return value: shared pointer to query object
 **/
rasqal_query*
rasqal_query_results_get_query(rasqal_query_results* query_results)
{
  RASQAL_ASSERT_OBJECT_POINTER_RETURN_VALUE(query_results, rasqal_query_results, NULL);

  return query_results->query;
}


/**
 * rasqal_query_results_get_type:
 * @query_results: #rasqal_query_results object
 *
 * Get query results type
 * 
 * Return value: non-0 if true
 **/
rasqal_query_results_type
rasqal_query_results_get_type(rasqal_query_results* query_results)
{
  RASQAL_ASSERT_OBJECT_POINTER_RETURN_VALUE(query_results, rasqal_query_results, (rasqal_query_results_type)0);

  return query_results->type;
}


static const char* const rasqal_query_results_type_labels[RASQAL_QUERY_RESULTS_LAST + 1] = {
  "Bindings",
  "Boolean",
  "Graph",
  "Syntax",
  "Unknown"
};



/**
 * rasqal_query_results_type_label:
 * @type: #rasqal_query_results_type type
 *
 * Get a label for a query results type
 *
 * Return value: label or NULL on failure (invalid type)
 **/
const char*
rasqal_query_results_type_label(rasqal_query_results_type type)
{
  if(type > RASQAL_QUERY_RESULTS_LAST)
    type = RASQAL_QUERY_RESULTS_UNKNOWN;

  return rasqal_query_results_type_labels[RASQAL_GOOD_CAST(int, type)];
}


/**
 * rasqal_query_results_is_bindings:
 * @query_results: #rasqal_query_results object
 *
 * Test if rasqal_query_results is variable bindings format.
 * 
 * Return value: non-0 if true
 **/
int
rasqal_query_results_is_bindings(rasqal_query_results* query_results)
{
  RASQAL_ASSERT_OBJECT_POINTER_RETURN_VALUE(query_results, rasqal_query_results, 0);

  return (query_results->type == RASQAL_QUERY_RESULTS_BINDINGS);
}


/**
 * rasqal_query_results_is_boolean:
 * @query_results: #rasqal_query_results object
 *
 * Test if rasqal_query_results is boolean format.
 * 
 * Return value: non-0 if true
 **/
int
rasqal_query_results_is_boolean(rasqal_query_results* query_results)
{
  RASQAL_ASSERT_OBJECT_POINTER_RETURN_VALUE(query_results, rasqal_query_results, 0);

  return (query_results->type == RASQAL_QUERY_RESULTS_BOOLEAN);
}
 

/**
 * rasqal_query_results_is_graph:
 * @query_results: #rasqal_query_results object
 *
 * Test if rasqal_query_results is RDF graph format.
 * 
 * Return value: non-0 if true
 **/
int
rasqal_query_results_is_graph(rasqal_query_results* query_results)
{
  RASQAL_ASSERT_OBJECT_POINTER_RETURN_VALUE(query_results, rasqal_query_results, 0);

  return (query_results->type == RASQAL_QUERY_RESULTS_GRAPH);
}


/**
 * rasqal_query_results_is_syntax:
 * @query_results: #rasqal_query_results object
 *
 * Test if the rasqal_query_results is a syntax.
 *
 * Many of the query results may be formatted as a syntax using the
 * #rasqal_query_formatter class however this function returns true
 * if a syntax result was specifically requested.
 * 
 * Return value: non-0 if true
 **/
int
rasqal_query_results_is_syntax(rasqal_query_results* query_results)
{
  RASQAL_ASSERT_OBJECT_POINTER_RETURN_VALUE(query_results, rasqal_query_results, 0);

  return (query_results->type == RASQAL_QUERY_RESULTS_SYNTAX);
}


/**
 * rasqal_query_check_limit_offset_core:
 * @result_offset: offset to check
 * @limit: limit
 * @offset: offset
 *
 * INTERNAL - Check the result_offset is in the limit and offset range if any.
 *
 * Return value: before range -1, in range 0, after range 1
 */
int
rasqal_query_check_limit_offset_core(int result_offset,
                                     int limit,
                                     int offset)
{
  if(result_offset < 0)
    return -1;

  if(!limit)
    return 1;

  if(offset > 0) {
    /* offset */
    if(result_offset <= offset)
      return -1;
    
    if(limit >= 0) {
      /* offset and limit */
      if(result_offset - offset > limit) {
        return 1;
      }
    }
    
  } else if(limit >= 0) {
    /* limit */
    if(result_offset > limit) {
      return 1;
    }
  }

  return 0;
}


/**
 * rasqal_query_check_limit_offset:
 * @query_results: query results object
 * @result_offset: offset to check
 *
 * INTERNAL - Check the query result count is in the limit and offset range if any.
 *
 * Return value: before range -1, in range 0, after range 1
 */
int
rasqal_query_check_limit_offset(rasqal_query* query,
                                int result_offset)
{
  int limit;
  int offset;
  
  if(!query)
    return 0;

  if(result_offset < 0)
    return -1;

  limit = rasqal_query_get_limit(query);

  /* Ensure ASK queries never do more than one result */
  if(query->verb == RASQAL_QUERY_VERB_ASK)
    limit = 1;

  offset = rasqal_query_get_offset(query);
  
  return rasqal_query_check_limit_offset_core(result_offset, limit, offset);
}


/**
 * rasqal_query_results_get_row_from_saved:
 * @query_results: Query results to execute
 *
 * INTERNAL - Get next result row from a stored query result sequence
 *
 * Return value: result row or NULL if finished or failed
 */
static rasqal_row*
rasqal_query_results_get_row_from_saved(rasqal_query_results* query_results)
{
  rasqal_query* query = query_results->query;
  int size;
  rasqal_row* row = NULL;
  
  size = raptor_sequence_size(query_results->results_sequence);
  
  while(1) {
    int check;
    
    if(query_results->result_count >= size) {
      query_results->finished = 1;
      break;
    }
    
    query_results->result_count++;
    
    check = rasqal_query_check_limit_offset(query, query_results->result_count);
    
    /* finished if beyond result range */
    if(check > 0) {
      query_results->finished = 1;
      query_results->result_count--;
      break;
    }
    
    /* continue if before start of result range */
    if(check < 0)
      continue;
    
    /* else got result */
    row = (rasqal_row*)raptor_sequence_get_at(query_results->results_sequence,
                                              query_results->result_count - 1);
    
    if(row) {
      row = rasqal_new_row_from_row(row);
      
      /* stored results may not be canonicalized yet - do it lazily */
      rasqal_row_to_nodes(row);

      query_results->row = row;
      
      if(query && query->constructs)
        rasqal_query_results_update_query_bindings(query_results, query);
    }
    break;
  }
  
  return row;
}


/**
 * rasqal_query_results_ensure_have_row_internal:
 * @query_results: #rasqal_query_results query_results
 *
 * INTERNAL - Ensure there is a row in the query results by getting it from the generator/stored list
 *
 * If one already is held, nothing is done.  It is assumed
 * that @query_results is not NULL and the query is neither finished
 * nor failed.
 *
 * Return value: non-0 if failed or results exhausted
 **/
static int
rasqal_query_results_ensure_have_row_internal(rasqal_query_results* query_results)
{
  /* already have row */
  if(query_results->row)
    return 0;
  
  if(query_results->results_sequence) {
    query_results->row = rasqal_query_results_get_row_from_saved(query_results);
  } else if(!query_results->finished && query_results->execution_factory &&
            query_results->execution_factory->get_row) {
    rasqal_engine_error execution_error = RASQAL_ENGINE_OK;
    struct timeval* previous_now = query_results->world->execution_now;

    /* handle limit/offset for incremental get_row() */
    while(1) {
      int check = rasqal_query_check_limit_offset(query_results->query,
                                                  query_results->result_count + 1);

      /* Asking for one more distinct row can scan the entire remaining input. */
      if(check > 0)
        break;

      query_results->world->execution_now = &query_results->now;
      query_results->row = query_results->execution_factory->get_row(query_results->execution_data, &execution_error);
      query_results->world->execution_now = previous_now;
      if(execution_error == RASQAL_ENGINE_FAILED) {
        query_results->failed = 1;
        break;
      }

      if(execution_error != RASQAL_ENGINE_OK)
        break;

      query_results->result_count++;
      
      /* continue if before start of result range */
      if(check < 0) {
        /* empty row because continuing */
        rasqal_free_row(query_results->row); query_results->row = NULL;
        continue;
      }

      /* got a row */
      break;

    } /* end while */
    
  }
  
  if(query_results->row) {
    rasqal_row_to_nodes(query_results->row);
    query_results->size = query_results->row->size;
  } else
    query_results->finished = 1;

  if(!query_results->vars_table_init) {
    /* Build variables table once, from first row or from query projection */
    int i;

    query_results->vars_table_init = 1;

    if(query_results->row) {
      /* Get variables from the first row */
      for(i = 0; 1; i++) {
        rasqal_variable* v;

        v = rasqal_row_get_variable_by_offset(query_results->row, i);
        if(!v)
          break;

        v = rasqal_variables_table_add2(query_results->vars_table,
                                        v->type,
                                        v->name, /* name len */ 0,
                                        /* value */ NULL);
        rasqal_free_variable(v);
      }
    } else if(query_results->query) {
      /* No rows - get variables from query projection for empty results */
      raptor_sequence* vars_seq;
      
      vars_seq = rasqal_query_get_bound_variable_sequence(query_results->query);
      if(vars_seq) {
        for(i = 0; i < raptor_sequence_size(vars_seq); i++) {
          rasqal_variable* v;
          
          v = (rasqal_variable*)raptor_sequence_get_at(vars_seq, i);
          if(!v)
            break;
          
          v = rasqal_variables_table_add2(query_results->vars_table,
                                          v->type,
                                          v->name, /* name len */ 0,
                                          /* value */ NULL);
          rasqal_free_variable(v);
        }
        query_results->size = raptor_sequence_size(vars_seq);
      }
    } else {
      /* Standalone results retain the header even with no rows. */
      query_results->size = rasqal_variables_table_get_named_variables_count(
          query_results->vars_table);
    }
  }

  /* A CONSTRUCT template reads the query variables.  Evaluating groups
   * leaves values there for variables that the row does not bind. */
  if(query_results->row && query_results->query &&
     query_results->query->constructs &&
     rasqal_solution_modifier_is_grouped(query_results->query->modifier))
    rasqal_query_results_update_query_bindings(query_results,
                                               query_results->query);

  return (query_results->row == NULL);
}


/**
 * rasqal_query_results_get_current_row:
 * @query_results: query results object
 *
 * INTERNAL - Get the current query result as a row of values
 *
 * The returned row is shared and owned by query_results
 *
 * Return value: result row or NULL on failure
 */
rasqal_row*
rasqal_query_results_get_current_row(rasqal_query_results* query_results)
{
  if(!query_results || query_results->failed || query_results->finished)
    return NULL;
  
  if(!rasqal_query_results_is_bindings(query_results))
    return NULL;

  /* ensure we have a row */
  rasqal_query_results_ensure_have_row_internal(query_results);

  return query_results->row;
}


/**
 * rasqal_query_results_get_count:
 * @query_results: #rasqal_query_results query_results
 *
 * Get number of bindings so far.
 * 
 * Return value: number of bindings found so far or < 0 on failure
 **/
int
rasqal_query_results_get_count(rasqal_query_results* query_results)
{
  rasqal_query* query;
  int offset = -1;

  RASQAL_ASSERT_OBJECT_POINTER_RETURN_VALUE(query_results, rasqal_query_results, -1);

  if(query_results->failed)
    return -1;

  if(!rasqal_query_results_is_bindings(query_results))
    return -1;

  query = query_results->query;

  if(query)
    offset = rasqal_query_get_offset(query);

  if(offset > 0)
    return query_results->result_count > offset ?
           query_results->result_count - offset : 0;
  else
    return query_results->result_count;
}


/*
 * rasqal_query_results_next_internal:
 * @query_results: #rasqal_query_results query_results
 *
 * INTERNAL - Move to the next result without query verb type checking
 * 
 * Return value: non-0 if failed or results exhausted
 **/
static int
rasqal_query_results_next_internal(rasqal_query_results* query_results)
{
  if(query_results->failed || query_results->finished)
    return 1;
  
  /* Remove any current row */
  if(query_results->row) {
    rasqal_free_row(query_results->row);
    query_results->row = NULL;
  }

  /* Now try to get a new one */
  return rasqal_query_results_ensure_have_row_internal(query_results);
}


/**
 * rasqal_query_results_next:
 * @query_results: #rasqal_query_results query_results
 *
 * Move to the next result.
 * 
 * Return value: non-0 if failed or results exhausted
 **/
int
rasqal_query_results_next(rasqal_query_results* query_results)
{
  RASQAL_ASSERT_OBJECT_POINTER_RETURN_VALUE(query_results, rasqal_query_results, 1);

  if(!rasqal_query_results_is_bindings(query_results))
    return 1;

  return rasqal_query_results_next_internal(query_results);
}


/**
 * rasqal_query_results_finished:
 * @query_results: #rasqal_query_results query_results
 *
 * Find out if binding results are exhausted.
 * 
 * Return value: non-0 if results are finished or query failed
 **/
int
rasqal_query_results_finished(rasqal_query_results* query_results)
{
  RASQAL_ASSERT_OBJECT_POINTER_RETURN_VALUE(query_results, rasqal_query_results, 1);

  if(query_results->failed || query_results->finished)
    return 1;
  
  if(!rasqal_query_results_is_bindings(query_results))
    return 1;

  /* need to have at least tried to get a row once */
  if(!query_results->failed && !query_results->finished)
    rasqal_query_results_ensure_have_row_internal(query_results);
  
  return (query_results->failed || query_results->finished);
}


/**
 * rasqal_query_results_rewind:
 * @query_results: #rasqal_query_results query_results
 *
 * Rewind stored query results to start
 *
 * This requires rasqal_query_set_store_results() to be called before
 * query execution.
 * 
 * Return value: non-0 if rewinding is not available because the
 * results are not stored or the results failed
 **/
int
rasqal_query_results_rewind(rasqal_query_results* query_results)
{
  int size;
  int limit = -1;
  int offset = -1;
  rasqal_query* query;
  
  RASQAL_ASSERT_OBJECT_POINTER_RETURN_VALUE(query_results, rasqal_query_results, 1);

  /* Failed results remain failed.  Stored rows do not depend on whether
   * another execution of the same query failed. */
  if(query_results->failed || !query_results->results_sequence)
    return 1;

  size = raptor_sequence_size(query_results->results_sequence);

  /* This may be NULL for a static query result.  The modifiers and template
   * of a query do not apply to the triples of a loaded graph. */
  query = query_results->has_triples ? NULL : query_results->query;

  if(query) {
    limit = rasqal_query_get_limit(query);
    offset = rasqal_query_get_offset(query);
  }
  
  /* reset to first result */
  if(query_results->row) {
    rasqal_free_row(query_results->row);
    query_results->row = NULL;
  }
  query_results->finished = (size == 0);
  query_results->current_triple_result = -1;
  
  if(query && !limit)
    query_results->finished = 1;
  
  if(!query_results->finished) {
    /* Reset to first result, index-1 into sequence of results */
    query_results->result_count = 0;
    
    /* skip past any OFFSET */
    if(query && offset > 0) {
      query_results->result_count += offset;
      
      if(query_results->result_count >= size)
        query_results->finished = 1;
    }
    
  }

    
  if(query_results->finished)
    query_results->result_count = 0;
  else {
    if(query && query->constructs)
      rasqal_query_results_update_query_bindings(query_results, query);
  }

  return 0;
}


/**
 * rasqal_query_results_get_bindings:
 * @query_results: #rasqal_query_results query_results
 * @names: pointer to an array of binding names (or NULL)
 * @values: pointer to an array of binding value #rasqal_literal (or NULL)
 *
 * Get all binding names, values for current result.
 * 
 * If names is not NULL, it is set to the address of a shared array
 * of names of the bindings (an output parameter).  These names
 * are shared and must not be freed by the caller
 *
 * If values is not NULL, it is set to the address of a shared array
 * of #rasqal_literal* binding values.  These values are shaerd
 * and must not be freed by the caller.
 * 
 * Return value: non-0 if the assignment failed
 **/
int
rasqal_query_results_get_bindings(rasqal_query_results* query_results,
                                  const unsigned char ***names, 
                                  rasqal_literal ***values)
{
  rasqal_row* row;

  RASQAL_ASSERT_OBJECT_POINTER_RETURN_VALUE(query_results, rasqal_query_results, 1);

  if(!rasqal_query_results_is_bindings(query_results))
    return 1;
  
  row = rasqal_query_results_get_current_row(query_results);

  if(!row) {
      query_results->finished = 1;
      return 0;
  }

  if(names)
    *names = rasqal_variables_table_get_names(query_results->vars_table);
  
  if(values)
    *values = row->values;
    
  return 0;
}


/**
 * rasqal_query_results_get_binding_value:
 * @query_results: #rasqal_query_results query_results
 * @offset: offset of binding name into array of known names
 *
 * Get one binding value for the current result.
 * 
 * Return value: a pointer to a shared #rasqal_literal binding value or NULL on failure
 **/
rasqal_literal*
rasqal_query_results_get_binding_value(rasqal_query_results* query_results, 
                                       int offset)
{
  rasqal_row* row;
  
  RASQAL_ASSERT_OBJECT_POINTER_RETURN_VALUE(query_results, rasqal_query_results, NULL);
  
  if(!rasqal_query_results_is_bindings(query_results))
    return NULL;
  
  if(offset < 0 || offset > query_results->size-1)
    return NULL;

  row = rasqal_query_results_get_current_row(query_results);
  if(row)
    return row->values[offset];

  query_results->finished = 1;
  return NULL;
}


/**
 * rasqal_query_results_get_binding_name:
 * @query_results: #rasqal_query_results query_results
 * @offset: offset of binding name into array of known names
 *
 * Get binding name for the current result.
 * 
 * Return value: a pointer to a shared copy of the binding name or NULL on failure
 **/
const unsigned char*
rasqal_query_results_get_binding_name(rasqal_query_results* query_results, 
                                      int offset)
{
  rasqal_variable* v;

  RASQAL_ASSERT_OBJECT_POINTER_RETURN_VALUE(query_results, rasqal_query_results, NULL);
  
  if(!rasqal_query_results_is_bindings(query_results)) 
    return NULL;
  
  /* Ensure variables table is initialized (may happen even with no rows) */
  rasqal_query_results_ensure_have_row_internal(query_results);
  
  v = rasqal_variables_table_get(query_results->vars_table, offset);
  if(!v)
    return NULL;
  
  return v->name;
}


/**
 * rasqal_query_results_get_binding_value_by_name:
 * @query_results: #rasqal_query_results query_results
 * @name: variable name
 *
 * Get one binding value for a given name in the current result.
 * 
 * Return value: a pointer to a shared #rasqal_literal binding value or NULL on failure
 **/
rasqal_literal*
rasqal_query_results_get_binding_value_by_name(rasqal_query_results* query_results,
                                               const unsigned char *name)
{
  rasqal_row* row;
  rasqal_variable* v;

  RASQAL_ASSERT_OBJECT_POINTER_RETURN_VALUE(query_results, rasqal_query_results, NULL);
  RASQAL_ASSERT_OBJECT_POINTER_RETURN_VALUE(name, char*, NULL);
  
  if(!rasqal_query_results_is_bindings(query_results))
    return NULL;
  
  row = rasqal_query_results_get_current_row(query_results);
  if(!row)
    return NULL;
  
  v = rasqal_variables_table_get_by_name(query_results->vars_table, 
                                         RASQAL_VARIABLE_TYPE_NORMAL, name);
  if(!v)
    return NULL;

  return row->values[v->offset];
}


/**
 * rasqal_query_results_get_bindings_count:
 * @query_results: #rasqal_query_results query_results
 *
 * Get the number of bound variables in the result.
 * 
 * Return value: <0 if failed or results exhausted
 **/
int
rasqal_query_results_get_bindings_count(rasqal_query_results* query_results)
{
  RASQAL_ASSERT_OBJECT_POINTER_RETURN_VALUE(query_results, rasqal_query_results, -1);

  if(query_results->failed)
    return -1;
  
  if(!rasqal_query_results_is_bindings(query_results))
    return -1;

  /* ensures an attempt is made to get at least 1 row */
  rasqal_query_results_ensure_have_row_internal(query_results);
  
  return query_results->failed ? -1 : query_results->size;
}


static unsigned char*
rasqal_prefix_id(int prefix_id, const unsigned char *string)
{
  int tmpid = prefix_id;
  unsigned char* buffer;
  size_t length = strlen(RASQAL_GOOD_CAST(const char*, string)) + 4;  /* "r" +... + "q" +... \0 */

  while(tmpid /= 10)
    length++;
  
  buffer = RASQAL_MALLOC(unsigned char*, length);
  if(!buffer)
    return NULL;
  
  sprintf(RASQAL_GOOD_CAST(char*, buffer), "r%dq%s", prefix_id, string);
  
  return buffer;
}


static raptor_term*
rasqal_literal_to_result_term(rasqal_query_results* query_results,
                              rasqal_literal* l)
{
  rasqal_literal* nodel;
  raptor_term* t = NULL;
  unsigned char *nodeid;
  
  nodel = rasqal_literal_as_node(l);
  if(!nodel)
    return NULL;

  switch(nodel->type) {
    case RASQAL_LITERAL_URI:
      t = raptor_new_term_from_uri(query_results->world->raptor_world_ptr,
                                   nodel->value.uri);
      break;
      
    case RASQAL_LITERAL_BLANK:
      if(l->type == RASQAL_LITERAL_BLANK) {
        /* original was a genuine blank node not a variable with a
         * blank node value so make a new one every result, not every triple
         */
        nodeid = rasqal_prefix_id(query_results->result_count,
                                  nodel->string);
      } else {
        nodeid = RASQAL_MALLOC(unsigned char*, nodel->string_len + 1);
        if(nodeid)
          memcpy(nodeid, nodel->string, nodel->string_len + 1);
      }

      if(nodeid)
        l = rasqal_new_simple_literal(query_results->world,
                                      RASQAL_LITERAL_BLANK,
                                      nodeid);

      if(!nodeid || !l)
        goto done;
      
      t = raptor_new_term_from_blank(query_results->world->raptor_world_ptr,
                                     nodeid);
      rasqal_free_literal(l);
      break;
      
    case RASQAL_LITERAL_STRING:
      t = rasqal_new_term_from_string_literal(query_results->world, nodel);
      break;
      
    case RASQAL_LITERAL_QNAME:
    case RASQAL_LITERAL_PATTERN:
    case RASQAL_LITERAL_XSD_STRING:
    case RASQAL_LITERAL_BOOLEAN:
    case RASQAL_LITERAL_INTEGER:
    case RASQAL_LITERAL_DOUBLE:
    case RASQAL_LITERAL_FLOAT:
    case RASQAL_LITERAL_VARIABLE:
    case RASQAL_LITERAL_DECIMAL:
    case RASQAL_LITERAL_DATE:
    case RASQAL_LITERAL_DATETIME:
    case RASQAL_LITERAL_UDT:
    case RASQAL_LITERAL_INTEGER_SUBTYPE:
      /* QNames should be gone by the time expression eval happens
       * Everything else is removed by rasqal_literal_as_node() above. 
       */
      
    case RASQAL_LITERAL_UNKNOWN:
    default:
      break;
  }
  
  
  done:
  if(nodel)
    rasqal_free_literal(nodel);

  return t;
}


/**
 * rasqal_query_results_get_triple:
 * @query_results: #rasqal_query_results query_results
 *
 * Get the current triple in the result.
 *
 * The return value is a shared #raptor_statement.
 * 
 * Return value: #raptor_statement or NULL if failed or results exhausted
 **/
raptor_statement*
rasqal_query_results_get_triple(rasqal_query_results* query_results)
{
  rasqal_query* query;
  rasqal_triple *t;
  raptor_statement *rs = NULL;
  
  RASQAL_ASSERT_OBJECT_POINTER_RETURN_VALUE(query_results, rasqal_query_results, NULL);

 if(query_results->failed || query_results->finished)
    return NULL;
  
  if(!rasqal_query_results_is_graph(query_results))
    return NULL;

  /* If this is a loaded graph, read from results_sequence */
  if(query_results->has_triples) {
    int size = raptor_sequence_size(query_results->results_sequence);
    if(query_results->current_triple_result < 0)
      query_results->current_triple_result = 0;
    if(query_results->current_triple_result >= size) {
      query_results->finished = 1;
      return NULL;
    }
    return (raptor_statement*)raptor_sequence_get_at(query_results->results_sequence,
                                                    query_results->current_triple_result);
  }

  query = query_results->query;
  if(!query)
    return NULL;

  if(query->verb == RASQAL_QUERY_VERB_DESCRIBE)
    return NULL;

 
  /* ensure we have a row to work on */
  if(rasqal_query_results_ensure_have_row_internal(query_results))
    return NULL;

  while(1) {
    int skip = 0;

    if(query_results->current_triple_result < 0)
      query_results->current_triple_result = 0;

    t = (rasqal_triple*)raptor_sequence_get_at(query->constructs,
                                               query_results->current_triple_result);
    if(!t) {
      /* Empty CONSTRUCT template: there are no triples to return */
      query_results->finished = 1;
      return NULL;
    }

    rs = &query_results->result_triple;

    raptor_statement_clear(rs);

    rs->subject = rasqal_literal_to_result_term(query_results, t->subject);
    if(!rs->subject || rs->subject->type == RAPTOR_TERM_TYPE_LITERAL) {
      rasqal_log_warning_simple(query_results->world,
                                RASQAL_WARNING_LEVEL_BAD_TRIPLE,
                                &query->locator,
                                "Triple with non-RDF subject term skipped");
      skip = 1;
    } else {
      rs->predicate = rasqal_literal_to_result_term(query_results, t->predicate);
      if(!rs->predicate || rs->predicate->type != RAPTOR_TERM_TYPE_URI) {
        rasqal_log_warning_simple(query_results->world,
                                  RASQAL_WARNING_LEVEL_BAD_TRIPLE,
                                  &query->locator,
                                  "Triple with non-RDF predicate term skipped");
        skip = 1;
      } else {
        rs->object = rasqal_literal_to_result_term(query_results, t->object);
        if(!rs->object) {
          rasqal_log_warning_simple(query_results->world,
                                    RASQAL_WARNING_LEVEL_BAD_TRIPLE,
                                    &query->locator,
                                    "Triple with non-RDF object term skipped");
          skip = 1;
        } 
      }
    }

    if(!skip)
      /* got triple, return it */
      break;

    /* Have to move to next triple internally */
    if(rasqal_query_results_next_triple(query_results)) {
      /* end of results or failed */
      rs = NULL;
      break;
    }
  }
  
  return rs;
}


/**
 * rasqal_query_results_next_triple:
 * @query_results: #rasqal_query_results query_results
 *
 * Move to the next triple result.
 * 
 * Return value: non-0 if failed or results exhausted
 **/
int
rasqal_query_results_next_triple(rasqal_query_results* query_results)
{
  rasqal_query* query;
  int rc = 0;
  
  RASQAL_ASSERT_OBJECT_POINTER_RETURN_VALUE(query_results, rasqal_query_results, 1);

  if(query_results->failed || query_results->finished)
    return 1;
  
  if(!rasqal_query_results_is_graph(query_results))
    return 1;

  /* Advance within loaded graph results sequence */
  if(query_results->has_triples) {
    int size = raptor_sequence_size(query_results->results_sequence);
    if(++query_results->current_triple_result >= size) {
      query_results->finished = 1;
      return 1;
    }
    return 0;
  }

  query = query_results->query;
  if(!query)
    return 1;

  if(query->verb == RASQAL_QUERY_VERB_DESCRIBE)
    return 1;
  
  if(++query_results->current_triple_result >= raptor_sequence_size(query->constructs)) {
    if(rasqal_query_results_next_internal(query_results))
      return 1;
    
    query_results->current_triple_result = -1;
  }

  return rc;
}


/**
 * rasqal_query_results_get_boolean:
 * @query_results: #rasqal_query_results query_results
 *
 * Get boolean query result.
 *
 * The return value is only meaningful if this is a boolean
 * query result - see rasqal_query_results_is_boolean()
 *
 * Return value: boolean query result - >0 is true, 0 is false, <0 on error
 */
int
rasqal_query_results_get_boolean(rasqal_query_results* query_results)
{
  RASQAL_ASSERT_OBJECT_POINTER_RETURN_VALUE(query_results, rasqal_query_results, -1);

  if(query_results->failed)
    return -1;
  
  if(!rasqal_query_results_is_boolean(query_results))
    return -1;
  
  if(query_results->ask_result >= 0)
    return query_results->ask_result;

  rasqal_query_results_ensure_have_row_internal(query_results);
  if(query_results->failed)
    return -1;
  
  query_results->ask_result = (query_results->result_count > 0) ? 1 : 0;
  query_results->finished = 1;
  
  return query_results->ask_result;
}


/**
 * rasqal_query_results_set_boolean:
 * @query_results: #rasqal_query_results query_results
 * @value: boolean value
 *
 * INTERNAL - Set boolean query result value.
 *
 * Return value: boolean query result - >0 is true, 0 is false, <0 on error
 */
int
rasqal_query_results_set_boolean(rasqal_query_results* query_results, int value)
{
  RASQAL_ASSERT_OBJECT_POINTER_RETURN_VALUE(query_results, rasqal_query_results, -1);

  if(query_results->failed)
    return -1;

  if(!rasqal_query_results_is_boolean(query_results))
    return -1;

  query_results->finished = 1;
  query_results->ask_result = value;
  return 0;
}


/**
 * rasqal_query_results_write:
 * @iostr: #raptor_iostream to write the query to
 * @results: #rasqal_query_results query results format
 * @name: format name (or NULL)
 * @mime_type: format mime type (or NULL)
 * @format_uri: #raptor_uri describing the format to write (or NULL for default)
 * @base_uri: #raptor_uri base URI of the output format
 *
 * Write the query results to an iostream in a format.
 * 
 * This uses the #rasqal_query_results_formatter class and the
 * rasqal_query_results_formatter_write() method to perform the
 * formatting.
 *
 * The format is found as described for
 * rasqal_new_query_results_formatter().  The default format is used
 * only if @name, @mime_type and @format_uri are all NULL; it is a
 * failure if @mime_type is the only one given and matches no format.
 *
 * Note that after calling this method, the query results will be
 * empty and rasqal_query_results_finished() will return true (non-0)
 *
 * See rasqal_world_get_query_results_format_description() for obtaining the
 * supported format names, mime_types and URIs at run time.
 *
 * Return value: non-0 on failure
 **/
int
rasqal_query_results_write(raptor_iostream *iostr,
                           rasqal_query_results* results,
                           const char *name,
                           const char *mime_type,
                           raptor_uri *format_uri,
                           raptor_uri *base_uri)
{
  rasqal_query_results_formatter *formatter;
  int status;
  
  RASQAL_ASSERT_OBJECT_POINTER_RETURN_VALUE(iostr, raptor_iostream, 1);
  RASQAL_ASSERT_OBJECT_POINTER_RETURN_VALUE(results, rasqal_query_results, 1);

  if(results->failed)
    return 1;

  formatter = rasqal_new_query_results_formatter(results->world, 
                                                 name, mime_type,
                                                 format_uri);
  if(!formatter)
    return 1;

  status = rasqal_query_results_formatter_write(iostr, formatter,
                                                results, base_uri);

  rasqal_free_query_results_formatter(formatter);
  return status;
}


/**
 * rasqal_query_results_read:
 * @iostr: #raptor_iostream to read the query from
 * @results: #rasqal_query_results query results format
 * @name: format name (or NULL)
 * @mime_type: format mime type (or NULL)
 * @format_uri: #raptor_uri describing the format to read (or NULL for default)
 * @base_uri: #raptor_uri base URI of the input format
 *
 * Read the query results from an iostream in a format.
 * 
 * This uses the #rasqal_query_results_formatter class
 * and the rasqal_query_results_formatter_read() method
 * to perform the formatting.
 *
 * The format is found as described for
 * rasqal_new_query_results_formatter().  The default format is used
 * only if @name, @mime_type and @format_uri are all NULL; it is a
 * failure if @mime_type is the only one given and matches no format.
 *
 * See rasqal_world_get_query_results_format_description() for
 * obtaining the supported format URIs at run time.
 *
 * Return value: non-0 on failure
 **/
int
rasqal_query_results_read(raptor_iostream *iostr,
                          rasqal_query_results* results,
                          const char *name,
                          const char *mime_type,
                          raptor_uri *format_uri,
                          raptor_uri *base_uri)
{
  rasqal_query_results_formatter *formatter;
  int status;
  
  RASQAL_ASSERT_OBJECT_POINTER_RETURN_VALUE(iostr, raptor_iostream, 1);
  RASQAL_ASSERT_OBJECT_POINTER_RETURN_VALUE(results, rasqal_query_results, 1);

  if(results->failed)
    return 1;

  formatter = rasqal_new_query_results_formatter(results->world,
                                                 name, mime_type,
                                                 format_uri);
  if(!formatter)
    return 1;

  status = rasqal_query_results_formatter_read(results->world, iostr, formatter,
                                               results, base_uri);

  rasqal_free_query_results_formatter(formatter);
  return status;
}


/**
 * rasqal_query_results_load_graph_iostream:
 * @query_results: query results object
 * @name: rdf graph format name (or NULL to guess)
 * @iostr: iostream to read from
 * @base_uri: base URI for reading from stream (or NULL)
 *
 * Append an RDF graph from an iostream. On failure, discard only the
 * triples added by this call.
 *
 * This fails if @query_results has the stored results of a query.
 *
 * Return value: non-0 on failure
 */
int
rasqal_query_results_load_graph_iostream(rasqal_query_results* query_results,
                                         const char* name,
                                         raptor_iostream* iostr,
                                         raptor_uri* base_uri)
{
  raptor_parser* parser;
  int initial_size;
  int rc;

  RASQAL_ASSERT_OBJECT_POINTER_RETURN_VALUE(query_results, rasqal_query_results, 1);
  RASQAL_ASSERT_OBJECT_POINTER_RETURN_VALUE(iostr, raptor_iostream, 1);

  if(!rasqal_query_results_is_graph(query_results))
    return 1;

  /* Stored rows cannot be mixed with triples */
  if(query_results->results_sequence && !query_results->has_triples)
    return 1;

  if(name) {
    if(!raptor_world_is_parser_name(query_results->world->raptor_world_ptr, name)) {
      rasqal_log_error_simple(query_results->world, RAPTOR_LOG_LEVEL_ERROR,
                              /* locator */ NULL,
                              "Invalid rdf syntax name %s ignored",
                              name);
      name = NULL;
    }
  }

  if(!name)
    name = "guess";

  parser = raptor_new_parser(query_results->world->raptor_world_ptr, name);
  if(!parser)
    return 1;

  raptor_parser_set_statement_handler(parser, query_results,
                                      rasqal_query_results_statement_handler);

  initial_size = query_results->results_sequence ?
                 raptor_sequence_size(query_results->results_sequence) : 0;
  rc = rasqal_parse_rdf_iostream(query_results->world, parser, iostr, base_uri);

  raptor_free_parser(parser);

  if(rc && query_results->results_sequence) {
    raptor_sequence* triples = query_results->results_sequence;
    while(raptor_sequence_size(triples) > initial_size)
      raptor_free_statement((raptor_statement*)raptor_sequence_pop(triples));
  }

  return rc;
}


int
rasqal_query_results_ensure_row_sequence(rasqal_query_results* results)
{
  /* The triples of a loaded graph cannot be mixed with rows */
  if(results->results_sequence)
    return results->has_triples;

  results->results_sequence = rasqal_result_sequence_new(
      rasqal_row_free_handler,
      rasqal_row_print_handler);
  results->result_count = 0;
  return !results->results_sequence;
}


/**
 * rasqal_query_results_add_row:
 * @query_results: query results object
 * @row: query result row
 *
 * Add a query result row to the sequence of result rows
 *
 * Return value: non-0 on failure
 */
int
rasqal_query_results_add_row(rasqal_query_results* query_results,
                             rasqal_row* row)
{
  RASQAL_ASSERT_OBJECT_POINTER_RETURN_VALUE(query_results, rasqal_query_results, 1);
  RASQAL_ASSERT_OBJECT_POINTER_RETURN_VALUE(row, rasqal_row, 1);

  if(rasqal_query_results_ensure_row_sequence(query_results))
    return 1;

  row->offset = raptor_sequence_size(query_results->results_sequence);

  if(rasqal_result_sequence_push(query_results->results_sequence, row))
    return 1;
  
  query_results->result_count++;
  
  return 0;
}


/**
 * rasqal_query_results_execute_and_store_results:
 * @query_results: query results object
 *
 * INTERNAL - Store all query result (rows) immediately
 *
 * Return value: non-0 on failure
 */
static int
rasqal_query_results_execute_and_store_results(rasqal_query_results* query_results)
{
  raptor_sequence* seq = NULL;

  if(query_results->results_sequence)
     raptor_free_sequence(query_results->results_sequence);
  query_results->has_triples = 0;

  if(query_results->execution_factory->get_all_rows) {
    rasqal_engine_error execution_error = RASQAL_ENGINE_OK;
    struct timeval* previous_now = query_results->world->execution_now;
    
    query_results->world->execution_now = &query_results->now;
    seq = query_results->execution_factory->get_all_rows(query_results->execution_data, &execution_error);
    query_results->world->execution_now = previous_now;
    if(execution_error == RASQAL_ENGINE_FAILED)
      query_results->failed = 1;
  }

  query_results->results_sequence = seq;

  if(!seq) {
    query_results->finished = 1;
  } else
    rasqal_query_results_rewind(query_results);

  return query_results->failed;
}


/*
 * rasqal_query_results_update_query_bindings:
 * @query_results: query results to read from
 * @query: query to set bindings to
 *
 * INTERNAL - bind the query variables to the values from the current query results row
 *
 * Used to handle query CONSTRUCT
 */
static void
rasqal_query_results_update_query_bindings(rasqal_query_results* query_results, rasqal_query* query)
{
  int i;
  int size;
  rasqal_row* row;

  RASQAL_ASSERT_OBJECT_POINTER_RETURN(query_results, rasqal_query_results);

  rasqal_query_results_ensure_have_row_internal(query_results);

  row = query_results->row;
  if(!row) {
    query_results->finished = 1;
    return;
  }

  size = rasqal_variables_table_get_named_variables_count(query_results->vars_table);
  for(i = 0; i < size; i++) {
    rasqal_variable* srcv;
    rasqal_variable* v;
    /* source value is in row */
    rasqal_literal* value = row->values[i];

    /* source variable is in query results */
    srcv = rasqal_variables_table_get(query_results->vars_table, i);

    /* destination variable is in query */
    v = rasqal_variables_table_get_by_name(query->vars_table, srcv->type, srcv->name);
    if(v)
      rasqal_variable_set_value(v, rasqal_new_literal_from_literal(value));
    else {
      RASQAL_DEBUG2("Cannot bind query results variable %s into query", srcv->name);
    }
  }
}


void
rasqal_query_results_remove_query_reference(rasqal_query_results* query_results)
{
  rasqal_query* query;

  RASQAL_ASSERT_OBJECT_POINTER_RETURN(query_results, rasqal_query_results);

  query = query_results->query;
  query_results->query = NULL;

  rasqal_free_query(query);
}


rasqal_variables_table*
rasqal_query_results_get_variables_table(rasqal_query_results* query_results)
{
  RASQAL_ASSERT_OBJECT_POINTER_RETURN_VALUE(query_results, rasqal_query_results, NULL);

  return query_results->vars_table;
}



rasqal_world*
rasqal_query_results_get_world(rasqal_query_results* query_results)
{
  RASQAL_ASSERT_OBJECT_POINTER_RETURN_VALUE(query_results, rasqal_query_results, NULL);

  return query_results->world;
}


/**
 * rasqal_query_results_get_row_by_offset:
 * @query_results: query result
 * @result_offset: index into result rows
 *
 * Get stored result row by an offset
 *
 * The result_offset index is 0-indexed into the subset of results
 * constrained by any query limit and offset.
 *
 * Return value: row or NULL if @result_offset is out of range or the
 * results are a loaded graph, which has no rows
 */
rasqal_row*
rasqal_query_results_get_row_by_offset(rasqal_query_results* query_results,
                                       int result_offset)
{
  rasqal_query* query;
  int check;
  rasqal_row* row;
  int offset = 0;
  
  RASQAL_ASSERT_OBJECT_POINTER_RETURN_VALUE(query_results, rasqal_query_results, NULL);

  if(!query_results->results_sequence || query_results->has_triples)
    return NULL;

  if(result_offset < 0)
    return NULL;

  query = query_results->query;
  if(query)
    offset = rasqal_query_get_offset(query);

  /* Adjust 0-indexed to query results 1-indexed + query result offset */
  result_offset += 1 + (offset > 0 ? offset : 0);

  check = rasqal_query_check_limit_offset(query_results->query,
                                          result_offset);
  /* outside limit/offset range in some way */
  if(check < 0 || check > 0)
    return NULL;

  row = (rasqal_row*)raptor_sequence_get_at(query_results->results_sequence,
                                            result_offset - 1);
  if(row) {
    row = rasqal_new_row_from_row(row);

    /* stored results may not be canonicalized yet - do it lazily */
    rasqal_row_to_nodes(row);
  }
  
  return row;
}


typedef struct {
  rasqal_row* row;
  rasqal_literal* keys[];
} rasqal_query_results_sort_entry;


static void
rasqal_query_results_free_sort_entry(void* object)
{
  rasqal_query_results_sort_entry* entry = (rasqal_query_results_sort_entry*)object;
  int i;

  for(i = 0; i < entry->row->size; i++)
    rasqal_free_literal(entry->keys[i]);
  RASQAL_FREE(rasqal_query_results_sort_entry, entry);
}


/**
 * rasqal_query_results_sort_compare_row:
 * @a: pointer to address of first #row
 * @b: pointer to address of second #row
 * @arg: unused
 *
 * INTERNAL - compare two pointers to #row objects with user data arg
 *
 * Suitable for use as a compare function with raptor_sort_r() or
 * compatible.  Used by rasqal_query_results_sort().
 *
 * Return value: <0, 0 or >0 comparison
 */
static int
rasqal_query_results_sort_compare_row(const void *a, const void *b, void *arg)
{
  rasqal_query_results_sort_entry* entry_a = *(rasqal_query_results_sort_entry**)a;
  rasqal_query_results_sort_entry* entry_b = *(rasqal_query_results_sort_entry**)b;
  int result;

  result = rasqal_literal_array_compare(entry_a->keys, entry_b->keys,
                                        NULL, entry_a->row->size, 0);

  /* still equal?  make sort stable by using the original order */
  if(!result) {
    result = entry_a->row->offset - entry_b->row->offset;
#ifdef RASQAL_DEBUG
    if(rasqal_get_debug_level() >= 2) {
      RASQAL_DEBUG2("Got equality result so using offsets, returning %d\n",
                    result);
    }
#endif
  }

  return result;
}


int
rasqal_query_results_sort(rasqal_query_results* query_results)
{
  raptor_sequence* entries = NULL;
  raptor_sequence* sorted = NULL;
  int* order;
  int size;
  int i;
  int rc = 1;

  /* A loaded graph has no rows to sort */
  if(query_results->has_triples)
    return 1;

  if(query_results->execution_factory && !query_results->results_sequence) {
    int execute_rc = rasqal_query_results_execute_and_store_results(query_results);
    if(execute_rc)
      return execute_rc;
  }

  order = rasqal_variables_table_get_order(query_results->vars_table);
  if(!order)
    return 1;

  size = query_results->results_sequence ?
         raptor_sequence_size(query_results->results_sequence) : 0;
  if(size < 2) {
    rc = 0;
    goto tidy;
  }

  entries = raptor_new_sequence(rasqal_query_results_free_sort_entry, NULL);
  sorted = raptor_new_sequence(rasqal_row_free_handler, rasqal_row_print_handler);
  if(!entries || !sorted)
    goto tidy;

  for(i = 0; i < size; i++) {
    rasqal_row* row = (rasqal_row*)raptor_sequence_get_at(query_results->results_sequence, i);
    rasqal_query_results_sort_entry* entry;
    int column;

    entry = RASQAL_CALLOC(rasqal_query_results_sort_entry*, 1,
                          sizeof(*entry) + row->size * sizeof(*entry->keys));
    if(!entry)
      goto tidy;
    entry->row = row;
    if(raptor_sequence_push(entries, entry))
      goto tidy;
    for(column = 0; column < row->size; column++) {
      if(rasqal_literal_prepare_order_key(row->values[order[column]],
                                          &entry->keys[column]))
        goto tidy;
    }
  }

  raptor_sequence_sort_r(entries, rasqal_query_results_sort_compare_row, NULL);
  for(i = 0; i < size; i++) {
    rasqal_query_results_sort_entry* entry =
      (rasqal_query_results_sort_entry*)raptor_sequence_get_at(entries, i);
    rasqal_row* row = rasqal_new_row_from_row(entry->row);
    if(!row || raptor_sequence_push(sorted, row))
      goto tidy;
  }

  rc = 0;

  tidy:
  if(entries)
    raptor_free_sequence(entries);
  if(!rc && sorted) {
    raptor_free_sequence(query_results->results_sequence);
    query_results->results_sequence = sorted;
  } else if(sorted)
    raptor_free_sequence(sorted);
  RASQAL_FREE(int*, order);
  return rc;
}

#endif /* not STANDALONE */


#ifdef RASQAL_INTERNAL_FUNCTIONS
/**
 * rasqal_query_results_add_binding_variable:
 * @query_results: query results object
 * @name: variable name
 *
 * Add a binding variable to the query results.
 *
 * This is an internal function for testing and internal use.
 *
 * Return value: non-0 on failure
 */
int
rasqal_query_results_add_binding_variable(rasqal_query_results* query_results,
                                         const unsigned char* name)
{
  rasqal_variable* var;

  if(!query_results || !name)
    return 1;

  if(!query_results->vars_table)
    return 1;

  var = rasqal_variables_table_add2(query_results->vars_table,
                                   RASQAL_VARIABLE_TYPE_NORMAL,
                                   name, strlen((const char*)name), NULL);
  if(!var)
    return 1;

  return 0;
}


/**
 * rasqal_query_results_add_binding:
 * @query_results: query results object
 * @var_offset: variable offset
 * @term: term to bind
 *
 * Add a binding to the current row in the query results.
 *
 * This is an internal function for testing and internal use.
 *
 * Return value: non-0 on failure
 */
int
rasqal_query_results_add_binding(rasqal_query_results* query_results,
                                int var_offset,
                                raptor_term* term)
{
  rasqal_literal* literal;
  rasqal_row* row;

  if(!query_results || var_offset < 0 || !term)
    return 1;

  /* Create a row if we don't have one */
  if(!query_results->row) {
    int size = rasqal_variables_table_get_named_variables_count(query_results->vars_table);
    if(size == 0)
      return 1;

    row = rasqal_new_row_for_size(query_results->world, size);
    if(!row)
      return 1;

    /* Initialize the row values to NULL */
    for(int i = 0; i < size; i++) {
      row->values[i] = NULL;
    }

    query_results->row = row;
  } else {
    row = query_results->row;
  }

  /* Convert raptor_term to rasqal_literal using existing function */
  literal = rasqal_new_literal_from_term(query_results->world, term);
  if(!literal)
    return 1;

  if(var_offset >= row->size) {
    rasqal_free_literal(literal);
    return 1;
  }

  if(row->values[var_offset])
    rasqal_free_literal(row->values[var_offset]);

  row->values[var_offset] = literal;

  return 0;
}


/**
 * rasqal_query_results_add_triple:
 * @query_results: query results object
 * @triple: triple to add
 *
 * Add a triple to the query results.
 *
 * This is an internal function for testing and internal use.
 *
 * Return value: non-0 on failure
 */
int
rasqal_query_results_add_triple(rasqal_query_results* query_results,
                               raptor_statement* triple)
{
  raptor_sequence* triples;
  raptor_statement* copied_triple;

  if(!query_results || !triple)
    return 1;

  if(query_results->type != RASQAL_QUERY_RESULTS_GRAPH)
    return 1;

  triples = rasqal_query_results_get_triple_sequence(query_results);
  if(!triples)
    return 1;

  copied_triple = raptor_statement_copy(triple);
  if(!copied_triple)
    return 1;

  raptor_sequence_push(triples, copied_triple);

  return 0;
}

#endif /* RASQAL_INTERNAL_FUNCTIONS */


#ifdef STANDALONE

static int
test_graph_loading_from_string(rasqal_world* world)
{
  raptor_uri* base_uri = NULL;
  rasqal_query_results* results = NULL;
  int result = 0;
  int triple_count = 0;
  raptor_world* rworld = rasqal_world_get_raptor(world);

  base_uri = raptor_new_uri(rworld,
                           (const unsigned char*)"http://example.org/");

  /* Create empty graph results and load Turtle from string via iostream */
  results = rasqal_new_query_results2(world, NULL, RASQAL_QUERY_RESULTS_GRAPH);
  if(!results) {
    fprintf(stderr, "Failed to create empty graph query results\n");
    goto cleanup;
  }

  {
    const char* ttl =
      "@prefix : <http://example.org/> .\n"
      "_:b1 :p \"o1\" .\n"
      "_:b2 :p \"o2\" .\n"
      "_:b1 :q _:b2 .\n";
    raptor_iostream* iostr = raptor_new_iostream_from_string(rworld,
                                  RASQAL_GOOD_CAST(void*, ttl), strlen(ttl));
    if(!iostr) {
      fprintf(stderr, "Failed to create iostream from string\n");
      goto cleanup;
    }
    if(rasqal_query_results_load_graph_iostream(results, "turtle", iostr, base_uri)) {
      fprintf(stderr, "Failed to load graph from iostream\n");
      raptor_free_iostream(iostr);
      goto cleanup;
    }
    raptor_free_iostream(iostr);
  }

  /* Iterate triples from results_sequence */
  rasqal_query_results_rewind(results);
  while(1) {
    raptor_statement* st = rasqal_query_results_get_triple(results);
    if(!st)
      break;
    triple_count++;
    if(rasqal_query_results_next_triple(results))
      break;
  }

  /* Should have 3 triples */
  if(triple_count != 3) {
    fprintf(stderr, "Expected 3 triples, got %d\n", triple_count);
    goto cleanup;
  }

  result = 1;

cleanup:
  if(results)
    rasqal_free_query_results(results);
  if(base_uri)
    raptor_free_uri(base_uri);

  return result;
}

/* one more prototype */
int main(int argc, char *argv[]);

static int
test_empty_bindings(rasqal_world* world, const char* uri, const char* text)
{
  raptor_uri* base = raptor_new_uri(world->raptor_world_ptr,
                                    (const unsigned char*)uri);
  rasqal_query_results* results;
  int failed = 1;

  if(!base)
    return 1;
  results = rasqal_new_query_results_from_string(world,
      RASQAL_QUERY_RESULTS_BINDINGS, base, text, 0);
  if(results) {
    const unsigned char* name = rasqal_query_results_get_binding_name(results, 0);
    failed = !name || strcmp((const char*)name, "v") ||
             rasqal_query_results_get_bindings_count(results) != 1 ||
             rasqal_query_results_get_count(results) != 0 ||
             rasqal_query_results_rewind(results) ||
             !rasqal_query_results_finished(results);
    rasqal_free_query_results(results);
  }
  raptor_free_uri(base);
  return failed;
}


/* An iostream over a string is at its end as soon as the last byte is
 * read, unlike one over a file, so parsing content that is a multiple of
 * a read buffer has to be finished separately. */
static int
test_rdf_results_lengths(rasqal_world* world)
{
  static const char* const valid =
    "@prefix rs: <http://www.w3.org/2001/sw/DataAccess/tests/result-set#> . "
    "[] a rs:ResultSet ; rs:resultVariable \"v\" ; "
    "rs:solution [ rs:binding [ rs:variable \"v\" ; rs:value \"a\" ] ] .";
  static const char* const end = " <urn:a>";
  static const int lengths[] = { 8191, 8192, 8193, 16384 };
  static char text[16384 + 1];
  char content[512];
  raptor_uri* base;
  size_t i;
  int truncated;
  int failed = 0;

  if(!raptor_world_is_parser_name(world->raptor_world_ptr, "turtle"))
    return 0;

  base = raptor_new_uri(world->raptor_world_ptr,
                        (const unsigned char*)"http://example.org/test.ttl");
  if(!base)
    return 1;

  for(i = 0; i < sizeof(lengths) / sizeof(lengths[0]); i++) {
    for(truncated = 0; truncated < 2; truncated++) {
      rasqal_query_results* results;
      int count;

      raptor_snprintf(content, sizeof(content), "%s%s", valid,
                      truncated ? end : "");
      memset(text, ' ', sizeof(text));
      memcpy(text + lengths[i] - strlen(content), content,
             strlen(content) + 1);
      results = rasqal_new_query_results_from_string(world,
          RASQAL_QUERY_RESULTS_BINDINGS, base, text, 0);
      for(count = 0; results && !rasqal_query_results_finished(results); count++)
        rasqal_query_results_next(results);
      if(truncated ? results != NULL : count != 1) {
        fprintf(stderr, "%s RDF results of length %d gave %s with %d rows\n",
                truncated ? "Truncated" : "Valid", lengths[i],
                results ? "results" : "a failure", count);
        failed = 1;
      }
      if(results)
        rasqal_free_query_results(results);

      raptor_snprintf(content, sizeof(content), "<urn:s> <urn:p> \"a\" .%s",
                      truncated ? end : "");
      memset(text, ' ', sizeof(text));
      memcpy(text + lengths[i] - strlen(content), content,
             strlen(content) + 1);
      results = rasqal_new_query_results_from_string(world,
          RASQAL_QUERY_RESULTS_GRAPH, base, text, 0);
      count = 0;
      if(results) {
        rasqal_query_results_rewind(results);
        while(rasqal_query_results_get_triple(results)) {
          count++;
          if(rasqal_query_results_next_triple(results))
            break;
        }
      }
      if(truncated ? results != NULL : count != 1) {
        fprintf(stderr, "%s graph of length %d gave %d triples\n",
                truncated ? "Truncated" : "Valid", lengths[i], count);
        failed = 1;
      }
      if(results)
        rasqal_free_query_results(results);
    }
  }
  raptor_free_uri(base);
  return failed;
}


/* Rewinding must go back to the first triple, however many were read. */
static int
test_graph_rewind(rasqal_world* world, const char* query_string,
                  const char* graph_string, const char* expected)
{
  const int expected_count = RASQAL_GOOD_CAST(int, strlen(expected));
  raptor_uri* base;
  rasqal_query* query = NULL;
  rasqal_query_results* results = NULL;
  int before = 0;
  int failed = 1;

  base = raptor_new_uri(rasqal_world_get_raptor(world),
                        (const unsigned char*)"http://example.org/");
  if(!base)
    goto tidy;

  for(before = 0; before <= expected_count; before++) {
    char got[16];
    int count = 0;
    int i;

    if(query_string) {
      query = rasqal_new_query(world, "sparql", NULL);
      if(!query ||
         rasqal_query_prepare(query, (const unsigned char*)query_string, NULL) ||
         rasqal_query_set_store_results(query, 1))
        goto tidy;
      results = rasqal_query_execute(query);
    } else
      results = rasqal_new_query_results_from_string(world,
          RASQAL_QUERY_RESULTS_GRAPH, base, graph_string, 0);
    if(!results)
      goto tidy;

    for(i = 0; i < before; i++) {
      if(!rasqal_query_results_get_triple(results))
        goto tidy;
      rasqal_query_results_next_triple(results);
    }
    if(rasqal_query_results_rewind(results))
      goto tidy;

    /* Each object is one character, so together they identify the triples */
    while(count < RASQAL_GOOD_CAST(int, sizeof(got)) - 1) {
      raptor_statement* triple = rasqal_query_results_get_triple(results);
      if(!triple)
        break;
      got[count++] = RASQAL_GOOD_CAST(char, triple->object->value.literal.string[0]);
      if(rasqal_query_results_next_triple(results))
        break;
    }
    got[count] = '\0';
    if(strcmp(got, expected)) {
      fprintf(stderr, "Rewinding after %d triples of %s gave '%s', expected '%s'\n",
              before, query_string ? query_string : "a loaded graph", got,
              expected);
      goto tidy;
    }

    rasqal_free_query_results(results);
    results = NULL;
    if(query)
      rasqal_free_query(query);
    query = NULL;
  }
  failed = 0;

  tidy:
  if(failed)
    fprintf(stderr, "Graph rewind test failed after reading %d triples\n",
            before);
  if(results)
    rasqal_free_query_results(results);
  if(query)
    rasqal_free_query(query);
  if(base)
    raptor_free_uri(base);
  return failed;
}


static int
test_graph_rewinds(rasqal_world* world)
{
  /* Two triples for each of three rows */
#define REWIND_QUERY(modifiers) \
    "CONSTRUCT { <urn:s> <urn:p> ?x . <urn:s> <urn:p> ?y } " \
    "WHERE { VALUES (?x ?y) { (1 2) (3 4) (5 6) } } " modifiers
  int failed = 0;

  failed += test_graph_rewind(world, REWIND_QUERY(""), NULL, "123456");
  failed += test_graph_rewind(world, REWIND_QUERY("LIMIT 2"), NULL, "1234");
  failed += test_graph_rewind(world, REWIND_QUERY("OFFSET 1"), NULL, "3456");
  failed += test_graph_rewind(world, REWIND_QUERY("LIMIT 0"), NULL, "");
#undef REWIND_QUERY
  /* The first template triple of the first row has no subject, so it is
   * skipped with a warning */
  rasqal_world_set_warning_level(world, 0);
  failed += test_graph_rewind(world,
      "CONSTRUCT { ?s <urn:p> 1 . <urn:s> <urn:p> ?x } "
      "WHERE { VALUES (?s ?x) { (UNDEF 2) (<urn:s> 3) } }", NULL, "213");
  rasqal_world_set_warning_level(world, RASQAL_WARNING_LEVEL_DEFAULT);

  if(raptor_world_is_parser_name(rasqal_world_get_raptor(world), "turtle"))
    failed += test_graph_rewind(world, NULL,
        "<urn:s> <urn:p> \"1\", \"2\", \"3\" .", "123");
  return failed;
}


static void
test_rdf_results_log_handler(void* user_data, raptor_log_message* message)
{
  int* errors = (int*)user_data;

  if(message->level >= RAPTOR_LOG_LEVEL_ERROR)
    (*errors)++;
}


static int
test_graph_load_errors(rasqal_world* world, raptor_uri* base, int* errors)
{
  static const char* const inputs[] = {
    "<urn:s> <urn:p> <urn:o> .\nbad:s <urn:p> <urn:o> .",
    "<urn:keep> <urn:p> <urn:o> .",
    "<urn:s> <urn:p> <urn:o> .\n<urn:s> <urn:p>",
    "<urn:s> <urn:p> <urn:o> .\nbad:s <urn:p> <urn:o> .",
    "<urn:last> <urn:p> <urn:o> ."
  };
  rasqal_query_results* results;
  size_t i;
  int count = 0;
  int failed = 0;

  results = rasqal_new_query_results2(world, NULL, RASQAL_QUERY_RESULTS_GRAPH);
  if(!results)
    return 1;
  for(i = 0; i < sizeof(inputs) / sizeof(inputs[0]); i++) {
    int invalid = i != 1 && i != 4;
    int rc;
    raptor_iostream* in = raptor_new_iostream_from_string(
        world->raptor_world_ptr, RASQAL_GOOD_CAST(void*, inputs[i]),
        strlen(inputs[i]));
    if(!in) {
      failed = 1;
      break;
    }
    *errors = 0;
    rc = rasqal_query_results_load_graph_iostream(results, "turtle", in, base);
    raptor_free_iostream(in);
    if(!!rc != invalid || (*errors > 0) != invalid) {
      fprintf(stderr, "Graph load %d returned %d with %d errors\n",
              (int)i, rc, *errors);
      failed = 1;
    }
  }
  rasqal_query_results_rewind(results);
  while(rasqal_query_results_get_triple(results)) {
    count++;
    if(rasqal_query_results_next_triple(results))
      break;
  }
  if(count != 2) {
    fprintf(stderr, "Expected two successful graph loads, got %d triples\n", count);
    failed = 1;
  }
  rasqal_free_query_results(results);
  return failed;
}


static int
test_rdf_results_parse_errors(void)
{
  static const char prefix[] =
    "@prefix rs: <http://www.w3.org/2001/sw/DataAccess/tests/result-set#> .\n";
  static const char header[] =
    "<urn:rs> a rs:ResultSet ; rs:resultVariable \"v\" .\n";
  static const char solution[] =
    "<urn:rs> rs:solution [ rs:binding [ rs:variable \"v\" ; rs:value \"a\" ] ] .\n";
  static const char malformed[] =
    "bad:subject <urn:predicate> <urn:object> .\n";
  static const struct {
    const char* name;
    const char* parts[4];
    int rows;
  } cases[] = {
    { "late error", { header, solution, malformed, solution }, -1 },
    { "early error", { malformed, header, solution, "" }, -1 },
    { "empty", { header, "", "", "" }, 0 },
    { "nonempty", { header, solution, "", "" }, 1 }
  };
  rasqal_world* world = rasqal_new_world();
  raptor_world* raptor_world_ptr;
  raptor_uri* base;
  int errors;
  int failed = 0;
  size_t i;

  if(!world)
    return 1;
  if(rasqal_world_open(world)) {
    rasqal_free_world(world);
    return 1;
  }
  raptor_world_ptr = rasqal_world_get_raptor(world);
  if(!raptor_world_is_parser_name(raptor_world_ptr, "turtle")) {
    rasqal_free_world(world);
    return 0;
  }
  base = raptor_new_uri(raptor_world_ptr,
                        (const unsigned char*)"http://example.org/results.ttl");
  if(!base) {
    rasqal_free_world(world);
    return 1;
  }

  /* Install directly on Raptor so a Rasqal handler cannot mask replacement. */
  raptor_world_set_log_handler(raptor_world_ptr, &errors,
                               test_rdf_results_log_handler);
  failed = test_graph_load_errors(world, base, &errors);
  for(i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
    char input[512];
    rasqal_query_results* results;
    int rows = -1;

    errors = 0;
    raptor_snprintf(input, sizeof(input), "%s%s%s%s%s", prefix,
                    cases[i].parts[0], cases[i].parts[1], cases[i].parts[2],
                    cases[i].parts[3]);
    results = rasqal_new_query_results_from_string(world,
        RASQAL_QUERY_RESULTS_BINDINGS, base, input, 0);
    if(results) {
      for(rows = 0; !rasqal_query_results_finished(results); rows++)
        rasqal_query_results_next(results);
      rasqal_free_query_results(results);
    }
    if(rows != cases[i].rows || (errors > 0) != (cases[i].rows < 0)) {
      fprintf(stderr, "RDF results %s: got %d rows and %d parser errors\n",
              cases[i].name, rows, errors);
      failed = 1;
    }
  }

  raptor_free_uri(base);
  rasqal_free_world(world);
  return failed;
}


#ifdef RASQAL_RESULT_FORMAT_SRJ
typedef struct {
  int errors;
  char first_error[256];
} test_srj_log;


static void
test_srj_log_handler(void* user_data, raptor_log_message* message)
{
  test_srj_log* log = (test_srj_log*)user_data;

  if(message->level == RAPTOR_LOG_LEVEL_ERROR ||
     message->level == RAPTOR_LOG_LEVEL_FATAL) {
    if(!log->errors)
      raptor_snprintf(log->first_error, sizeof(log->first_error), "%s", message->text);
    log->errors++;
  }
}


static int
test_srj_rejection(rasqal_world* world, raptor_uri* base,
                   rasqal_query_results_type type, const char* text,
                   const char* expected_error)
{
  raptor_log_handler previous_handler = world->log_handler;
  void* previous_data = world->log_handler_user_data;
  test_srj_log log = { 0, { 0 } };
  rasqal_query_results* results;
  int accepted;

  rasqal_world_set_log_handler(world, &log, test_srj_log_handler);
  results = rasqal_new_query_results_from_string(world, type, base, text, 0);
  accepted = results != NULL;
  if(results)
    rasqal_free_query_results(results);
  rasqal_world_set_log_handler(world, previous_data, previous_handler);

  if(!accepted && log.errors == 1 && !strcmp(log.first_error, expected_error))
    return 0;
  fprintf(stderr, "SRJ rejection for %s: accepted=%d, errors=%d, first error='%s'\n",
          text, accepted, log.errors, log.first_error);
  return 1;
}


static int
test_srj_rejections(rasqal_world* world, raptor_uri* base)
{
  static const struct {
    const char* term;
    const char* error;
  } cases[] = {
    { "\"type\":\"uri\",\"value\":\"\"", "Empty term member 'value'" },
    { "\"type\":\"bnode\",\"value\":\"\"", "Empty term member 'value'" },
    { "\"type\":\"literal\",\"value\":\"42\",\"datatype\":\"\"",
      "Empty term member 'datatype'" },
    { "\"type\":\"typed-literal\",\"value\":\"42\"",
      "Term type 'typed-literal' requires a non-empty 'datatype'" },
    { "\"type\":\"typed-literal\",\"value\":\"42\",\"datatype\":\"\"",
      "Term type 'typed-literal' requires a non-empty 'datatype'" },
    { "\"type\":\"typed-literal\",\"value\":\"42\",\"xml:lang\":\"en\"",
      "Term type 'typed-literal' forbids 'xml:lang'" },
    { "\"type\":\"typed-literal\",\"value\":\"42\",\"xml:lang\":\"en\",\"datatype\":\"urn:custom\"",
      "Term type 'typed-literal' forbids 'xml:lang'" },
    { "\"type\":\"literal\",\"value\":\"42\",\"direction\":\"rtl\"",
      "Unknown term member 'direction'" },
    { "\"type\":\"literal\",\"value\":\"42\",\"extra\":{\"nested\":[null]}",
      "Unknown term member 'extra'" },
    { "\"type\":\"triple\",\"value\":\"42\"", "Unknown term type 'triple'" },
    { "\"type\":\"literal\",\"value\":null", "Unexpected value for 'value'" }
  };
  const char* ask = "{\"head\":{\"vars\":[\"v\"]},\"boolean\":true}";
  const char* ask_error = "SRJ parse error: ASK results cannot contain 'head.vars'";
  char text[256];
  char error[160];
  size_t i;
  int has_extension;
  int failed = 0;

  for(i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
    raptor_snprintf(error, sizeof(error), "SRJ parse error: %s for variable 'v' in row 1",
                    cases[i].error);
    for(has_extension = 0; has_extension < 2; has_extension++) {
      raptor_snprintf(text, sizeof(text),
                      "{%s\"head\":{\"vars\":[\"v\"]},\"results\":{\"bindings\":[{\"v\":{%s}}]}}",
                      has_extension ? "\"extension\":0," : "", cases[i].term);
      failed |= test_srj_rejection(world, base, RASQAL_QUERY_RESULTS_BINDINGS, text, error);
    }
  }
  failed |= test_srj_rejection(world, base, RASQAL_QUERY_RESULTS_BINDINGS, ask, ask_error);
  failed |= test_srj_rejection(world, base, RASQAL_QUERY_RESULTS_BOOLEAN, ask, ask_error);
  return failed;
}


static int
test_srj_extension_bindings(rasqal_world* world, raptor_uri* base)
{
  static const char* extensions[] = {
    "\"ignored\":false,", "\"ignored\":{\"bindings\":[null,{\"type\":\"uri\"}]},"
  };
  static const struct {
    const char* name;
    rasqal_literal_type type;
    const char* value;
    const char* language;
    const char* datatype;
  } expected[] = {
    { "plain", RASQAL_LITERAL_STRING, "", NULL, NULL },
    { "lang", RASQAL_LITERAL_STRING, "bonjour", "fr", NULL },
    { "number", RASQAL_LITERAL_STRING, "42", NULL, "http://www.w3.org/2001/XMLSchema#integer" },
    { "custom", RASQAL_LITERAL_STRING, "custom value", NULL, "urn:custom" },
    { "uri", RASQAL_LITERAL_URI, "urn:resource", NULL, NULL },
    { "blank", RASQAL_LITERAL_BLANK, "node", NULL, NULL }
  };
  const char* binding =
    "{"
    "\"plain\":{\"type\":\"literal\",\"value\":\"\"},"
    "\"lang\":{\"type\":\"literal\",\"value\":\"bonjour\",\"xml:lang\":\"fr\"},"
    "\"number\":{\"type\":\"literal\",\"value\":\"42\","
    "\"datatype\":\"http://www.w3.org/2001/XMLSchema#integer\"},"
    "\"custom\":{\"type\":\"literal\",\"value\":\"custom value\",\"datatype\":\"urn:custom\"},"
    "\"uri\":{\"type\":\"uri\",\"value\":\"urn:resource\"},"
    "\"blank\":{\"type\":\"bnode\",\"value\":\"node\"}}";
  int scope;
  size_t i;

  for(scope = 0; scope < 3; scope++) {
    for(i = 0; i < sizeof(extensions) / sizeof(extensions[0]); i++) {
      const char* extension = extensions[i];
      rasqal_query_results* results;
      char text[768];
      size_t column;
      int failed;

      raptor_snprintf(text, sizeof(text),
                      "{%s\"head\":{%s\"vars\":[\"plain\",\"lang\",\"number\",\"custom\",\"uri\",\"blank\"]},"
                      "\"results\":{%s\"bindings\":[%s]}}",
                      scope == 0 ? extension : "", scope == 1 ? extension : "",
                      scope == 2 ? extension : "", binding);
      results = rasqal_new_query_results_from_string(world,
          RASQAL_QUERY_RESULTS_BINDINGS, base, text, 0);
      if(!results)
        return 1;
      failed = rasqal_query_results_finished(results) ||
               rasqal_query_results_get_bindings_count(results) !=
                 (int)(sizeof(expected) / sizeof(expected[0]));
      for(column = 0; !failed && column < sizeof(expected) / sizeof(expected[0]); column++) {
        const char* name = (const char*)rasqal_query_results_get_binding_name(
            results, (int)column);
        rasqal_literal* term = rasqal_query_results_get_binding_value(results, (int)column);
        const char* value = term ? (const char*)rasqal_literal_as_string(term) : NULL;
        const char* language = rasqal_literal_get_language(term);
        raptor_uri* datatype_uri = term ? rasqal_literal_datatype(term) : NULL;
        const char* datatype = datatype_uri ?
          (const char*)raptor_uri_as_string(datatype_uri) : NULL;

        failed = !name || strcmp(name, expected[column].name) || !value ||
                 strcmp(value, expected[column].value) ||
                 rasqal_literal_get_rdf_term_type(term) != expected[column].type;
        if(expected[column].language)
          failed |= !language || strcmp(language, expected[column].language);
        else
          failed |= language != NULL;
        if(expected[column].datatype)
          failed |= !datatype || strcmp(datatype, expected[column].datatype);
        else
          failed |= datatype != NULL;
        if(failed)
          fprintf(stderr, "SRJ extension in scope %d changed binding '%s'\n",
                  scope, expected[column].name);
      }
      failed |= !rasqal_query_results_next(results);
      rasqal_free_query_results(results);
      if(failed)
        return 1;
    }
  }
  return 0;
}


static int
test_srj_typed_literals(rasqal_world* world, raptor_uri* base)
{
  const char* datatype = "http://www.w3.org/2001/XMLSchema#integer";
  const char* text =
    "{\"head\":{\"vars\":[\"v\",\"legacy\"]},\"results\":{\"bindings\":[{"
    "\"v\":{\"type\":\"literal\",\"datatype\":"
    "\"http://www.w3.org/2001/XMLSchema#integer\",\"value\":\"42\"},"
    "\"legacy\":{\"value\":\"42\",\"datatype\":"
    "\"http://www.w3.org/2001/XMLSchema#integer\",\"type\":\"typed-literal\"}}]}}";
  rasqal_query_results* results = rasqal_new_query_results_from_string(world,
      RASQAL_QUERY_RESULTS_BINDINGS, base, text, 0);
  rasqal_literal* literal;
  rasqal_literal* legacy;
  raptor_uri* uri;
  int failed;

  failed = !results || rasqal_query_results_finished(results);
  if(!failed) {
    literal = rasqal_query_results_get_binding_value(results, 0);
    legacy = rasqal_query_results_get_binding_value(results, 1);
    uri = legacy ? rasqal_literal_datatype(legacy) : NULL;
    failed = !literal || !legacy || !uri ||
             strcmp((const char*)raptor_uri_as_string(uri), datatype) ||
             strcmp((const char*)rasqal_literal_as_string(legacy), "42") ||
             !rasqal_literal_same_term(literal, legacy) ||
             !rasqal_query_results_next(results);
  }
  if(results)
    rasqal_free_query_results(results);
  return failed;
}


static int
test_srj_results(rasqal_world* world)
{
  const char* uri = "http://example.org/test.srj";
  const char* empty = "{\"head\":{\"vars\":[\"v\"]},\"results\":{\"bindings\":[]}}";
  const char* full[] = {
    "{\"results\":{\"bindings\":[{},"
    "{\"v\":{\"value\":\"a\",\"type\":\"literal\"}},{}]},"
    "\"head\":{\"vars\":[\"u\",\"v\"]}}",
    "{\"head\":{\"vars\":[\"u\",\"v\"]},\"results\":{\"bindings\":[{},"
    "{\"v\":{\"value\":\"a\",\"type\":\"literal\"}},{}]}}"
  };
  const char* invalid[] = {
    "{\"head\":{\"vars\":[\"v\"]},\"results\":{\"bindings\":["
    "{\"v\":{\"type\":\"literal\",\"value\":\"a\"}}]}} trailing",
    "{\"results\":{\"bindings\":[{}]},\"head\":{\"vars\":[]}}{}",
    "{\"head\":{\"vars\":[]},\"results\":{\"bindings\":["
    "{\"v\":{\"type\":\"literal\",\"value\":\"a\"}}]}}",
    "{\"head\":{\"vars\":[\"v\"]},\"results\":{\"bindings\":["
    "{\"v\":{\"type\":\"literal\",\"value\":\"a\"},"
    "\"v\":{\"type\":\"literal\",\"value\":\"b\"}}]}}"
  };
  const char* boolean[] = {
    "{\"head\":{},\"boolean\":false}",
    "{\"boolean\":true,\"head\":{}}",
    "{\"head\":{},\"boolean\":true"
  };
  raptor_uri* base = raptor_new_uri(world->raptor_world_ptr,
                                   (const unsigned char*)uri);
  rasqal_query_results* results;
  rasqal_literal* value;
  int failed;
  int i;

  if(!base)
    return 1;
  failed = test_empty_bindings(world, uri, empty);
  failed |= test_srj_typed_literals(world, base);
  failed |= test_srj_extension_bindings(world, base);
  failed |= test_srj_rejections(world, base);
  for(i = 0; i < 2; i++) {
    results = rasqal_new_query_results_from_string(world,
        RASQAL_QUERY_RESULTS_BINDINGS, base, full[i], 0);
    if(!results || rasqal_query_results_finished(results) ||
       rasqal_query_results_get_binding_value(results, 0) ||
       rasqal_query_results_get_binding_value(results, 1) ||
       rasqal_query_results_next(results))
      failed = 1;
    else {
      value = rasqal_query_results_get_binding_value(results, 1);
      if(!value || strcmp((const char*)rasqal_literal_as_string(value), "a") ||
         rasqal_query_results_get_binding_value(results, 0) ||
         rasqal_query_results_next(results) ||
         rasqal_query_results_get_binding_value(results, 0) ||
         rasqal_query_results_get_binding_value(results, 1) ||
         !rasqal_query_results_next(results) ||
         rasqal_query_results_get_count(results) != 3)
        failed = 1;
    }
    if(results)
      rasqal_free_query_results(results);
  }
  for(i = 0; i < 4; i++) {
    results = rasqal_new_query_results_from_string(world,
        RASQAL_QUERY_RESULTS_BINDINGS, base, invalid[i], 0);
    if(results) {
      failed = 1;
      rasqal_free_query_results(results);
    }
  }
  for(i = 0; i < 3; i++) {
    results = rasqal_new_query_results_from_string(world,
        RASQAL_QUERY_RESULTS_BOOLEAN, base, boolean[i], 0);
    if(i == 2 ? results != NULL :
       (!results || rasqal_query_results_get_boolean(results) != i))
      failed = 1;
    if(results)
      rasqal_free_query_results(results);
  }
  raptor_free_uri(base);
  return failed;
}
#endif


static int
test_xml_results(rasqal_world* world)
{
  const char* empty =
    "<sparql xmlns='http://www.w3.org/2005/sparql-results#'>"
    "<head><variable name='v'/><link href='m.rdf'/></head><results/></sparql>";
  const char* boolean =
    "<sparql xmlns='http://www.w3.org/2005/sparql-results#'>"
    "<head><link href='m.rdf'/></head><boolean>true</boolean></sparql>";
  static const char* invalid[] = {
    "<sparql xmlns='http://www.w3.org/2005/sparql-results#'>"
    "<head><variable name='v'/></head></sparql>",
    "<results xmlns='http://www.w3.org/2005/sparql-results#'>"
    "<head/><results/></results>",
    "<sparql xmlns='http://www.w3.org/2005/sparql-results#'>"
    "<head/><results/><boolean>true</boolean></sparql>",
    "<sparql xmlns='http://www.w3.org/2005/sparql-results#'>"
    "<head/><results/><results/></sparql>",
    "<sparql xmlns='http://www.w3.org/2005/sparql-results#'>"
    "<head/><boolean>true</boolean><results/></sparql>",
    "<sparql xmlns='http://www.w3.org/2005/sparql-results#'>"
    "<head/><results><results/></results></sparql>",
    "<sparql xmlns='http://www.w3.org/2005/sparql-results#'>"
    "<head/><results><sparql/></results></sparql>",
    "<sparql xmlns='http://www.w3.org/2005/sparql-results#'>"
    "<head><variable name='v'/></head><results><result>"
    "<binding name='v'><literal>a</literal></binding></result>"
    "</results><results/></sparql>",
    NULL
  };
  int i;
  raptor_uri* base = raptor_new_uri(world->raptor_world_ptr,
                                   (const unsigned char*)"http://example.org/test.srx");
  rasqal_query_results* results;
  int failed;

  if(!base)
    return 1;
  failed = test_empty_bindings(world, "http://example.org/test.srx", empty);
  results = rasqal_new_query_results_from_string(world,
      RASQAL_QUERY_RESULTS_BOOLEAN, base, boolean, 0);
  if(!results || rasqal_query_results_get_boolean(results) != 1)
    failed = 1;
  if(results)
    rasqal_free_query_results(results);
  for(i = 0; invalid[i]; i++) {
    results = rasqal_new_query_results_from_string(world,
        RASQAL_QUERY_RESULTS_BINDINGS, base, invalid[i], 0);
    if(results) {
      rasqal_free_query_results(results);
      failed = 1;
    }
    results = rasqal_new_query_results_from_string(world,
        RASQAL_QUERY_RESULTS_BOOLEAN, base, invalid[i], 0);
    if(results) {
      rasqal_free_query_results(results);
      failed = 1;
    }
  }
  raptor_free_uri(base);
  return failed;
}


#define FORMAT_READER RASQAL_QUERY_RESULTS_FORMAT_FLAG_READER
#define FORMAT_WRITER RASQAL_QUERY_RESULTS_FORMAT_FLAG_WRITER
#define FORMAT_BOTH (FORMAT_READER | FORMAT_WRITER)

/* Another format with the JSON mime types can read when it is built in */
#ifdef RASQAL_RESULT_FORMAT_SRJ
#define FORMAT_JSON_FLAGS FORMAT_BOTH
#else
#define FORMAT_JSON_FLAGS FORMAT_WRITER
#endif


/*
 * Check that a lookup constructs @expected (or fails if NULL) and is
 * supported for exactly the capabilities in @expected_flags
 */
static int
test_format_lookup(rasqal_world* world, const char* name,
                   const char* uri_string, const char* mime_type,
                   const char* expected, int expected_flags)
{
  raptor_uri* uri = NULL;
  rasqal_query_results_formatter* formatter;
  const char* found = NULL;
  int failed = 0;
  int flags;

  if(uri_string) {
    uri = raptor_new_uri(world->raptor_world_ptr,
                         (const unsigned char*)uri_string);
    if(!uri)
      return 1;
  }

  formatter = rasqal_new_query_results_formatter(world, name, mime_type, uri);
  if(formatter)
    found = formatter->factory->desc.names[0];
  if(expected ? (!found || strcmp(found, expected)) : found != NULL)
    failed = 1;

  for(flags = 0; flags <= FORMAT_BOTH; flags++) {
    int supported = expected && (expected_flags & flags) == flags;

    int found_format = rasqal_query_results_formats_check2(world, name, uri,
                                                           mime_type, flags);

    if((found_format != 0) != supported) {
      fprintf(stderr, "Format check with flags %d should be %d\n", flags,
              supported);
      failed = 1;
    }
  }

  if(failed)
    fprintf(stderr,
            "Format lookup of name '%s' URI '%s' mime type '%s' found '%s' expected '%s'\n",
            name ? name : "NULL", uri_string ? uri_string : "NULL",
            mime_type ? mime_type : "NULL", found ? found : "NULL",
            expected ? expected : "NULL");

  if(formatter)
    rasqal_free_query_results_formatter(formatter);
  if(uri)
    raptor_free_uri(uri);
  return failed;
}


static int
test_registered_format_mime_types(rasqal_world* world)
{
  const raptor_syntax_description* desc;
  unsigned int i;
  int failed = 0;

  for(i = 0;
      (desc = rasqal_world_get_query_results_format_description(world, i));
      i++) {
    const char* name = desc->names[0];
    int flags = RASQAL_GOOD_CAST(int, desc->flags);
    unsigned int j;

    if(!strcmp(name, "json") || !strcmp(name, "srj")) {
      /* These share mime types and "json" is registered first */
      name = "json";
      flags = FORMAT_JSON_FLAGS;
    }

    for(j = 0; j < desc->mime_types_count; j++)
      failed |= test_format_lookup(world, NULL, NULL,
                                   desc->mime_types[j].mime_type, name, flags);
  }
  return failed;
}


static int
test_format_without_mime_types(rasqal_world* world)
{
  rasqal_query_results_format_factory* factory;
  const raptor_type_q* mime_types;
  int failed;

  factory = (rasqal_query_results_format_factory*)raptor_sequence_get_at(world->query_results_formats, 0);
  mime_types = factory->desc.mime_types;
  factory->desc.mime_types = NULL;
  failed = test_format_lookup(world, NULL, NULL, "text/csv", "csv",
                              FORMAT_BOTH);
  failed |= test_format_lookup(world, NULL, NULL, mime_types[0].mime_type,
                               NULL, 0);
  factory->desc.mime_types = mime_types;
  return failed;
}


static char*
test_write_format(rasqal_world* world, const char* name, const char* uri_string,
                  const char* mime_type)
{
  raptor_uri* base;
  raptor_uri* uri = NULL;
  rasqal_query_results* results = NULL;
  raptor_iostream* iostr = NULL;
  void* string = NULL;

  base = raptor_new_uri(world->raptor_world_ptr,
                        (const unsigned char*)"http://example.org/test.csv");
  if(uri_string)
    uri = raptor_new_uri(world->raptor_world_ptr,
                         (const unsigned char*)uri_string);
  if(base)
    results = rasqal_new_query_results_from_string(world,
        RASQAL_QUERY_RESULTS_BINDINGS, base, "v\r\na\r\n", 0);
  if(results)
    iostr = raptor_new_iostream_to_string(world->raptor_world_ptr, &string,
                                          NULL, NULL);
  if(iostr) {
    int rc = rasqal_query_results_write(iostr, results, name, mime_type, uri,
                                        base);

    raptor_free_iostream(iostr);
    if(rc && string) {
      raptor_free_memory(string);
      string = NULL;
    }
  }

  if(results)
    rasqal_free_query_results(results);
  if(uri)
    raptor_free_uri(uri);
  if(base)
    raptor_free_uri(base);
  return (char*)string;
}


/* Check that a format writes the same however it is selected */
static int
test_format_writes(rasqal_world* world)
{
  static const struct {
    const char* name;
    const char* uri;
    const char* mime_type;
  } cases[] = {
    { "csv", NULL, "text/csv" },
    { "turtle", NULL, "application/turtle" },
    { "turtle", "http://www.w3.org/TeamSubmission/turtle/", NULL },
    { "rdfxml", NULL, "application/rdf+xml" }
  };
  size_t i;
  int failed = 0;

  for(i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
    char* expected;
    char* found;

    if(!strcmp(cases[i].name, "rdfxml") &&
       !raptor_world_is_serializer_name(world->raptor_world_ptr, "rdfxml-abbrev"))
      continue;
    expected = test_write_format(world, cases[i].name, NULL, NULL);
    found = test_write_format(world, NULL, cases[i].uri, cases[i].mime_type);

    if(!expected || !*expected || !found || strcmp(expected, found)) {
      fprintf(stderr, "Format %s wrote '%s' expected '%s'\n", cases[i].name,
              found ? found : "NULL", expected ? expected : "NULL");
      failed = 1;
    }
    if(expected)
      raptor_free_memory(expected);
    if(found)
      raptor_free_memory(found);
  }
  return failed;
}


/* Write results with a literal that the format cannot write.  Reading a row
 * makes its values RDF terms so change the row after that.  Run this with a
 * memory checker to see that everything is freed. */
static int
test_write_error(rasqal_world* world, const char* format)
{
  raptor_uri* base;
  unsigned char* pattern;
  rasqal_literal* l = NULL;
  rasqal_query_results* results;
  raptor_iostream* iostr;
  void* output = NULL;
  int errors = 0;
  int rc = 0;

  if(!strcmp(format, "rdfxml") &&
     !raptor_world_is_serializer_name(world->raptor_world_ptr, "rdfxml-abbrev"))
    return 0;

  base = raptor_new_uri(world->raptor_world_ptr,
                        (const unsigned char*)"http://example.org/test.csv");
  if(!base)
    return 1;

  results = rasqal_new_query_results_from_string(world,
      RASQAL_QUERY_RESULTS_BINDINGS, base, "v,w\r\na,b\r\nc,d\r\n", 0);
  iostr = raptor_new_iostream_to_string(world->raptor_world_ptr, &output,
                                        NULL, NULL);
  /* an empty pattern */
  pattern = RASQAL_CALLOC(unsigned char*, 1, 1);
  if(pattern)
    l = rasqal_new_pattern_literal(world, pattern, NULL);

  if(results && iostr && l &&
     !rasqal_row_set_value_at(rasqal_query_results_get_current_row(results),
                              1, l)) {
    /* HTML can show a pattern, but no format can write this type */
    l->type = RASQAL_LITERAL_UNKNOWN;
    rasqal_world_set_log_handler(world, &errors, test_rdf_results_log_handler);
    rc = rasqal_query_results_write(iostr, results, format, NULL, NULL, base);
    rasqal_world_set_log_handler(world, NULL, NULL);
    l->type = RASQAL_LITERAL_PATTERN;
  }
  if(!rc || errors != 1)
    fprintf(stderr, "Writing a bad literal as %s returned %d with %d errors\n",
            format, rc, errors);

  if(l)
    rasqal_free_literal(l);
  if(iostr)
    raptor_free_iostream(iostr);
  if(output)
    raptor_free_memory(output);
  if(results)
    rasqal_free_query_results(results);
  raptor_free_uri(base);
  return !rc || errors != 1;
}


static int
test_format_lookups(rasqal_world* world)
{
#define CSV_URI "http://www.w3.org/ns/formats/SPARQL_Results_CSV"
#define XML_URI "http://www.w3.org/ns/formats/SPARQL_Results_XML"
#define JSON_URI "http://www.w3.org/ns/formats/SPARQL_Results_JSON"
#define UNKNOWN_URI "http://example.org/unknown"
#define XML_TYPE "application/sparql-results+xml"
#define JSON_TYPE "application/sparql-results+json"
  static const struct {
    const char* name;
    const char* uri;
    const char* mime_type;
    const char* expected;
    int flags;
  } cases[] = {
    /* default */
    { NULL, NULL, NULL, "xml", FORMAT_BOTH },

    /* mime types that match no format */
    { NULL, NULL, "application/unknown", NULL, 0 },
    { NULL, NULL, "application/unknown; charset=utf-8", NULL, 0 },
    { NULL, NULL, "", NULL, 0 },
    { NULL, NULL, " \t", NULL, 0 },
    { NULL, NULL, "; charset=utf-8", NULL, 0 },
    { NULL, NULL, "text", NULL, 0 },
    { NULL, NULL, "text/cs", NULL, 0 },
    { NULL, NULL, "text/csvx", NULL, 0 },
    { NULL, NULL, "text/csv junk", NULL, 0 },

    /* mime types of each format */
    { NULL, NULL, XML_TYPE, "xml", FORMAT_BOTH },
    { NULL, NULL, JSON_TYPE, "json", FORMAT_JSON_FLAGS },
    { NULL, NULL, "application/json", "json", FORMAT_JSON_FLAGS },
    { NULL, NULL, "text/csv", "csv", FORMAT_BOTH },
    { NULL, NULL, "text/csv; header=present", "csv", FORMAT_BOTH },
    { NULL, NULL, "text/tab-separated-values", "tsv", FORMAT_BOTH },
    { NULL, NULL, "application/turtle", "turtle", FORMAT_BOTH },
    { NULL, NULL, "application/rdf+xml", "rdfxml", FORMAT_BOTH },
    /* formats that can be written but not read */
    { NULL, NULL, "text/plain", "table", FORMAT_WRITER },
    { NULL, NULL, "text/html", "html", FORMAT_WRITER },
    { NULL, NULL, "application/xhtml+xml", "html", FORMAT_WRITER },

    /* case, parameters and surrounding space */
    { NULL, NULL, "TEXT/CSV", "csv", FORMAT_BOTH },
    { NULL, NULL, "Application/SPARQL-Results+XML", "xml", FORMAT_BOTH },
    { NULL, NULL, "text/csv;charset=utf-8", "csv", FORMAT_BOTH },
    { NULL, NULL, " \tText/CSV \t; charset=utf-8", "csv", FORMAT_BOTH },
    { NULL, NULL, "text/csv \t", "csv", FORMAT_BOTH },
    { NULL, NULL, "text/html; charset=utf-8", "html", FORMAT_WRITER },
    { NULL, NULL, JSON_TYPE "; charset=utf-8", "json", FORMAT_JSON_FLAGS },

    /* names and URIs */
    { "xml", NULL, NULL, "xml", FORMAT_BOTH },
    { "csv", NULL, NULL, "csv", FORMAT_BOTH },
    { "json", NULL, NULL, "json", FORMAT_WRITER },
    { "table", NULL, NULL, "table", FORMAT_WRITER },
    { "CSV", NULL, NULL, NULL, 0 },
    { "unknown", NULL, NULL, NULL, 0 },
    { NULL, XML_URI, NULL, "xml", FORMAT_BOTH },
    { NULL, CSV_URI, NULL, "csv", FORMAT_BOTH },
    { NULL, JSON_URI, NULL, "json", FORMAT_JSON_FLAGS },
    { NULL, "http://www.w3.org/TeamSubmission/turtle/", NULL, "turtle",
      FORMAT_BOTH },
    { NULL, UNKNOWN_URI, NULL, NULL, 0 },

    /* The first registered format with any identical value is used */
    { "csv", NULL, "text/csv", "csv", FORMAT_BOTH },
    { "csv", NULL, XML_TYPE, "xml", FORMAT_BOTH },
    { "xml", NULL, "text/csv", "xml", FORMAT_BOTH },
    { "csv", XML_URI, NULL, "xml", FORMAT_BOTH },
    { "xml", CSV_URI, NULL, "xml", FORMAT_BOTH },
    { NULL, CSV_URI, XML_TYPE, "xml", FORMAT_BOTH },
    { NULL, XML_URI, "text/csv", "xml", FORMAT_BOTH },

    /* Values that match no format do not hide those that do */
    { "csv", NULL, "application/unknown", "csv", FORMAT_BOTH },
    { NULL, CSV_URI, "application/unknown", "csv", FORMAT_BOTH },
    { "unknown", UNKNOWN_URI, "text/csv", "csv", FORMAT_BOTH },
    { "unknown", UNKNOWN_URI, "TEXT/CSV", "csv", FORMAT_BOTH },
    { "unknown", UNKNOWN_URI, "application/unknown", NULL, 0 },

    /* An identical value is preferred to an equivalent mime type */
    { "csv", NULL, "Application/SPARQL-Results+XML", "csv", FORMAT_BOTH },
    { NULL, CSV_URI, XML_TYPE "; charset=utf-8", "csv", FORMAT_BOTH }
  };
  size_t i;
  int failed = 0;

  for(i = 0; i < sizeof(cases) / sizeof(cases[0]); i++)
    failed |= test_format_lookup(world, cases[i].name, cases[i].uri,
                                 cases[i].mime_type, cases[i].expected,
                                 cases[i].flags);
  failed |= test_registered_format_mime_types(world);
  failed |= test_format_without_mime_types(world);
  failed |= test_format_writes(world);
  return failed;
}


#define NTESTS 2

const struct {
  const char* qr_string;
  int expected_vars_count;
  int expected_rows_count;
  int expected_equality;
} expected_data[NTESTS] = {
  {
    "?a\t?b\t?c\t?d\n\"a\"\t\"b\"\t\"c\"\t\"d\"\n",
    4, 1, 1
  },
  {
    "a,b,c,d,e,f\n\"a\",\"b\",\"c\",\"d\",\"e\",\"f\"\n",
    6, 1, 1
  }
};


#ifdef RASQAL_DEBUG
static void
print_bindings_results_simple(rasqal_query_results *results, FILE* output)
{
  while(!rasqal_query_results_finished(results)) {
    int i;

    fputs("row: [", output);
    for(i = 0; i < rasqal_query_results_get_bindings_count(results); i++) {
      const unsigned char *name;
      rasqal_literal *value;

      name = rasqal_query_results_get_binding_name(results, i);
      value = rasqal_query_results_get_binding_value(results, i);

      if(i > 0)
        fputs(", ", output);

      fprintf(output, "%s=", name);
      rasqal_literal_print(value, output);
    }
    fputs("]\n", output);

    rasqal_query_results_next(results);
  }
}
#endif



int
main(int argc, char *argv[])
{
  static const char* const write_error_formats[] = {
    "rdfxml", "turtle", "xml", "json", "csv", "tsv", "html", "table",
#ifdef RASQAL_RESULT_FORMAT_SRJ
    "srj",
#endif
    NULL
  };
  const char *program = rasqal_basename(argv[0]);
  rasqal_world* world = NULL;
  int failures = 0;
  int i;

  world = rasqal_new_world(); rasqal_world_open(world);

  /* Test graph loading from string */
  if(!test_graph_loading_from_string(world)) {
    fprintf(stderr, "%s: FAILED graph loading from string test\n", program);
    failures++;
  } else {
    printf("%s: PASSED graph loading from string test\n", program);
  }

  if(test_empty_bindings(world, "http://example.org/test.csv", "v\r\n") ||
     test_empty_bindings(world, "http://example.org/test.tsv", "?v\n")) {
    fprintf(stderr, "%s: FAILED empty CSV/TSV results test\n", program);
    failures++;
  }

  if(test_graph_rewinds(world)) {
    fprintf(stderr, "%s: FAILED graph results rewind test\n", program);
    failures++;
  }

  if(test_rdf_results_lengths(world)) {
    fprintf(stderr, "%s: FAILED RDF results lengths test\n", program);
    failures++;
  }

  failures += test_rdf_results_parse_errors();

#ifdef RASQAL_RESULT_FORMAT_SRJ
  if(test_srj_results(world)) {
    fprintf(stderr, "%s: FAILED SRJ results test\n", program);
    failures++;
  }
#endif

  if(test_xml_results(world)) {
    fprintf(stderr, "%s: FAILED XML results test\n", program);
    failures++;
  }

  for(i = 0; write_error_formats[i]; i++) {
    if(test_write_error(world, write_error_formats[i])) {
      fprintf(stderr, "%s: FAILED %s results write error test\n", program,
              write_error_formats[i]);
      failures++;
    }
  }

  if(test_format_lookups(world)) {
    fprintf(stderr, "%s: FAILED query results format lookup test\n", program);
    failures++;
  }

  for(i = 0; i < NTESTS; i++) {
    raptor_uri* base_uri = raptor_new_uri(world->raptor_world_ptr,
                                          (const unsigned char*)"http://example.org/");
    rasqal_query_results *qr;
    int expected_vars_count = expected_data[i].expected_vars_count;
    int vars_count;

    qr = rasqal_new_query_results_from_string(world,
                                              RASQAL_QUERY_RESULTS_BINDINGS,
                                              base_uri,
                                              expected_data[i].qr_string,
                                              0);
#ifdef RASQAL_DEBUG
    if(rasqal_get_debug_level() >= 2) {
      RASQAL_DEBUG1("Query result from string:");
      print_bindings_results_simple(qr, stderr);
      rasqal_query_results_rewind(qr);
    }
#endif

    raptor_free_uri(base_uri);

    if(!qr) {
      fprintf(stderr, "%s: failed to create query results\n", program);
      failures++;
    } else {
      rasqal_variables_table* vt;
      
      vt = rasqal_query_results_get_variables_table(qr);
      vars_count = rasqal_variables_table_get_named_variables_count(vt);
      RASQAL_DEBUG4("%s: query results test %d returned %d vars\n", program, i,
                    vars_count);
      if(vars_count != expected_vars_count) {
        fprintf(stderr,
                "%s: FAILED query results test %d returned %d vars  expected %d vars\n",
                program, i, vars_count, expected_vars_count);
        failures++;
      }
    }

    if(qr)
      rasqal_free_query_results(qr);
  }

  if(world)
    rasqal_free_world(world);

  return failures;
}

#endif /* STANDALONE */
