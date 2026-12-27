/* -*- Mode: c; c-basic-offset: 2 -*-
 *
 * rasqal_format_srj.c - Read SPARQL Results JSON format
 *
 * The reader accepts legacy "typed-literal" terms as "literal" terms with
 * a datatype and no "xml:lang". A supplied "datatype" must be non-empty
 * for either type, as must the "value" of a URI or blank node term.
 * Unknown members and their values are ignored in the root, "head" and
 * "results" objects. The "head.link", "results.distinct" and
 * "results.ordered" members are supported.
 * Unknown term members and types, binding names absent from "head.vars",
 * malformed JSON and documents with both "results" and "boolean" are errors.
 * An ASK result cannot contain "head.vars".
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
 *
 */

#ifdef HAVE_CONFIG_H
#include <rasqal_config.h>
#endif

#ifdef WIN32
#include <win32_rasqal_config.h>
#endif

#include <stdio.h>
#include <limits.h>
#include <string.h>
#ifdef HAVE_STDLIB_H
#include <stdlib.h>
#endif

#include <raptor.h>

/* Rasqal includes */
#include <rasqal.h>
#include <rasqal_internal.h>

#include <yajl/yajl_parse.h>

#ifdef HAVE_YAJL2
#define RASQAL_YAJL_LEN_TYPE size_t
#else
#define RASQAL_YAJL_LEN_TYPE unsigned int
#endif

/* Forward declarations */
static rasqal_rowsource* rasqal_query_results_get_rowsource_srj(rasqal_query_results_formatter* formatter, rasqal_world *world, rasqal_variables_table* vars_table, raptor_iostream *iostr, raptor_uri *base_uri, unsigned int flags);
static int rasqal_srj_recognise_syntax(rasqal_query_results_format_factory* factory, const unsigned char *buffer, size_t len, const unsigned char *identifier, const unsigned char *suffix, const char *mime_type);
static int rasqal_srj_rowsource_ensure_variables(rasqal_rowsource* rowsource, void* user_data);
static int rasqal_srj_get_boolean(rasqal_query_results_formatter *formatter, rasqal_world* world, raptor_iostream *iostr, raptor_uri *base_uri, unsigned int flags);
static rasqal_literal* rasqal_srj_create_literal(rasqal_world* world, const char* type, const char* value, const char* datatype, const char* lang);

/* Writer forward declarations */
static int rasqal_query_results_write_srj(rasqal_query_results_formatter* formatter, raptor_iostream *iostr, rasqal_query_results* results, raptor_uri *base_uri);
static void rasqal_srj_write_head(raptor_iostream* iostr, rasqal_query_results* results);
static void rasqal_srj_write_boolean(raptor_iostream* iostr, rasqal_query_results* results);
static int rasqal_srj_write_results(raptor_iostream* iostr, rasqal_query_results* results, rasqal_query* query);
static void rasqal_srj_write_uri(raptor_iostream* iostr, raptor_uri* uri);
static void rasqal_srj_write_literal(raptor_iostream* iostr, rasqal_literal* literal);
static void rasqal_srj_write_bnode(raptor_iostream* iostr, const unsigned char* bnode_id);

/* Parsing state machine */
typedef enum {
  STATE_BEFORE_ROOT,
  STATE_IN_ROOT,
  STATE_IN_LINK_ARRAY,
  STATE_IN_HEAD,
  STATE_IN_VARS_ARRAY,
  STATE_IN_RESULTS,
  STATE_IN_BINDINGS_ARRAY,
  STATE_IN_BINDING_OBJECT,
  STATE_IN_VALUE_OBJECT,
  STATE_COMPLETE
} rasqal_srj_context_state;

/* JSON object members can arrive in either order. Keep names only for
 * bindings without a known column offset. Empty objects still
 * contribute a row, even when there are no bound values. */
typedef struct rasqal_srj_binding_s {
  struct rasqal_srj_binding_s* next;
  int row;
  int offset;
  char* name;
  rasqal_literal* value;
} rasqal_srj_binding;

typedef struct {
  rasqal_rowsource* rowsource;
  rasqal_world* world;
  raptor_iostream* iostr;
  yajl_handle handle;
  rasqal_srj_context_state state;
  int skip_member;
  size_t skip_depth;
  char* current_key;
  char* variable_name;
  char* value_type;
  char* value_value;
  char* value_datatype;
  char* value_lang;
  int head_seen;
  int vars_seen;
  int results_seen;
  int bindings_seen;
  int boolean_value;
  int rows_count;
  int current_row_index;
  rasqal_srj_binding* first;
  rasqal_srj_binding* last;
} rasqal_srj_context;

/* YAJL memory allocators using Rasqal's memory management */
static void*
rasqal_srj_yajl_malloc(void* ctx, RASQAL_YAJL_LEN_TYPE size)
{
  (void)ctx; /* unused parameter */
  return RASQAL_MALLOC(void*, size);
}

static void*
rasqal_srj_yajl_realloc(void* ctx, void* ptr, RASQAL_YAJL_LEN_TYPE size)
{
  (void)ctx; /* unused parameter */
  return RASQAL_REALLOC(void*, ptr, size);
}

static void
rasqal_srj_yajl_free(void* ctx, void* ptr)
{
  (void)ctx; /* unused parameter */
  RASQAL_FREE(void*, ptr);
}

static yajl_alloc_funcs rasqal_srj_yajl_alloc_funcs = {
  rasqal_srj_yajl_malloc,
  rasqal_srj_yajl_realloc,
  rasqal_srj_yajl_free,
  NULL
};

/* YAJL callback functions */
static int rasqal_srj_null_handler(void* ctx);
static int rasqal_srj_number_handler(void* ctx, const char* value, RASQAL_YAJL_LEN_TYPE len);
static int rasqal_srj_boolean_handler(void* ctx, int value);
static int rasqal_srj_string_handler(void* ctx, const unsigned char* str, RASQAL_YAJL_LEN_TYPE len);
static int rasqal_srj_start_map_handler(void* ctx);
static int rasqal_srj_map_key_handler(void* ctx, const unsigned char* key, RASQAL_YAJL_LEN_TYPE len);
static int rasqal_srj_end_map_handler(void* ctx);
static int rasqal_srj_start_array_handler(void* ctx);
static int rasqal_srj_end_array_handler(void* ctx);

static yajl_callbacks srj_callbacks = {
  rasqal_srj_null_handler,
  rasqal_srj_boolean_handler,
  NULL, /* integer */
  NULL, /* double */
  rasqal_srj_number_handler,
  rasqal_srj_string_handler,
  rasqal_srj_start_map_handler,
  rasqal_srj_map_key_handler,
  rasqal_srj_end_map_handler,
  rasqal_srj_start_array_handler,
  rasqal_srj_end_array_handler
};

static const char* const srj_names[] = { "srj", NULL};

static const char* const srj_uri_strings[] = {
  "http://www.w3.org/ns/formats/SPARQL_Results_JSON",
  NULL
};

static const raptor_type_q srj_types[] = {
  { "application/sparql-results+json", 31, 10},
  { "application/json", 16, 5},
  { NULL, 0, 0}
};

static int
rasqal_query_results_srj_register_factory(rasqal_query_results_format_factory *factory)
{
  int rc = 0;

  factory->desc.names = srj_names;
  factory->desc.mime_types = srj_types;

  factory->desc.label = "SPARQL Results JSON";
  factory->desc.uri_strings = srj_uri_strings;

  factory->desc.flags = 0;

  factory->write         = rasqal_query_results_write_srj;
  factory->get_rowsource = rasqal_query_results_get_rowsource_srj;
  factory->recognise_syntax = rasqal_srj_recognise_syntax;
  factory->get_boolean      = rasqal_srj_get_boolean;

  return rc;
}

/* Initialize the SRJ reader subsystem */
int
rasqal_init_result_format_srj(rasqal_world* world)
{
  return !rasqal_world_register_query_results_format_factory(world,
                                                             &rasqal_query_results_srj_register_factory);
}

/* Format recognition function */
static int
rasqal_srj_recognise_syntax(rasqal_query_results_format_factory* factory,
                            const unsigned char *buffer, size_t len,
                            const unsigned char *identifier,
                            const unsigned char *suffix,
                            const char *mime_type)
{
  int score = 0;
  (void)factory; /* unused parameter */
  (void)identifier; /* unused parameter */

  if(suffix) {
    if(!strcmp((const char*)suffix, "srj"))
      score = 9;
  }

  if(mime_type) {
    if(!strcmp(mime_type, "application/sparql-results+json") ||
       !strcmp(mime_type, "application/json"))
      score = 6;
  }

  if(!score && buffer && len > 10) {
    /* Look for SRJ-specific JSON structure */
    if(strstr((const char*)buffer, "\"head\"") &&
       (strstr((const char*)buffer, "\"vars\"") ||
        strstr((const char*)buffer, "\"boolean\"")))
      score = 4;
  }

  return score;
}

/* Error handling */
static int
rasqal_srj_reject(rasqal_srj_context* context, const char* reason,
                  const char* member)
{
  if(context->variable_name)
    rasqal_log_error_simple(context->world, RAPTOR_LOG_LEVEL_ERROR, NULL,
                            "SRJ parse error: %s '%s' for variable '%s' in row %d",
                            reason, member, context->variable_name,
                            context->rows_count + 1);
  else
    rasqal_log_error_simple(context->world, RAPTOR_LOG_LEVEL_ERROR, NULL,
                            "SRJ parse error: %s '%s'", reason, member);
  return 0;
}


static int
rasqal_srj_unexpected_value(rasqal_srj_context* context)
{
  const char* member = context->current_key;

  switch(context->state) {
    case STATE_IN_LINK_ARRAY:
      member = "head.link";
      break;
    case STATE_IN_VARS_ARRAY:
      member = "head.vars";
      break;
    case STATE_IN_BINDINGS_ARRAY:
      member = "results.bindings";
      break;
    case STATE_BEFORE_ROOT:
    case STATE_COMPLETE:
      member = "document root";
      break;
    case STATE_IN_ROOT:
    case STATE_IN_HEAD:
    case STATE_IN_RESULTS:
    case STATE_IN_BINDING_OBJECT:
    case STATE_IN_VALUE_OBJECT:
      break;
  }
  return rasqal_srj_reject(context, "Unexpected value for",
                           member ? member : "document root");
}


static void
rasqal_srj_handle_parse_error(rasqal_srj_context* context,
                              yajl_status status,
                              const unsigned char* json_text,
                              size_t json_length)
{
  unsigned char* error_str;

  /* A callback has already reported the offending member. */
  if(status == yajl_status_client_canceled)
    return;

#ifdef HAVE_YAJL2
  error_str = yajl_get_error(context->handle, 1, json_text, json_length);
#else
  error_str = yajl_get_error(context->handle, 1, json_text, json_length);
#endif

  rasqal_log_error_simple(context->world, RAPTOR_LOG_LEVEL_ERROR,
                          NULL, /* FIXME: add locator */
                          "SRJ parse error: %s", error_str);

  yajl_free_error(context->handle, error_str);
}

/* Release the fields of a completed or partially parsed RDF term. */
static void
rasqal_srj_clear_value(rasqal_srj_context* context)
{
  if(context->value_type) {
    RASQAL_FREE(char*, context->value_type);
    context->value_type = NULL;
  }

  if(context->value_value) {
    RASQAL_FREE(char*, context->value_value);
    context->value_value = NULL;
  }

  if(context->value_datatype) {
    RASQAL_FREE(char*, context->value_datatype);
    context->value_datatype = NULL;
  }

  if(context->value_lang) {
    RASQAL_FREE(char*, context->value_lang);
    context->value_lang = NULL;
  }
}


static void
rasqal_srj_pop_binding(rasqal_srj_context* context)
{
  rasqal_srj_binding* binding = context->first;
  context->first = binding->next;
  if(!context->first)
    context->last = NULL;
  if(binding->value)
    rasqal_free_literal(binding->value);
  if(binding->name)
    RASQAL_FREE(char*, binding->name);
  RASQAL_FREE(rasqal_srj_binding*, binding);
}


static void
rasqal_srj_context_finish(rasqal_srj_context* context)
{
  if(context->handle)
    yajl_free(context->handle);
  if(context->current_key)
    RASQAL_FREE(char*, context->current_key);
  if(context->variable_name)
    RASQAL_FREE(char*, context->variable_name);
  rasqal_srj_clear_value(context);
  while(context->first)
    rasqal_srj_pop_binding(context);
  RASQAL_FREE(rasqal_srj_context*, context);
}

/* Helper function to duplicate a string with length */
static char*
rasqal_srj_strndup(const unsigned char* str, RASQAL_YAJL_LEN_TYPE len)
{
  char* result = RASQAL_MALLOC(char*, len + 1);
  if(result) {
    memcpy(result, str, len);
    result[len] = '\0';
  }
  return result;
}

/* Create literal from SRJ type/value/datatype/lang */
static rasqal_literal*
rasqal_srj_create_literal(rasqal_world* world,
                          const char* type,
                          const char* value,
                          const char* datatype,
                          const char* lang)
{
  if(!type || !value)
    return NULL;

  if(!strcmp(type, "uri")) {
    raptor_uri* uri = raptor_new_uri(world->raptor_world_ptr,
                                     (const unsigned char*)value);
    if(!uri)
      return NULL;
    return rasqal_new_uri_literal(world, uri);
  } else if(!strcmp(type, "literal")) {
    raptor_uri* dt_uri = NULL;
    unsigned char* copied_value;
    char* copied_lang = NULL;

    /* Copy the value string to avoid memory corruption */
    size_t value_len = strlen(value);
    copied_value = RASQAL_MALLOC(unsigned char*, value_len + 1);
    if(!copied_value)
      return NULL;
    memcpy(copied_value, value, value_len + 1);

    /* Copy the language string if present */
    if(lang) {
      size_t lang_len = strlen(lang);
      copied_lang = RASQAL_MALLOC(char*, lang_len + 1);
      if(!copied_lang) {
        RASQAL_FREE(unsigned char*, copied_value);
        return NULL;
      }
      memcpy(copied_lang, lang, lang_len + 1);
    }

    if(datatype) {
      dt_uri = raptor_new_uri(world->raptor_world_ptr,
                              (const unsigned char*)datatype);
      if(!dt_uri) {
        if(copied_lang)
          RASQAL_FREE(char*, copied_lang);
        RASQAL_FREE(unsigned char*, copied_value);
        return NULL;
      }
    }
    return rasqal_new_string_literal(world, copied_value,
                                     copied_lang, dt_uri, NULL);
  } else if(!strcmp(type, "bnode")) {
    /* Copy the value string for bnode as well */
    size_t value_len = strlen(value);
    unsigned char* copied_value = RASQAL_MALLOC(unsigned char*, value_len + 1);
    if(!copied_value)
      return NULL;
    memcpy(copied_value, value, value_len + 1);
    return rasqal_new_simple_literal(world, RASQAL_LITERAL_BLANK,
                                     copied_value);
  }
  return NULL;
}

static int
rasqal_srj_is_extension(rasqal_srj_context_state state, const char* key)
{
  switch(state) {
    case STATE_IN_ROOT:
      return strcmp(key, "head") && strcmp(key, "results") &&
             strcmp(key, "boolean");
    case STATE_IN_HEAD:
      return strcmp(key, "vars") && strcmp(key, "link");
    case STATE_IN_RESULTS:
      return strcmp(key, "bindings") && strcmp(key, "ordered") &&
             strcmp(key, "distinct");
    case STATE_BEFORE_ROOT:
    case STATE_IN_LINK_ARRAY:
    case STATE_IN_VARS_ARRAY:
    case STATE_IN_BINDINGS_ARRAY:
    case STATE_IN_BINDING_OBJECT:
    case STATE_IN_VALUE_OBJECT:
    case STATE_COMPLETE:
      return 0;
  }
  return 0;
}


static char**
rasqal_srj_term_field(rasqal_srj_context* context, const char* key)
{
  if(!strcmp(key, "type"))
    return &context->value_type;
  if(!strcmp(key, "value"))
    return &context->value_value;
  if(!strcmp(key, "datatype"))
    return &context->value_datatype;
  if(!strcmp(key, "xml:lang"))
    return &context->value_lang;
  return NULL;
}


static int
rasqal_srj_skip_scalar(rasqal_srj_context* context)
{
  if(!context->skip_member)
    return 0;
  if(!context->skip_depth)
    context->skip_member = 0;
  return 1;
}


/* YAJL callback implementations. Returning zero cancels an invalid input. */
static int
rasqal_srj_null_handler(void* ctx)
{
  rasqal_srj_context* context = (rasqal_srj_context*)ctx;

  return rasqal_srj_skip_scalar(context) || rasqal_srj_unexpected_value(context);
}


static int
rasqal_srj_number_handler(void* ctx, const char* value, RASQAL_YAJL_LEN_TYPE len)
{
  rasqal_srj_context* context = (rasqal_srj_context*)ctx;

  (void)value;
  (void)len;
  return rasqal_srj_skip_scalar(context) || rasqal_srj_unexpected_value(context);
}


static int
rasqal_srj_boolean_handler(void* ctx, int value)
{
  rasqal_srj_context* context = (rasqal_srj_context*)ctx;
  const char* key = context->current_key;

  if(rasqal_srj_skip_scalar(context))
    return 1;
  /* Older writers include these flags alongside bindings. */
  if(context->state == STATE_IN_RESULTS &&
     (!strcmp(key, "ordered") || !strcmp(key, "distinct")))
    return 1;

  if(context->state != STATE_IN_ROOT || strcmp(key, "boolean"))
    return rasqal_srj_unexpected_value(context);
  if(context->results_seen)
    return rasqal_srj_reject(context, "Member 'boolean' conflicts with", "results");
  if(context->boolean_value >= 0)
    return rasqal_srj_reject(context, "Duplicate member", key);
  context->boolean_value = value;
  return 1;
}


static int
rasqal_srj_string_handler(void* ctx, const unsigned char* str,
                          RASQAL_YAJL_LEN_TYPE len)
{
  rasqal_srj_context* context = (rasqal_srj_context*)ctx;
  const char* key = context->current_key;
  char** field;

  if(rasqal_srj_skip_scalar(context))
    return 1;
  if(memchr(str, 0, len))
    return rasqal_srj_unexpected_value(context);
  if(context->state == STATE_IN_LINK_ARRAY)
    return 1;
  if(context->state == STATE_IN_VARS_ARRAY) {
    rasqal_rowsource* rs = context->rowsource;
    rasqal_variable* v;
    char* name;
    int offset;

    if(!len)
      return rasqal_srj_reject(context, "Empty variable name in", "head.vars");
    /* YAJL strings need not be NUL terminated. */
    name = rasqal_srj_strndup(str, len);
    if(!name)
      return rasqal_srj_reject(context, "Could not read", "head.vars");
    v = rasqal_variables_table_add2(rs->vars_table, RASQAL_VARIABLE_TYPE_NORMAL,
                                    (const unsigned char*)name, len, NULL);
    RASQAL_FREE(char*, name);
    if(!v)
      return rasqal_srj_reject(context, "Could not read", "head.vars");
    offset = rs->size;
    if(rasqal_rowsource_add_variable(rs, v) != offset)
      offset = -1;
    rasqal_free_variable(v);
    if(offset < 0)
      return rasqal_srj_reject(context, "Duplicate or invalid variable in", "head.vars");
    return 1;
  }
  if(context->state != STATE_IN_VALUE_OBJECT)
    return rasqal_srj_unexpected_value(context);

  field = rasqal_srj_term_field(context, key);
  *field = rasqal_srj_strndup(str, len);
  return *field != NULL || rasqal_srj_reject(context, "Could not read term member", key);
}


static int
rasqal_srj_map_key_handler(void* ctx, const unsigned char* key,
                           RASQAL_YAJL_LEN_TYPE len)
{
  rasqal_srj_context* context = (rasqal_srj_context*)ctx;
  int embedded_nul;

  if(context->skip_member)
    return 1;
  if(context->current_key)
    RASQAL_FREE(char*, context->current_key);
  context->current_key = rasqal_srj_strndup(key, len);
  if(!context->current_key)
    return rasqal_srj_reject(context, "Could not read", "JSON member name");

  embedded_nul = memchr(key, 0, len) != NULL;
  if(rasqal_srj_is_extension(context->state,
                             embedded_nul ? "" : context->current_key)) {
    context->skip_member = 1;
    return 1;
  }
  if(embedded_nul)
    return rasqal_srj_reject(context, "NUL in member name beginning with",
                             context->current_key);
  if(context->state == STATE_IN_BINDING_OBJECT && !len)
    return rasqal_srj_reject(context, "Empty variable name in", "results.bindings");
  if(context->state == STATE_IN_VALUE_OBJECT) {
    char** field = rasqal_srj_term_field(context, context->current_key);
    if(!field)
      return rasqal_srj_reject(context, "Unknown term member",
                               context->current_key);
    if(*field)
      return rasqal_srj_reject(context, "Duplicate term member",
                               context->current_key);
  }
  return 1;
}


static int
rasqal_srj_start_map_handler(void* ctx)
{
  rasqal_srj_context* context = (rasqal_srj_context*)ctx;
  const char* key = context->current_key;

  if(context->skip_member) {
    context->skip_depth++;
    return 1;
  }
  switch(context->state) {
    case STATE_BEFORE_ROOT:
      context->state = STATE_IN_ROOT;
      break;
    case STATE_IN_ROOT:
      if(!strcmp(key, "head") && !context->head_seen) {
        context->head_seen = 1;
        context->state = STATE_IN_HEAD;
      } else if(!strcmp(key, "results") && !context->results_seen) {
        if(context->boolean_value >= 0)
          return rasqal_srj_reject(context, "Member 'results' conflicts with", "boolean");
        if(!context->rowsource)
          return rasqal_srj_unexpected_value(context);
        context->results_seen = 1;
        context->state = STATE_IN_RESULTS;
      } else
        return rasqal_srj_unexpected_value(context);
      break;
    case STATE_IN_BINDINGS_ARRAY:
      if(context->rows_count == INT_MAX)
        return rasqal_srj_reject(context, "Too many rows in", "results.bindings");
      context->state = STATE_IN_BINDING_OBJECT;
      break;
    case STATE_IN_BINDING_OBJECT:
      context->variable_name = context->current_key;
      context->current_key = NULL;
      context->state = STATE_IN_VALUE_OBJECT;
      break;
    case STATE_IN_LINK_ARRAY:
    case STATE_IN_HEAD:
    case STATE_IN_VARS_ARRAY:
    case STATE_IN_RESULTS:
    case STATE_IN_VALUE_OBJECT:
    case STATE_COMPLETE:
    default:
      return rasqal_srj_unexpected_value(context);
  }
  return 1;
}


static int
rasqal_srj_end_map_handler(void* ctx)
{
  rasqal_srj_context* context = (rasqal_srj_context*)ctx;
  rasqal_srj_binding* binding;
  const char* type = context->value_type;

  if(context->skip_member) {
    if(!--context->skip_depth)
      context->skip_member = 0;
    return 1;
  }
  switch(context->state) {
    case STATE_IN_HEAD:
    case STATE_IN_RESULTS:
      context->state = STATE_IN_ROOT;
      break;
    case STATE_IN_ROOT:
      context->state = STATE_COMPLETE;
      break;
    case STATE_IN_BINDING_OBJECT:
      context->rows_count++;
      context->state = STATE_IN_BINDINGS_ARRAY;
      break;
    case STATE_IN_VALUE_OBJECT:
      if(!type)
        return rasqal_srj_reject(context, "Missing term member", "type");
      if(!strcmp(type, "typed-literal")) {
        if(context->value_lang)
          return rasqal_srj_reject(context, "Term type 'typed-literal' forbids",
                                   "xml:lang");
        if(!context->value_datatype || !*context->value_datatype)
          return rasqal_srj_reject(context,
                                   "Term type 'typed-literal' requires a non-empty",
                                   "datatype");
        type = "literal";
      } else if(strcmp(type, "literal") && strcmp(type, "uri") && strcmp(type, "bnode"))
        return rasqal_srj_reject(context, "Unknown term type", type);
      if(!context->value_value)
        return rasqal_srj_reject(context, "Missing term member", "value");
      if(!*context->value_value && strcmp(type, "literal"))
        return rasqal_srj_reject(context, "Empty term member", "value");
      if(context->value_lang && context->value_datatype)
        return rasqal_srj_reject(context, "Term member 'xml:lang' conflicts with", "datatype");
      if((context->value_lang || context->value_datatype) && strcmp(type, "literal"))
        return rasqal_srj_reject(context, "Unexpected datatype or language for term type", type);
      if(context->value_datatype && !*context->value_datatype)
        return rasqal_srj_reject(context, "Empty term member", "datatype");
      binding = RASQAL_CALLOC(rasqal_srj_binding*, 1, sizeof(*binding));
      if(!binding)
        return rasqal_srj_reject(context, "Could not allocate term of type", type);
      binding->value = rasqal_srj_create_literal(context->world, type,
          context->value_value, context->value_datatype, context->value_lang);
      if(!binding->value) {
        RASQAL_FREE(rasqal_srj_binding*, binding);
        return rasqal_srj_reject(context, "Could not create term from member", "value");
      }
      binding->offset = -1;
      if(context->vars_seen)
        binding->offset = rasqal_rowsource_get_variable_offset_by_name(
            context->rowsource, (const unsigned char*)context->variable_name);
      if(binding->offset >= 0)
        RASQAL_FREE(char*, context->variable_name);
      else
        binding->name = context->variable_name;
      context->variable_name = NULL;
      binding->row = context->rows_count;
      if(context->last)
        context->last->next = binding;
      else
        context->first = binding;
      context->last = binding;
      rasqal_srj_clear_value(context);
      context->state = STATE_IN_BINDING_OBJECT;
      break;
    case STATE_BEFORE_ROOT:
    case STATE_IN_LINK_ARRAY:
    case STATE_IN_VARS_ARRAY:
    case STATE_IN_BINDINGS_ARRAY:
    case STATE_COMPLETE:
    default:
      return rasqal_srj_unexpected_value(context);
  }
  return 1;
}


static int
rasqal_srj_start_array_handler(void* ctx)
{
  rasqal_srj_context* context = (rasqal_srj_context*)ctx;
  const char* key = context->current_key;

  if(context->skip_member) {
    context->skip_depth++;
    return 1;
  }
  if(context->state == STATE_IN_HEAD && !strcmp(key, "vars") &&
     !context->vars_seen) {
    if(!context->rowsource)
      return rasqal_srj_reject(context, "ASK results cannot contain", "head.vars");
    context->vars_seen = 1;
    context->state = STATE_IN_VARS_ARRAY;
  } else if(context->state == STATE_IN_HEAD && !strcmp(key, "link"))
    context->state = STATE_IN_LINK_ARRAY;
  else if(context->state == STATE_IN_RESULTS && !strcmp(key, "bindings") &&
          !context->bindings_seen) {
    context->bindings_seen = 1;
    context->state = STATE_IN_BINDINGS_ARRAY;
  } else
    return rasqal_srj_unexpected_value(context);
  return 1;
}


static int
rasqal_srj_end_array_handler(void* ctx)
{
  rasqal_srj_context* context = (rasqal_srj_context*)ctx;

  if(context->skip_member) {
    if(!--context->skip_depth)
      context->skip_member = 0;
    return 1;
  }
  if(context->state == STATE_IN_VARS_ARRAY ||
     context->state == STATE_IN_LINK_ARRAY)
    context->state = STATE_IN_HEAD;
  else if(context->state == STATE_IN_BINDINGS_ARRAY)
    context->state = STATE_IN_RESULTS;
  else
    return rasqal_srj_unexpected_value(context);
  return 1;
}


/* Always finish the parser, even after seeing a boolean or the last row.
 * A later chunk may still contain a syntax error or a conflicting body. */
static int
rasqal_srj_parse(rasqal_srj_context* context)
{
  unsigned char buffer[1024];
  const char* missing_member = NULL;
  yajl_status status;
  int len;

  while((len = raptor_iostream_read_bytes(buffer, 1, sizeof(buffer),
                                           context->iostr)) > 0) {
    status = yajl_parse(context->handle, buffer, len);
    if(status != yajl_status_ok
#ifndef HAVE_YAJL2
       && status != yajl_status_insufficient_data
#endif
    ) {
      rasqal_srj_handle_parse_error(context, status, buffer, len);
      return 1;
    }
  }
  if(len < 0)
    return 1;
#ifdef HAVE_YAJL2
  status = yajl_complete_parse(context->handle);
#else
  status = yajl_parse_complete(context->handle);
#endif
  if(status != yajl_status_ok) {
    rasqal_srj_handle_parse_error(context, status, buffer, 0);
    return 1;
  }
  if(context->state != STATE_COMPLETE || !context->head_seen)
    missing_member = "head";
  else if(context->rowsource) {
    /* Let callers retry a valid ASK document with the boolean reader. */
    if(context->boolean_value >= 0) {
      if(context->vars_seen)
        rasqal_srj_reject(context, "ASK results cannot contain", "head.vars");
      return 1;
    }
    if(!context->results_seen)
      missing_member = "results";
    else if(!context->vars_seen)
      missing_member = "head.vars";
    else if(!context->bindings_seen)
      missing_member = "results.bindings";
  } else if(context->boolean_value < 0)
    missing_member = "boolean";
  if(missing_member) {
    rasqal_srj_reject(context, "Missing required member", missing_member);
    return 1;
  }
  return 0;
}


static int
rasqal_srj_rowsource_finish(rasqal_rowsource* rowsource, void *user_data)
{
  (void)rowsource;
  rasqal_srj_context_finish((rasqal_srj_context*)user_data);
  return 0;
}


static rasqal_row*
rasqal_srj_rowsource_read_row(rasqal_rowsource* rowsource, void *user_data)
{
  rasqal_srj_context* context = (rasqal_srj_context*)user_data;
  rasqal_row* row;

  if(context->current_row_index == context->rows_count)
    return NULL;
  row = rasqal_new_row(rowsource);
  if(!row)
    goto failed;
  while(context->first && context->first->row == context->current_row_index) {
    rasqal_srj_binding* binding = context->first;
    int offset = binding->offset;
    if(binding->name)
      offset = rasqal_rowsource_get_variable_offset_by_name(rowsource,
                                        (const unsigned char*)binding->name);
    if(offset < 0) {
      rasqal_log_error_simple(context->world, RAPTOR_LOG_LEVEL_ERROR, NULL,
                              "SRJ parse error: Variable '%s' in row %d is absent from 'head.vars'",
                              binding->name, context->current_row_index + 1);
      goto failed;
    }
    if(row->values[offset]) {
      rasqal_variable* variable = rasqal_rowsource_get_variable_by_offset(rowsource, offset);
      rasqal_log_error_simple(context->world, RAPTOR_LOG_LEVEL_ERROR, NULL,
                              "SRJ parse error: Duplicate variable '%s' in row %d",
                              variable->name, context->current_row_index + 1);
      goto failed;
    }
    row->values[offset] = binding->value;
    binding->value = NULL;
    rasqal_srj_pop_binding(context);
  }
  context->current_row_index++;
  return row;

  failed:
  if(row)
    rasqal_free_row(row);
  rowsource->failed = 1;
  return NULL;
}


static int
rasqal_srj_rowsource_ensure_variables(rasqal_rowsource* rowsource, void* user_data)
{
  rasqal_srj_context* context = (rasqal_srj_context*)user_data;

  context->rowsource = rowsource;
  if(rasqal_srj_parse(context))
    return 1;
  if(!context->rows_count)
    rowsource->flags |= RASQAL_ROWSOURCE_FLAGS_EMPTY_RESULT;
  return 0;
}

static const rasqal_rowsource_handler rasqal_srj_rowsource_handler = {
  /* .version = */ 1,
  "srj",
  /* .init = */ NULL,
  /* .finish = */ rasqal_srj_rowsource_finish,
  /* .ensure_variables = */ rasqal_srj_rowsource_ensure_variables,
  /* .read_row = */ rasqal_srj_rowsource_read_row,
  /* .read_all_rows = */ NULL,
  /* .reset = */ NULL,
  /* .get_inner_rowsource = */ NULL,
  /* .set_origin = */ NULL
};

static rasqal_srj_context*
rasqal_srj_new_context(rasqal_world* world, raptor_iostream* iostr)
{
  rasqal_srj_context* context;

  context = RASQAL_CALLOC(rasqal_srj_context*, 1, sizeof(*context));
  if(!context)
    return NULL;

  context->world = world;
  context->state = STATE_BEFORE_ROOT;
  context->boolean_value = -1; /* unknown */

  /* Initialize YAJL parser */
#ifdef HAVE_YAJL2
  context->handle = yajl_alloc(&srj_callbacks, &rasqal_srj_yajl_alloc_funcs, context);
  if(context->handle) {
    yajl_config(context->handle, yajl_allow_comments, 0);
    yajl_config(context->handle, yajl_dont_validate_strings, 0);
  }
#else
  yajl_parser_config config = { 0, 0 }; /* no comments, validate strings */
  context->handle = yajl_alloc(&srj_callbacks, &config, &rasqal_srj_yajl_alloc_funcs, context);
#endif

  if(!context->handle) {
    rasqal_srj_context_finish(context);
    return NULL;
  }

  context->iostr = iostr;

  return context;
}


/* Formatter boolean result support */
static int
rasqal_srj_get_boolean(rasqal_query_results_formatter *formatter,
                       rasqal_world* world, raptor_iostream *iostr,
                       raptor_uri *base_uri, unsigned int flags)
{
  rasqal_srj_context* context;
  int bv;
  (void)formatter; /* unused parameter */
  (void)base_uri; /* unused parameter */
  (void)flags; /* unused parameter */

  context = rasqal_srj_new_context(world, iostr);
  if(!context)
    return -1;
  bv = rasqal_srj_parse(context) ? -1 : context->boolean_value;
  rasqal_srj_context_finish(context);
  return bv;
}


/* Main rowsource constructor */
static rasqal_rowsource*
rasqal_query_results_get_rowsource_srj(rasqal_query_results_formatter* formatter,
                                       rasqal_world* world,
                                       rasqal_variables_table* vars_table,
                                       raptor_iostream* iostr,
                                       raptor_uri* base_uri,
                                       unsigned int flags)
{
  rasqal_srj_context* context;
  (void)formatter; /* unused parameter */
  (void)base_uri; /* unused parameter */
  (void)flags; /* unused parameter */

  context = rasqal_srj_new_context(world, iostr);
  if(!context)
    return NULL;
  return rasqal_new_rowsource_from_handler(world, NULL, context,
                                           &rasqal_srj_rowsource_handler,
                                           vars_table, 0);
}

/* SRJ Writing Implementation */

/* Helper function to write URI terms */
static void
rasqal_srj_write_uri(raptor_iostream* iostr, raptor_uri* uri)
{
  const unsigned char* str;
  size_t str_len;

  raptor_iostream_counted_string_write("\"type\": \"uri\", \"value\": \"", 25,
                                       iostr);
  str = raptor_uri_as_counted_string(uri, &str_len);
  str_len = strlen(RASQAL_GOOD_CAST(const char*, str));
  raptor_string_escaped_write(str, str_len, '\"',
                              RAPTOR_ESCAPED_WRITE_JSON_LITERAL, iostr);
  raptor_iostream_write_byte('\"', iostr);
}

/* Helper function to write literal terms */
static void
rasqal_srj_write_literal(raptor_iostream* iostr, rasqal_literal* literal)
{
  raptor_iostream_counted_string_write("\"type\": \"literal\", \"value\": \"",
                                       29, iostr);
  raptor_string_escaped_write(literal->string, literal->string_len, '\"',
                              RAPTOR_ESCAPED_WRITE_JSON_LITERAL, iostr);
  raptor_iostream_write_byte('\"', iostr);

  if(literal->language) {
    raptor_iostream_counted_string_write(", \"xml:lang\": \"", 15, iostr);
    raptor_iostream_string_write(RASQAL_GOOD_CAST(const unsigned char*, literal->language), iostr);
    raptor_iostream_write_byte('\"', iostr);
  }

  if(literal->datatype) {
    const unsigned char* dt_str;
    raptor_iostream_counted_string_write(", \"datatype\": \"", 15, iostr);
    dt_str = raptor_uri_as_string(literal->datatype);
    raptor_iostream_string_write(dt_str, iostr);
    raptor_iostream_write_byte('\"', iostr);
  }
}

/* Helper function to write blank node terms */
static void
rasqal_srj_write_bnode(raptor_iostream* iostr, const unsigned char* bnode_id)
{
  raptor_iostream_counted_string_write("\"type\": \"bnode\", \"value\": \"", 27, iostr);
  raptor_string_ntriples_write(bnode_id, strlen(RASQAL_GOOD_CAST(const char*, bnode_id)), '\"', iostr);
  raptor_iostream_write_byte('\"', iostr);
}

/* Write head section */
static void
rasqal_srj_write_head(raptor_iostream* iostr, rasqal_query_results* results)
{
  int i;

  raptor_iostream_counted_string_write("  \"head\": {\n", 12, iostr);

  if(rasqal_query_results_is_bindings(results)) {
    raptor_iostream_counted_string_write("    \"vars\": [", 13, iostr);

    for(i = 0; 1; i++) {
      const unsigned char *name = rasqal_query_results_get_binding_name(results, i);
      if(!name)
        break;

      if(i > 0)
        raptor_iostream_counted_string_write(", ", 2, iostr);

      raptor_iostream_write_byte('\"', iostr);
      raptor_iostream_string_write(name, iostr);
      raptor_iostream_write_byte('\"', iostr);
    }

    raptor_iostream_counted_string_write("]\n", 2, iostr);
  }

  raptor_iostream_counted_string_write("  },\n", 5, iostr);
}

/* Write boolean results */
static void
rasqal_srj_write_boolean(raptor_iostream* iostr, rasqal_query_results* results)
{
  raptor_iostream_counted_string_write("  \"boolean\": ", 12, iostr);

  if(rasqal_query_results_get_boolean(results))
    raptor_iostream_counted_string_write("true", 4, iostr);
  else
    raptor_iostream_counted_string_write("false", 5, iostr);
}

/* Write results section */
static int
rasqal_srj_write_results(raptor_iostream* iostr, rasqal_query_results* results, rasqal_query* query)
{
  int row_comma = 0;

  raptor_iostream_counted_string_write("  \"results\": {\n", 15, iostr);

  /* Write optional metadata */
  if(query) {
    raptor_iostream_counted_string_write("    \"ordered\": ", 15, iostr);
    if(rasqal_query_get_order_condition(query, 0) != NULL)
      raptor_iostream_counted_string_write("true", 4, iostr);
    else
      raptor_iostream_counted_string_write("false", 5, iostr);
    raptor_iostream_counted_string_write(",\n", 2, iostr);

    raptor_iostream_counted_string_write("    \"distinct\": ", 16, iostr);
    if(rasqal_query_get_distinct(query))
      raptor_iostream_counted_string_write("true", 4, iostr);
    else
      raptor_iostream_counted_string_write("false", 5, iostr);
    raptor_iostream_counted_string_write(",\n", 2, iostr);
  }

  /* Write bindings array */
  raptor_iostream_counted_string_write("    \"bindings\": [\n", 18, iostr);

  while(!rasqal_query_results_finished(results)) {
    int column_comma = 0;
    int i;

    if(row_comma)
      raptor_iostream_counted_string_write(",\n", 2, iostr);

    raptor_iostream_counted_string_write("      {\n", 8, iostr);

    for(i = 0; i < rasqal_query_results_get_bindings_count(results); i++) {
      const unsigned char *name = rasqal_query_results_get_binding_name(results, i);
      rasqal_literal *l = rasqal_query_results_get_binding_value(results, i);

      if(l) {
        if(column_comma)
          raptor_iostream_counted_string_write(",\n", 2, iostr);

        raptor_iostream_counted_string_write("        \"", 9, iostr);
        raptor_iostream_string_write(name, iostr);
        raptor_iostream_counted_string_write("\": { ", 5, iostr);

        switch(l->type) {
          case RASQAL_LITERAL_URI:
            rasqal_srj_write_uri(iostr, l->value.uri);
            break;
          case RASQAL_LITERAL_BLANK:
            rasqal_srj_write_bnode(iostr, l->string);
            break;
          case RASQAL_LITERAL_STRING:
          case RASQAL_LITERAL_XSD_STRING:
          case RASQAL_LITERAL_BOOLEAN:
          case RASQAL_LITERAL_INTEGER:
          case RASQAL_LITERAL_FLOAT:
          case RASQAL_LITERAL_DOUBLE:
          case RASQAL_LITERAL_DECIMAL:
          case RASQAL_LITERAL_DATETIME:
          case RASQAL_LITERAL_DATE:
          case RASQAL_LITERAL_UDT:
          case RASQAL_LITERAL_INTEGER_SUBTYPE:
            rasqal_srj_write_literal(iostr, l);
            break;
          case RASQAL_LITERAL_PATTERN:
          case RASQAL_LITERAL_QNAME:
          case RASQAL_LITERAL_VARIABLE:
          case RASQAL_LITERAL_UNKNOWN:
          default:
            rasqal_log_error_simple(rasqal_query_results_get_world(results),
                                    RAPTOR_LOG_LEVEL_ERROR, NULL,
                                    "Cannot turn literal type %u into SRJ",
                                    l->type);
            return 1;
        }

        raptor_iostream_counted_string_write(" }", 2, iostr);
        column_comma = 1;
      }
    }

    raptor_iostream_counted_string_write("\n      }", 8, iostr);
    row_comma = 1;

    rasqal_query_results_next(results);
  }

  raptor_iostream_counted_string_write("\n    ]\n", 6, iostr);
  raptor_iostream_counted_string_write("  }", 3, iostr);
  return 0;
}

/* Main writer function */
static int
rasqal_query_results_write_srj(rasqal_query_results_formatter* formatter,
                               raptor_iostream *iostr,
                               rasqal_query_results* results,
                               raptor_uri *base_uri)
{
  rasqal_world* world = rasqal_query_results_get_world(results);
  rasqal_query* query = rasqal_query_results_get_query(results);
  rasqal_query_results_type type;
  (void)formatter; /* unused parameter */
  (void)base_uri; /* unused parameter */

  type = rasqal_query_results_get_type(results);

  if(type != RASQAL_QUERY_RESULTS_BINDINGS &&
     type != RASQAL_QUERY_RESULTS_BOOLEAN) {
    rasqal_log_error_simple(world, RAPTOR_LOG_LEVEL_ERROR, NULL,
                            "Cannot write SRJ for %s query result format",
                            rasqal_query_results_type_label(type));
    return 1;
  }

  /* Write opening brace */
  raptor_iostream_counted_string_write("{\n", 2, iostr);

  /* Write head section */
  rasqal_srj_write_head(iostr, results);

  /* Handle boolean results */
  if(rasqal_query_results_is_boolean(results)) {
    rasqal_srj_write_boolean(iostr, results);
    goto done;
  }

  /* Write results section */
  if(rasqal_srj_write_results(iostr, results, query))
    return 1;

done:
  /* Write closing brace */
  raptor_iostream_counted_string_write("\n}\n", 3, iostr);

  return 0;
}

/* End of SRJ format implementation */
