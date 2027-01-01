/* -*- Mode: c; c-basic-offset: 2 -*-
 *
 * rasqal_regex.c - Rasqal regex support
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
#include <ctype.h>
#ifdef HAVE_STDLIB_H
#include <stdlib.h>
#endif
#include <stdarg.h>

#ifdef RASQAL_REGEX_PCRE2
#define PCRE2_CODE_UNIT_WIDTH 8
#include <pcre2.h>
#endif

#ifdef RASQAL_REGEX_PCRE
#include <pcre.h>
#endif

#ifdef RASQAL_REGEX_POSIX
#include <sys/types.h>
#include <regex.h>
#endif

#include "rasqal.h"
#include "rasqal_internal.h"


/**
 * SECTION:section-utilities
 * @section_id: rasqal-section-utilities
 * @title: Utilities
 * @short_description: Utility functions.
 *
 * Miscellaneous utility functions.
 */





#ifndef STANDALONE


/*
 * rasqal_regex_match:
 * @world: world
 * @locator: locator
 * @pattern: regex pattern
 * @regex_flags: regex flags string
 * @subject: input string
 * @subject_len: input string length
 *
 * INTERNAL - Test if a string matches a regex pattern.
 *
 * Intended to be used for executing #RASQAL_EXPR_STR_MATCH and
 * #RASQAL_EXPR_STR_NMATCH operations (unused)
 *
 * Return value: <0 on error, 0 for no match, >0 for match
 *
 */
int
rasqal_regex_match(rasqal_world* world, raptor_locator* locator,
                   const char* pattern,
                   const char* regex_flags,
                   const char* subject, size_t subject_len)
{
  int flag_i = 0; /* regex_flags contains i */
  const char *p;
#ifdef RASQAL_REGEX_PCRE2
  pcre2_code* re_code;
  /* \C matches one byte so can split a UTF-8 character */
  uint32_t compile_options = PCRE2_UTF | PCRE2_NEVER_BACKSLASH_C;
  int errornumber = 0;
  PCRE2_SIZE erroroffset = 0;
#endif
#ifdef RASQAL_REGEX_PCRE
  pcre* re;
  int compile_options = PCRE_UTF8;
  int exec_options = 0;
  const char *re_error = NULL;
  int erroffset = 0;
#endif
#ifdef RASQAL_REGEX_POSIX
  regex_t reg;
  int compile_options = REG_EXTENDED;
  int exec_options = 0;
#endif
  int rc = 0;

  for(p = regex_flags; p && *p; p++)
    if(*p == 'i')
      flag_i++;
      
#ifdef RASQAL_REGEX_PCRE2
  if(flag_i)
    compile_options |= PCRE2_CASELESS;

  re_code = pcre2_compile(RASQAL_GOOD_CAST(PCRE2_SPTR, pattern),
                          PCRE2_ZERO_TERMINATED,
                          compile_options,
                          &errornumber,
                          &erroroffset,
                          /* ccontext */ NULL);
  if(!re_code) {
    PCRE2_UCHAR buffer[256];
    pcre2_get_error_message(errornumber, buffer, sizeof(buffer));
    rasqal_log_error_simple(world, RAPTOR_LOG_LEVEL_ERROR, locator,
                            "Regex compile of '%s' failed at offset %d: %s",
                            pattern, (int)erroroffset, buffer);
    rc = -1;
  } else {
    pcre2_match_data *md = pcre2_match_data_create(4, NULL);

    if(!md)
      rc = PCRE2_ERROR_NOMEMORY;
    else
      rc = pcre2_match(re_code,
                       RASQAL_GOOD_CAST(PCRE2_SPTR, subject),
                       RASQAL_GOOD_CAST(PCRE2_SIZE, subject_len),
                       /* startoffset */ 0,
                       /* options */ 0,
                       md,
                       /* mcontext */ NULL  /* no match detail wanted */
                       );
    if(rc >= 0)
      rc = 1;
    else if(rc != PCRE2_ERROR_NOMATCH) {
      rasqal_log_error_simple(world, RAPTOR_LOG_LEVEL_ERROR, locator,
                              "Regex match failed - returned code %d", rc);
      rc= -1;
    } else
      rc = 0;
    pcre2_match_data_free(md);
  }
  pcre2_code_free(re_code);

#endif

#ifdef RASQAL_REGEX_PCRE
  if(flag_i)
    compile_options |= PCRE_CASELESS;
    
  re = pcre_compile(RASQAL_GOOD_CAST(const char*, pattern), compile_options,
                    &re_error, &erroffset, NULL);
  if(!re) {
    rasqal_log_error_simple(world, RAPTOR_LOG_LEVEL_ERROR, locator,
                            "Regex compile of '%s' failed - %s", pattern, re_error);
    rc = -1;
  } else {
    rc = pcre_exec(re, 
                   NULL, /* no study */
                   subject,
                   RASQAL_BAD_CAST(int, subject_len), /* PCRE API is an int */
                   0 /* startoffset */,
                   exec_options /* options */,
                   NULL, 0 /* ovector, ovecsize - no matches wanted */
                   );
    if(rc >= 0)
      rc = 1;
    else if(rc != PCRE_ERROR_NOMATCH) {
      rasqal_log_error_simple(world, RAPTOR_LOG_LEVEL_ERROR, locator,
                              "Regex match failed - returned code %d", rc);
      rc= -1;
    } else
      rc = 0;
  }
  pcre_free(re);
  
#endif
    
#ifdef RASQAL_REGEX_POSIX
  if(flag_i)
    compile_options |= REG_ICASE;
    
  rc = regcomp(&reg, RASQAL_GOOD_CAST(const char*, pattern), compile_options);
  if(rc) {
    rasqal_log_error_simple(world, RAPTOR_LOG_LEVEL_ERROR,
                            locator,
                            "Regex compile of '%s' failed", pattern);
    rc = -1;
  } else {
    rc = regexec(&reg, RASQAL_GOOD_CAST(const char*, subject),
                 0, NULL, /* nmatch, regmatch_t pmatch[] - no matches wanted */
                 exec_options /* eflags */
                 );
    if(!rc)
      rc = 1;
    else if (rc != REG_NOMATCH) {
      rasqal_log_error_simple(world, RAPTOR_LOG_LEVEL_ERROR, locator,
                              "Regex match failed - returned code %d", rc);
      rc = -1;
    } else
      rc = 0;
  }
  regfree(&reg);
#endif

#ifdef RASQAL_REGEX_NONE
  rasqal_log_warning_simple(world, RASQAL_WARNING_LEVEL_MISSING_SUPPORT, locator,
                            "Regex support missing, cannot compare '%s' to '%s'",
                            match_string, pattern);
  rc = -1;
#endif

  return rc;
}


#if defined(RASQAL_REGEX_PCRE2) || defined(RASQAL_REGEX_PCRE) || defined(RASQAL_REGEX_POSIX)
/*
 * rasqal_regex_get_ref_number:
 * @str: pointer to pointer to buffer at '$' symbol
 * @end: end of the buffer, or NULL if it ends at a NUL
 *
 * INTERNAL - Decode a $N or $NN reference at *str and move *str past it
 *
 * Return value: reference number or <0 if none found
 */
static int
rasqal_regex_get_ref_number(const char **str, const char *end)
{
  const char *p = *str;
  int ref_number = 0;
  
  if(p + 1 == end || !p[1])
    return -1;
  
  /* skip $ */
  p++;

  if(*p >= '0' && *p <= '9') {
    ref_number = (*p - '0');
    p++;
  } else
    return -1;
  
  if(p != end && *p && *p >= '0' && *p <= '9') {
    ref_number = ref_number * 10 + (*p - '0');
    p++;
  }
  
  *str = p;
  return ref_number;	
}
#endif


#if defined(RASQAL_REGEX_PCRE2) || defined(RASQAL_REGEX_PCRE)
#ifdef RASQAL_REGEX_PCRE2
typedef pcre2_code rasqal_regex_code;
typedef uint32_t rasqal_regex_options;
typedef PCRE2_SIZE rasqal_regex_offset;
#define RASQAL_REGEX_ERROR_NOMATCH PCRE2_ERROR_NOMATCH
#define RASQAL_REGEX_MATCHED_EMPTY_OPTIONS (PCRE2_NOTEMPTY_ATSTART | PCRE2_ANCHORED)
#else
typedef pcre rasqal_regex_code;
typedef int rasqal_regex_options;
typedef int rasqal_regex_offset;
#define RASQAL_REGEX_ERROR_NOMATCH PCRE_ERROR_NOMATCH
#ifdef PCRE_NOTEMPTY_ATSTART
#define RASQAL_REGEX_MATCHED_EMPTY_OPTIONS (PCRE_NOTEMPTY_ATSTART | PCRE_ANCHORED)
#else
/* PCRE before 8.00 */
#define RASQAL_REGEX_MATCHED_EMPTY_OPTIONS (PCRE_NOTEMPTY | PCRE_ANCHORED)
#endif
#endif

/* Used for both PCRE2 and PCRE so that they give the same results */
static char*
rasqal_regex_replace_pcre(rasqal_world* world, raptor_locator* locator,
                          rasqal_regex_code* re, rasqal_regex_options options,
                          const char *subject, size_t subject_len,
                          const char *replace, size_t replace_len,
                          size_t *result_len_p)
{
#ifdef RASQAL_REGEX_PCRE2
  pcre2_match_data *md;
#else
  int capture_count;
  int ovecsize;
#endif
  rasqal_regex_offset *ovector = NULL;
  size_t startoffset;
  size_t copyoffset;
  rasqal_regex_options matched_empty_options;
  char *result = NULL;
  size_t result_size; /* allocated size of result (excluding NUL) */
  size_t result_len; /* used size of result */
  const char *replace_end = replace + replace_len;

  /* PCRE reports this as an error but PCRE2 can take it as empty */
  if(!subject)
    return NULL;

#ifdef RASQAL_REGEX_PCRE2
  md = pcre2_match_data_create_from_pattern(re, NULL);
  if(!md)
    goto failed;
  ovector = pcre2_get_ovector_pointer(md);
#else
  if(pcre_fullinfo(re, NULL, PCRE_INFO_CAPTURECOUNT, &capture_count) < 0)
    goto failed;

  ovecsize = (capture_count + 1) * 3; /* +1 for whole pattern match pair */
  ovector = RASQAL_CALLOC(int *, RASQAL_GOOD_CAST(size_t, ovecsize), sizeof(int));
  if(!ovector)
    goto failed;
#endif

  result_size = subject_len << 1;
  result = RASQAL_MALLOC(char*, result_size + 1);
  if(!result)
    goto failed;
  result_len = 0;

  /* Match and replace loop; adjusting startoffset each time */
  startoffset = 0;
  copyoffset = 0;
  matched_empty_options = 0;
  while(1) {
    int stringcount;
    const char *subject_piece = subject + copyoffset;

#ifdef RASQAL_REGEX_PCRE2
    stringcount = pcre2_match(re,
                              RASQAL_GOOD_CAST(PCRE2_SPTR, subject),
                              subject_len,
                              startoffset,
                              options | matched_empty_options,
                              md,
                              /* mcontext */ NULL);

    /* The first call checked that all of the subject is valid UTF-8 */
    options |= PCRE2_NO_UTF_CHECK;
#else
    stringcount = pcre_exec(re,
                            NULL, /* no study */
                            subject,
                            RASQAL_BAD_CAST(int, subject_len), /* PCRE API is an int */
                            RASQAL_BAD_CAST(int, startoffset),
                            options | matched_empty_options,
                            ovector, ovecsize);

    /* "The value returned by pcre_exec() is one more than the
     * highest numbered pair that has been set. ...  If there are no
     * capturing subpatterns, the return value from a successful
     * match is 1, indicating that just the first pair of offsets has
     * been set." - pcreapi
     */

    if(!stringcount)
      /* ovector was too small - how can this happen?.  Use all
       * the variables available.  Should return an warning? FIXME
       */
      stringcount = ovecsize / 3;
#endif

    if(stringcount > 0) {
      /* matches have been found */
      const char *subject_match;
      size_t piece_len;
      size_t new_result_len;
      const char *replace_p;
      char last_char;
      char *result_p;

      /* Using \K in an assertion can start a match after its end or
       * inside text that was already copied
       */
      if(ovector[0] > ovector[1] ||
         RASQAL_GOOD_CAST(size_t, ovector[0]) < copyoffset) {
        rasqal_log_error_simple(world, RAPTOR_LOG_LEVEL_ERROR, locator,
                                "Regex replace failed - invalid match offsets");
        goto failed;
      }

      subject_match = subject + ovector[0];

      /* compute new length of replacement with expanded variables */
      new_result_len = result_len;

      /* compute size of piece before the match */
      piece_len = RASQAL_GOOD_CAST(size_t, subject_match - subject_piece);
      new_result_len += piece_len;

      /* compute size of matched piece */
      replace_p = replace;
      last_char = '\0';
      while(replace_p < replace_end) {
        if(*replace_p == '\\' || *replace_p == '$') {
          int ref_number;

          if(last_char == '\\') {
            /* Allow \\ and \$ */
            replace_p++;
            last_char = '\0';
            continue;
          }

          ref_number = rasqal_regex_get_ref_number(&replace_p, replace_end);
          if(ref_number >= 0) {
            if(ref_number < stringcount)
              new_result_len = new_result_len + RASQAL_GOOD_CAST(size_t, ovector[(ref_number << 1) + 1] - ovector[ref_number << 1]);
            continue;
          }
        }

        new_result_len++;

        last_char = *replace_p;
        replace_p++;
      }

      /* need to expand result buffer? */
      if(new_result_len > result_size) {
        char* new_result;

        result_size += new_result_len << 1;
        new_result = RASQAL_MALLOC(char*, result_size + 1);
        if(!new_result)
          goto failed;

        memcpy(new_result, result, result_len);
        RASQAL_FREE(char*, result);
        result = new_result;
      }

      /* copy the piece of the input before the match */
      piece_len = RASQAL_GOOD_CAST(size_t, subject_match - subject_piece);
      memcpy(&result[result_len], subject_piece, piece_len);
      result_len += piece_len;

      /* copy replacement into result inserting matched references */
      result_p = result + result_len;
      replace_p = replace;
      last_char = '\0';
      while(replace_p < replace_end) {
        if(*replace_p == '\\' || *replace_p == '$') {
          int ref_number;

          if(last_char == '\\') {
            /* Allow \\ and \$ */
            *(result_p - 1) = *replace_p++;
            last_char = '\0';
            continue;
          }

          ref_number = rasqal_regex_get_ref_number(&replace_p, replace_end);
          if(ref_number >= 0) {
            if(ref_number < stringcount) {
              size_t match_len;
              rasqal_regex_offset match_start_offset = ovector[ref_number << 1];
              
              match_len = RASQAL_BAD_CAST(size_t, ovector[(ref_number << 1) + 1] - match_start_offset);
              /* The offsets of an unset group are not in the subject */
              if(match_len)
                memcpy(result_p, subject + match_start_offset, match_len);
              result_p += match_len;
              result_len += match_len;
            }
            continue;
          }
        }

        *result_p++ = *replace_p;
        result_len++;
        
        last_char = *replace_p;
        replace_p++;
      }
      *result_p = '\0';

      /* continue at offset after all matches */
      startoffset = RASQAL_BAD_CAST(size_t, ovector[1]);
      copyoffset = startoffset;
      
      /*
       * "It is possible to emulate Perl's behaviour after matching a
       * null string by first trying the match again at the same
       * offset with PCRE_NOTEMPTY_ATSTART and PCRE_ANCHORED, and then if
       * that fails by advancing the starting offset ... and trying
       * an ordinary match again." - pcreapi
       *
       * The 'and then if' part is implemented by the if() inside
       * the if(stringcount == RASQAL_REGEX_ERROR_NOMATCH) below.
       *
       */
      matched_empty_options = (ovector[0] == ovector[1]) ?
                              RASQAL_REGEX_MATCHED_EMPTY_OPTIONS : 0;

    } else if(stringcount == RASQAL_REGEX_ERROR_NOMATCH) {
      /* No match */
      size_t piece_len;
      size_t new_result_len;

      if(matched_empty_options && (size_t)startoffset < subject_len) {
        /* Find the next UTF-8 character boundary. Leave the skipped
         * character to be copied with the next unmatched piece. */
        do {
          startoffset++;
        } while(startoffset < subject_len &&
                (subject[startoffset] & 0xc0) == 0x80);
        matched_empty_options = 0;
        continue;
      }

      /* otherwise we are finished - copy the remaining input */
      piece_len = subject_len - copyoffset;
      new_result_len = result_len + piece_len;
      
      if(new_result_len > result_size) {
        char* new_result;
        
        result_size = new_result_len;
        new_result = RASQAL_MALLOC(char*, result_size + 1);
        if(!new_result)
          goto failed;
        
        memcpy(new_result, result, result_len);
        RASQAL_FREE(char*, result);
        result = new_result;
      }
      
      memcpy(&result[result_len], subject_piece, piece_len);
      result_len += piece_len;

      /* NUL terminate the result and end */
      result[result_len] = '\0';
      break;
    } else {
      /* stringcount < 0 : other failures */
      rasqal_log_error_simple(world, RAPTOR_LOG_LEVEL_ERROR, locator,
                              "Regex replace failed - returned code %d",
                              stringcount);
      goto failed;
    }
  }

#ifdef RASQAL_REGEX_PCRE2
  pcre2_match_data_free(md);
#else
  RASQAL_FREE(int*, ovector);
#endif

  if(result_len_p)
    *result_len_p = result_len;

  return result;

  failed:
  if(result)
    RASQAL_FREE(char*, result);

#ifdef RASQAL_REGEX_PCRE2
  pcre2_match_data_free(md);
#else
  if(ovector)
    RASQAL_FREE(int*, ovector);
#endif

  return NULL;
}
#endif


#ifdef RASQAL_REGEX_POSIX
static char*
rasqal_regex_replace_posix(rasqal_world* world, raptor_locator* locator,
                           regex_t reg, int options,
                           const char *subject, size_t subject_len,
                           const char *replace, size_t replace_len,
                           size_t *result_len_p)
{
  size_t capture_count;
  regmatch_t* pmatch;
  off_t startoffset;
  int matched_empty;
  char *result = NULL;
  size_t result_size; /* allocated size of result (excluding NUL) */
  size_t result_len; /* used size of result */
  const char *replace_end = replace + replace_len;

  capture_count = reg.re_nsub;

  pmatch = RASQAL_CALLOC(regmatch_t*, capture_count + 1, sizeof(regmatch_t));
  if(!pmatch)
    return NULL;

  result_size = subject_len << 1;
  result = RASQAL_MALLOC(char*, result_size + 1);
  if(!result)
    goto failed;
  result_len = 0;

  /* Match and replace loop; adjusting startoffset each time */
  startoffset = 0;
  matched_empty = 0;
  while(1) {
    int rc;
    const char *subject_piece = subject + startoffset;

    rc = regexec(&reg, RASQAL_GOOD_CAST(const char*, subject_piece),
                 capture_count, pmatch,
                 options /* eflags */
                 );

    if(!rc) {
      /* matches have been found */
      const char *subject_match;
      size_t piece_len;
      size_t new_result_len;
      const char *replace_p;
      char last_char;
      char *result_p;

      subject_match = subject_piece + pmatch[0].rm_so;

      /* compute new length of replacement with expanded variables */
      new_result_len = result_len;

      /* compute size of piece before the match */
      piece_len = subject_match - subject_piece;
      new_result_len += piece_len;

      /* compute size of matched piece */
      replace_p = replace;
      last_char = '\0';
      while(replace_p < replace_end) {
        if(*replace_p == '\\' || *replace_p == '$') {
          int ref_number;

          if(last_char == '\\') {
            /* Allow \\ and \$ */
            replace_p++;
            last_char = '\0';
            continue;
          }

          ref_number = rasqal_regex_get_ref_number(&replace_p, NULL);
          if(ref_number >= 0) {
            regmatch_t rm;
            size_t copy_len;

            rm = pmatch[ref_number];
            copy_len = rm.rm_eo - rm.rm_so + 1;
            if((size_t)ref_number < capture_count)
              new_result_len += copy_len;
            continue;
          }
        }

        new_result_len++;

        last_char = *replace_p;
        replace_p++;
      }

      /* need to expand result buffer? */
      if(new_result_len > result_size) {
        char* new_result;

        result_size += new_result_len << 1;
        new_result = RASQAL_MALLOC(char*, result_size + 1);
        if(!new_result)
          goto failed;

        memcpy(new_result, result, result_len);
        RASQAL_FREE(char*, result);
        result = new_result;
      }

      /* copy the piece of the input before the match */
      piece_len = subject_match - subject_piece;
      if(piece_len)
        memcpy(&result[result_len], subject_piece, piece_len);
      result_len += piece_len;

      /* copy replacement into result inserting matched references */
      result_p = result + result_len;
      replace_p = replace;
      last_char = '\0';
      while(replace_p < replace_end) {
        if(*replace_p == '\\' || *replace_p == '$') {
          int ref_number;

          if(last_char == '\\') {
            /* Allow \\ and \$ */
            *(result_p - 1) = *replace_p++;
            last_char = '\0';
            continue;
          }

          ref_number = rasqal_regex_get_ref_number(&replace_p, NULL);
          if(ref_number >= 0) {
            if((size_t)ref_number < capture_count) {
              regmatch_t rm;
              size_t match_len;

              rm = pmatch[ref_number];
              match_len = rm.rm_eo - rm.rm_so + 1;
              memcpy(result_p, subject + rm.rm_so, match_len);
              result_p += match_len;
              result_len += match_len;
            }
            continue;
          }
        }

        *result_p++ = *replace_p;
        result_len++;
        
        last_char = *replace_p;
        replace_p++;
      }
      *result_p = '\0';

      /* continue at offset after all matches */
      startoffset += pmatch[0].rm_eo;

      matched_empty = (pmatch[0].rm_so == pmatch[0].rm_eo);
    } else if (rc == REG_NOMATCH) {
      /* No match */
      size_t piece_len;
      size_t new_result_len;

      if(matched_empty && (size_t)startoffset < subject_len) {
        /* If the previous match was an empty string and there is
         * still some input to try, move on one char and continue
         * ordinary matches.
         */
        result[result_len++] = *subject_piece;
        startoffset++;
        matched_empty = 0;
        continue;
      }

      /* otherwise we are finished - copy the remaining input */
      piece_len = subject_len - startoffset;
      new_result_len = result_len + piece_len;
      
      if(new_result_len > result_size) {
        char* new_result;
        
        result_size = new_result_len;
        new_result = RASQAL_MALLOC(char*, result_size + 1);
        if(!new_result)
          goto failed;
        
        memcpy(new_result, result, result_len);
        RASQAL_FREE(char*, result);
        result = new_result;
      }
      
      memcpy(&result[result_len], subject_piece, piece_len);
      result_len += piece_len;

      /* NUL terminate the result and end */
      result[result_len] = '\0';
      break;
    } else {
      rasqal_log_error_simple(world, RAPTOR_LOG_LEVEL_ERROR, locator,
                              "Regex match failed - returned code %d", rc);
      goto failed;
    }
  }

  RASQAL_FREE(regmatch_t*, pmatch);

  return result;


  failed:
  if(result)
    RASQAL_FREE(char*, result);

  RASQAL_FREE(regmatch_t*, pmatch);
  
  return NULL;
}
#endif



/**
 * rasqal_regex_replace:
 * @world: world
 * @locator: locator
 * @pattern: regex pattern
 * @regex_flags: regex flags string
 * @subject: input string
 * @subject_len: input string length
 * @replace: replacement string
 * @replace_len: Length of replacement string
 * @result_len_p: pointer to store result length (output)
 *
 * Replace all copies of matches to a pattern with a replacement with subsitution
 *
 * Intended to be used for SPARQL 1.1 REPLACE() implementation.
 *
 * Return value: result string or NULL on failure
 *
 */
char*
rasqal_regex_replace(rasqal_world* world, raptor_locator* locator,
                     const char* pattern,
                     const char* regex_flags,
                     const char* subject, size_t subject_len,
                     const char* replace, size_t replace_len,
                     size_t* result_len_p) 
{
  const char *p;
#ifdef RASQAL_REGEX_PCRE2
  pcre2_code* re_code;
  /* \C matches one byte so can split a UTF-8 character */
  uint32_t compile_options = PCRE2_UTF | PCRE2_NEVER_BACKSLASH_C;
  uint32_t exec_options = 0;
  int errornumber = 0;
  PCRE2_SIZE erroroffset = 0;
#endif
#ifdef RASQAL_REGEX_PCRE
  pcre* re;
  int compile_options = PCRE_UTF8;
  int exec_options = 0;
  const char *re_error = NULL;
  int erroffset = 0;
#endif
#ifdef RASQAL_REGEX_POSIX
  regex_t reg;
  int compile_options = REG_EXTENDED;
  int exec_options = 0;
  int rc = 0;
  size_t pattern_len;
  char* pattern2;
#endif
  char *result_s = NULL;

#ifdef RASQAL_REGEX_PCRE2
  for(p = regex_flags; p && *p; p++) {
    if(*p == 'i')
      compile_options |= PCRE2_CASELESS;
  }

  re_code = pcre2_compile(RASQAL_GOOD_CAST(PCRE2_SPTR, pattern),
                          PCRE2_ZERO_TERMINATED,
                          compile_options,
                          &errornumber,
                          &erroroffset,
                          /* ccontext */ NULL);
  if(!re_code) {
    PCRE2_UCHAR buffer[256];
    pcre2_get_error_message(errornumber, buffer, sizeof(buffer));
    rasqal_log_error_simple(world, RAPTOR_LOG_LEVEL_ERROR, locator,
                            "Regex compile of '%s' failed at offset %d: %s",
                            pattern, (int)erroroffset, buffer);
  } else
    result_s = rasqal_regex_replace_pcre(world, locator,
                                         re_code, exec_options,
                                         subject, subject_len,
                                         replace, replace_len,
                                         result_len_p);
  pcre2_code_free(re_code);
#endif

#ifdef RASQAL_REGEX_PCRE
  for(p = regex_flags; p && *p; p++) {
    if(*p == 'i')
      compile_options |= PCRE_CASELESS;
  }

  re = pcre_compile(pattern, compile_options,
                    &re_error, &erroffset, NULL);
  if(!re) {
    rasqal_log_error_simple(world, RAPTOR_LOG_LEVEL_ERROR, locator,
                            "Regex compile of '%s' failed - %s", pattern, re_error);
  } else
    result_s = rasqal_regex_replace_pcre(world, locator,
                                         re, exec_options,
                                         subject, subject_len,
                                         replace, replace_len,
                                         result_len_p);
  pcre_free(re);
#endif
    
#ifdef RASQAL_REGEX_POSIX
  /* Add an outer capture so we can always find what was matched */
  pattern_len = strlen(pattern);
  pattern2 = RASQAL_MALLOC(char*, pattern_len + 3);
  if(!pattern2)
    return NULL;

  pattern2[0] = '(';
  memcpy(pattern2 + 1, pattern, pattern_len);
  pattern2[pattern_len + 1]=')';
  pattern2[pattern_len + 2]='\0';
  
  for(p = regex_flags; p && *p; p++) {
    if(*p == 'i')
      compile_options |= REG_ICASE;
  }
    
  rc = regcomp(&reg, pattern2, compile_options);
  if(rc) {
    RASQAL_FREE(char*, pattern2);
    rasqal_log_error_simple(world, RAPTOR_LOG_LEVEL_ERROR, locator,
                            "Regex compile of '%s' failed - %d", pattern, rc);
  } else {
    RASQAL_FREE(char*, pattern2);
    result_s = rasqal_regex_replace_posix(world, locator,
                                          reg, exec_options,
                                          subject, subject_len,
                                          replace, replace_len,
                                          result_len_p);
  }

  regfree(&reg);
#endif

#ifdef RASQAL_REGEX_NONE
  rasqal_log_warning_simple(world, RASQAL_WARNING_LEVEL_MISSING_SUPPORT,
                            locator,
                            "Regex support missing, cannot replace '%s' from '%s' to '%s'", subject, pattern, replace);
#endif

  return result_s;
}

#endif /* not STANDALONE */


#ifdef STANDALONE
#include <stdio.h>

int main(int argc, char *argv[]);


#if defined(RASQAL_REGEX_PCRE) || defined(RASQAL_REGEX_PCRE2)
/* A string literal and its length, which allows for NULs in the string */
#define COUNTED(s) s, sizeof(s) - 1

static const struct {
  const char* pattern;
  const char* flags;
  const char* subject;
  size_t subject_len;
  int expected; /* 1 match, 0 no match, <0 error */
} match_tests[] = {
  { "b+",                 NULL, COUNTED("abbc"),                     1 },
  { "^b",                 "",   COUNTED("abbc"),                     0 },
  { "ABB",                NULL, COUNTED("abbc"),                     0 },
  { "ABB",                "i",  COUNTED("abbc"),                     1 },
  { "",                   NULL, COUNTED(""),                         1 },
  { "(a)(b)(c)(d)(e)",    NULL, COUNTED("abcde"),                    1 },
  /* characters not bytes */
  { "^.$",                NULL, COUNTED("\xc3\xa9"),                 1 },
  { "^..$",               NULL, COUNTED("\xc3\xa9"),                 0 },
  { "^.{2}$",             NULL, COUNTED("\xe6\x97\xa5\xe6\x9c\xac"), 1 },
  { "^.$",                NULL, COUNTED("\xf0\x9f\x98\x80"),         1 },
  { "^[\xc3\xa8-\xc3\xaa]$", NULL, COUNTED("\xc3\xa9"),              1 },
  { "^[^a]$",             NULL, COUNTED("\xc3\xa9"),                 1 },
  { "^\\x{e9}$",          NULL, COUNTED("\xc3\xa9"),                 1 },
  { "\xc3\xa9",           NULL, COUNTED("\xc3\x89"),                 0 },
  { "\xc3\xa9",           "i",  COUNTED("\xc3\x89"),                 1 },
  /* not UTF-8, including where a match was possible before the error */
  { "a",                  NULL, COUNTED("a\xff"),                    -1 },
  { "^z",                 NULL, COUNTED("a\xff"),                    -1 },
  { "a",                  NULL, COUNTED("a\xc3"),                    -1 },
  { "a",                  NULL, COUNTED("a\xc0\x80"),                -1 },
  { "a",                  NULL, COUNTED("a\xed\xa0\x80"),            -1 },
  { "\xc3",               NULL, COUNTED("a"),                        -1 },
  /* counted subject */
  { "b",                  NULL, "ab", 1,                             0 },
  { "a$",                 NULL, "ab", 1,                             1 },
  { "b",                  NULL, COUNTED("a\0b"),                     1 },
  { ".",                  NULL, "\xc3\xa9", 1,                       -1 },
  /* bad patterns */
  { "(a",                 NULL, COUNTED("a"),                        -1 },
#ifdef RASQAL_REGEX_PCRE2
  { "\\C",                NULL, COUNTED("a"),                        -1 },
#endif
};

static const struct {
  const char* pattern;
  const char* flags;
  const char* subject;
  size_t subject_len;
  const char* replace;
  size_t replace_len;
  const char* expected; /* NULL for an error */
  size_t expected_len;
} replace_tests[] = {
  { "[^a-z0-9]", "", COUNTED("abcd1234-^"), COUNTED("-"), COUNTED("abcd1234--") },
  { "z", NULL, COUNTED("abba"), COUNTED("$0"), COUNTED("abba") },
  { "b", NULL, COUNTED("abba"), COUNTED(""), COUNTED("aa") },
  { ".", NULL, COUNTED("abba"), COUNTED(""), COUNTED("") },
  { "B", "i", COUNTED("abBa"), COUNTED("-"), COUNTED("a--a") },
  /* needs a larger result more than once */
  { "b", NULL, COUNTED("bab"), COUNTED("0123456789abcdef"),
    COUNTED("0123456789abcdefa0123456789abcdef") },
  /* group references */
  { "(b)", NULL, COUNTED("abcd"), COUNTED("[$1]"), COUNTED("a[b]cd") },
  { "b(.)", NULL, COUNTED("abcbd"), COUNTED("<$0$1>"), COUNTED("a<bcc><bdd>") },
  { "b(.)", NULL, COUNTED("abcbd"), COUNTED("<\\0\\1>"), COUNTED("a<bcc><bdd>") },
  { "(a)(b)(c)(d)(e)(f)(g)(h)(i)(j)", NULL, COUNTED("abcdefghij"),
    COUNTED("$10:\\10:$1:$01:$001:$100"), COUNTED("j:j:a:a:abcdefghij1:j0") },
  /* groups that are not set, inside and after the ones that are */
  { "(a)|(b)|(c)", NULL, COUNTED("abc"), COUNTED("[$1:$2:$3]"),
    COUNTED("[a::][:b:][::c]") },
  { "(x)?b(y)?", NULL, COUNTED("ab"), COUNTED("[$1$2]"), COUNTED("a[]") },
  /* groups that are not in the pattern */
  { "(b)", NULL, COUNTED("abc"), COUNTED("[$2\\3$10$99]"), COUNTED("a[]c") },
  { "b", NULL, COUNTED("abc"), COUNTED("[$1]"), COUNTED("a[]c") },
  /* escapes */
  { "(b)", NULL, COUNTED("b"), COUNTED("\\$1"), COUNTED("$1") },
  { "(b)", NULL, COUNTED("b"), COUNTED("\\\\$1"), COUNTED("\\b") },
  { "(b)", NULL, COUNTED("b"), COUNTED("\\\\1"), COUNTED("\\1") },
  { "(b)", NULL, COUNTED("b"), COUNTED("\\\\\\$1"), COUNTED("\\$1") },
  { "(b)", NULL, COUNTED("b"), COUNTED("$1\\$1$1"), COUNTED("b$1b") },
  { "(b)", NULL, COUNTED("abc"), COUNTED("$"), COUNTED("a$c") },
  { "(b)", NULL, COUNTED("abc"), COUNTED("\\"), COUNTED("a\\c") },
  { "(b)", NULL, COUNTED("abc"), COUNTED("$1$"), COUNTED("ab$c") },
  { "(b)", NULL, COUNTED("abc"), COUNTED("$1\\"), COUNTED("ab\\c") },
  /* other substitution syntaxes are only text */
  { "(?<n>b)", NULL, COUNTED("b"), COUNTED("${n}${1}$n$$$&$*MARK$*{MARK}"),
    COUNTED("${n}${1}$n$$$&$*MARK$*{MARK}") },
  { "(b)", NULL, COUNTED("b"), COUNTED("$$1 \\n \\U$1\\E ${1:-x} ${"),
    COUNTED("$b \\n \\Ub\\E ${1:-x} ${") },
  /* characters not bytes */
  { ".", NULL, COUNTED("\xe6\x97\xa5\xe6\x9c\xac"), COUNTED("x"), COUNTED("xx") },
  { "^(.)", NULL, COUNTED("\xf0\x9f\x98\x80" "a"), COUNTED("$1$1"),
    COUNTED("\xf0\x9f\x98\x80\xf0\x9f\x98\x80" "a") },
  { "(\xc3\xa9)", "i", COUNTED("\xc3\x89\xc3\xa9"), COUNTED("[$1]"),
    COUNTED("[\xc3\x89][\xc3\xa9]") },
  { "[\xc3\xa9]", NULL, COUNTED("\xc3\xa8\xc3\xa9"), COUNTED("-"),
    COUNTED("\xc3\xa8-") },
  { "e", NULL, COUNTED("e"), COUNTED("\xc3\xa9$0"), COUNTED("\xc3\xa9" "e") },
  /* empty matches */
  { "x*", NULL, COUNTED(""), COUNTED("-"), COUNTED("-") },
  { "x*", NULL, COUNTED("axb"), COUNTED("-"), COUNTED("-a--b-") },
  { "x*", NULL, COUNTED("\xc3\xa9" "a"), COUNTED("-"),
    COUNTED("-\xc3\xa9-a-") },
  { "x*", NULL, COUNTED("\xe6\x97\xa5\xf0\x9f\x98\x80"), COUNTED("[$0]"),
    COUNTED("[]\xe6\x97\xa5[]\xf0\x9f\x98\x80[]") },
  { "(?=a)|a", NULL, COUNTED("a"), COUNTED("-"), COUNTED("--") },
  { "$", NULL, COUNTED("\xc3\xa9"), COUNTED("-"), COUNTED("\xc3\xa9-") },
  { "(?=\xc3\xa9)", NULL, COUNTED("a\xc3\xa9\xc3\xa9"), COUNTED("-"),
    COUNTED("a-\xc3\xa9-\xc3\xa9") },
  { "(?<=\xc3\xa9)", NULL, COUNTED("\xc3\xa9\xc3\xa9"), COUNTED("-"),
    COUNTED("\xc3\xa9-\xc3\xa9-") },
  /* not UTF-8, including where the bad text is not in a match */
  { "a", NULL, COUNTED("a\xff"), COUNTED("-"), NULL, 0 },
  { "^z", NULL, COUNTED("a\xff"), COUNTED("-"), NULL, 0 },
  { "a", NULL, COUNTED("a\xc3"), COUNTED("-"), NULL, 0 },
  { "x*", NULL, COUNTED("\xa9\xa9"), COUNTED("-"), NULL, 0 },
  { "\xc3", NULL, COUNTED("\xc3\xa9"), COUNTED("-"), NULL, 0 },
  /* counted subject and replacement */
  { "b", NULL, "abb", 2, COUNTED("-"), COUNTED("a-") },
  { ".", NULL, "\xc3\xa9", 1, COUNTED("-"), NULL, 0 },
  { "b", NULL, COUNTED("ab\0b"), COUNTED("-"), COUNTED("a-\0-") },
  { "(b)", NULL, COUNTED("abc"), COUNTED("$1\0$1"), COUNTED("ab\0bc") },
  { "(b)", NULL, COUNTED("abc"), "$10", 2, COUNTED("abc") },
  { "(b)", NULL, COUNTED("abc"), "$1", 1, COUNTED("a$c") },
  { "(b)", NULL, COUNTED("abc"), "\\1", 1, COUNTED("a\\c") },
  { "(b)", NULL, COUNTED("abc"), "x", 0, COUNTED("ac") },
  /* \K moves the start of a match */
  { "a\\Kb", NULL, COUNTED("abab"), COUNTED("-"), COUNTED("a-a-") },
  { "a\\K", NULL, COUNTED("aaa"), COUNTED("-"), COUNTED("a-a-a-") },
  { "\xc3\xa9\\K", NULL, COUNTED("\xc3\xa9\xc3\xa9"), COUNTED("-"),
    COUNTED("\xc3\xa9-\xc3\xa9-") },
  /* and must not move it after the end or into text already copied */
  { "(?=ab\\K)", NULL, COUNTED("ab"), COUNTED("-"), NULL, 0 },
  { "(?<=\\Ka)", NULL, COUNTED("aa"), COUNTED("$0$0"), NULL, 0 },
  /* no subject */
  { "a*", NULL, NULL, 0, COUNTED("-"), NULL, 0 },
  /* bad patterns */
  { "(b", NULL, COUNTED("b"), COUNTED("-"), NULL, 0 },
#ifdef RASQAL_REGEX_PCRE2
  { "\\C", NULL, COUNTED("\xc3\xa9"), COUNTED("-"), NULL, 0 },
#endif
};
#undef COUNTED
#endif

int
main(int argc, char *argv[])
{
  rasqal_world* world;
  const char *program = rasqal_basename(argv[0]);
#if defined(RASQAL_REGEX_PCRE) || defined(RASQAL_REGEX_PCRE2)
  raptor_locator* locator = NULL;
  size_t test;
#endif
  int failures = 0;

  world = rasqal_new_world();
  if(!world || rasqal_world_open(world)) {
    fprintf(stderr, "%s: rasqal_world init failed\n", program);
    failures++;
    goto tidy;
  }

#if defined(RASQAL_REGEX_POSIX) || defined(RASQAL_REGEX_NONE)
    fprintf(stderr,
            "%s: WARNING: Cannot only run regex tests with PCRE regexes\n",
            program);
#endif

#if defined(RASQAL_REGEX_PCRE) || defined(RASQAL_REGEX_PCRE2)
  for(test = 0; test < sizeof(match_tests) / sizeof(match_tests[0]); test++) {
    const char* pattern = match_tests[test].pattern;
    const char* subject = match_tests[test].subject;
    int expected = match_tests[test].expected;
    int rc;

    fprintf(stderr, "%s: Match test %zu pattern: '%s' subject '%s'\n",
            program, test, pattern, subject);

    rc = rasqal_regex_match(world, locator,
                            pattern, match_tests[test].flags,
                            subject, match_tests[test].subject_len);

    if(rc != expected) {
      fprintf(stderr, "%s: Match test %zu failed - expected %d but got %d\n",
              program, test, expected, rc);
      failures++;
    }
  }

  for(test = 0; test < sizeof(replace_tests) / sizeof(replace_tests[0]); test++) {
    const char* pattern = replace_tests[test].pattern;
    const char* subject = replace_tests[test].subject;
    const char* replace = replace_tests[test].replace;
    const char* expected = replace_tests[test].expected;
    char* result;
    size_t result_len = 0;

    fprintf(stderr,
            "%s: Replace test %zu pattern: '%s' subject '%s' replace '%s'\n",
            program, test, pattern, subject ? subject : "(null)", replace);

    result = rasqal_regex_replace(world, locator,
                                  pattern, replace_tests[test].flags,
                                  subject, replace_tests[test].subject_len,
                                  replace, replace_tests[test].replace_len,
                                  &result_len);

    if(!result || !expected) {
      if(result || expected) {
        fprintf(stderr,
                "%s: Replace test %zu failed - expected '%s' but got '%s'\n",
                program, test, expected ? expected : "(error)",
                result ? result : "(error)");
        failures++;
      }
    } else if(result_len != replace_tests[test].expected_len ||
              memcmp(result, expected, result_len + 1)) {
      /* the comparison includes the final NUL */
      fprintf(stderr,
              "%s: Replace test %zu failed - expected '%s' but got '%s'\n",
              program, test, expected, result);
      failures++;
    }

    if(result)
      RASQAL_FREE(char*, result);
  }
#endif

  tidy:
  rasqal_free_world(world);

  return failures;
}
#endif /* STANDALONE */
