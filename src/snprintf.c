/* -*- Mode: c; c-basic-offset: 2 -*-
 *
 * snprintf.c - Rasqal formatted numbers utilities
 *
 * Copyright (C) 2011, David Beckett http://www.dajobe.org/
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

/**
 * rasqal_format_integer:
 * @buffer: buffer (or NULL)
 * @bufsize: size of above (or 0)
 * @integer: integer value to format
 * @width: minimum field width, or -1 for no padding
 * @padding: padding character, or NUL for a space
 *
 * INTERNAL - Format an integer as a decimal into a buffer or
 * calculate the size needed.
 *
 * Works Like the C99 snprintf() but just for integers.
 *
 * If @buffer is NULL or the @bufsize is too small, the number of
 * bytes needed (excluding NUL) is returned and no formatting is done.
 *
 * Return value: number of bytes needed or written (excluding NUL) or 0 on failure
 */
size_t
rasqal_format_integer(char* buffer, size_t bufsize, int integer,
                      int width, char padding)
{
#ifdef HAVE_WORKING_RAPTOR_FORMAT_INTEGER
  return raptor_format_integer(buffer, bufsize, integer, 10, width, padding);
#else
  static const char digits[] = "0123456789";
  size_t len = 1;
  char *p;
  unsigned int value;
  unsigned int base = 10;

  if(integer < 0) {
    value = RASQAL_GOOD_CAST(unsigned int, -integer);
    len++;
    width++;
  } else
    value = RASQAL_GOOD_CAST(unsigned int, integer);
  while(value /= base)
    len++;

  if(width > 0) {
    size_t width_l = RASQAL_GOOD_CAST(size_t, width);
    if(width_l > len)
      len = width_l;
  }

  if(!buffer || bufsize < (len + 1)) /* +1 for NUL */
    return len;

  if(!padding)
    padding = ' ';

  if(integer < 0)
    value = RASQAL_GOOD_CAST(unsigned int, -integer);
  else
    value = RASQAL_GOOD_CAST(unsigned int, integer);

  p = &buffer[len];
  *p = '\0';
  do {
    *--p = digits[value % base];
    value /= base;
  } while(value > 0);
  while(p > buffer)
    *--p = padding;
  if(integer < 0)
    *buffer = '-';

  return len;
#endif
}

#else

int
main(void)
{
  static const struct {
    int value;
    int width;
    char padding;
    const char* expected;
  } tests[] = {
    { 0, -1, '\0', "0" },
    { 0, 0, '\0', "0" },
    { 0, 3, '\0', "  0" },
    { 0, 3, '0', "000" },
    { 42, 0, '\0', "42" },
    { -42, 0, '\0', "-42" }
  };
  size_t i;
  int failures = 0;

  for(i = 0; i < sizeof(tests) / sizeof(tests[0]); i++) {
    char buffer[16] = "";
    size_t len = strlen(tests[i].expected);
    if(rasqal_format_integer(NULL, 0, tests[i].value, tests[i].width,
                             tests[i].padding) != len ||
       rasqal_format_integer(buffer, len + 1, tests[i].value, tests[i].width,
                             tests[i].padding) != len ||
       memcmp(buffer, tests[i].expected, len + 1)) {
      fprintf(stderr, "Formatting %d with width %d gave '%s', expected '%s'\n",
              tests[i].value, tests[i].width, buffer, tests[i].expected);
      failures++;
    }
  }

  return failures;
}

#endif
