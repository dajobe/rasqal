/* -*- Mode: c; c-basic-offset: 2 -*-
 *
 * rasqal-mcp-server.c - Rasqal Model Context Protocol (MCP) Server
 *
 * Copyright (C) 2025, David Beckett https://www.dajobe.org/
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
 * This is a reference implementation of an MCP server that demonstrates
 * how to expose SPARQL query capabilities to AI agents.
 */

#ifdef HAVE_CONFIG_H
#include <rasqal_config.h>
#endif

#ifdef WIN32
#include <win32_rasqal_config.h>
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <errno.h>
#include <math.h>
#include <unistd.h>
#include <getopt.h>
#include <time.h>

/* Rasqal includes */
#include <rasqal.h>
#include <raptor.h>
#include "rasqalcmdline.h"

/* YAJL includes for parsing only */
#include <yajl/yajl_parse.h>
#include <yajl/yajl_tree.h>

/* MCP Protocol constants */

/* The revision that has the protocol version in _meta of each request */
#define MCP_PROTOCOL_VERSION "2026-07-28"

/* Revisions that start with an initialize request, newest first.  2025-03-26
 * is not here since it requires JSON-RPC batches, which are not supported. */
static const char* const mcp_initialize_versions[] = {
  "2025-11-25",
  "2025-06-18",
  "2024-11-05",
  NULL
};

/* Keys in _meta */
#define META_PROTOCOL_VERSION "io.modelcontextprotocol/protocolVersion"
#define META_CLIENT_CAPABILITIES "io.modelcontextprotocol/clientCapabilities"
#define META_SERVER_INFO "io.modelcontextprotocol/serverInfo"

/* MCP error code */
#define ERROR_UNSUPPORTED_PROTOCOL_VERSION -32022

/* How long a client can keep a result that is compiled in: one hour */
#define MCP_CACHE_TTL_MS 3600000

/* Most Rasqal and Raptor errors to return for one request */
#define MAX_LOG_ERRORS 10

/* JSON-RPC constants */
#define JSONRPC_VERSION "2.0"

/* Initial size of the buffer for reading a request; it grows as needed */
#define LINE_BUFFER_SIZE 4096

/* Largest request in bytes, without the newline: 16 MiB */
#define MAX_REQUEST_SIZE (16 * 1024 * 1024)

/* Most arrays and objects inside each other in a request.  The YAJL tree
 * functions are recursive, so without a limit they can use all the stack. */
#define MAX_REQUEST_DEPTH 128

/* MCP Server constants */
#define MCP_SERVER_CAPABILITIES "{\"tools\":{\"listChanged\":false}}"
static const char* const MCP_SERVER_NAME = "rasqal-mcp-server";
static const char* const MCP_SERVER_INSTRUCTIONS = "SPARQL query server for RDF data. Use execute_sparql_query to run queries, validate_sparql_query to check syntax, and list_formats to see supported formats.";


/* Global state */
static rasqal_world* world = NULL;
static raptor_world* raptor_world_ptr = NULL;

/* Command line options */
static int help = 0;
static int version = 0;
static int quiet = 0;
static int debug = 0;
static char* log_file = NULL;
static FILE* log_fp = NULL;

/* Program name for error messages */
static char* program = NULL;


/* Printf format attribute for log_message() */
#if __GNUC__ > 2 || (__GNUC__ == 2 && __GNUC_MINOR__ > 4)
#define PRINTF_FORMAT(string_index, first_to_check_index) \
  __attribute__((__format__(__printf__, string_index, first_to_check_index)))
#else
#define PRINTF_FORMAT(string_index, first_to_check_index)
#endif

static void
log_message(raptor_log_level level, const char* format, ...) PRINTF_FORMAT(2, 3);


static void
log_message(raptor_log_level level, const char* format, ...)
{
  va_list args;
  char* buffer = NULL;
  size_t length;
  const char* level_str;
  time_t now;
  struct tm* tm_info;
  /* 20 = strlen("YYYY-MM-DD HH:MM:SS\n") + 1 for null terminator */
  char time_str[20];

  va_start(args, format);

  /* Debug messages are only shown when debug is enabled */
  if(level == RAPTOR_LOG_LEVEL_DEBUG && !debug) {
    va_end(args);
    return;
  }

  /* Get level string directly from raptor */
  level_str = raptor_log_level_get_label(level);

  /* Format the timestamp for this log message in ISO 8601 format */
  now = time(NULL);
  tm_info = localtime(&now);
  strftime(time_str, sizeof(time_str), "%Y-%m-%d %H:%M:%S", tm_info);

  length = raptor_vasprintf(&buffer, format, args);
  if(!buffer) {
    /* Fallback to direct vfprintf if allocation fails */
    if(level == RAPTOR_LOG_LEVEL_ERROR || !quiet) {
      fprintf(stderr, "%s %s: %s - ", time_str, program, level_str);
      vfprintf(stderr, format, args);
      fprintf(stderr, "\n");
    }

    /* Write to log file if specified (always, regardless of quiet mode) */
    if(log_fp) {
      fprintf(log_fp, "%s %s: %s - ", time_str, program, level_str);
      vfprintf(log_fp, format, args);
      fprintf(log_fp, "\n");
      fflush(log_fp);
    }

    va_end(args);
    return;
  }

  /* Remove trailing newline if present */
  if(length >= 1 && buffer[length-1] == '\n')
    buffer[length-1] = '\0';

  /* Always write to stderr for errors, and to stderr for other levels unless quiet */
  if(level == RAPTOR_LOG_LEVEL_ERROR || !quiet)
    fprintf(stderr, "%s %s: %s - %s\n", time_str, program, level_str, buffer);

  /* Write to log file if specified (always, regardless of quiet mode) */
  if(log_fp) {
    fprintf(log_fp, "%s %s: %s - %s\n", time_str, program, level_str, buffer);
    fflush(log_fp);
  }

  raptor_free_memory(buffer);

  va_end(args);
}


/* Tool definitions */
typedef struct {
  const char* name;
  const char* description;
  const char* inputSchema;
} mcp_tool_t;

/* JSON Schema 2020-12 of the arguments common to the query tools */
#define QUERY_SCHEMA \
  "\"query\":{\"type\":\"string\"," \
    "\"description\":\"SPARQL query text\"}," \
  "\"query_language\":{\"type\":\"string\",\"enum\":[\"sparql\"]," \
    "\"default\":\"sparql\"," \
    "\"description\":\"Query language of the query\"}"

static const mcp_tool_t mcp_tools[] = {
  {
    "execute_sparql_query",
    "Execute a SPARQL SELECT or ASK query against RDF data graphs",
    "{\"type\":\"object\",\"properties\":{"
      QUERY_SCHEMA ","
      "\"data_graphs\":{\"type\":\"array\","
        "\"description\":\"RDF data to query. Without any, only data named by FROM or FROM NAMED in the query is used.\","
        "\"items\":{\"type\":\"object\",\"properties\":{"
          "\"uri\":{\"type\":\"string\","
            "\"description\":\"URI or file name of the RDF data. A relative file name is relative to the directory the server runs in.\"},"
          "\"type\":{\"type\":\"string\",\"enum\":[\"background\",\"named\"],"
            "\"description\":\"background adds the data to the default graph; named adds it to the graph called name\"},"
          "\"name\":{\"type\":\"string\","
            "\"description\":\"URI of the named graph. Required when type is named and otherwise ignored.\"},"
          "\"format\":{\"type\":\"string\","
            "\"description\":\"Name of an RDF format from rdf_formats in the list_formats result, such as turtle. If not given, the format is guessed.\"}"
        "},\"required\":[\"uri\",\"type\"]}},"
      "\"result_format\":{\"type\":\"string\",\"default\":\"json\","
        "\"description\":\"Name of a format from result_formats in the list_formats result, such as json or csv\"}"
    "},\"required\":[\"query\"]}"
  },
  {
    "validate_sparql_query",
    "Parse and validate SPARQL query syntax without execution",
    "{\"type\":\"object\",\"properties\":{"
      QUERY_SCHEMA
    "},\"required\":[\"query\"]}"
  },

  {
    "list_formats",
    "List supported RDF input formats and result output formats",
    "{\"type\":\"object\",\"properties\":{}}"
  }
};


/* A JSON-RPC request being handled */
typedef struct {
  /* id as JSON text */
  const char* id;

  /* non-0 if the request has its protocol version in _meta, or 0 if it is
   * from a client that uses initialize */
  int modern;
} mcp_request;


/* Non-0 after an initialize request, so later requests need no _meta */
static int initialized = 0;

/* Rasqal and Raptor error messages for the current request: char* items */
static raptor_sequence* log_errors = NULL;

/* Number of messages for the current request that were not kept */
static int log_errors_dropped = 0;


/*
 * replace_invalid_utf8:
 * @text: string to change
 *
 * Replace bytes that are not part of a UTF-8 character with '?'.
 *
 * A message may quote one byte of a longer character, which is not valid in
 * a JSON string.  raptor_unicode_check_utf8_string() does not find that.
 */
static void
replace_invalid_utf8(unsigned char* text)
{
  while(*text) {
    int len = 1;
    int i;

    if(*text >= 0xC2 && *text <= 0xDF)
      len = 2;
    else if(*text >= 0xE0 && *text <= 0xEF)
      len = 3;
    else if(*text >= 0xF0 && *text <= 0xF4)
      len = 4;
    else if(*text >= 0x80)
      *text = '?';

    /* This stops at the end of the string since NUL does not match */
    for(i = 1; i < len; i++) {
      if((text[i] & 0xC0) != 0x80) {
        *text = '?';
        len = 1;
      }
    }

    text += len;
  }
}


/*
 * new_log_text:
 * @message: log message
 *
 * Format a log message with its location as valid UTF-8.
 *
 * Return value: new string to free with raptor_free_memory() or NULL on
 * failure
 */
static char*
new_log_text(const raptor_log_message* message)
{
  const raptor_locator* locator = message->locator;
  unsigned char* text = NULL;
  raptor_iostream* iostr;

  iostr = raptor_new_iostream_to_string(raptor_world_ptr, (void**)&text,
                                        NULL, 0);
  if(!iostr)
    return NULL;

  if(locator) {
    const char* source = locator->file;

    if(locator->uri) {
      size_t len;

      source = (const char*)raptor_uri_as_string(locator->uri);
      len = strlen(source);

      /* A query has the current directory as its base URI, which would be
       * confusing as the location of an error in the query */
      if(!strncmp(source, "file:", 5) && source[len - 1] == '/')
        source = NULL;
    }

    if(source) {
      raptor_iostream_string_write(source, iostr);
      raptor_iostream_counted_string_write(": ", 2, iostr);
    }

    if(locator->line > 0) {
      raptor_iostream_string_write("line ", iostr);
      raptor_iostream_decimal_write(locator->line, iostr);
      if(locator->column > 0) {
        raptor_iostream_string_write(" column ", iostr);
        raptor_iostream_decimal_write(locator->column, iostr);
      }
      raptor_iostream_counted_string_write(": ", 2, iostr);
    }
  }

  raptor_iostream_string_write(message->text ? message->text : "unknown error",
                               iostr);
  raptor_free_iostream(iostr);

  if(!text)
    return NULL;

  replace_invalid_utf8(text);

  return (char*)text;
}


/* Rasqal and Raptor log handler: keep errors to return to the client */
static void
server_log_handler(void* user_data, raptor_log_message* message)
{
  char* text;

  /* Lower levels are for tracing normal events in the query engine */
  if(message->level < RAPTOR_LOG_LEVEL_WARN && !debug)
    return;

  text = new_log_text(message);
  if(!text) {
    if(message->level >= RAPTOR_LOG_LEVEL_ERROR)
      log_errors_dropped++;
    return;
  }

  if(message->level < RAPTOR_LOG_LEVEL_ERROR) {
    log_message(message->level, "%s", text);
    raptor_free_memory(text);
    return;
  }

  log_message(RAPTOR_LOG_LEVEL_ERROR, "%s", text);

  /* A data file can have an error on every line */
  if(raptor_sequence_size(log_errors) >= MAX_LOG_ERRORS) {
    log_errors_dropped++;
    raptor_free_memory(text);
    return;
  }

  /* This frees text on failure */
  if(raptor_sequence_push(log_errors, text))
    log_errors_dropped++;
}


/* Forget the errors for the previous request */
static void
reset_log_errors(void)
{
  while(raptor_sequence_size(log_errors) > 0)
    raptor_free_memory(raptor_sequence_pop(log_errors));

  log_errors_dropped = 0;
}


/* Test if there was an error since reset_log_errors() */
static int
have_log_errors(void)
{
  return raptor_sequence_size(log_errors) > 0 || log_errors_dropped > 0;
}


/* Get the value of a member of a JSON object or NULL if there is none */
static yajl_val
get_member(yajl_val object, const char* name)
{
  const char* path[2];

  path[0] = name;
  path[1] = NULL;

  return yajl_tree_get(object, path, yajl_t_any);
}


/*
 * get_string_member:
 * @object: JSON object
 * @name: member name
 *
 * Get the string value of a member of a JSON object.
 *
 * Return value: shared string or NULL if there is none or it is not a string
 */
static const char*
get_string_member(yajl_val object, const char* name)
{
  yajl_val val = get_member(object, name);

  if(!val || !YAJL_IS_STRING(val))
    return NULL;

  return YAJL_GET_STRING(val);
}


/*
 * write_json_id:
 * @id: request id as JSON text
 * @iostr: iostream to write to
 *
 * Write the id of a response.
 *
 * JSON-RPC requires the same value as in the request, so the id is kept as
 * JSON text and not decoded: 1 and "1" are different ids.
 */
static void
write_json_id(const char* id, raptor_iostream* iostr)
{
  raptor_iostream_string_write((const unsigned char*)id, iostr);
}


/*
 * new_json_id:
 * @id_val: parsed id: a string or a number
 *
 * Get the JSON text of a request id.
 *
 * Return value: new string to free with raptor_free_memory() or NULL if the
 * id is not a string or integer, or on failure
 */
static char*
new_json_id(yajl_val id_val)
{
  unsigned char* output_string = NULL;
  raptor_iostream* iostr;

  if(!YAJL_IS_STRING(id_val) && !YAJL_IS_NUMBER(id_val))
    return NULL;

  /* 1.0 is an integer in JSON Schema but 1.5 is not */
  if(YAJL_IS_DOUBLE(id_val) &&
     floor(YAJL_GET_DOUBLE(id_val)) < YAJL_GET_DOUBLE(id_val))
    return NULL;

  iostr = raptor_new_iostream_to_string(raptor_world_ptr,
                                        (void**)&output_string, NULL, 0);
  if(!iostr)
    return NULL;

  if(YAJL_IS_STRING(id_val)) {
    const char* str = YAJL_GET_STRING(id_val);

    raptor_iostream_write_byte('"', iostr);
    raptor_string_escaped_write((const unsigned char*)str, strlen(str), '"',
                                RAPTOR_ESCAPED_WRITE_JSON_LITERAL, iostr);
    raptor_iostream_write_byte('"', iostr);
  } else {
    /* The digits as sent, since the value may not fit a C type */
    raptor_iostream_string_write((const unsigned char*)YAJL_GET_NUMBER(id_val),
                                 iostr);
  }

  raptor_free_iostream(iostr);

  return (char*)output_string;
}


/*
 * All functions below with a @response_p argument return a response in it as
 * a new string to free with raptor_free_memory(), and return non-0 on failure.
 */

/*
 * create_error_response:
 * @code: error code
 * @message: error message
 * @data: more about the error or NULL
 * @id: request id as JSON text, or NULL if it is not known
 * @response_p: pointer to store the response
 *
 * Create JSON-RPC error response.
 *
 * If the id is not known the response has none, since the MCP schema allows
 * that and does not allow the null that JSON-RPC uses.
 *
 * Return value: non-0 on failure
 */
static int
create_error_response(int code, const char* message, const char* data,
                      const char* id, char** response_p)
{
  unsigned char* output_string = NULL;
  raptor_iostream* iostr;

  iostr = raptor_new_iostream_to_string(raptor_world_ptr, (void**)&output_string, NULL, 0);
  if(!iostr)
    return 1;

  raptor_iostream_string_write((const unsigned char*)"{\"jsonrpc\":\"", iostr);
  raptor_iostream_string_write((const unsigned char*)JSONRPC_VERSION, iostr);
  raptor_iostream_write_byte('"', iostr);
  if(id) {
    raptor_iostream_string_write((const unsigned char*)",\"id\":", iostr);
    write_json_id(id, iostr);
  }

  raptor_iostream_string_write((const unsigned char*)",\"error\":{\"code\":", iostr);
  raptor_iostream_decimal_write(code, iostr);
  raptor_iostream_string_write((const unsigned char*)",\"message\":\"", iostr);
  raptor_string_escaped_write((const unsigned char*)message, strlen(message), '\"', RAPTOR_ESCAPED_WRITE_JSON_LITERAL, iostr);

  if(data) {
    raptor_iostream_string_write((const unsigned char*)"\",\"data\":\"", iostr);
    raptor_string_escaped_write((const unsigned char*)data, strlen(data), '\"', RAPTOR_ESCAPED_WRITE_JSON_LITERAL, iostr);
    raptor_iostream_write_byte('\"', iostr);
  } else {
    raptor_iostream_write_byte('\"', iostr);
  }

  raptor_iostream_string_write((const unsigned char*)"}}", iostr);
  raptor_iostream_write_byte('\n', iostr);

  raptor_free_iostream(iostr);

  if(output_string) {
    size_t output_len = strlen((const char*)output_string);

    /* Debug log the error response being created */
    log_message(RAPTOR_LOG_LEVEL_DEBUG, "create_error_response - code: %d, message: '%s', data: '%s'",
                code, message, data ? data : "null");
    log_message(RAPTOR_LOG_LEVEL_DEBUG, "Error response buffer content: '%s'",
                (const char*)output_string);
    log_message(RAPTOR_LOG_LEVEL_DEBUG, "Error response buffer length: %zu",
                output_len);
  }

  *response_p = (char*)output_string;

  return output_string ? 0 : 1;
}


/* Write a string as a quoted JSON string */
static void
write_json_string(const char* string, raptor_iostream* iostr)
{
  raptor_iostream_write_byte('"', iostr);
  raptor_string_escaped_write((const unsigned char*)string, strlen(string),
                              '"', RAPTOR_ESCAPED_WRITE_JSON_LITERAL, iostr);
  raptor_iostream_write_byte('"', iostr);
}


/* Write the name and version of this server as a JSON object */
static void
write_server_info(raptor_iostream* iostr)
{
  raptor_iostream_string_write("{\"name\":", iostr);
  write_json_string(MCP_SERVER_NAME, iostr);
  raptor_iostream_string_write(",\"version\":", iostr);
  write_json_string(rasqal_version_string, iostr);
  raptor_iostream_write_byte('}', iostr);
}


/*
 * write_result_start:
 * @request: request
 * @iostr: iostream to write to
 *
 * Write the start of a response with a result, up to the first member that
 * depends on the method.  The caller must write at least one member and then
 * call write_result_end().
 *
 * The members that every 2026-07-28 result has are not in a reply to an
 * older client, since some of those reject members they do not know.
 */
static void
write_result_start(const mcp_request* request, raptor_iostream* iostr)
{
  raptor_iostream_string_write("{\"jsonrpc\":\"" JSONRPC_VERSION "\",\"id\":",
                               iostr);
  write_json_id(request->id, iostr);
  raptor_iostream_string_write(",\"result\":{", iostr);

  if(request->modern) {
    raptor_iostream_string_write("\"resultType\":\"complete\",\"_meta\":{\""
                                 META_SERVER_INFO "\":", iostr);
    write_server_info(iostr);
    raptor_iostream_string_write("},", iostr);
  }
}


/*
 * write_cache_hints:
 * @request: request
 * @iostr: iostream to write to
 *
 * Write how long a client can keep a result.
 *
 * The results with these are compiled in and are the same for every user.
 */
static void
write_cache_hints(const mcp_request* request, raptor_iostream* iostr)
{
  if(!request->modern)
    return;

  raptor_iostream_string_write("\"ttlMs\":", iostr);
  raptor_iostream_decimal_write(MCP_CACHE_TTL_MS, iostr);
  raptor_iostream_string_write(",\"cacheScope\":\"public\",", iostr);
}


/* Write the end of a response with a result */
static void
write_result_end(raptor_iostream* iostr)
{
  raptor_iostream_string_write("}}\n", iostr);
}


/* Create the error response for a protocol version that is not supported */
static int
create_unsupported_version_response(const char* requested, const char* id,
                                    char** response_p)
{
  unsigned char* output_string = NULL;
  raptor_iostream* iostr;

  iostr = raptor_new_iostream_to_string(raptor_world_ptr,
                                        (void**)&output_string, NULL, 0);
  if(!iostr)
    return 1;

  raptor_iostream_string_write("{\"jsonrpc\":\"" JSONRPC_VERSION "\",\"id\":",
                               iostr);
  write_json_id(id, iostr);
  raptor_iostream_string_write(",\"error\":{\"code\":", iostr);
  raptor_iostream_decimal_write(ERROR_UNSUPPORTED_PROTOCOL_VERSION, iostr);
  raptor_iostream_string_write(",\"message\":\"Unsupported protocol version\","
                               "\"data\":{\"supported\":[\""
                               MCP_PROTOCOL_VERSION "\"],\"requested\":",
                               iostr);
  write_json_string(requested, iostr);
  raptor_iostream_string_write("}}}\n", iostr);

  raptor_free_iostream(iostr);

  *response_p = (char*)output_string;

  return output_string ? 0 : 1;
}


/*
 * create_mcp_tool_response:
 * @request: request
 * @tool_result: result of the tool as JSON text
 * @response_p: pointer to store the response
 *
 * Create the response for a tool that worked.
 *
 * Return value: non-0 on failure
 */
static int
create_mcp_tool_response(const mcp_request* request, const char* tool_result,
                         char** response_p)
{
  unsigned char* output_string = NULL;
  raptor_iostream* iostr;

  if(!tool_result)
    return 1;

  iostr = raptor_new_iostream_to_string(raptor_world_ptr,
                                        (void**)&output_string, NULL, 0);
  if(!iostr)
    return 1;

  write_result_start(request, iostr);
  /* The text is the same JSON, for clients that do not use
   * structuredContent */
  raptor_iostream_string_write("\"content\":[{\"type\":\"text\",\"text\":",
                               iostr);
  write_json_string(tool_result, iostr);
  raptor_iostream_string_write("}],\"structuredContent\":", iostr);
  raptor_iostream_string_write(tool_result, iostr);
  raptor_iostream_string_write(",\"isError\":false", iostr);
  write_result_end(iostr);

  raptor_free_iostream(iostr);

  *response_p = (char*)output_string;

  return output_string ? 0 : 1;
}


/*
 * create_tool_error_response:
 * @request: request
 * @message: error message
 * @detail: the value with the error, or NULL or an empty string if none
 * @response_p: pointer to store the response
 *
 * Create the response for a tool that failed, for a reason that the user of
 * the tool may be able to correct.
 *
 * The text also has any errors that Rasqal and Raptor logged for the request.
 *
 * Return value: non-0 on failure
 */
static int
create_tool_error_response(const mcp_request* request, const char* message,
                           const char* detail, char** response_p)
{
  unsigned char* text = NULL;
  unsigned char* output_string = NULL;
  raptor_iostream* iostr;
  int size;
  int i;

  iostr = raptor_new_iostream_to_string(raptor_world_ptr, (void**)&text,
                                        NULL, 0);
  if(!iostr)
    return 1;

  raptor_iostream_string_write(message, iostr);
  if(detail && *detail) {
    raptor_iostream_counted_string_write(": ", 2, iostr);
    raptor_iostream_string_write(detail, iostr);
  }

  size = raptor_sequence_size(log_errors);
  for(i = 0; i < size; i++) {
    raptor_iostream_write_byte('\n', iostr);
    raptor_iostream_string_write(raptor_sequence_get_at(log_errors, i), iostr);
  }

  if(log_errors_dropped) {
    raptor_iostream_string_write("\nMore errors not shown: ", iostr);
    raptor_iostream_decimal_write(log_errors_dropped, iostr);
  }

  raptor_free_iostream(iostr);
  if(!text)
    return 1;

  iostr = raptor_new_iostream_to_string(raptor_world_ptr,
                                        (void**)&output_string, NULL, 0);
  if(!iostr) {
    raptor_free_memory(text);
    return 1;
  }

  write_result_start(request, iostr);
  raptor_iostream_string_write("\"content\":[{\"type\":\"text\",\"text\":",
                               iostr);
  write_json_string((const char*)text, iostr);
  raptor_iostream_string_write("}],\"isError\":true", iostr);
  write_result_end(iostr);

  raptor_free_iostream(iostr);
  raptor_free_memory(text);

  *response_p = (char*)output_string;

  return output_string ? 0 : 1;
}


/* Initialize log file if specified */
static int
init_log_file(void)
{
  time_t now;
  struct tm* tm_info;
  char time_str[26];

  if(!log_file)
    return 0;

  log_fp = fopen(log_file, "w");
  if(!log_fp) {
    fprintf(stderr, "%s: Failed to open log file '%s': %s\n",
            program, log_file, strerror(errno));
    return 1;
  }

  /* Write log header */
  now = time(NULL);
  tm_info = localtime(&now);
  strftime(time_str, 26, "%Y-%m-%d %H:%M:%S", tm_info);
  fprintf(log_fp, "%s %s: Log file opened\n", time_str, program);
  fflush(log_fp);

  return 0;
}

/* MCP Server initialization */
static int
mcp_server_init(void)
{
  log_message(RAPTOR_LOG_LEVEL_INFO, "Initializing MCP server");

  world = rasqal_new_world();
  if(!world)
    return 1;

  if(rasqal_world_open(world))
    return 1;

  raptor_world_ptr = rasqal_world_get_raptor(world);
  if(!raptor_world_ptr)
    return 1;

  log_errors = raptor_new_sequence(raptor_free_memory, NULL);
  if(!log_errors)
    return 1;

  rasqal_world_set_log_handler(world, NULL, server_log_handler);

  log_message(RAPTOR_LOG_LEVEL_DEBUG, "Rasqal world initialized successfully");

  return 0;
}


/* Handle initialize method, which 2026-07-28 does not have */
static int
handle_initialize(const mcp_request* request, yajl_val params,
                  char** response_p)
{
  const char* version_reply = mcp_initialize_versions[0];
  const char* requested;
  unsigned char* output_string = NULL;
  raptor_iostream* iostr;
  size_t i;

  /* Choose the newest revision that is not newer than the requested one,
   * since a client asks for the newest one it has.  They sort as strings. */
  requested = get_string_member(params, "protocolVersion");
  for(i = 0; requested && mcp_initialize_versions[i]; i++) {
    if(strcmp(mcp_initialize_versions[i], requested) <= 0) {
      version_reply = mcp_initialize_versions[i];
      break;
    }
  }

  iostr = raptor_new_iostream_to_string(raptor_world_ptr,
                                        (void**)&output_string, NULL, 0);
  if(!iostr)
    return create_error_response(-32603,
                                 "Failed to create output stream", NULL,
                                 request->id, response_p);

  write_result_start(request, iostr);
  raptor_iostream_string_write("\"protocolVersion\":", iostr);
  write_json_string(version_reply, iostr);
  raptor_iostream_string_write(",\"capabilities\":" MCP_SERVER_CAPABILITIES
                               ",\"serverInfo\":", iostr);
  write_server_info(iostr);
  raptor_iostream_string_write(",\"instructions\":", iostr);
  write_json_string(MCP_SERVER_INSTRUCTIONS, iostr);
  write_result_end(iostr);

  /* Free iostream to get the string */
  raptor_free_iostream(iostr);

  *response_p = (char*)output_string;

  if(!output_string)
    return 1;

  initialized = 1;

  return 0;
}


/* Handle server/discover method */
static int
handle_discover(const mcp_request* request, char** response_p)
{
  unsigned char* output_string = NULL;
  raptor_iostream* iostr;

  iostr = raptor_new_iostream_to_string(raptor_world_ptr,
                                        (void**)&output_string, NULL, 0);
  if(!iostr)
    return create_error_response(-32603,
                                 "Failed to create output stream", NULL,
                                 request->id, response_p);

  write_result_start(request, iostr);
  write_cache_hints(request, iostr);
  /* Only revisions that a client can use in _meta, not those that need
   * initialize */
  raptor_iostream_string_write("\"supportedVersions\":[\""
                               MCP_PROTOCOL_VERSION "\"],\"capabilities\":"
                               MCP_SERVER_CAPABILITIES ",\"instructions\":",
                               iostr);
  write_json_string(MCP_SERVER_INSTRUCTIONS, iostr);
  write_result_end(iostr);

  raptor_free_iostream(iostr);

  *response_p = (char*)output_string;

  return output_string ? 0 : 1;
}


/* Handle tools/list method */
static int
handle_list_tools(const mcp_request* request, yajl_val params,
                  char** response_p)
{
  yajl_val cursor = get_member(params, "cursor");
  unsigned char* output_string = NULL;
  raptor_iostream* iostr;
  size_t i;

  /* All the tools are in one result, so no cursor can be from this server */
  if(cursor && !YAJL_IS_NULL(cursor))
    return create_error_response(-32602, "Invalid cursor", NULL, request->id,
                                 response_p);

  iostr = raptor_new_iostream_to_string(raptor_world_ptr,
                                        (void**)&output_string, NULL, 0);
  if(!iostr)
    return create_error_response(-32603,
                                 "Failed to create output stream", NULL,
                                 request->id, response_p);

  write_result_start(request, iostr);
  write_cache_hints(request, iostr);
  raptor_iostream_string_write("\"tools\":[", iostr);

  for(i = 0; i < sizeof(mcp_tools) / sizeof(mcp_tools[0]); i++) {
    if(i > 0)
      raptor_iostream_write_byte(',', iostr);

    raptor_iostream_string_write("{\"name\":", iostr);
    write_json_string(mcp_tools[i].name, iostr);
    raptor_iostream_string_write(",\"description\":", iostr);
    write_json_string(mcp_tools[i].description, iostr);
    raptor_iostream_string_write(",\"inputSchema\":", iostr);
    raptor_iostream_string_write(mcp_tools[i].inputSchema, iostr);
    raptor_iostream_write_byte('}', iostr);
  }

  raptor_iostream_string_write("],\"query_languages\":[\"sparql\"]", iostr);
  write_result_end(iostr);

  /* Free iostream to get the string */
  raptor_free_iostream(iostr);

  *response_p = (char*)output_string;

  return output_string ? 0 : 1;
}


/*
 * The functions below with a @detail_p argument check tool arguments.  They
 * return a shared error message or NULL if there is no error, and may set
 * *detail_p to the name or value of the argument with the error.
 */

/* Get an optional string member of tool arguments or NULL if there is none */
static const char*
get_string_argument(yajl_val arguments, const char* name,
                    const char** value_p, const char** detail_p)
{
  yajl_val val = get_member(arguments, name);

  *value_p = NULL;
  if(!val)
    return NULL;

  if(!YAJL_IS_STRING(val)) {
    *detail_p = name;
    return "Argument must be a string";
  }

  *value_p = YAJL_GET_STRING(val);

  return NULL;
}


/* Get the query from tool arguments */
static const char*
get_query_argument(yajl_val arguments, const char** query_p,
                   const char** detail_p)
{
  const char* query_language;
  const char* error;

  error = get_string_argument(arguments, "query", query_p, detail_p);
  if(error)
    return error;

  if(!*query_p) {
    *detail_p = "query";
    return "Missing required argument";
  }

  error = get_string_argument(arguments, "query_language", &query_language,
                              detail_p);
  if(error)
    return error;

  if(query_language && strcmp(query_language, "sparql")) {
    *detail_p = query_language;
    return "Only the sparql query language is supported, not";
  }

  return NULL;
}


/*
 * get_data_uri:
 * @string: URI or file name
 * @uri_p: pointer to store new URI
 *
 * Get the URI of data, after checking that it can be read if it is a file.
 *
 * raptor_new_uri_from_uri_or_file_string() fails if there is no such file
 * but does not say why, and with some versions of Raptor it fails for any
 * URI that is not a file.
 *
 * Return value: shared error message or NULL if there is no error
 */
static const char*
get_data_uri(const char* string, raptor_uri** uri_p)
{
  const unsigned char* uri_string = (const unsigned char*)string;
  const char* error = NULL;
  char* path = NULL;
  FILE* fh;

  if(!*string)
    return "Data graph uri is empty";

  if(raptor_uri_uri_string_is_file_uri(uri_string)) {
    path = raptor_uri_uri_string_to_filename(uri_string);
    if(!path)
      return "Invalid file URI";
  } else if(raptor_uri_uri_string_is_absolute(uri_string) > 0) {
    *uri_p = raptor_new_uri(raptor_world_ptr, uri_string);
    return *uri_p ? NULL : "Invalid data graph uri";
  }

  fh = fopen(path ? path : string, "rb");
  if(fh) {
    /* Opening a directory works but reading it does not */
    if(getc(fh) == EOF && ferror(fh))
      error = strerror(errno);
    fclose(fh);
  } else
    error = strerror(errno);

  if(path)
    raptor_free_memory(path);

  if(error)
    return error;

  *uri_p = raptor_new_uri_from_uri_or_file_string(raptor_world_ptr, NULL,
                                                  uri_string);

  return *uri_p ? NULL : "Invalid data graph uri";
}


/* Add an item of the data_graphs tool argument to a query */
static const char*
add_data_graph(rasqal_query* query, yajl_val graph, const char** detail_p)
{
  const char* uri;
  const char* type;
  const char* name;
  const char* format;
  const char* error;
  raptor_uri* source_uri = NULL;
  raptor_uri* name_uri = NULL;
  rasqal_data_graph* data_graph = NULL;
  int named;

  if(!YAJL_IS_OBJECT(graph))
    return "Data graph must be an object";

  error = get_string_argument(graph, "uri", &uri, detail_p);
  if(!error)
    error = get_string_argument(graph, "type", &type, detail_p);
  if(!error)
    error = get_string_argument(graph, "name", &name, detail_p);
  if(!error)
    error = get_string_argument(graph, "format", &format, detail_p);
  if(error)
    return error;

  if(!uri)
    return "Data graph has no uri";

  *detail_p = uri;

  if(!type || (strcmp(type, "background") && strcmp(type, "named")))
    return "Data graph type must be background or named";

  named = !strcmp(type, "named");
  if(named && !name)
    return "Named data graph has no name";

  if(format && !raptor_world_is_parser_name(raptor_world_ptr, format)) {
    *detail_p = format;
    return "Unknown data graph format";
  }

  error = get_data_uri(uri, &source_uri);
  if(error)
    return error;

  if(named) {
    name_uri = raptor_new_uri(raptor_world_ptr, (const unsigned char*)name);
    if(!name_uri) {
      raptor_free_uri(source_uri);
      *detail_p = name;
      return "Invalid data graph name";
    }
  }

  data_graph = rasqal_new_data_graph_from_uri(world, source_uri, name_uri,
                                              named ? RASQAL_DATA_GRAPH_NAMED
                                              : RASQAL_DATA_GRAPH_BACKGROUND,
                                              NULL, format, NULL);

  if(name_uri)
    raptor_free_uri(name_uri);
  raptor_free_uri(source_uri);

  /* The query owns the data graph after this */
  if(!data_graph || rasqal_query_add_data_graph(query, data_graph))
    return "Failed to add data graph";

  return NULL;
}


/*
 * new_formatted_results:
 * @results: query results
 * @format: name of query results format
 *
 * Format query results as a string.
 *
 * Return value: new string to free with raptor_free_memory() or NULL on
 * failure
 */
static char*
new_formatted_results(rasqal_query_results* results, const char* format)
{
  rasqal_query_results_formatter* formatter;
  unsigned char* output_string = NULL;
  raptor_iostream* iostr;
  int rc = 1;

  formatter = rasqal_new_query_results_formatter(world, format, NULL, NULL);
  if(!formatter)
    return NULL;

  iostr = raptor_new_iostream_to_string(raptor_world_ptr,
                                        (void**)&output_string, NULL, 0);
  if(iostr) {
    rc = rasqal_query_results_formatter_write(iostr, formatter, results, NULL);
    /* Free iostream to get the string */
    raptor_free_iostream(iostr);
  }

  rasqal_free_query_results_formatter(formatter);

  if(rc && output_string) {
    raptor_free_memory(output_string);
    output_string = NULL;
  }

  return (char*)output_string;
}


/* Handle call of the execute_sparql_query tool */
static int
handle_execute_sparql_query(const mcp_request* request, yajl_val arguments,
                            char** response_p)
{
  const char* query_string = NULL;
  const char* result_format = NULL;
  const char* error;
  const char* detail = NULL;
  yajl_val graphs;
  rasqal_query* query_obj;
  rasqal_query_results* results = NULL;
  char* output_string = NULL;
  unsigned char* result_string = NULL;
  raptor_iostream* iostr;
  size_t i;
  int result;

  error = get_query_argument(arguments, &query_string, &detail);
  if(!error)
    error = get_string_argument(arguments, "result_format", &result_format,
                                &detail);
  if(error)
    return create_tool_error_response(request, error, detail, response_p);

  if(!result_format)
    result_format = "json";

  if(!rasqal_query_results_formats_check2(world, result_format, NULL, NULL,
                                          RASQAL_QUERY_RESULTS_FORMAT_FLAG_WRITER))
    return create_tool_error_response(request, "Unknown result format",
                                      result_format, response_p);

  graphs = get_member(arguments, "data_graphs");
  if(graphs && !YAJL_IS_ARRAY(graphs))
    return create_tool_error_response(request, "Argument must be an array",
                                      "data_graphs", response_p);

  log_message(RAPTOR_LOG_LEVEL_DEBUG, "Executing SPARQL query: %s",
              query_string);

  query_obj = rasqal_new_query(world, "sparql", NULL);
  if(!query_obj)
    return create_error_response(-32603, "Failed to create query",
                                 NULL, request->id, response_p);

  if(rasqal_query_prepare(query_obj, (const unsigned char*)query_string,
                          NULL)) {
    result = create_tool_error_response(request, "Query parse error", NULL,
                                        response_p);
    goto tidy;
  }

  for(i = 0; graphs && i < YAJL_GET_ARRAY(graphs)->len; i++) {
    error = add_data_graph(query_obj, YAJL_GET_ARRAY(graphs)->values[i],
                           &detail);
    if(error) {
      result = create_tool_error_response(request, error, detail, response_p);
      goto tidy;
    }
  }

  /* This also loads the data graphs */
  results = rasqal_query_execute(query_obj);
  if(!results) {
    result = create_tool_error_response(request, "Query execution failed",
                                        NULL, response_p);
    goto tidy;
  }

  output_string = new_formatted_results(results, result_format);

  /* Data with a syntax error can still give results, using the data before
   * the error.  They would look complete, so do not return them. */
  if(!output_string || have_log_errors()) {
    result = create_tool_error_response(request, "Query execution failed",
                                        NULL, response_p);
    goto tidy;
  }

  iostr = raptor_new_iostream_to_string(raptor_world_ptr,
                                        (void**)&result_string, NULL, 0);
  if(!iostr) {
    result = create_error_response(-32603, "Failed to create result stream",
                                   NULL, request->id, response_p);
    goto tidy;
  }

  raptor_iostream_string_write("{\"output\":", iostr);
  write_json_string(output_string, iostr);
  raptor_iostream_string_write(",\"format\":", iostr);
  write_json_string(result_format, iostr);
  raptor_iostream_write_byte('}', iostr);

  /* Free iostream to get the string */
  raptor_free_iostream(iostr);

  result = create_mcp_tool_response(request, (const char*)result_string,
                                    response_p);

  tidy:
  if(result_string)
    raptor_free_memory(result_string);
  if(output_string)
    raptor_free_memory(output_string);
  if(results)
    rasqal_free_query_results(results);
  rasqal_free_query(query_obj);

  return result;
}


/* Write the errors for a query that is not valid as a JSON array */
static void
write_query_errors(raptor_iostream* iostr)
{
  int size = raptor_sequence_size(log_errors);
  int i;

  raptor_iostream_write_byte('[', iostr);

  for(i = 0; i < size; i++) {
    if(i > 0)
      raptor_iostream_write_byte(',', iostr);
    raptor_iostream_string_write("{\"message\":", iostr);
    write_json_string((const char*)raptor_sequence_get_at(log_errors, i),
                      iostr);
    raptor_iostream_write_byte('}', iostr);
  }

  if(!size)
    raptor_iostream_string_write("{\"message\":\"Query parse error\"}", iostr);

  raptor_iostream_write_byte(']', iostr);
}


/*
 * handle_validate_sparql_query:
 * @request: request
 * @arguments: tool arguments or NULL
 * @response_p: pointer to store the response
 *
 * Handle call of the validate_sparql_query tool.
 *
 * A query that is not valid is not an error of this tool: it is what the
 * tool was called to find out.
 *
 * Return value: non-0 on failure
 */
static int
handle_validate_sparql_query(const mcp_request* request, yajl_val arguments,
                             char** response_p)
{
  const char* query_string = NULL;
  const char* error;
  const char* detail = NULL;
  rasqal_query* query_obj;
  unsigned char* result_string = NULL;
  raptor_iostream* iostr;
  int parse_result;
  int result;

  error = get_query_argument(arguments, &query_string, &detail);
  if(error)
    return create_tool_error_response(request, error, detail, response_p);

  log_message(RAPTOR_LOG_LEVEL_DEBUG, "Validating SPARQL query: %s",
              query_string);

  query_obj = rasqal_new_query(world, "sparql", NULL);
  if(!query_obj)
    return create_error_response(-32603, "Failed to create query",
                                 NULL, request->id, response_p);

  parse_result = rasqal_query_prepare(query_obj,
                                      (const unsigned char*)query_string,
                                      NULL);

  iostr = raptor_new_iostream_to_string(raptor_world_ptr,
                                        (void**)&result_string, NULL, 0);
  if(!iostr) {
    rasqal_free_query(query_obj);
    return create_error_response(-32603, "Failed to create result stream",
                                 NULL, request->id, response_p);
  }

  if(parse_result) {
    raptor_iostream_string_write("{\"valid\":false,\"errors\":", iostr);
    write_query_errors(iostr);
  } else {
    /* Get query type */
    rasqal_query_results_type query_type = rasqal_query_get_result_type(query_obj);
    const char* type_str = "unknown";

    switch(query_type) {
      case RASQAL_QUERY_RESULTS_BINDINGS: type_str = "SELECT"; break;
      case RASQAL_QUERY_RESULTS_BOOLEAN: type_str = "ASK"; break;
      case RASQAL_QUERY_RESULTS_GRAPH: type_str = "CONSTRUCT"; break;
      case RASQAL_QUERY_RESULTS_SYNTAX: type_str = "DESCRIBE"; break;
      case RASQAL_QUERY_RESULTS_UNKNOWN: type_str = "UNKNOWN"; break;
      default: break;
    }

    raptor_iostream_string_write("{\"valid\":true,\"query_type\":", iostr);
    write_json_string(type_str, iostr);

    if(query_type == RASQAL_QUERY_RESULTS_BINDINGS) {
      /* For SELECT queries, use bound variables which includes all variables used in the query */
      raptor_sequence* vars_seq = rasqal_query_get_bound_variable_sequence(query_obj);
      int num_vars = vars_seq ? raptor_sequence_size(vars_seq) : 0;
      int i;

      raptor_iostream_string_write(",\"variables\":[", iostr);

      for(i = 0; i < num_vars; i++) {
        rasqal_variable* var = (rasqal_variable*)raptor_sequence_get_at(vars_seq, i);

        if(i > 0)
          raptor_iostream_write_byte(',', iostr);
        write_json_string((const char*)var->name, iostr);
      }

      raptor_iostream_write_byte(']', iostr);
    }
  }

  raptor_iostream_write_byte('}', iostr);

  /* Free iostream to get the string */
  raptor_free_iostream(iostr);

  result = create_mcp_tool_response(request, (const char*)result_string,
                                    response_p);

  if(result_string)
    raptor_free_memory(result_string);
  rasqal_free_query(query_obj);

  return result;
}


/* Handle list_formats method */
static int
handle_list_formats(const mcp_request* request, char** response_p)
{
  unsigned char* output_string = NULL;
  raptor_iostream* iostr;
  int parser_count;
  int first;
  int i;
  int result;

  iostr = raptor_new_iostream_to_string(raptor_world_ptr,
                                        (void**)&output_string, NULL, 0);
  if(!iostr) {
    return create_error_response(-32603, "Failed to create output stream",
                                 NULL, request->id, response_p);
  }

  /* Build comprehensive JSON with descriptions */
  raptor_iostream_string_write((const unsigned char*)"{\"rdf_formats\":[", iostr);

  /* Get supported RDF input formats from Raptor with descriptions */
  parser_count = raptor_world_get_parsers_count(raptor_world_ptr);
  first = 1;
  for (i = 0; i < parser_count; i++) {
    const raptor_syntax_description* desc;
    desc = raptor_world_get_parser_description(raptor_world_ptr, i);
    if(desc && desc->names && desc->names[0]) {
      if(!first)
        raptor_iostream_string_write((const unsigned char*)",", iostr);

      raptor_iostream_string_write((const unsigned char*)"{\"name\":\"", iostr);
      raptor_iostream_string_write((const unsigned char*)desc->names[0], iostr);
      raptor_iostream_string_write((const unsigned char*)"\",\"description\":\"", iostr);

      /* Add descriptions for common formats */
      if(!strcmp(desc->names[0], "rdfxml")) {
        raptor_iostream_string_write((const unsigned char*)"RDF/XML format - W3C standard XML serialization of RDF", iostr);
      } else if(!strcmp(desc->names[0], "ntriples")) {
        raptor_iostream_string_write((const unsigned char*)"N-Triples format - Simple line-based RDF serialization", iostr);
      } else if(!strcmp(desc->names[0], "turtle")) {
        raptor_iostream_string_write((const unsigned char*)"Turtle format - Human-readable RDF serialization", iostr);
      } else if(!strcmp(desc->names[0], "trig")) {
        raptor_iostream_string_write((const unsigned char*)"TriG format - Turtle-based format for named graphs", iostr);
      } else if(!strcmp(desc->names[0], "rss-tag-soup")) {
        raptor_iostream_string_write((const unsigned char*)"RSS Tag Soup - RSS feed parsing with tag soup approach", iostr);
      } else if(!strcmp(desc->names[0], "grddl")) {
        raptor_iostream_string_write((const unsigned char*)"GRDDL format - Gleaning Resource Descriptions from Dialects of Languages", iostr);
      } else if(!strcmp(desc->names[0], "guess")) {
        raptor_iostream_string_write((const unsigned char*)"Auto-detect format - Automatically determine input format", iostr);
      } else if(!strcmp(desc->names[0], "rdfa")) {
        raptor_iostream_string_write((const unsigned char*)"RDFa format - RDF annotations embedded in HTML", iostr);
      } else if(!strcmp(desc->names[0], "nquads")) {
        raptor_iostream_string_write((const unsigned char*)"N-Quads format - N-Triples with graph context", iostr);
      } else {
        /* Generic description for other formats */
        raptor_iostream_string_write((const unsigned char*)"RDF format supported by Raptor parser", iostr);
      }

      raptor_iostream_string_write((const unsigned char*)"\"}", iostr);
      first = 0;
    }
  }

  raptor_iostream_string_write((const unsigned char*)"],\"result_formats\":[", iostr);

  /* Get supported result output formats from Rasqal with descriptions */
  first = 1;
  i = 0;
  while (1) {
    const raptor_syntax_description* desc;
    desc = rasqal_world_get_query_results_format_description(world, i);
    if (!desc) break;

    if(desc->names && desc->names[0]) {
      if(!first) {
        raptor_iostream_string_write((const unsigned char*)",", iostr);
      }

      raptor_iostream_string_write((const unsigned char*)"{\"name\":\"", iostr);
      raptor_iostream_string_write((const unsigned char*)desc->names[0], iostr);
      raptor_iostream_string_write((const unsigned char*)"\",\"description\":\"", iostr);

      /* Add descriptions for result formats */
      if(!strcmp(desc->names[0], "xml")) {
        raptor_iostream_string_write((const unsigned char*)"SPARQL Results XML - W3C standard XML format for query results", iostr);
      } else if(!strcmp(desc->names[0], "json")) {
        raptor_iostream_string_write((const unsigned char*)"SPARQL Results JSON - JSON format for query results", iostr);
      } else if(!strcmp(desc->names[0], "table")) {
        raptor_iostream_string_write((const unsigned char*)"Table format - Human-readable tabular output", iostr);
      } else if(!strcmp(desc->names[0], "csv")) {
        raptor_iostream_string_write((const unsigned char*)"CSV format - Comma-separated values for spreadsheet import", iostr);
      } else if(!strcmp(desc->names[0], "tsv")) {
        raptor_iostream_string_write((const unsigned char*)"TSV format - Tab-separated values for spreadsheet import", iostr);
      } else if(!strcmp(desc->names[0], "html")) {
        raptor_iostream_string_write((const unsigned char*)"HTML format - Web-ready HTML table output", iostr);
      } else if(!strcmp(desc->names[0], "turtle")) {
        raptor_iostream_string_write((const unsigned char*)"Turtle format - RDF serialization of query results", iostr);
      } else if(!strcmp(desc->names[0], "rdfxml")) {
        raptor_iostream_string_write((const unsigned char*)"RDF/XML format - XML serialization of query results", iostr);
      } else if(!strcmp(desc->names[0], "srj")) {
        raptor_iostream_string_write((const unsigned char*)"SPARQL Results JSON - Alternative JSON format", iostr);
      } else {
        /* Generic description for other formats */
        raptor_iostream_string_write((const unsigned char*)"Query result format supported by Rasqal", iostr);
      }

      raptor_iostream_string_write((const unsigned char*)"\"}", iostr);
      first = 0;
    }
    i++;
  }

  raptor_iostream_string_write((const unsigned char*)"],\"query_languages\":[{\"name\":\"sparql\",\"description\":\"SPARQL 1.1 Query Language - W3C standard for querying RDF data\"}]}", iostr);

  /* Free iostream to get the string */
  raptor_free_iostream(iostr);

  /* Create proper MCP tool response */
  result = create_mcp_tool_response(request,
                                   (const char*)output_string,
                                   response_p);

  /* Cleanup */
  if(output_string)
    raptor_free_memory(output_string);

  return result;
}


/* Cleanup resources */
static void
cleanup(void)
{
  if(log_fp) {
    time_t now;
    struct tm* tm_info;
    char time_str[26];

    now = time(NULL);
    tm_info = localtime(&now);
    strftime(time_str, 26, "%Y-%m-%d %H:%M:%S", tm_info);
    fprintf(log_fp, "%s %s: Log file closed\n", time_str, program);
    fclose(log_fp);
    log_fp = NULL;
  }

  if(world) {
    rasqal_free_world(world);
    world = NULL;
  }

  /* Last, since freeing the world can log errors */
  if(log_errors) {
    raptor_free_sequence(log_errors);
    log_errors = NULL;
  }
}


/* Handle ping method, which 2026-07-28 does not have */
static int
handle_ping(const mcp_request* request, char** response_p)
{
  unsigned char* output_string = NULL;
  raptor_iostream* iostr;

  iostr = raptor_new_iostream_to_string(raptor_world_ptr,
                                        (void**)&output_string, NULL, 0);
  if(!iostr)
    return 1;

  write_result_start(request, iostr);
  write_result_end(iostr);

  raptor_free_iostream(iostr);

  *response_p = (char*)output_string;

  return output_string ? 0 : 1;
}


/* Handle tools/call method */
static int
handle_call_tool(const mcp_request* request, yajl_val params,
                 char** response_p)
{
  const char* tool_name;
  yajl_val arguments;

  tool_name = get_string_member(params, "name");
  if(!tool_name)
    return create_error_response(-32602, "Invalid params", "Missing tool name",
                                 request->id, response_p);

  arguments = get_member(params, "arguments");
  if(arguments && !YAJL_IS_OBJECT(arguments))
    return create_error_response(-32602, "Invalid params",
                                 "The arguments must be an object",
                                 request->id, response_p);

  log_message(RAPTOR_LOG_LEVEL_DEBUG, "Calling tool: %s", tool_name);

  reset_log_errors();

  if(!strcmp(tool_name, "execute_sparql_query"))
    return handle_execute_sparql_query(request, arguments, response_p);

  if(!strcmp(tool_name, "validate_sparql_query"))
    return handle_validate_sparql_query(request, arguments, response_p);

  if(!strcmp(tool_name, "list_formats"))
    return handle_list_formats(request, response_p);

  return create_error_response(-32602, "Unknown tool", tool_name, request->id,
                               response_p);
}


/*
 * check_request_meta:
 * @request: request to set the modern field of
 * @method: request method
 * @params: request params or NULL
 * @response_p: pointer to store an error response
 *
 * Find which kind of client sent a request and check the protocol version.
 *
 * A request with a protocol version in _meta is handled on its own.  One
 * without can only be from a client that uses initialize, which may send
 * ping before it.
 *
 * Return value: non-0 if the request must not be handled, with an error
 * response in *response_p, or NULL there on failure
 */
static int
check_request_meta(mcp_request* request, const char* method, yajl_val params,
                   char** response_p)
{
  yajl_val meta = get_member(params, "_meta");
  yajl_val version_val = get_member(meta, META_PROTOCOL_VERSION);
  const char* version_string = get_string_member(meta, META_PROTOCOL_VERSION);
  yajl_val capabilities = get_member(meta, META_CLIENT_CAPABILITIES);
  const char* error = NULL;

  request->modern = 0;
  if(!version_val && !capabilities &&
     (initialized || !strcmp(method, "initialize") || !strcmp(method, "ping")))
    return 0;

  request->modern = 1;

  if(!version_val)
    error = "Missing " META_PROTOCOL_VERSION
            " in params._meta, and there was no initialize request";
  else if(!version_string)
    error = META_PROTOCOL_VERSION " in params._meta must be a string";
  else if(strcmp(version_string, MCP_PROTOCOL_VERSION)) {
    /* Checked before the other keys, which depend on the version */
    create_unsupported_version_response(version_string, request->id,
                                        response_p);
    return 1;
  } else if(!capabilities)
    error = "Missing " META_CLIENT_CAPABILITIES " in params._meta";
  else if(!YAJL_IS_OBJECT(capabilities))
    error = META_CLIENT_CAPABILITIES " in params._meta must be an object";

  if(!error)
    return 0;

  create_error_response(-32602, "Invalid params", error, request->id,
                        response_p);
  return 1;
}


/* Call the handler for the method of a JSON-RPC request */
static int
handle_method(yajl_val request_val, const char* method, const char* id,
              char** response_p)
{
  yajl_val params = get_member(request_val, "params");
  mcp_request request;

  request.id = id;
  if(check_request_meta(&request, method, params, response_p))
    return *response_p ? 0 : 1;

  if(!strcmp(method, "tools/list"))
    return handle_list_tools(&request, params, response_p);

  if(!strcmp(method, "tools/call"))
    return handle_call_tool(&request, params, response_p);

  if(request.modern) {
    if(!strcmp(method, "server/discover"))
      return handle_discover(&request, response_p);
  } else {
    if(!strcmp(method, "initialize"))
      return handle_initialize(&request, params, response_p);

    if(!strcmp(method, "ping"))
      return handle_ping(&request, response_p);
  }

  return create_error_response(-32601, "Method not found", method, id,
                               response_p);
}


/*
 * handle_jsonrpc_request:
 * @request: parsed JSON
 * @response_p: pointer to store the response, set to NULL if there is none
 *
 * Handle a JSON-RPC request or notification.
 *
 * Return value: non-0 on failure
 */
static int
handle_jsonrpc_request(yajl_val request, char** response_p)
{
  const char* jsonrpc;
  const char* method;
  yajl_val id_val;
  char* id = NULL;
  int result;

  *response_p = NULL;

  jsonrpc = get_string_member(request, "jsonrpc");
  method = get_string_member(request, "method");
  id_val = get_member(request, "id");

  if(method && !id_val) {
    /* A notification must not get a response, even if it is not known */
    log_message(RAPTOR_LOG_LEVEL_DEBUG, "Received notification: %s", method);
    return 0;
  }

  if(id_val)
    id = new_json_id(id_val);

  log_message(RAPTOR_LOG_LEVEL_DEBUG, "Handling method: %s, id: %s",
              method ? method : "null", id ? id : "null");

  if(!method)
    result = create_error_response(-32600, "Invalid Request",
                                   "Missing or invalid method", id,
                                   response_p);
  else if(!id)
    result = create_error_response(-32600, "Invalid Request",
                                   "The id must be a string or integer", NULL,
                                   response_p);
  else if(!jsonrpc || strcmp(jsonrpc, JSONRPC_VERSION))
    result = create_error_response(-32600, "Invalid Request",
                                   "The jsonrpc member must be \""
                                   JSONRPC_VERSION "\"", id, response_p);
  else
    result = handle_method(request, method, id, response_p);

  if(id)
    raptor_free_memory(id);

  return result;
}


/* YAJL handler for the start of an array or object.  Returns 0 to stop. */
static int
depth_start_handler(void* user_data)
{
  int* depth_p = (int*)user_data;

  return ++(*depth_p) <= MAX_REQUEST_DEPTH;
}


/* YAJL handler for the end of an array or object */
static int
depth_end_handler(void* user_data)
{
  int* depth_p = (int*)user_data;

  (*depth_p)--;

  return 1;
}


/*
 * check_request_json:
 * @json: request text
 *
 * Check the syntax and depth of a request before making a tree of it.
 *
 * This uses the YAJL parser with the same options as yajl_tree_parse(), so
 * that both find the same arrays and objects.
 *
 * Return value: yajl_status_ok, yajl_status_client_canceled if the request
 * is too deep or yajl_status_error if it is not JSON or on failure
 */
static yajl_status
check_request_json(const char* json)
{
  yajl_callbacks callbacks;
  yajl_handle handle;
  yajl_status status;
  int depth = 0;

  memset(&callbacks, 0, sizeof(callbacks));
  callbacks.yajl_start_map = depth_start_handler;
  callbacks.yajl_end_map = depth_end_handler;
  callbacks.yajl_start_array = depth_start_handler;
  callbacks.yajl_end_array = depth_end_handler;

  handle = yajl_alloc(&callbacks, NULL, &depth);
  if(!handle)
    return yajl_status_error;

  yajl_config(handle, yajl_allow_comments, 1);

  status = yajl_parse(handle, (const unsigned char*)json, strlen(json));
  if(status == yajl_status_ok)
    status = yajl_complete_parse(handle);

  yajl_free(handle);

  return status;
}


/*
 * handle_line:
 * @line: request text
 * @response_p: pointer to store the response, set to NULL if there is none
 *
 * Handle a line of input.
 *
 * Return value: non-0 on failure
 */
static int
handle_line(const char* line, char** response_p)
{
  yajl_val request = NULL;
  yajl_status status;
  int rc;

  *response_p = NULL;

  status = check_request_json(line);
  if(status == yajl_status_client_canceled) {
    log_message(RAPTOR_LOG_LEVEL_WARN, "JSON-RPC request is too deep");
    return create_error_response(-32600, "Invalid Request",
                                 "Too many nested arrays and objects", NULL,
                                 response_p);
  }

  if(status == yajl_status_ok)
    request = yajl_tree_parse(line, NULL, 0);

  if(!request) {
    log_message(RAPTOR_LOG_LEVEL_WARN, "Failed to parse JSON-RPC request");
    return create_error_response(-32700, "Parse error", NULL, NULL,
                                 response_p);
  }

  rc = handle_jsonrpc_request(request, response_p);
  yajl_tree_free(request);

  return rc;
}


/* Help text macros */
#ifdef HAVE_GETOPT_LONG
#define HELP_TEXT(short, long, description) "  -" short ", --" long "  " description
#define HELP_TEXT_LONG(long, description) "      --" long "  " description
#else
#define HELP_TEXT(short, long, description) "  -" short "  " description
#define HELP_TEXT_LONG(long, description)
#endif

/* Getopt string */
#define GETOPT_STRING "hvqdl:"

#ifdef HAVE_GETOPT_LONG
static struct option long_options[] = {
  {"help", 0, 0, 'h'},
  {"version", 0, 0, 'v'},
  {"quiet", 0, 0, 'q'},
  {"debug", 0, 0, 'd'},
  {"log-file", 1, 0, 'l'},
  {NULL, 0, 0, 0}
};
#endif

/* Title string */
static const char* title_string = "Rasqal MCP Server ";


/* Parse command line arguments */
static int parse_args(int argc, char* argv[])
{
  int c;

  program = argv[0];
  if(strrchr(program, '/'))
    program = strrchr(program, '/') + 1;

#ifdef HAVE_GETOPT_LONG
  while ((c = getopt_long(argc, argv, GETOPT_STRING, long_options, NULL)) != -1) {
#else
  while ((c = getopt(argc, argv, GETOPT_STRING)) != -1) {
#endif
    switch (c) {
      case 'h':
        help = 1;
        break;
      case 'v':
        version = 1;
        break;
      case 'q':
        quiet = 1;
        break;
      case 'd':
        debug = 1;
        break;
      case 'l':
        log_file = optarg;
        if(!log_file || !strlen(log_file)) {
          fprintf(stderr, "%s: Invalid log file path\n", program);
          return 1;
        }
        break;
      case '?':
        /* getopt already printed an error message */
        return 1;
      default:
        return 1;
    }
  }

  if(optind < argc) {
    fprintf(stderr, "%s: unexpected argument '%s'\n", program, argv[optind]);
    return 1;
  }

  return 0;
}


/* Print help information */
static void print_help(void)
{
  int i;

  puts(title_string);
  puts("Model Context Protocol (MCP) server for Rasqal SPARQL queries.\n");
  printf("Usage: %s [OPTIONS]\n\n", program);

  puts("The MCP server runs as a JSON-RPC server over stdin/stdout, providing");
  puts("SPARQL query capabilities to AI agents and other MCP clients.\n");

  puts("Options:");
  puts(HELP_TEXT("h", "help", "Print this help, then exit"));
  puts(HELP_TEXT("v", "version", "Print version information, then exit"));
  puts(HELP_TEXT("q", "quiet", "Suppress non-error messages"));
  puts(HELP_TEXT("d", "debug", "Enable debug output"));
  puts(HELP_TEXT("l", "log-file FILE", "Write log output to FILE"));

  puts("\nThe server implements the following MCP tools:");
  puts("  execute_sparql_query - Execute a SPARQL query against RDF data");
  puts("  validate_sparql_query - Validate SPARQL query syntax");
  puts("  list_formats - List supported input/output formats");

  puts("\nProtocol revisions:");
  puts("  " MCP_PROTOCOL_VERSION " with the version in _meta of each request");
  for(i = 0; mcp_initialize_versions[i]; i++)
    printf("  %s after an initialize request\n", mcp_initialize_versions[i]);

  puts("\nExample usage:");
  puts("  echo '{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/list\",\"params\":{\"_meta\":{\"" META_PROTOCOL_VERSION "\":\"" MCP_PROTOCOL_VERSION "\",\"" META_CLIENT_CAPABILITIES "\":{}}}}' | ./rasqal-mcp-server");
}

/* Print version information */
static void print_version(void)
{
  puts(title_string);
  puts(rasqal_version_string);
  printf("\nRasqal home page: %s\n", rasqal_home_url_string);
  puts("This package is Free Software and part of Redland http://librdf.org/");
  puts("\nIt is licensed under the following three licenses as alternatives:");
  puts("  1. GNU Lesser General Public License (LGPL) V2.1 or any newer version");
  puts("  2. GNU General Public License (GPL) V2 or any newer version");
  puts("  3. Apache License, V2.0 or any newer version");
}


/*
 * read_line:
 * @buffer_p: pointer to buffer allocated with malloc(), which may be replaced
 * @size_p: pointer to size of buffer
 * @len_p: pointer to store length of line
 *
 * Read a line from stdin without the newline.
 *
 * A line of more than MAX_REQUEST_SIZE bytes is read to its end but not kept.
 *
 * Return value: <0 on failure, 0 at end of input, 1 if there is a line or
 * 2 if there is a line that is too long
 */
static int
read_line(char** buffer_p, size_t* size_p, size_t* len_p)
{
  size_t len = 0;
  int too_long = 0;
  int c;

  while((c = getchar()) != EOF && c != '\n') {
    if(len == MAX_REQUEST_SIZE)
      too_long = 1;
    if(too_long)
      continue;

    /* Leave space for this byte and a NUL */
    if(len + 2 > *size_p) {
      size_t new_size = *size_p * 2;
      char* new_buffer = (char*)realloc(*buffer_p, new_size);

      if(!new_buffer)
        return -1;
      *buffer_p = new_buffer;
      *size_p = new_size;
    }
    (*buffer_p)[len++] = (char)c;
  }

  if(ferror(stdin))
    return -1;

  (*buffer_p)[len] = '\0';
  *len_p = len;

  if(too_long)
    return 2;

  return (c != EOF || len > 0);
}


/* Main function */
int main(int argc, char *argv[])
{
  /* Variable declarations */
  char* line_buffer;
  size_t line_size = LINE_BUFFER_SIZE;
  size_t len;

  line_buffer = (char*)malloc(line_size);
  if(!line_buffer) {
    fprintf(stderr, "Failed to allocate line buffer\n");
    return 1;
  }

  /* Parse command line arguments first */
  if(parse_args(argc, argv)) {
    print_help();
    return 1;
  }

  if(help) {
    print_help();
    return 0;
  }

  if(version) {
    print_version();
    return 0;
  }

  /* Initialize log file if specified (after parsing args) */
  if(init_log_file()) {
    fprintf(stderr, "Failed to initialize log file\n");
    goto cleanup;
  }

  /* Initialize MCP server */
  if(mcp_server_init()) {
    fprintf(stderr, "Failed to initialize MCP server\n");
    goto cleanup;
  }

  /* Set up cleanup on exit */
  atexit(cleanup);

  if(help) {
    print_help();
    return 0;
  }

  if(version) {
    print_version();
    return 0;
  }

  /* Start MCP server */
  if(!quiet)
    log_message(RAPTOR_LOG_LEVEL_INFO, "Starting MCP server");

  log_message(RAPTOR_LOG_LEVEL_DEBUG, "Waiting for MCP requests");

  /* Main MCP server loop */
  while(1) {
    char* response = NULL;
    size_t response_len;
    size_t written;
    int rc;

    rc = read_line(&line_buffer, &line_size, &len);
    if(rc < 0) {
      log_message(RAPTOR_LOG_LEVEL_ERROR, "Error reading from stdin");
      break;
    }
    if(!rc) {
      log_message(RAPTOR_LOG_LEVEL_INFO, "End of input, shutting down");
      break;
    }

    if(!len)
      continue;

    if(rc == 2) {
      log_message(RAPTOR_LOG_LEVEL_WARN, "JSON-RPC request is too long");
      rc = create_error_response(-32600, "Invalid Request",
                                 "The request is too long", NULL, &response);
    } else {
      log_message(RAPTOR_LOG_LEVEL_DEBUG, "Received request: %s", line_buffer);
      rc = handle_line(line_buffer, &response);
    }

    if(rc) {
      log_message(RAPTOR_LOG_LEVEL_ERROR, "Failed to handle JSON-RPC request");
      continue;
    }

    if(!response) {
      log_message(RAPTOR_LOG_LEVEL_DEBUG, "No response needed (notification)");
      continue;
    }

    /* Send response */
    response_len = strlen(response);
    written = fwrite(response, 1, response_len, stdout);
    raptor_free_memory(response);

    if(written != response_len || fflush(stdout)) {
      log_message(RAPTOR_LOG_LEVEL_ERROR, "Failed to write response of %zu bytes", response_len);
      break;
    }

    log_message(RAPTOR_LOG_LEVEL_DEBUG, "Wrote %zu bytes to stdout", written);
  }

  free(line_buffer);

  log_message(RAPTOR_LOG_LEVEL_INFO, "MCP server shutdown complete");

  return 0;

cleanup:
  free(line_buffer);

  return 1;
}
