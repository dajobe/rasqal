/* -*- Mode: c; c-basic-offset: 2 -*-
 *
 * rasqal_format_sv.c - Format results in CSV/TSV
 *
 * Intended to read and write the
 *   SPARQL 1.1 Query Results CSV and TSV Formats (DRAFT)
 *   http://www.w3.org/2009/sparql/docs/csv-tsv-results/results-csv-tsv.html
 *
 * Copyright (C) 2009-2011, David Beckett http://www.dajobe.org/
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

#ifndef FILE_READ_BUF_SIZE
#ifdef BUFSIZ
#define FILE_READ_BUF_SIZE BUFSIZ
#else
#define FILE_READ_BUF_SIZE 1024
#endif
#endif

#include "rasqal.h"
#include "rasqal_internal.h"

#include "sv_config.h"

#include "sv.h"

static int
rasqal_iostream_write_csv_string(const unsigned char *string, size_t len,
                                 raptor_iostream *iostr)
{
  const char delim = '\x22';
  int quoting_needed = 0;
  size_t i;

  for(i = 0; i < len; i++) {
    char c = RASQAL_GOOD_CAST(char, string[i]);
    /* Quoting needed for delim (double quote), comma, linefeed or return */
    if(c == delim   || c == ',' || c == '\r' || c == '\n') {
      quoting_needed++;
      break;
    }
  }
  if(!quoting_needed)
    return raptor_iostream_counted_string_write(string, len, iostr);

  raptor_iostream_write_byte(delim, iostr);
  for(i = 0; i < len; i++) {
    char c = RASQAL_GOOD_CAST(char, string[i]);
    if(c == delim)
      raptor_iostream_write_byte(delim, iostr);
    raptor_iostream_write_byte(c, iostr);
  }
  raptor_iostream_write_byte(delim, iostr);

  return 0;
}

/* Identify the Turtle shorthand forms allowed in SPARQL TSV cells. */
static rasqal_literal_type
rasqal_tsv_bare_literal_type(const char* field)
{
  static const char digits[] = "0123456789";
  const char* p = field;
  size_t whole, fraction = 0;
  rasqal_literal_type type = RASQAL_LITERAL_INTEGER;

  if(!strcmp(field, "true") || !strcmp(field, "false"))
    return RASQAL_LITERAL_BOOLEAN;

  if(*p == '+' || *p == '-')
    p++;
  whole = strspn(p, digits);
  p += whole;
  if(*p == '.') {
    type = RASQAL_LITERAL_DECIMAL;
    p++;
    fraction = strspn(p, digits);
    p += fraction;
  }

  if(!whole && !fraction)
    return RASQAL_LITERAL_UNKNOWN;

  if(*p == 'e' || *p == 'E') {
    p++;
    if(*p == '+' || *p == '-')
      p++;
    if(!*p || p[strspn(p, digits)])
      return RASQAL_LITERAL_UNKNOWN;
    return RASQAL_LITERAL_DOUBLE;
  }

  if(*p || (type == RASQAL_LITERAL_DECIMAL && !fraction))
    return RASQAL_LITERAL_UNKNOWN;
  return type;
}


/*
 * rasqal_query_results_write_sv:
 * @iostr: #raptor_iostream to write the query to
 * @results: #rasqal_query_results query results format
 * @base_uri: #raptor_uri base URI of the output format
 * @label: name of this format for errors
 * @sep: column sep character
 * @csv_escape: non-0 if values are written escaped with CSV rules, else turtle
 * @variable_prefix: char to print before a variable name or NUL
 * @eol_str: end of line string
 * @eol_str_len: length of @eol_str
 *
 * INTERNAL - Write a @sep-separated values version of the query results format to an iostream.
 *
 * If the writing succeeds, the query results will be exhausted.
 *
 * Return value: non-0 on failure
 **/
static int
rasqal_query_results_write_sv(raptor_iostream *iostr,
                              rasqal_query_results* results,
                              raptor_uri *base_uri,
                              const char* label,
                              const char sep,
                              int csv_escape,
                              const char variable_prefix,
                              const char* eol_str,
                              size_t eol_str_len)
{
  rasqal_world* world = rasqal_query_results_get_world(results);
  rasqal_query* query = rasqal_query_results_get_query(results);
  int i;
  int vars_count;

  /* Handle both variable binding results (SELECT) and boolean results (ASK) */
  if(!rasqal_query_results_is_bindings(results) &&
     !rasqal_query_results_is_boolean(results)) {
    rasqal_log_error_simple(world, RAPTOR_LOG_LEVEL_ERROR,
                            query ? &query->locator : NULL,
                            "Can only write %s format for variable binding or boolean results",
                            label);
    return 1;
  }

  /* Handle Boolean Results (ASK queries) */
  if(rasqal_query_results_is_boolean(results)) {
    int boolean_result = rasqal_query_results_get_boolean(results);

    if(boolean_result < 0) {
      rasqal_log_error_simple(world, RAPTOR_LOG_LEVEL_ERROR,
                              query ? &query->locator : NULL,
                              "Failed to get boolean result for %s format",
                              label);
      return 1;
    }

    /* Write the boolean value as per W3C SPARQL CSV/TSV specification */
    if(boolean_result)
      raptor_iostream_counted_string_write("true", 4, iostr);
    else
      raptor_iostream_counted_string_write("false", 5, iostr);

    raptor_iostream_counted_string_write(eol_str, eol_str_len, iostr);
    return 0;
  }



  /* Header */
  for(i = 0; 1; i++) {
    const unsigned char *name;

    name = rasqal_query_results_get_binding_name(results, i);
    if(!name)
      break;

    if(i > 0)
      raptor_iostream_write_byte(sep, iostr);

    if(variable_prefix)
      raptor_iostream_write_byte(variable_prefix, iostr);
    raptor_iostream_string_write(name, iostr);
  }
  raptor_iostream_counted_string_write(eol_str, eol_str_len, iostr);


  /* Variable Binding Results */
  vars_count = rasqal_query_results_get_bindings_count(results);
  while(!rasqal_query_results_finished(results)) {
    /* Result row */
    for(i = 0; i < vars_count; i++) {
      rasqal_literal *l = rasqal_query_results_get_binding_value(results, i);

      if(i > 0)
        raptor_iostream_write_byte(sep, iostr);

      if(l) {
        const unsigned char* str;
        size_t len;

        switch(l->type) {
          case RASQAL_LITERAL_URI:
            str = RASQAL_GOOD_CAST(const unsigned char*, raptor_uri_as_counted_string(l->value.uri, &len));
            if(csv_escape)
              rasqal_iostream_write_csv_string(str, len, iostr);
            else {
              raptor_iostream_write_byte('<', iostr);
              if(str && len > 0)
                raptor_string_ntriples_write(str, len, '"', iostr);
              raptor_iostream_write_byte('>', iostr);
            }
            break;

          case RASQAL_LITERAL_BLANK:
            raptor_bnodeid_ntriples_write(l->string, l->string_len, iostr);
            break;

          case RASQAL_LITERAL_STRING:
            if(csv_escape) {
              rasqal_iostream_write_csv_string(l->string, l->string_len, iostr);
            } else {
              if(l->datatype && l->valid) {
                rasqal_literal_type ltype;
                ltype = rasqal_xsd_datatype_uri_to_type(l->world, l->datatype);

                if(ltype >= RASQAL_LITERAL_INTEGER &&
                   ltype <= RASQAL_LITERAL_DECIMAL &&
                   ltype == rasqal_tsv_bare_literal_type((const char*)l->string)) {
                  /* Use shorthand when it preserves the datatype. */
                  raptor_string_ntriples_write(l->string, l->string_len, '\0', iostr);
                  break;
                }
              }

              raptor_iostream_write_byte('"', iostr);
              raptor_string_ntriples_write(l->string, l->string_len, '"', iostr);
              raptor_iostream_write_byte('"', iostr);

              if(l->language) {
                raptor_iostream_write_byte('@', iostr);
                raptor_iostream_string_write(RASQAL_GOOD_CAST(const unsigned char*, l->language), iostr);
              }

              if(l->datatype) {
                raptor_iostream_string_write("^^<", iostr);
                str = RASQAL_GOOD_CAST(const unsigned char*, raptor_uri_as_counted_string(l->datatype, &len));
                raptor_string_ntriples_write(str, len, '"', iostr);
                raptor_iostream_write_byte('>', iostr);
              }
            }

            break;

          case RASQAL_LITERAL_PATTERN:
          case RASQAL_LITERAL_QNAME:
          case RASQAL_LITERAL_INTEGER:
          case RASQAL_LITERAL_XSD_STRING:
          case RASQAL_LITERAL_BOOLEAN:
          case RASQAL_LITERAL_DOUBLE:
          case RASQAL_LITERAL_FLOAT:
          case RASQAL_LITERAL_VARIABLE:
          case RASQAL_LITERAL_DECIMAL:
          case RASQAL_LITERAL_DATE:
          case RASQAL_LITERAL_DATETIME:
          case RASQAL_LITERAL_UDT:
          case RASQAL_LITERAL_INTEGER_SUBTYPE:

          case RASQAL_LITERAL_UNKNOWN:
          default:
            rasqal_log_error_simple(world, RAPTOR_LOG_LEVEL_ERROR,
                                    query ? &query->locator : NULL,
                                    "Cannot turn literal type %u into %s",
                                    l->type, label);
            return 1;
        }
      }

      /* End Binding */
    }

    /* End Result Row */
    raptor_iostream_counted_string_write(eol_str, eol_str_len, iostr);

    rasqal_query_results_next(results);
  }


  /* end sparql */
  return 0;
}


static int
rasqal_query_results_write_csv(rasqal_query_results_formatter* formatter,
                               raptor_iostream *iostr,
                               rasqal_query_results* results,
                               raptor_uri *base_uri)
{
  return rasqal_query_results_write_sv(iostr, results, base_uri,
                                       "CSV", ',', 1, '\0',
                                       "\r\n", 2);
}





static int
rasqal_query_results_write_tsv(rasqal_query_results_formatter* formatter,
                               raptor_iostream *iostr,
                               rasqal_query_results* results,
                               raptor_uri *base_uri)
{
  return rasqal_query_results_write_sv(iostr, results, base_uri,
                                       "TSV", '\t', 0, '?',
                                       "\n", 1);
}



typedef struct
{
  rasqal_world* world;
  rasqal_rowsource* rowsource;

  int failed;
  int finished;

  /* Input fields */
  raptor_uri* base_uri;
  raptor_iostream* iostr;

  raptor_locator locator;

  /* SV processing */
  char sep;
  sv* t;
  char buffer[FILE_READ_BUF_SIZE]; /* iostream read buffer */
  int offset; /* current result row number */

  /* Output fields */
  raptor_sequence* results_sequence; /* saved result rows */

  /* Variables table allocated for variables in the result set */
  rasqal_variables_table* vars_table;
  size_t variables_count;

  unsigned int flags;

  int data_is_turtle;
} rasqal_rowsource_sv_context;


static int
rasqal_sv_is_varname(const unsigned char* name, size_t len)
{
  size_t pos = 0;

  while(pos < len) {
    raptor_unichar c;
    int i;
    int width = raptor_unicode_utf8_string_get_char(name + pos, len - pos, &c);

    if(width < 1 || width > 4)
      return 0;
    /* Raptor's decoder does not check the continuation byte markers. */
    for(i = 1; i < width; i++)
      if((name[pos + i] & 0xc0) != 0x80)
        return 0;

    /* SPARQL 1.1 VARNAME starts with PN_CHARS_U or an ASCII digit. */
    if(!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
         (c >= '0' && c <= '9') || c == '_' ||
         (c >= 0x00c0 && c <= 0x00d6) || (c >= 0x00d8 && c <= 0x00f6) ||
         (c >= 0x00f8 && c <= 0x02ff) || (c >= 0x0370 && c <= 0x037d) ||
         (c >= 0x037f && c <= 0x1fff) || (c >= 0x200c && c <= 0x200d) ||
         (c >= 0x2070 && c <= 0x218f) || (c >= 0x2c00 && c <= 0x2fef) ||
         (c >= 0x3001 && c <= 0xd7ff) || (c >= 0xf900 && c <= 0xfdcf) ||
         (c >= 0xfdf0 && c <= 0xfffd) || (c >= 0x10000 && c <= 0xeffff) ||
         (pos && (c == 0x00b7 || (c >= 0x0300 && c <= 0x036f) ||
                  (c >= 0x203f && c <= 0x2040)))))
      return 0;

    pos += RASQAL_GOOD_CAST(size_t, width);
  }

  return pos != 0;
}


static sv_status_t
rasqal_rowsource_csv_header_line(sv *t, void *user_data,
                                const char* line, size_t length)
{
  rasqal_rowsource_sv_context* con = (rasqal_rowsource_sv_context*)user_data;
  size_t i;
  int quoted = 0;

  /* libsv accepts text after a closing quote. Check the original header
   * so that, for example, "x"y cannot become the valid name xy. */
  for(i = 0; i < length; i++) {
    if(line[i] != '"')
      continue;
    if(quoted && i + 1 < length && line[i + 1] == '"') {
      i++;
      continue;
    }
    if((quoted && i + 1 < length && line[i + 1] != ',') ||
       (!quoted && i && line[i - 1] != ',')) {
      con->failed = 1;
      return SV_STATUS_FAILED;
    }
    quoted = !quoted;
  }

  sv_set_option(t, SV_OPTION_LINE_CALLBACK, (sv_line_callback)NULL);
  return SV_STATUS_OK;
}


static sv_status_t
rasqal_rowsource_sv_header_callback(sv *t, void *user_data,
                                    char** fields, size_t *widths,
                                    size_t count)
{
  rasqal_rowsource_sv_context* con;
  int legacy_prefix = 0;
  unsigned i;

  con = (rasqal_rowsource_sv_context*)user_data;

  for(i = 0; i < count; i++) {
    rasqal_variable *v;
    char *p = fields[i];
    size_t len = widths[i];
    int offset;

    /* Accept legacy headers, but validate names after removing one '?'. */
    if(len && *p == '?') {
      if(!con->data_is_turtle)
        legacy_prefix = 1;
      p++;
      len--;
    } else if(con->data_is_turtle)
      legacy_prefix = 1;
    if(!rasqal_sv_is_varname(RASQAL_GOOD_CAST(const unsigned char*, p), len))
      goto fail;

    v = rasqal_variables_table_add2(con->vars_table,
                                    RASQAL_VARIABLE_TYPE_NORMAL,
                                    RASQAL_GOOD_CAST(const unsigned char*, p),
                                    len, NULL);
    offset = rasqal_rowsource_add_variable(con->rowsource, v);
    if(v)
      rasqal_free_variable(v);
    if(offset < 0 || (unsigned int)offset != i)
      goto fail;
  }
  con->variables_count = count;
  if(legacy_prefix) {
    con->locator.line = 1;
    con->locator.column = con->locator.byte = -1;
    rasqal_log_warning_simple(con->world, RASQAL_WARNING_LEVEL_SV_HEADER,
                              &con->locator, "%s",
                              con->data_is_turtle ?
                              "TSV header should prefix each variable name with '?'" :
                              "CSV header should omit '?' before variable names");
  }

  return SV_STATUS_OK;

  fail:
  con->failed = 1;
  return SV_STATUS_FAILED;
}


static sv_status_t
rasqal_rowsource_sv_data_callback(sv *t, void *user_data,
                                  char** fields, size_t *widths,
                                  size_t count)
{
  rasqal_rowsource_sv_context* con;
  rasqal_row* row;
  sv_status_t status = SV_STATUS_NO_MEMORY;
  unsigned i;

  con = (rasqal_rowsource_sv_context*)user_data;

  if(con->failed || count != con->variables_count) {
    con->failed = 1;
    return SV_STATUS_LINE_FIELDS;
  }
  row = rasqal_new_row(con->rowsource);
  if(!row)
    goto fail;
  /* The rowsource holds the row until it is read */
  rasqal_row_weaken_rowsource(row);

  RASQAL_DEBUG2("Made new row %d\n", con->offset);
  con->offset++;

  for(i = 0; i < count; i++) {
    char* field = fields[i];
    size_t field_len = widths[i];
    rasqal_literal* l;

    if(!field_len) {
      /* missing */
      l = NULL;
    } else {
      unsigned char* lvalue;
      raptor_uri* datatype = NULL;

      lvalue = RASQAL_MALLOC(unsigned char*, field_len + 1);
      if(!lvalue)
        goto fail;

      memcpy(lvalue, field, field_len + 1);
      if(con->data_is_turtle &&
         (*field == '"' || *field == '<' || !strncmp(field, "_:", 2))) {
        /* Raptor 2.0.16 decodes escapes in place. */
        l = rasqal_new_literal_from_ntriples_counted_string(con->world, lvalue,
                                                            field_len);
        RASQAL_FREE(unsigned char*, lvalue);
        if(!l)
          status = SV_STATUS_FAILED;
      } else {
        if(con->data_is_turtle) {
          rasqal_literal_type type = rasqal_tsv_bare_literal_type(field);
          if(type != RASQAL_LITERAL_UNKNOWN) {
            datatype = raptor_uri_copy(rasqal_xsd_datatype_type_to_uri(con->world,
                                                                     type));
            if(!datatype) {
              RASQAL_FREE(unsigned char*, lvalue);
              goto fail;
            }
          }
        }
        /* CSV fields and legacy bare TSV strings have no datatype. */
        if(datatype)
          l = rasqal_new_string_literal(con->world, lvalue, NULL, datatype, NULL);
        else
          l = rasqal_new_string_literal_node(con->world, lvalue, NULL, NULL);
      }
      if(!l)
        goto fail;
    }

    rasqal_row_set_value_at(row, RASQAL_GOOD_CAST(int, i), l);
    if(l) {
      RASQAL_DEBUG4("Saving row result %d %s value at offset %u\n",
                    con->offset, rasqal_literal_type_label(l->type), i);
      rasqal_free_literal(l);
    } else {
      RASQAL_DEBUG3("Saving row result %d NULL value at offset %u\n",
                    con->offset, i);
    }
  }
  if(raptor_sequence_push(con->results_sequence, row)) {
    con->failed = 1;
    return SV_STATUS_NO_MEMORY;
  }

  return SV_STATUS_OK;

  fail:
  con->failed = 1;
  if(row)
    rasqal_free_row(row);
  return status;
}


static int
rasqal_rowsource_sv_init(rasqal_rowsource* rowsource, void *user_data)
{
  rasqal_rowsource_sv_context* con;

  con = (rasqal_rowsource_sv_context*)user_data;

  con->rowsource = rowsource;

  con->t = sv_new(con,
                  rasqal_rowsource_sv_header_callback,
                  rasqal_rowsource_sv_data_callback,
                  con->sep);
  if(!con->t)
    return 1;

  /* Only empty fields are unbound. By default libsv also returns NA, NULL
   * and \N as empty fields. */
  sv_set_option(con->t, SV_OPTION_NULL_VALUES, (char**)NULL, 0);

  if(con->data_is_turtle)
    /* Preserve RDF quoting and escapes for the TSV term parser. */
    sv_set_option(con->t, SV_OPTION_QUOTE_CHAR, 0);
  else
    sv_set_option(con->t, SV_OPTION_LINE_CALLBACK, rasqal_rowsource_csv_header_line);

  return 0;
}


static int
rasqal_rowsource_sv_finish(rasqal_rowsource* rowsource, void *user_data)
{
  rasqal_rowsource_sv_context* con;

  con = (rasqal_rowsource_sv_context*)user_data;

  if(con->t)
    sv_free(con->t);

  if(con->base_uri)
    raptor_free_uri(con->base_uri);

  if(con->results_sequence)
    raptor_free_sequence(con->results_sequence);

  if(con->vars_table)
    rasqal_free_variables_table(con->vars_table);

  if(con->flags) {
    if(con->iostr)
      raptor_free_iostream(con->iostr);
  }

  RASQAL_FREE(rasqal_rowsource_sv_context, con);

  return 0;
}


static void
rasqal_rowsource_sv_process(rasqal_rowsource_sv_context* con)
{
  if(con->finished || con->failed || raptor_sequence_size(con->results_sequence))
    return;

  while(!raptor_iostream_read_eof(con->iostr)) {
    char* buffer = con->buffer;
    int len = raptor_iostream_read_bytes(con->buffer, 1, FILE_READ_BUF_SIZE,
                                         con->iostr);
    if(len < 0) {
      con->failed = 1;
      return;
    }
    if(!len)
      break;

    /* libsv drops NUL bytes. Reject them in the header before they vanish. */
    if(!con->variables_count) {
      char* nul = (char*)memchr(buffer, '\0', (size_t)len);
      if(nul) {
        int prefix_len = (int)(nul - buffer);
        if(!prefix_len || sv_parse_chunk(con->t, buffer, (size_t)prefix_len) ||
           con->failed || !con->variables_count) {
          con->failed = 1;
          return;
        }
        buffer = nul;
        len -= prefix_len;
      }
    }
    if(sv_parse_chunk(con->t, buffer, (size_t)len) || con->failed) {
      con->failed = 1;
      return;
    }
    if(raptor_sequence_size(con->results_sequence))
      return;
  }

  con->finished = 1;
  if(sv_parse_chunk(con->t, NULL, 0) || !con->variables_count)
    con->failed = 1;
  if(!con->failed && !con->offset)
    con->rowsource->flags |= RASQAL_ROWSOURCE_FLAGS_EMPTY_RESULT;
}


static int
rasqal_rowsource_sv_ensure_variables(rasqal_rowsource* rowsource,
                                             void *user_data)
{
  rasqal_rowsource_sv_context* con;

  con = (rasqal_rowsource_sv_context*)user_data;

  rasqal_rowsource_sv_process(con);

  return con->failed;
}


static rasqal_row*
rasqal_rowsource_sv_read_row(rasqal_rowsource* rowsource,
                                     void *user_data)
{
  rasqal_rowsource_sv_context* con;
  rasqal_row* row=NULL;

  con = (rasqal_rowsource_sv_context*)user_data;

  rasqal_rowsource_sv_process(con);

  if(con->failed)
    rowsource->failed = 1;
  if(!con->failed && raptor_sequence_size(con->results_sequence) > 0) {
    RASQAL_DEBUG1("getting row from stored sequence\n");
    row=(rasqal_row*)raptor_sequence_unshift(con->results_sequence);
    rasqal_row_set_rowsource(row, rowsource);
  }

  return row;
}





static const rasqal_rowsource_handler rasqal_rowsource_csv_handler={
  /* .version = */ 1,
  "CSV",
  /* .init = */ rasqal_rowsource_sv_init,
  /* .finish = */ rasqal_rowsource_sv_finish,
  /* .ensure_variables = */ rasqal_rowsource_sv_ensure_variables,
  /* .read_row = */ rasqal_rowsource_sv_read_row,
  /* .read_all_rows = */ NULL,
  /* .reset = */ NULL,
  /* .get_inner_rowsource = */ NULL,
  /* .set_origin = */ NULL,
};



static const rasqal_rowsource_handler rasqal_rowsource_tsv_handler={
  /* .version = */ 1,
  "TSV",
  /* .init = */ rasqal_rowsource_sv_init,
  /* .finish = */ rasqal_rowsource_sv_finish,
  /* .ensure_variables = */ rasqal_rowsource_sv_ensure_variables,
  /* .read_row = */ rasqal_rowsource_sv_read_row,
  /* .read_all_rows = */ NULL,
  /* .reset = */ NULL,
  /* .get_inner_rowsource = */ NULL,
  /* .set_origin = */ NULL,
};



/*
 * rasqal_query_results_getrowsource_csv:
 * @world: rasqal world object
 * @iostr: #raptor_iostream to read the query results from
 * @base_uri: #raptor_uri base URI of the input format
 *
 * INTERNAL - Read SPARQL CSV query results format from an iostream
 * in a format returning a rowsource.
 *
 * Return value: a new rasqal_rowsource or NULL on failure
 **/
static rasqal_rowsource*
rasqal_query_results_get_rowsource_csv(rasqal_query_results_formatter* formatter,
                                       rasqal_world *world,
                                       rasqal_variables_table* vars_table,
                                       raptor_iostream *iostr,
                                       raptor_uri *base_uri,
                                       unsigned int flags)
{
  rasqal_rowsource_sv_context* con;

  con = RASQAL_CALLOC(rasqal_rowsource_sv_context*, 1, sizeof(*con));
  if(!con)
    return NULL;

  con->world = world;
  con->base_uri = base_uri ? raptor_uri_copy(base_uri) : NULL;
  con->iostr = iostr;

  con->locator.uri = base_uri;

  con->flags = flags;

  con->results_sequence = raptor_new_sequence(rasqal_row_free_handler, rasqal_row_print_handler);

  con->vars_table = rasqal_new_variables_table_from_variables_table(vars_table);

  con->sep = ',';

  return rasqal_new_rowsource_from_handler(world, NULL,
                                           con,
                                           &rasqal_rowsource_csv_handler,
                                           con->vars_table,
                                           0);
}



/*
 * rasqal_query_results_getrowsource_tsv:
 * @world: rasqal world object
 * @iostr: #raptor_iostream to read the query results from
 * @base_uri: #raptor_uri base URI of the input format
 *
 * INTERNAL - Read SPARQL TSV query results format from an iostream
 * in a format returning a rowsource.
 *
 * Return value: a new rasqal_rowsource or NULL on failure
 **/
static rasqal_rowsource*
rasqal_query_results_get_rowsource_tsv(rasqal_query_results_formatter* formatter,
                                       rasqal_world *world,
                                       rasqal_variables_table* vars_table,
                                       raptor_iostream *iostr,
                                       raptor_uri *base_uri,
                                       unsigned int flags)
{
  rasqal_rowsource_sv_context* con;

  con = RASQAL_CALLOC(rasqal_rowsource_sv_context*, 1, sizeof(*con));
  if(!con)
    return NULL;

  con->world = world;
  con->base_uri = base_uri ? raptor_uri_copy(base_uri) : NULL;
  con->iostr = iostr;

  con->locator.uri = base_uri;

  con->flags = flags;

  con->results_sequence = raptor_new_sequence(rasqal_row_free_handler, rasqal_row_print_handler);

  con->vars_table = rasqal_new_variables_table_from_variables_table(vars_table);

  con->sep = '\t';
  con->data_is_turtle = 1;

  return rasqal_new_rowsource_from_handler(world, NULL,
                                           con,
                                           &rasqal_rowsource_tsv_handler,
                                           con->vars_table,
                                           0);
}



/*
 * Calculate score for buffer based on score of number of 'sep' chars
 * in first line; minimum @min_count gives a based score, boosted if
 * more than @boost_count
 */
static int
rasqal_query_results_sv_score_first_line(const unsigned char* p, size_t len,
                                         const char sep,
                                         unsigned int min_count,
                                         unsigned int boost_count)
{
  unsigned int count = 0;
  int score = 0;

  if(!p || !len)
    return 0;

  for(; (len && *p && *p !='\r' && *p != '\n'); p++, len--) {
    if(*p == sep) {
      count++;

      if(count >= min_count) {
        score = 6;

        if(count >= boost_count) {
          score += 2;
          /* if the score is this high, we can end */
          break;
        }
      }
    }
  }
  return score;
}


static int
rasqal_query_results_csv_recognise_syntax(rasqal_query_results_format_factory* factory,
                                          const unsigned char *buffer,
                                          size_t len,
                                          const unsigned char *identifier,
                                          const unsigned char *suffix,
                                          const char *mime_type)
{
  int score = 0;

  if(suffix && !strcmp(RASQAL_GOOD_CAST(const char*, suffix), "csv"))
    return 7;

  if(buffer && len) {
    /* use number of tabs in first line - comma needs higher counts since it
     * is more likely to appear in text.
     */
    score = rasqal_query_results_sv_score_first_line(buffer, len, ',', 5, 7);
  }

  return score;
}




static int
rasqal_query_results_tsv_recognise_syntax(rasqal_query_results_format_factory* factory,
                                          const unsigned char *buffer,
                                          size_t len,
                                          const unsigned char *identifier,
                                          const unsigned char *suffix,
                                          const char *mime_type)
{
  int score = 0;

  if(suffix && !strcmp(RASQAL_GOOD_CAST(const char*, suffix), "tsv"))
    return 7;

  if(buffer && len) {
    /* use number of tabs in first line - tab is more rare so guess
     * with fewer than csv's comma. */
    score = rasqal_query_results_sv_score_first_line(buffer, len, '\t', 3, 5);
  }

  return score;
}





static const char* const csv_names[] = { "csv", NULL};

static const char* const csv_uri_strings[] = {
  "http://www.w3.org/ns/formats/SPARQL_Results_CSV",
  "http://www.w3.org/TR/sparql11-results-csv-tsv/",
  "http://www.ietf.org/rfc/rfc4180.txt",
  NULL
};

static const raptor_type_q csv_types[] = {
  { "text/csv", 8, 10},
  { "text/csv; header=present", 24, 10},
  { NULL, 0, 0}
};

static int
rasqal_query_results_csv_register_factory(rasqal_query_results_format_factory *factory)
{
  int rc = 0;

  factory->desc.names = csv_names;
  factory->desc.mime_types = csv_types;

  factory->desc.label = "Comma Separated Values (CSV)";
  factory->desc.uri_strings = csv_uri_strings;

  factory->desc.flags = 0;

  factory->write         = rasqal_query_results_write_csv;
  factory->get_rowsource = rasqal_query_results_get_rowsource_csv;
  factory->recognise_syntax = rasqal_query_results_csv_recognise_syntax;

  return rc;
}




static const char* const tsv_names[] = { "tsv", NULL};

static const char* const tsv_uri_strings[] = {
  "http://www.w3.org/ns/formats/SPARQL_Results_TSV",
  "http://www.w3.org/TR/sparql11-results-csv-tsv/",
  "http://www.iana.org/assignments/media-types/text/tab-separated-values",
  NULL
};


static const raptor_type_q tsv_types[] = {
  { "text/tab-separated-values", 25, 10},
  { NULL, 0, 0}
};


static int
rasqal_query_results_tsv_register_factory(rasqal_query_results_format_factory *factory)
{
  int rc = 0;

  factory->desc.names = tsv_names;
  factory->desc.mime_types = tsv_types;

  factory->desc.label = "Tab Separated Values (TSV)";
  factory->desc.uri_strings = tsv_uri_strings;

  factory->desc.flags = 0;

  factory->write         = rasqal_query_results_write_tsv;
  factory->get_rowsource = rasqal_query_results_get_rowsource_tsv;
  factory->recognise_syntax = rasqal_query_results_tsv_recognise_syntax;

  return rc;
}


int
rasqal_init_result_format_sv(rasqal_world* world)
{
  if(!rasqal_world_register_query_results_format_factory(world,
                                                         &rasqal_query_results_csv_register_factory))
    return 1;



  if(!rasqal_world_register_query_results_format_factory(world,
                                                         &rasqal_query_results_tsv_register_factory))
    return 1;

  return 0;
}
