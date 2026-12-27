/*
 * rasqal_xsd_datatypes.c - Rasqal XML Schema Datatypes support
 *
 * Copyright (C) 2005-2010, David Beckett http://www.dajobe.org/
 * Copyright (C) 2005-2005, University of Bristol, UK http://www.bristol.ac.uk/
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
#include <ctype.h>
#include <locale.h>
#include <float.h>
#ifdef HAVE_STDLIB_H
#include <stdlib.h>
#endif
#include <stdarg.h>
/* for isnan() and isinf() */
#ifdef HAVE_MATH_H
#include <math.h>
#endif
#ifdef HAVE_LIMITS_H
#include <limits.h>
#endif
#ifdef HAVE_ERRNO_H
#include <errno.h>
#endif

#include "rasqal.h"
#include "rasqal_internal.h"

/* local prototypes */
int rasqal_xsd_check_double_format(const unsigned char* string, int flags);


#ifndef STANDALONE

/*
 *
 * References
 *
 * XPath Functions and Operators
 * http://www.w3.org/TR/xpath-functions/
 *
 * Datatypes hierarchy
 * http://www.w3.org/TR/xpath-functions/#datatypes
 *
 * Casting
 * http://www.w3.org/TR/xpath-functions/#casting-from-primitive-to-primitive
 *
 */


int
rasqal_xsd_boolean_value_from_string(const unsigned char* string)
{
  return !strcmp(RASQAL_GOOD_CAST(const char*, string), "true") ||
         !strcmp(RASQAL_GOOD_CAST(const char*, string), "1");
}


static int
rasqal_xsd_check_boolean_format(const unsigned char* string, int flags)
{
  /* XSD lexical forms are case-sensitive, unlike SPARQL keywords. */
  return rasqal_xsd_boolean_value_from_string(string) ||
         !strcmp(RASQAL_GOOD_CAST(const char*, string), "false") ||
         !strcmp(RASQAL_GOOD_CAST(const char*, string), "0");
}


#define ADVANCE_OR_DIE(p) if(!*(++p)) return 0;


/**
 * rasqal_xsd_check_date_format:
 * @string: lexical form string
 * flags: flags
 *
 * INTERNAL - Check an XSD date lexical form
 *
 * Return value: non-0 if the string is valid
 */
static int
rasqal_xsd_check_date_format(const unsigned char* string, int flags) 
{
  /* This should be correct according to 
   * http://www.w3.org/TR/xmlschema-2/#date
   */
  return rasqal_xsd_date_check(RASQAL_GOOD_CAST(const char*, string));
}


/**
 * rasqal_xsd_check_dateTime_format:
 * @string: lexical form string
 * flags: flags
 *
 * INTERNAL - Check an XSD dateTime lexical form
 *
 * Return value: non-0 if the string is valid
 */
static int
rasqal_xsd_check_dateTime_format(const unsigned char* string, int flags) 
{
  /* This should be correct according to 
   * http://www.w3.org/TR/xmlschema-2/#dateTime
   */
  return rasqal_xsd_datetime_check(RASQAL_GOOD_CAST(const char*, string));
}


/**
 * rasqal_xsd_check_decimal_format:
 * @string: lexical form string
 * flags: flags
 *
 * INTERNAL - Check an XSD decimal lexical form
 *
 * Return value: non-0 if the string is valid
 */
static int
rasqal_xsd_check_decimal_format(const unsigned char* string, int flags) 
{
  const char* p;
  int digits = 0;

  /* This should be correct according to
   * http://www.w3.org/TR/xmlschema-2/#decimal
   */
  p = RASQAL_GOOD_CAST(const char*, string);
  if(*p == '+' || *p == '-') {
    ADVANCE_OR_DIE(p);
  }

  while(*p && isdigit(RASQAL_GOOD_CAST(int, *p))) {
    p++;
    digits = 1;
  }
  /* Digits are required before or after any '.' */
  if(!*p)
    return digits;
  /* Fail if first non-digit is not '.' */
  if(*p != '.')
    return 0;
  p++;

  while(*p && isdigit(RASQAL_GOOD_CAST(int, *p))) {
    p++;
    digits = 1;
  }
  /* Fail if anything other than a digit seen before NUL */
  if(*p)
    return 0;

  return digits;
}


/* Legal special double values */
#define XSD_DOUBLE_SPECIALS_LEN 3
static const char * const xsd_double_specials[XSD_DOUBLE_SPECIALS_LEN] = {
  "-INF",
  "INF",
  "NaN"
};

/**
 * rasqal_xsd_check_double_format:
 * @string: lexical form string
 * flags: flags
 *
 * INTERNAL - Check an XSD double lexical form
 *
 * Return value: non-0 if the string is valid
 */
int
rasqal_xsd_check_double_format(const unsigned char* string, int flags) 
{
  const char *p = RASQAL_GOOD_CAST(const char*, string);
  const char *saved_p;
  int has_digits;
  int i;
  
  if(!*p)
    return 0;

  /* Validating http://www.w3.org/TR/xmlschema-2/#double */

  /* check for specials */
  for(i = 0; i < XSD_DOUBLE_SPECIALS_LEN; i++) {
    if(!strcmp(xsd_double_specials[i], p))
      return 1;
  }

  /* mantissa: follows http://www.w3.org/TR/xmlschema-2/#decimal */
  if(*p == '-' || *p == '+')
    p++;
  if(!*p)
    return 0;

  saved_p = p;
  while(*p >= '0' && *p <= '9')
    p++;
  has_digits = (p != saved_p);

  /* The mantissa needs a digit on at least one side of the point. */
  if(*p == '.') {
    p++;
    saved_p = p;
    while(*p >= '0' && *p <= '9')
      p++;
    has_digits |= (p != saved_p);
  }
  if(!has_digits)
    return 0;
  if(!*p)
    return 1;

  /* must be an exponent letter here (-1E... +2e... , -1.3E...,
   * +2.4e..., 2E..., -4e...) */
  if(*p != 'e' && *p != 'E')
    return 0;
  p++;

  /* exponent: follows http://www.w3.org/TR/xmlschema-2/#integer */
  if(*p == '-' || *p == '+')
    p++;

  saved_p = p;
  while(*p >= '0' && *p <= '9')
    p++;
  if(p == saved_p)
    return 0;

  if(*p)
    return 0;

  return 1;
}


/* Replace the locale's radix character in a formatted number with '.'. */
void
rasqal_xsd_normalize_decimal_point(char* string)
{
  const char* separator = localeconv()->decimal_point;
  char* point;

  if(!*separator || !strcmp(separator, "."))
    return;

  point = strstr(string, separator);
  if(point) {
    const char* rest = point + strlen(separator);
    *point = '.';
    memmove(point + 1, rest, strlen(rest) + 1);
  }
}


/* Make a localized copy of a valid XSD numeric string if needed. */
int
rasqal_xsd_localize_number(const char* string, char** localized_p)
{
  const char* point = strchr(string, '.');
  const char* separator;
  size_t prefix_len;
  size_t separator_len;
  size_t suffix_len;
  char* localized;

  *localized_p = NULL;
  if(!point)
    return 0;

  separator = localeconv()->decimal_point;
  if(!*separator || !strcmp(separator, "."))
    return 0;

  prefix_len = RASQAL_GOOD_CAST(size_t, point - string);
  separator_len = strlen(separator);
  suffix_len = strlen(point + 1);
  localized = RASQAL_MALLOC(char*, prefix_len + separator_len + suffix_len + 1);
  if(!localized)
    return 1;

  memcpy(localized, string, prefix_len);
  memcpy(localized + prefix_len, separator, separator_len);
  memcpy(localized + prefix_len + separator_len, point + 1, suffix_len + 1);
  *localized_p = localized;
  return 0;
}


/**
 * rasqal_xsd_check_float_format:
 * @string: lexical form string
 * flags: flags
 *
 * INTERNAL - Check an XSD float lexical form
 *
 * Return value: non-0 if the string is valid
 */
static int
rasqal_xsd_check_float_format(const unsigned char* string, int flags) 
{
  /* http://www.w3.org/TR/xmlschema-2/#float is the same as double */
  return rasqal_xsd_check_double_format(string, flags);
}


/**
 * rasqal_xsd_check_integer_format:
 * @string: lexical form string
 * flags: flags
 *
 * INTERNAL - Check an XSD integer lexical form
 *
 * Return value: non-0 if the string is valid
 */
static int
rasqal_xsd_check_integer_format(const unsigned char* string, int flags)
{
  /* This should be correct according to 
   * http://www.w3.org/TR/xmlschema-2/#integer
   */

  /* Forbid empty string */
  if(!*string)
    return 0;

  if(*string == '+' || *string == '-') {
    string++;
    /* Forbid "+" and "-" */
    if(!*string)
      return 0;
  }

  /* Digits */
  for(;*string; string++) {
    if(*string < '0' || *string > '9')
      return 0;
  }
  return 1;
}


/**
 * rasqal_xsd_format_integer:
 * @i: integer
 * @len_p: pointer to length of result or NULL
 *
 * INTERNAL - Format a C integer as a string in XSD decimal integer format.
 *
 * This is suitable for multiple XSD decimal integer types that are
 * xsd:integer or sub-types such as xsd:short, xsd:int, xsd:long,
 *
 * See http://www.w3.org/TR/xmlschema-2/#built-in-datatypes for the full list.
 *
 * Return value: new string or NULL on failure
 */
unsigned char*
rasqal_xsd_format_integer(int i, size_t *len_p)
{
  unsigned char* string;
  
  /* Buffer sizes need to format:
   *   4:  8 bit decimal integers (xsd:byte)  "-128" to "127"
   *   6: 16 bit decimal integers (xsd:short) "-32768" to "32767" 
   *  11: 32 bit decimal integers (xsd:int)   "-2147483648" to "2147483647"
   *  20: 64 bit decimal integers (xsd:long)  "-9223372036854775808" to "9223372036854775807"
   * (the lexical form may have leading 0s in non-canonical representations)
   */
#define INTEGER_BUFFER_SIZE 20
  string = RASQAL_MALLOC(unsigned char*, INTEGER_BUFFER_SIZE + 1);
  if(!string)
    return NULL;
  /* raptor_snprintf() takes as length the buffer size including NUL */
  raptor_snprintf(RASQAL_GOOD_CAST(char*, string), INTEGER_BUFFER_SIZE + 1, "%d", i);
  if(len_p)
    *len_p = strlen(RASQAL_GOOD_CAST(const char*, string));

  return string;
}


/**
 * rasqal_xsd_format_float:
 * @i: float
 * @len_p: pointer to length of result or NULL
 *
 * INTERNAL - Format a new an xsd:float correctly
 *
 * Return value: new string or NULL on failure
 */
unsigned char*
rasqal_xsd_format_float(float f, size_t *len_p)
{
  unsigned char* string;
  
  /* FIXME: This is big enough for C float formatted in decimal as %1g */
#define FLOAT_BUFFER_SIZE 30
  string = RASQAL_MALLOC(unsigned char*, FLOAT_BUFFER_SIZE + 1);
  if(!string)
    return NULL;
  /* raptor_snprintf() takes as length the buffer size including NUL */
  /* FIXME: %1g may not be the nearest to XSD xsd:float canonical format */
  raptor_snprintf(RASQAL_GOOD_CAST(char*, string), FLOAT_BUFFER_SIZE + 1, "%1g", (double)f);
  if(len_p)
    *len_p = strlen(RASQAL_GOOD_CAST(const char*, string));

  return string;
}


/* Keep the customary 15 significant digits when they suffice.  Add
 * digits only when parsing that spelling would produce a different value.
 * Return the number of digits after the decimal point, or -1 on error. */
int
rasqal_xsd_format_double_exponent(char* buffer, size_t size, double d)
{
  int precision;

  for(precision = DBL_DIG - 1; ; precision++) {
    int len = raptor_snprintf(buffer, size, "%.*E", precision, d);
    if(len < 0 || RASQAL_GOOD_CAST(size_t, len) >= size)
      return -1;
    if(precision == DBL_DIG + 1 ||
       fpclassify(strtod(buffer, NULL) - d) == FP_ZERO)
      break;
  }
  rasqal_xsd_normalize_decimal_point(buffer);
  return precision;
}


/**
 * rasqal_xsd_format_double:
 * @d: double
 * @len_p: pointer to length of result or NULL
 *
 * INTERNAL - Format a new an xsd:double correctly
 *
 * Return value: new string or NULL on failure
 */
unsigned char*
rasqal_xsd_format_double(double d, size_t *len_p)
{
  char tmp[DBL_DIG + MB_LEN_MAX + 12];
  const char* mantissa_end;
  const char* exponent;
  const char* p;
  int exponent_is_negative = 0;
  size_t mantissa_len;
  size_t exponent_len;
  size_t len;
  unsigned char* buf;
  unsigned char* out;

  if(isnan(d) || isinf(d)) {
    /* XSD special values have no mantissa or exponent */
    const char* special = isnan(d) ? "NaN" : ((d < 0) ? "-INF" : "INF");

    len = strlen(special);
    buf = RASQAL_MALLOC(unsigned char*, len + 1);
    if(!buf)
      return NULL;
    memcpy(buf, special, len + 1);
    if(len_p)
      *len_p = len;
    return buf;
  }

  if(rasqal_xsd_format_double_exponent(tmp, sizeof(tmp), d) < 0)
    return NULL;

  p = strchr(tmp, 'E');
  if(!p)
    return NULL;

  /* Remove the mantissa's trailing zeros but keep one digit after '.' */
  mantissa_end = p;
  while(mantissa_end > tmp && mantissa_end[-1] == '0')
    mantissa_end--;
  if(mantissa_end > tmp && mantissa_end[-1] == '.')
    mantissa_end++;
  mantissa_len = RASQAL_GOOD_CAST(size_t, mantissa_end - tmp);

  /* Remove the exponent's '+' sign and leading zeros but keep one digit */
  exponent = p + 1;
  if(*exponent == '-') {
    exponent_is_negative = 1;
    exponent++;
  } else if(*exponent == '+')
    exponent++;
  while(*exponent == '0' && exponent[1])
    exponent++;
  exponent_len = strlen(exponent);

  len = mantissa_len + 1 + RASQAL_GOOD_CAST(size_t, exponent_is_negative) +
        exponent_len;
  buf = RASQAL_MALLOC(unsigned char*, len + 1);
  if(!buf)
    return NULL;

  out = buf;
  memcpy(out, tmp, mantissa_len);
  out += mantissa_len;
  *out++ = 'E';
  if(exponent_is_negative)
    *out++ = '-';
  memcpy(out, exponent, exponent_len + 1);

  if(len_p)
    *len_p = len;

  return buf;
}


typedef rasqal_literal* (*rasqal_extension_fn)(raptor_uri* name, raptor_sequence *args, char **error_p);


typedef struct {
  const unsigned char *name;
  int min_nargs;
  int max_nargs;
  rasqal_extension_fn fn;
  raptor_uri* uri;
} rasqal_xsd_datatype_fn_info;


#define XSD_INTEGER_DERIVED_COUNT 12
#define XSD_INTEGER_DERIVED_FIRST (RASQAL_LITERAL_LAST_XSD + 1)
#define XSD_INTEGER_DERIVED_LAST (XSD_INTEGER_DERIVED_FIRST + XSD_INTEGER_DERIVED_COUNT - 1)

/* Integer subtype indices within sparql_xsd_names array */
#define XSD_SUBTYPE_NONPOSITIVEINTEGER (XSD_INTEGER_DERIVED_FIRST + 0)
#define XSD_SUBTYPE_NEGATIVEINTEGER (XSD_INTEGER_DERIVED_FIRST + 1)
#define XSD_SUBTYPE_LONG (XSD_INTEGER_DERIVED_FIRST + 2)
#define XSD_SUBTYPE_INT (XSD_INTEGER_DERIVED_FIRST + 3)
#define XSD_SUBTYPE_SHORT (XSD_INTEGER_DERIVED_FIRST + 4)
#define XSD_SUBTYPE_BYTE (XSD_INTEGER_DERIVED_FIRST + 5)
#define XSD_SUBTYPE_NONNEGATIVEINTEGER (XSD_INTEGER_DERIVED_FIRST + 6)
#define XSD_SUBTYPE_UNSIGNEDLONG (XSD_INTEGER_DERIVED_FIRST + 7)
#define XSD_SUBTYPE_POSITIVEINTEGER (XSD_INTEGER_DERIVED_FIRST + 8)
#define XSD_SUBTYPE_UNSIGNEDINT (XSD_INTEGER_DERIVED_FIRST + 9)
#define XSD_SUBTYPE_UNSIGNEDSHORT (XSD_INTEGER_DERIVED_FIRST + 10)
#define XSD_SUBTYPE_UNSIGNEDBYTE (XSD_INTEGER_DERIVED_FIRST + 11)

#define XSD_DATE_OFFSET (XSD_INTEGER_DERIVED_LAST + 1)

/* atomic XSD literals + 12 types derived from xsd:integer plus DATE plus a NULL */
#define SPARQL_XSD_NAMES_COUNT (RASQAL_LITERAL_LAST_XSD + 1 + XSD_INTEGER_DERIVED_COUNT + 1)


static const char* const sparql_xsd_names[SPARQL_XSD_NAMES_COUNT + 1] =
{
  NULL, /* RASQAL_LITERAL_UNKNOWN */
  NULL, /* ...BLANK */
  NULL, /* ...URI */ 
  NULL, /* ...LITERAL */
  "string",
  "boolean",
  "integer", /* may type-promote all the way to xsd:decimal */
  "float",
  "double",
  "decimal",
  "dateTime",
  /* all of the following always type-promote to xsd:integer */
  "nonPositiveInteger", "negativeInteger",
  "long", "int", "short", "byte",
  "nonNegativeInteger", "unsignedLong", "positiveInteger",
  "unsignedInt", "unsignedShort", "unsignedByte",
  /* RASQAL_LITERAL_DATE onwards (NOT next to dateTime) */
  "date",
  NULL
};

#define CHECKFNS_COUNT (RASQAL_LITERAL_LAST_XSD - RASQAL_LITERAL_FIRST_XSD + 2)
static int (*const sparql_xsd_checkfns[CHECKFNS_COUNT])(const unsigned char* string, int flags) =
{
  NULL, /* RASQAL_LITERAL_XSD_STRING */
  rasqal_xsd_check_boolean_format, /* RASQAL_LITERAL_BOOLEAN */
  rasqal_xsd_check_integer_format, /* RASQAL_LITERAL_INTEGER */
  rasqal_xsd_check_float_format, /* RASQAL_LITERAL_FLOAT */
  rasqal_xsd_check_double_format, /* RASQAL_LITERAL_DOUBLE */
  rasqal_xsd_check_decimal_format, /* RASQAL_LITERAL_DECIMAL */
  rasqal_xsd_check_dateTime_format, /* RASQAL_LITERAL_DATETIME */
  /* GAP */
  rasqal_xsd_check_date_format /* RASQAL_LITERAL_DATE */
};

#define CHECKFN_DATE_OFFSET (RASQAL_LITERAL_DATETIME - RASQAL_LITERAL_FIRST_XSD + 1)


int
rasqal_xsd_init(rasqal_world* world) 
{
  int i;

  world->xsd_namespace_uri = raptor_new_uri(world->raptor_world_ptr,
                                            raptor_xmlschema_datatypes_namespace_uri);
  if(!world->xsd_namespace_uri)
    return 1;

  world->xsd_datatype_uris = RASQAL_CALLOC(raptor_uri**, SPARQL_XSD_NAMES_COUNT + 1, sizeof(raptor_uri*));
  if(!world->xsd_datatype_uris)
    return 1;

  for(i = RASQAL_LITERAL_FIRST_XSD; i < SPARQL_XSD_NAMES_COUNT; i++) {
    const unsigned char* name = RASQAL_GOOD_CAST(const unsigned char*, sparql_xsd_names[i]);
    world->xsd_datatype_uris[i] =
      raptor_new_uri_from_uri_local_name(world->raptor_world_ptr,
                                         world->xsd_namespace_uri, name);
    if(!world->xsd_datatype_uris[i])
      return 1;
  }

  return 0;
}


void
rasqal_xsd_finish(rasqal_world* world) 
{
  if(world->xsd_datatype_uris) {
    int i;
    
    for(i = RASQAL_LITERAL_FIRST_XSD; i < SPARQL_XSD_NAMES_COUNT; i++) {
      if(world->xsd_datatype_uris[i])
        raptor_free_uri(world->xsd_datatype_uris[i]);
    }

    RASQAL_FREE(table, world->xsd_datatype_uris);
    world->xsd_datatype_uris = NULL;
  }

  if(world->xsd_namespace_uri) {
    raptor_free_uri(world->xsd_namespace_uri);
    world->xsd_namespace_uri = NULL;
  }
}
 

  
rasqal_literal_type
rasqal_xsd_datatype_uri_to_type(rasqal_world* world, raptor_uri* uri)
{
  int i;
  rasqal_literal_type native_type = RASQAL_LITERAL_UNKNOWN;
  
  if(!uri || !world->xsd_datatype_uris)
    return native_type;
  
  for(i = RASQAL_GOOD_CAST(int, RASQAL_LITERAL_FIRST_XSD); i <= RASQAL_GOOD_CAST(int, XSD_INTEGER_DERIVED_LAST); i++) {
    if(raptor_uri_equals(uri, world->xsd_datatype_uris[i])) {
      if(i >= XSD_INTEGER_DERIVED_FIRST)
        native_type = RASQAL_LITERAL_INTEGER_SUBTYPE;
      else
        native_type = (rasqal_literal_type)i;
      break;
    }
  }

  if(native_type == RASQAL_LITERAL_UNKNOWN) {
    /* DATE is not in the range FIRST_XSD .. INTEGER_DERIVED_LAST */
    i = RASQAL_GOOD_CAST(int, XSD_DATE_OFFSET);
    if(raptor_uri_equals(uri, world->xsd_datatype_uris[i]))
      native_type = RASQAL_LITERAL_DATE;
  }

  return native_type;
}


raptor_uri*
rasqal_xsd_datatype_type_to_uri(rasqal_world* world, rasqal_literal_type type)
{
  if(!world->xsd_datatype_uris)
    return NULL;

  if(type >= RASQAL_LITERAL_FIRST_XSD && type <= RASQAL_LITERAL_LAST_XSD)
    return world->xsd_datatype_uris[RASQAL_GOOD_CAST(int, type)];

  if(type == RASQAL_LITERAL_DATE)
    return world->xsd_datatype_uris[XSD_DATE_OFFSET];

  return NULL;
}


/**
 * rasqal_xsd_datatype_check:
 * @native_type: rasqal XSD type
 * @string: string
 * @flags: check flags
 *
 * INTERNAL - check a string as a valid lexical form of an XSD datatype
 *
 * Return value: non-0 if the string is valid
 */
int
rasqal_xsd_datatype_check(rasqal_literal_type native_type, 
                          const unsigned char* string, int flags)
{
  /* calculate check function index in sparql_xsd_checkfns table */
  int checkidx = -1;

  if(native_type >= RASQAL_GOOD_CAST(int, RASQAL_LITERAL_FIRST_XSD) &&
     native_type <= RASQAL_GOOD_CAST(int, RASQAL_LITERAL_LAST_XSD))
    checkidx = RASQAL_GOOD_CAST(int, native_type - RASQAL_LITERAL_FIRST_XSD);
  else if(native_type == RASQAL_LITERAL_DATE)
    checkidx = CHECKFN_DATE_OFFSET;

  /* test for index out of bounds and check function not defined */
  if(checkidx < 0 || !sparql_xsd_checkfns[checkidx])
    return 1;

  return sparql_xsd_checkfns[checkidx](string, flags);
}


const char*
rasqal_xsd_datatype_label(rasqal_literal_type native_type)
{
  if(native_type == RASQAL_LITERAL_DATE)
    return sparql_xsd_names[XSD_DATE_OFFSET];

  return sparql_xsd_names[native_type];
}


int
rasqal_xsd_is_datatype_uri(rasqal_world* world, raptor_uri* uri)
{
  return (rasqal_xsd_datatype_uri_to_type(world, uri) != RASQAL_LITERAL_UNKNOWN);
}


int
rasqal_xsd_datatype_is_numeric(rasqal_literal_type type)
{
  return ((type >= RASQAL_LITERAL_BOOLEAN && type <= RASQAL_LITERAL_DECIMAL) ||
          (type == RASQAL_LITERAL_INTEGER_SUBTYPE));
}


static const rasqal_literal_type parent_xsd_type[RASQAL_LITERAL_LAST + 1] =
{
  /*   RASQAL_LITERAL_UNKNOWN  */  RASQAL_LITERAL_UNKNOWN,
  /* RDF Blank / RDF Term: Blank */
  /*   RASQAL_LITERAL_BLANK    */  RASQAL_LITERAL_UNKNOWN,
  /* RDF URI / RDF Term: URI */
  /*   RASQAL_LITERAL_URI      */  RASQAL_LITERAL_UNKNOWN,
  /* RDF Plain Literal / RDF Term: Literal */
  /*   RASQAL_LITERAL_STRING   */  RASQAL_LITERAL_UNKNOWN,
  /* XSD types / RDF Term Literal */
  /*   RASQAL_LITERAL_XSD_STRING */  RASQAL_LITERAL_UNKNOWN,
  /*   RASQAL_LITERAL_BOOLEAN  */  RASQAL_LITERAL_INTEGER,
  /*   RASQAL_LITERAL_INTEGER  */  RASQAL_LITERAL_FLOAT,
  /*   RASQAL_LITERAL_FLOAT    */  RASQAL_LITERAL_DOUBLE,
  /*   RASQAL_LITERAL_DOUBLE   */  RASQAL_LITERAL_DECIMAL,
  /*   RASQAL_LITERAL_DECIMAL  */  RASQAL_LITERAL_UNKNOWN,
  /*   RASQAL_LITERAL_DATETIME */  RASQAL_LITERAL_UNKNOWN,
  /* not datatypes */
  /*   RASQAL_LITERAL_UDT      */  RASQAL_LITERAL_UNKNOWN,
  /*   RASQAL_LITERAL_PATTERN  */  RASQAL_LITERAL_UNKNOWN,
  /*   RASQAL_LITERAL_QNAME    */  RASQAL_LITERAL_UNKNOWN,
  /*   RASQAL_LITERAL_VARIABLE */  RASQAL_LITERAL_UNKNOWN,
  /*   RASQAL_LITERAL_INTEGER_SUBTYPE */  RASQAL_LITERAL_UNKNOWN,
  /*   RASQAL_LITERAL_DATE     */  RASQAL_LITERAL_UNKNOWN
};

rasqal_literal_type
rasqal_xsd_datatype_parent_type(rasqal_literal_type type)
{
  if(type == RASQAL_LITERAL_INTEGER_SUBTYPE)
    return RASQAL_LITERAL_INTEGER;
  
  if((type >= RASQAL_LITERAL_FIRST_XSD && type <= RASQAL_LITERAL_LAST_XSD) ||
     type == RASQAL_LITERAL_DATE)
    return parent_xsd_type[type];

  return RASQAL_LITERAL_UNKNOWN;
}


/*
 * rasqal_xsd_get_integer_subtype_index:
 * @world: rasqal world object
 * @uri: datatype URI
 *
 * INTERNAL - Get the integer subtype index for a datatype URI
 *
 * Returns the index in the sparql_xsd_names array for integer subtypes,
 * or -1 if not an integer subtype.
 *
 * Return value: subtype index or -1
 */
static int
rasqal_xsd_get_integer_subtype_index(rasqal_world* world, raptor_uri* uri)
{
  int i;
  
  if(!uri || !world->xsd_datatype_uris)
    return -1;
  
  for(i = RASQAL_GOOD_CAST(int, XSD_INTEGER_DERIVED_FIRST);
      i <= RASQAL_GOOD_CAST(int, XSD_INTEGER_DERIVED_LAST);
      i++) {
    if(raptor_uri_equals(uri, world->xsd_datatype_uris[i]))
      return i;
  }
  
  return -1;
}


/* Inclusive ranges of the integer subtypes, NULL where there is no limit,
 * in the order of the names in the sparql_xsd_names array */
static const struct {
  const char* min;
  const char* max;
} xsd_integer_subtype_ranges[XSD_INTEGER_DERIVED_COUNT] = {
  { NULL, "0" }, /* nonPositiveInteger */
  { NULL, "-1" }, /* negativeInteger */
  { "-9223372036854775808", "9223372036854775807" }, /* long */
  { "-2147483648", "2147483647" }, /* int */
  { "-32768", "32767" }, /* short */
  { "-128", "127" }, /* byte */
  { "0", NULL }, /* nonNegativeInteger */
  { "0", "18446744073709551615" }, /* unsignedLong */
  { "1", NULL }, /* positiveInteger */
  { "0", "4294967295" }, /* unsignedInt */
  { "0", "65535" }, /* unsignedShort */
  { "0", "255" } /* unsignedByte */
};


/*
 * rasqal_xsd_integer_string_compare:
 * @a: first integer
 * @b: second integer
 *
 * INTERNAL - Compare the values of two valid XSD integer lexical forms
 *
 * This is not limited to the range of any C type.
 *
 * Return value: <0, 0 or >0
 */
static int
rasqal_xsd_integer_string_compare(const char* a, const char* b)
{
  int a_is_negative = (*a == '-');
  int b_is_negative = (*b == '-');
  size_t a_len;
  size_t b_len;
  int rc;

  if(*a == '-' || *a == '+')
    a++;
  while(*a == '0')
    a++;
  if(*b == '-' || *b == '+')
    b++;
  while(*b == '0')
    b++;

  /* No digits are left for zero, which has no sign */
  if(!*a)
    a_is_negative = 0;
  if(!*b)
    b_is_negative = 0;

  if(a_is_negative != b_is_negative)
    return a_is_negative ? -1 : 1;

  a_len = strlen(a);
  b_len = strlen(b);
  if(a_len != b_len)
    rc = (a_len < b_len) ? -1 : 1;
  else
    rc = strcmp(a, b);

  return a_is_negative ? -rc : rc;
}


/*
 * rasqal_xsd_integer_subtype_check:
 * @world: rasqal world object
 * @uri: datatype URI of a type derived from xsd:integer
 * @string: string
 *
 * INTERNAL - Check a string is a lexical form in the range of an integer subtype
 *
 * Return value: non-0 if the string is valid
 */
int
rasqal_xsd_integer_subtype_check(rasqal_world* world, raptor_uri* uri,
                                 const unsigned char* string)
{
  const char* value = RASQAL_GOOD_CAST(const char*, string);
  const char* min;
  const char* max;
  int idx;

  idx = rasqal_xsd_get_integer_subtype_index(world, uri);
  if(idx < 0 || !rasqal_xsd_check_integer_format(string, 0))
    return 0;

  idx -= RASQAL_GOOD_CAST(int, XSD_INTEGER_DERIVED_FIRST);
  min = xsd_integer_subtype_ranges[idx].min;
  max = xsd_integer_subtype_ranges[idx].max;

  return (!min || rasqal_xsd_integer_string_compare(value, min) >= 0) &&
         (!max || rasqal_xsd_integer_string_compare(value, max) <= 0);
}


/*
 * rasqal_xsd_decimal_subtype_promote_index:
 * @world: rasqal world object
 * @l1: first literal (must be INTEGER_SUBTYPE)
 * @l2: second literal (must be INTEGER_SUBTYPE)
 * @target_idx_p: pointer to store target subtype index
 *
 * INTERNAL - Determine promotion subtype index for two integer subtypes
 *
 * Per XML Schema type promotion rules for decimal subtypes:
 * - unsignedByte < unsignedShort < unsignedInt < unsignedLong < 
 *   nonNegativeInteger < integer < decimal
 * - byte < short < int < long < integer < decimal
 * - When mixing signed and unsigned, promote to wider signed type
 *
 * The promotion type is the least common ancestor that can represent
 * both values. For example:
 * - unsignedByte + unsignedShort → unsignedShort
 * - byte + short → short
 * - unsignedByte + byte → short or wider
 *
 * Return value: non-0 on success, 0 on failure
 */
static int
rasqal_xsd_decimal_subtype_promote_index(rasqal_world* world,
                                         rasqal_literal* l1,
                                         rasqal_literal* l2,
                                         int* target_idx_p)
{
  int idx1, idx2;
  int target_idx;
  
  if(!l1 || !l2 || !l1->datatype || !l2->datatype || !target_idx_p)
    return 0;
  
  idx1 = rasqal_xsd_get_integer_subtype_index(world, l1->datatype);
  idx2 = rasqal_xsd_get_integer_subtype_index(world, l2->datatype);
  
  if(idx1 < 0 || idx2 < 0)
    return 0;
  
  /* If same subtype, return that subtype */
  if(idx1 == idx2) {
    *target_idx_p = idx1;
    return 1;
  }
  
  /* 
   * Type hierarchy in sparql_xsd_names array:
   * Signed types (XSD_SUBTYPE_NONPOSITIVEINTEGER to XSD_SUBTYPE_BYTE):
   *   nonPositiveInteger, negativeInteger, long, int, short, byte
   * Unsigned types (XSD_SUBTYPE_NONNEGATIVEINTEGER to XSD_SUBTYPE_UNSIGNEDBYTE):
   *   nonNegativeInteger, unsignedLong, positiveInteger,
   *   unsignedInt, unsignedShort, unsignedByte
   *
   * Note: Higher index = narrower type (more specific)
   * Lower index = wider type (more general)
   *
   * For unsigned types: unsignedByte is narrowest, nonNegativeInteger is widest
   * For signed types: byte is narrowest, nonPositiveInteger is widest
   */
  
  /* Both unsigned types */
  if(idx1 >= XSD_SUBTYPE_NONNEGATIVEINTEGER && idx2 >= XSD_SUBTYPE_NONNEGATIVEINTEGER) {
    /* Return wider type (lower index) */
    target_idx = (idx1 < idx2) ? idx1 : idx2;
    *target_idx_p = target_idx;
    return 1;
  }
  
  /* Both signed types */
  if(idx1 < XSD_SUBTYPE_NONNEGATIVEINTEGER && idx2 < XSD_SUBTYPE_NONNEGATIVEINTEGER) {
    /* Return wider type (lower index) */
    target_idx = (idx1 < idx2) ? idx1 : idx2;
    *target_idx_p = target_idx;
    return 1;
  }
  
  /* Mixed signed and unsigned: promote to wider signed type */
  /* Find the wider signed type that can represent both */
  if(idx1 < XSD_SUBTYPE_NONNEGATIVEINTEGER) {
    /* l1 is signed, l2 is unsigned */
    /* Use l1's signed type, but may need to promote to wider */
    target_idx = idx1;
  } else {
    /* l1 is unsigned, l2 is signed */
    /* Use l2's signed type */
    target_idx = idx2;
  }
  
  /* Ensure we use at least 'short' which can represent both */
  if(target_idx > XSD_SUBTYPE_SHORT)
    target_idx = XSD_SUBTYPE_SHORT;
  
  *target_idx_p = target_idx;
  return 1;
}


/*
 * rasqal_xsd_decimal_subtype_promote_uri:
 * @world: rasqal world object
 * @l1: first literal (must be INTEGER_SUBTYPE)
 * @l2: second literal (must be INTEGER_SUBTYPE)
 *
 * INTERNAL - Get target datatype URI for integer subtype promotion
 *
 * Returns the datatype URI for the promoted subtype.
 *
 * Return value: target datatype URI or NULL
 */
raptor_uri*
rasqal_xsd_decimal_subtype_promote_uri(rasqal_world* world,
                                       rasqal_literal* l1,
                                       rasqal_literal* l2)
{
  int target_idx;
  
  if(!rasqal_xsd_decimal_subtype_promote_index(world, l1, l2, &target_idx))
    return NULL;
  
  if(!world->xsd_datatype_uris || target_idx < 0)
    return NULL;
  
  return world->xsd_datatype_uris[target_idx];
}

#endif /* not STANDALONE */


#ifdef STANDALONE
#include <stdio.h>

int main(int argc, char *argv[]);

static const char* const double_valid_tests[] = {
  "-INF", "INF", 
  "NaN",
  "-0", "+0", "0",
  "-12", "+12", "12",
  "-12.34", "+12.34", "12.34",
  "-0.", "+0.", "0.", "-12.", "+12.", "12.",
  ".5", "+.5", "-.5", ".5e2", "-.5E-2", "12.E-2",
  "-1E4", "+1E4", "1267.43233E12", "-1267.43233E12", "12.78E-2",
  "-1e4", "+1e4", "1267.43233e12", "-1267.43233e12", "12.78e-2",
  "-1e0", "1e0",  "1267.43233e0",  "-1267.43233e0",  "12.78e-0",
  NULL
};

static const char* const double_invalid_tests[] = {
  "-inf", "inf", "+inf", "+INF",
  "NAN", "nan",
  "", "+", "-", ".", "+.", "-.", ".e2", ".5e", ".5e+", "1.2.3",
  "-E4", "E4", "+E4",
  "-e4", "e4", "+e4",
  "-1E", "+1E", "1E",
  "-1e", "+1e", "1e",
  "-1.E", "+1.E", "1.E",
  NULL
};

static const char* const decimal_valid_tests[] = {
  "0", "+0", "-0", "12", "-12.34", "+12.34", "12.", ".5", "-.5", NULL
};

static const char* const decimal_invalid_tests[] = {
  "", "+", "-", ".", "+.", "-.", "1.2.3", "1e4", " 1", "1 ", "x", NULL
};

int
main(int argc, char *argv[])
{
  rasqal_world* world;
  const char *program = rasqal_basename(argv[0]);
  int failures = 0;
  int test = 0;

  world = rasqal_new_world();
  if(!world || rasqal_world_open(world)) {
    fprintf(stderr, "%s: rasqal_world init failed\n", program);
    failures++;
    goto tidy;
  }

  for(test = 0; double_valid_tests[test]; test++) {
    const unsigned char *str;
    str = RASQAL_GOOD_CAST(const unsigned char*, double_valid_tests[test]);
    
#ifdef RASQAL_DEBUG
  if(rasqal_get_debug_level() >= 2) {
    fprintf(stderr, "%s: Valid Test %3d value: %s\n", program, test, str);
  }
#endif
    if(!rasqal_xsd_check_double_format(str, 0 /* flags */)) {
      fprintf(stderr, "%s: Valid Test %3d value: %s FAILED\n", 
              program, test, str);
      failures++;
    }
  }

  for(test = 0; double_invalid_tests[test]; test++) {
    const unsigned char *str;
    str = RASQAL_GOOD_CAST(const unsigned char*, double_invalid_tests[test]);
    
#ifdef RASQAL_DEBUG
  if(rasqal_get_debug_level() >= 2) {
    fprintf(stderr, "%s: Invalid Test %3d value: %s\n", program, test, str);
  }
#endif
    if(rasqal_xsd_check_double_format(str, 0 /* flags */)) {
      fprintf(stderr,
              "%s: Invalid Test %3d value: %s PASSED (expected failure)\n",
              program, test, str);
      failures++;
    }
  }

  for(test = 0; decimal_valid_tests[test]; test++) {
    const unsigned char* str;
    str = RASQAL_GOOD_CAST(const unsigned char*, decimal_valid_tests[test]);

    if(!rasqal_xsd_datatype_check(RASQAL_LITERAL_DECIMAL, str, 0)) {
      fprintf(stderr, "%s: Valid decimal '%s' FAILED\n",
              program, decimal_valid_tests[test]);
      failures++;
    }
  }

  for(test = 0; decimal_invalid_tests[test]; test++) {
    const unsigned char* str;
    str = RASQAL_GOOD_CAST(const unsigned char*, decimal_invalid_tests[test]);

    if(rasqal_xsd_datatype_check(RASQAL_LITERAL_DECIMAL, str, 0)) {
      fprintf(stderr, "%s: Invalid decimal '%s' PASSED (expected failure)\n",
              program, decimal_invalid_tests[test]);
      failures++;
    }
  }

  tidy:

  rasqal_free_world(world);

  return failures;
}
#endif /* STANDALONE */
