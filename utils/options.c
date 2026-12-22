/* -*- Mode: c; c-basic-offset: 2 -*-
 *
 * options.c - Rasqal command line option parsing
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

#include <stdio.h>
#include <rasqal.h>
#include "rasqalcmdline.h"


/* Return the decimal warning level, or -1 for an invalid argument. */
int
rasqal_cmdline_parse_warning_level(const char* arg)
{
  int level = 0;

  if(!arg || !*arg)
    return -1;

  for(; *arg; arg++) {
    if(*arg < '0' || *arg > '9')
      return -1;
    level = 10 * level + (*arg - '0');
    if(level > 100)
      return -1;
  }

  return level;
}
