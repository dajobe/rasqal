/* -*- Mode: c; c-basic-offset: 2 -*-
 *
 * rasqal_expr_datetimes.c - Rasqal date and time expression functions
 *
 * Copyright (C) 2010, David Beckett http://www.dajobe.org/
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
#ifdef HAVE_STDLIB_H
#include <stdlib.h>
#endif
#include <stdarg.h>
#include <limits.h>
#ifdef HAVE_ERRNO_H
#include <errno.h>
#endif

#include "rasqal.h"
#include "rasqal_internal.h"





/* 
 * rasqal_expression_evaluate_now:
 * @e: The expression to evaluate.
 * @eval_context: Evaluation context
 *
 * INTERNAL - Evaluate RASQAL_EXPR_NOW, RASQAL_EXPR_DATETIME expressions.
 *
 * Return value: A #rasqal_literal value or NULL on failure.
 */
rasqal_literal*
rasqal_expression_evaluate_now(rasqal_expression *e,
                               rasqal_evaluation_context *eval_context,
                               int *error_p)
{
  rasqal_world* world = eval_context->world;
  struct timeval *tv;
  rasqal_xsd_datetime* dt;
  (void)e; /* unused parameter */

  tv = rasqal_world_get_now_timeval(world);
  if(!tv)
    goto failed;
  
  dt = rasqal_new_xsd_datetime_from_timeval(world, tv);
  if(!dt)
    goto failed;
  
  return rasqal_new_datetime_literal_from_datetime(world, dt);
  
  failed:
  if(error_p)
    *error_p = 1;
  
  return NULL;
}


/* 
 * rasqal_expression_evaluate_to_unixtime:
 * @e: The expression to evaluate.
 * @eval_context: Evaluation context
 *
 * INTERNAL - Evaluate RASQAL_EXPR_TO_UNIXTIME (datetime) expression.
 *
 * Return value: A #rasqal_literal integer value or NULL on failure.
 */
rasqal_literal*
rasqal_expression_evaluate_to_unixtime(rasqal_expression *e,
                                       rasqal_evaluation_context *eval_context,
                                       int *error_p)
{
  rasqal_world* world = eval_context->world;
  rasqal_literal* l;
  time_t unixtime = 0;
  
  l = rasqal_expression_evaluate2(e->arg1, eval_context, error_p);
  if((error_p && *error_p) || !l)
    goto failed;

  if(l->type != RASQAL_LITERAL_DATETIME)
    goto failed;

  if(rasqal_xsd_datetime_to_time_t(l->value.datetime, &unixtime))
    goto failed;
  rasqal_free_literal(l);

  l = rasqal_new_integer_literal_from_long_long(world, unixtime);
  if(!l && error_p)
    *error_p = 1;
  return l;

  failed:
  if(error_p)
    *error_p = 1;
  
  if(l)
    rasqal_free_literal(l);
  return NULL;

}


/*
 * rasqal_literal_as_unixtime:
 * @l: literal
 * @secs_p: pointer to store unix time
 *
 * INTERNAL - Get a literal as unix time seconds, removing any fraction
 *
 * This takes the same types as rasqal_literal_as_integer() but is limited
 * by the range of time_t rather than of int.
 *
 * Return value: non-0 if the literal is not a number or is out of range
 */
static int
rasqal_literal_as_unixtime(rasqal_literal* l, time_t* secs_p)
{
  const char* string;
  char* end = NULL;
  long long value;
  double d;

  l = rasqal_literal_value(l);
  if(!l)
    return 1;

  switch(l->type) {
    case RASQAL_LITERAL_INTEGER:
    case RASQAL_LITERAL_INTEGER_SUBTYPE:
    case RASQAL_LITERAL_BOOLEAN:
      value = l->value.integer;
      break;

    case RASQAL_LITERAL_DECIMAL:
      /* Integers wider than int are also stored as decimals. Use the
       * lexical form since a decimal converts to a long, which is 32 bits
       * on Windows. */
      string = RASQAL_GOOD_CAST(const char*, l->string);
      errno = 0;
      value = strtoll(string, &end, 10);
      if(errno == ERANGE)
        return 1;
      if(end == string) {
        /* A decimal may have no digits before the point */
        if(*string == '-' || *string == '+')
          string++;
        if(*string != '.')
          return 1;
      }
      break;

    case RASQAL_LITERAL_STRING:
    case RASQAL_LITERAL_XSD_STRING:
      string = RASQAL_GOOD_CAST(const char*, l->string);
      errno = 0;
      value = strtoll(string, &end, 10);
      if(end != string && !*end) {
        if(errno == ERANGE)
          return 1;
        break;
      }

      d = strtod(string, &end);
      if(end == string || *end)
        return 1;
      goto from_double;

    case RASQAL_LITERAL_DOUBLE:
    case RASQAL_LITERAL_FLOAT:
      d = l->value.floating;

    from_double:
      /* This is also false for NaN. LLONG_MAX is not exact as a double. */
      if(!(d >= (double)LLONG_MIN && d < -(double)LLONG_MIN))
        return 1;
      value = (long long)d;
      break;

    case RASQAL_LITERAL_UNKNOWN:
    case RASQAL_LITERAL_BLANK:
    case RASQAL_LITERAL_URI:
    case RASQAL_LITERAL_QNAME:
    case RASQAL_LITERAL_PATTERN:
    case RASQAL_LITERAL_VARIABLE:
    case RASQAL_LITERAL_DATE:
    case RASQAL_LITERAL_DATETIME:
    case RASQAL_LITERAL_UDT:
    default:
      return 1;
  }

  *secs_p = (time_t)value;
  return (long long)*secs_p != value;
}


/* 
 * rasqal_expression_evaluate_from_unixtime:
 * @e: The expression to evaluate.
 * @eval_context: Evaluation context
 *
 * INTERNAL - Evaluate RASQAL_EXPR_FROM_UNIXTIME (integer expr) expression.
 *
 * Return value: A #rasqal_literal datetime value or NULL on failure.
 */
rasqal_literal*
rasqal_expression_evaluate_from_unixtime(rasqal_expression *e,
                                         rasqal_evaluation_context *eval_context,
	int *error_p)
{
  rasqal_world* world = eval_context->world;
  rasqal_literal* l;
  time_t unixtime = 0;
  rasqal_xsd_datetime* dt;
  
  l = rasqal_expression_evaluate2(e->arg1, eval_context, error_p);
  if((error_p && *error_p) || !l)
    goto failed;

  if(rasqal_literal_as_unixtime(l, &unixtime))
    goto failed;
  rasqal_free_literal(l); l = NULL;

  dt = rasqal_new_xsd_datetime_from_unixtime(world, unixtime);
  if(!dt)
    goto failed;

  return rasqal_new_datetime_literal_from_datetime(world, dt);

  failed:
  if(error_p)
    *error_p = 1;
  
  if(l)
    rasqal_free_literal(l);
  return NULL;

}


/*
 * rasqal_literal_get_datetime:
 * @l: literal
 * @dt: datetime to fill in
 *
 * INTERNAL - Get the date, time and timezone of a dateTime or date literal
 *
 * SPARQL defines YEAR(), TZ() etc. only for xsd:dateTime.  This allows
 * xsd:date for the parts it has, like Apache Jena.
 *
 * Return value: non-0 if the literal is another type
 */
static int
rasqal_literal_get_datetime(const rasqal_literal* l, rasqal_xsd_datetime* dt)
{
  if(l->type == RASQAL_LITERAL_DATETIME) {
    *dt = *l->value.datetime;
    return 0;
  }

  if(l->type == RASQAL_LITERAL_DATE) {
    memset(dt, '\0', sizeof(*dt));
    dt->year = l->value.date->year;
    dt->month = l->value.date->month;
    dt->day = l->value.date->day;
    dt->timezone_minutes = l->value.date->timezone_minutes;
    dt->have_tz = l->value.date->have_tz;
    return 0;
  }

  return 1;
}


/*
 * rasqal_expression_evaluate_datetime_part:
 * @e: The expression to evaluate.
 * @eval_context: Evaluation context
 *
 * INTERNAL - Evaluate SPARQL 1.1 RASQAL_EXPR_YEAR, RASQAL_EXPR_MONTH,
 *  RASQAL_EXPR_DAY, RASQAL_EXPR_HOURS, RASQAL_EXPR_MINUTES,
 *  RASQAL_EXPR_SECONDS (datetime) expressions.
 *
 * Return value: A #rasqal_literal integer value or NULL on failure.
 */
rasqal_literal*
rasqal_expression_evaluate_datetime_part(rasqal_expression *e,
                                         rasqal_evaluation_context *eval_context,
	int *error_p)
{
  rasqal_world* world = eval_context->world;
  rasqal_literal* l;
  rasqal_xsd_datetime dt;
  int i;

  l = rasqal_expression_evaluate2(e->arg1, eval_context, error_p);
  if((error_p && *error_p) || !l)
    goto failed;
  
  if(rasqal_literal_get_datetime(l, &dt))
    goto failed;

  /* A date has no time */
  if(l->type == RASQAL_LITERAL_DATE &&
     e->op != RASQAL_EXPR_YEAR && e->op != RASQAL_EXPR_MONTH &&
     e->op != RASQAL_EXPR_DAY)
    goto failed;

  /* SECONDS accessor has decimal results and includes microseconds */
  if(e->op == RASQAL_EXPR_SECONDS) {
    rasqal_xsd_decimal* dec;
    rasqal_literal* result = NULL;

    dec = rasqal_xsd_datetime_get_seconds_as_decimal(world, &dt);
    rasqal_free_literal(l); l = NULL;
    if(dec)
      result = rasqal_new_decimal_literal_from_decimal(world, NULL, dec);
    
    if(!result)
      goto failed;
    
    return result;
  }
  
  /* The remaining accessors have xsd:integer results */
  if(e->op == RASQAL_EXPR_YEAR)
    i = dt.year;
  else if(e->op == RASQAL_EXPR_MONTH)
    i = dt.month;
  else if(e->op == RASQAL_EXPR_DAY)
    i = dt.day;
  else if(e->op == RASQAL_EXPR_HOURS)
    i = dt.hour;
  else if(e->op == RASQAL_EXPR_MINUTES)
    i = dt.minute;
  else if(e->op == RASQAL_EXPR_SECONDS)
    i = dt.second;
  else
    i = 0;
  
  rasqal_free_literal(l);

  return rasqal_new_integer_literal(world, RASQAL_LITERAL_INTEGER, i);

  
  failed:
  if(error_p)
    *error_p = 1;
  
  if(l)
    rasqal_free_literal(l);

  return NULL;
}


/* 
 * rasqal_expression_evaluate_datetime_timezone:
 * @e: The expression to evaluate.
 * @eval_context: Evaluation context
 *
 * INTERNAL - Evaluate SPARQL 1.1 RASQAL_EXPR_TIMEZONE (datetime) expression.
 *
 * Return value: A #rasqal_literal xsd:dayTimeDuration value or NULL on failure.
 */
rasqal_literal*
rasqal_expression_evaluate_datetime_timezone(rasqal_expression *e,
                                             rasqal_evaluation_context *eval_context,
	int *error_p)
{
  rasqal_world* world = eval_context->world;
  rasqal_literal* l;
  rasqal_xsd_datetime dt;
  const unsigned char* s = NULL;
  raptor_uri* dt_uri;
  
  l = rasqal_expression_evaluate2(e->arg1, eval_context, error_p);
  if((error_p && *error_p) || !l)
    goto failed;
  
  if(rasqal_literal_get_datetime(l, &dt))
    goto failed;

  s = RASQAL_GOOD_CAST(const unsigned char*, rasqal_xsd_datetime_get_timezone_as_counted_string(&dt, NULL));
  if(!s)
    goto failed;

  dt_uri = raptor_new_uri_from_uri_local_name(world->raptor_world_ptr,
                                              world->xsd_namespace_uri, 
                                              RASQAL_GOOD_CAST(unsigned char*, "dayTimeDuration"));
  if(!dt_uri)
    goto failed;
  
  rasqal_free_literal(l);

  /* after this s and dt_uri are owned by the result literal */
  return rasqal_new_string_literal(world, s, NULL, dt_uri, NULL);

  failed:
  if(error_p)
    *error_p = 1;
  
  if(s)
    RASQAL_FREE(char*, s);
  
  if(l)
    rasqal_free_literal(l);

  return NULL;
}


/* 
 * rasqal_expression_evaluate_datetime_tz:
 * @e: The expression to evaluate.
 * @eval_context: Evaluation context
 *
 * INTERNAL - Evaluate SPARQL 1.1 RASQAL_EXPR_TZ (datetime) expression.
 *
 * Return value: A #rasqal_literal string value or NULL on failure.
 */
rasqal_literal*
rasqal_expression_evaluate_datetime_tz(rasqal_expression *e,
                                       rasqal_evaluation_context *eval_context,
                                       int *error_p)
{
  rasqal_world* world = eval_context->world;
  rasqal_literal* l;
  rasqal_xsd_datetime dt;
  char* s = NULL;
  const size_t offset_len = sizeof("-00:00") - 1;

  l = rasqal_expression_evaluate2(e->arg1, eval_context, error_p);
  if((error_p && *error_p) || !l)
    goto failed;

  if(rasqal_literal_get_datetime(l, &dt))
    goto failed;
  
  s = rasqal_xsd_datetime_get_tz_as_counted_string(&dt, NULL);
  if(!s)
    goto failed;

  /* The signed zero offsets represent UTC but TZ returns their spelling. */
  if(dt.have_tz == 'Y' && !dt.timezone_minutes && l->string_len >= offset_len)
    s[0] = RASQAL_GOOD_CAST(char, l->string[l->string_len - offset_len]);
  
  rasqal_free_literal(l);

  /* after this s is owned by the result literal */
  return rasqal_new_string_literal(world, (const unsigned char*)s,
                                   NULL, NULL, NULL);

  failed:
  if(error_p)
    *error_p = 1;
  
  if(l)
    rasqal_free_literal(l);

  return NULL;
}
