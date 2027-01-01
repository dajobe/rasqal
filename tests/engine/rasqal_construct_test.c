/* -*- Mode: c; c-basic-offset: 2 -*-
 *
 * rasqal_construct_test.c - Rasqal RDF Query CONSTRUCT Tests
 *
 * Copyright (C) 2006, David Beckett http://purl.org/net/dajobe/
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

#ifdef RASQAL_QUERY_SPARQL

#define QUERY_LANGUAGE "sparql"

#define QUERY_FORMAT "\
CONSTRUCT {\
  ?s ?p ?o . \
  ?o ?p ?s \
}\n\
FROM <%s/%s>\n \
WHERE { \
   ?s ?p ?o \
  FILTER(!isLiteral(?o)) \
} \n\
"

#else
#define NO_QUERY_LANGUAGE
#endif

#define QUERY_DATA "dc.rdf"
#define QUERY_EXPECTED_COUNT 4

#ifdef NO_QUERY_LANGUAGE
int
main(int argc, char **argv) {
  const char *program = rasqal_basename(argv[0]);
  fprintf(stderr, "%s: No supported query language available, skipping test\n", program);
  return(0);
}
#else

/* Solutions: 2 for :a, 1 for :b and 3 for :c */
#define GROUP_WHERE \
  " WHERE { VALUES (?s ?o) " \
  "{ (:a 1) (:a 2) (:b 3) (:c 4) (:c 5) (:c 6) } } "
#define GROUP_EMPTY " WHERE { VALUES (?s ?o) { } } "

#define GROUPED(template, modifiers, triples) \
  { "CONSTRUCT { " template " }" GROUP_WHERE modifiers, triples }

/* Issue #206: grouping in the CONSTRUCT itself.  The triples are in the order
 * returned, without the namespace and datatypes.  A blank node is a number
 * counting the different ones seen. */
static const struct {
  const char* query;
  const char* triples;
} grouped_tests[] = {
  GROUPED("?s :n 1", "GROUP BY ?s", "a n 1\nb n 1\nc n 1\n"),
  GROUPED("?s :n ?o", "GROUP BY ?s ?o ?s",
          "a n 1\na n 2\nb n 3\nc n 4\nc n 5\nc n 6\n"),

  /* A variable that is not grouped has no value, streamed or stored */
  GROUPED("?s :m ?o . ?s :n 1", "GROUP BY ?s", "a n 1\nb n 1\nc n 1\n"),
  GROUPED("?s :m ?o . ?s :n 1", "GROUP BY ?s ORDER BY ?s",
          "a n 1\nb n 1\nc n 1\n"),
  GROUPED("?s :m 1 . :x :n 1", "GROUP BY STR(?s)", "x n 1\nx n 1\nx n 1\n"),
  GROUPED("?s :m 1 . ?x :n 1", "GROUP BY (?s AS ?x)",
          "a n 1\nb n 1\nc n 1\n"),

  GROUPED("?s :n ?x", "GROUP BY ?s (?o > 2 AS ?x)",
          "a n false\nb n true\nc n true\n"),
  GROUPED("?s :n ?x", "GROUP BY ?s (?o > 2 AS ?x) ORDER BY DESC(?x) DESC(?s)",
          "c n true\nb n true\na n false\n"),

  GROUPED("?s :n 1", "GROUP BY ?s HAVING (COUNT(?o) > 1)", "a n 1\nc n 1\n"),
  GROUPED("?s :n 1", "GROUP BY ?s HAVING (?s != :a)", "b n 1\nc n 1\n"),
  GROUPED("?s :m 1 . :x :n 1", "HAVING (COUNT(?o) = 6)", "x n 1\n"),
  GROUPED(":x :n 1", "HAVING (COUNT(?o) > 6)", ""),
  /* No aggregate so no groups */
  GROUPED("?s :n ?o", "HAVING (?o > 4)", "c n 5\nc n 6\n"),

  GROUPED("?s :n 1", "GROUP BY ?s ORDER BY DESC(COUNT(?o))",
          "c n 1\na n 1\nb n 1\n"),
  GROUPED("?s :m 1 . :x :n 1", "ORDER BY COUNT(?o)", "x n 1\n"),
  GROUPED("?s :n 1",
          "GROUP BY ?s HAVING (SUM(?o) > 2) ORDER BY DESC(SUM(?o)) "
          "LIMIT 1 OFFSET 1", "a n 1\n"),
  GROUPED("?s :n 1", "GROUP BY ?s LIMIT 1 OFFSET 1", "b n 1\n"),
  GROUPED("?s :n 1", "GROUP BY ?s LIMIT 0", ""),

  /* VALUES joins with the groups */
  GROUPED("?s :n ?x", "GROUP BY ?s VALUES (?s ?x) { (:a 1) (:b 2) (:d 4) }",
          "a n 1\nb n 2\n"),
  GROUPED("?s :n ?o", "GROUP BY ?s VALUES ?o { 7 }", "a n 7\nb n 7\nc n 7\n"),
  GROUPED("?s :n ?x",
          "GROUP BY ?s HAVING (COUNT(?o) > 1) ORDER BY DESC(COUNT(?o)) "
          "VALUES (?s ?x) { (:a 1) (:b 2) (:c 3) }", "c n 3\na n 1\n"),

  { "CONSTRUCT { ?s :n 1 . :x :n 1 }" GROUP_EMPTY "GROUP BY ?s", "" },
  { "CONSTRUCT { :x :n 1 }" GROUP_EMPTY "HAVING (COUNT(?o) = 0)", "x n 1\n" },
  { "CONSTRUCT { :x :n 1 }" GROUP_EMPTY "HAVING (COUNT(?o) > 0)", "" },

  /* Blank nodes are shared in a solution but not between them */
  GROUPED("?s :n _:x . _:x :m []", "GROUP BY ?s",
          "a n _1\n_1 m _2\nb n _3\n_3 m _4\nc n _5\n_5 m _6\n"),
  GROUPED("?s :n _:x . ?s :m _:x", "GROUP BY ?s ORDER BY DESC(?s) LIMIT 2",
          "c n _1\nc m _1\nb n _2\nb m _2\n"),

  /* Grouping only in a subquery */
  { "CONSTRUCT { ?s :n ?x } WHERE { { SELECT ?s (SUM(?o) AS ?x)"
    GROUP_WHERE "GROUP BY ?s } }", "a n 3\nb n 3\nc n 15\n" },

  /* Rasqal gives no triples for DESCRIBE but it must not fail */
  { "DESCRIBE ?s" GROUP_WHERE "GROUP BY ?s", "" },
  { "DESCRIBE ?s" GROUP_WHERE "GROUP BY ?s HAVING (COUNT(?o) > 1) "
    "LIMIT 1 VALUES ?s { :a }", "" },
  { NULL, NULL }
};


#define MAX_BNODES 8

typedef struct {
  char* labels[MAX_BNODES];
  int count;
} bnode_labels;


static void
append_term(raptor_stringbuffer* sb, raptor_term* term, bnode_labels* bnodes)
{
  const char* str;
  int i;

  switch(term->type) {
    case RAPTOR_TERM_TYPE_URI:
      str = (const char*)raptor_uri_as_string(term->value.uri);
      str = strrchr(str, '/') + 1;
      break;

    case RAPTOR_TERM_TYPE_LITERAL:
      str = (const char*)term->value.literal.string;
      break;

    case RAPTOR_TERM_TYPE_BLANK:
      str = (const char*)term->value.blank.string;
      for(i = 0; i < bnodes->count; i++) {
        if(!strcmp(bnodes->labels[i], str))
          break;
      }
      if(i == bnodes->count && i < MAX_BNODES) {
        bnodes->labels[i] = RASQAL_MALLOC(char*, strlen(str) + 1);
        strcpy(bnodes->labels[i], str);
        bnodes->count++;
      }
      raptor_stringbuffer_append_string(sb, (const unsigned char*)"_", 1);
      raptor_stringbuffer_append_decimal(sb, i + 1);
      return;

    case RAPTOR_TERM_TYPE_UNKNOWN:
    default:
      str = "?";
  }

  raptor_stringbuffer_append_string(sb, (const unsigned char*)str, 1);
}


/* Returns non-0 if the results are not as expected */
static int
check_grouped_results(rasqal_query_results* results, const char* expected)
{
  raptor_stringbuffer* sb = raptor_new_stringbuffer();
  bnode_labels bnodes = { { NULL }, 0 };
  const char* actual;
  int rc;

  while(1) {
    raptor_statement* triple = rasqal_query_results_get_triple(results);

    if(!triple)
      break;
    append_term(sb, triple->subject, &bnodes);
    raptor_stringbuffer_append_string(sb, (const unsigned char*)" ", 1);
    append_term(sb, triple->predicate, &bnodes);
    raptor_stringbuffer_append_string(sb, (const unsigned char*)" ", 1);
    append_term(sb, triple->object, &bnodes);
    raptor_stringbuffer_append_string(sb, (const unsigned char*)"\n", 1);
    if(rasqal_query_results_next_triple(results))
      break;
  }

  actual = (const char*)raptor_stringbuffer_as_string(sb);
  if(!actual)
    actual = "";
  rc = strcmp(actual, expected);
  if(rc)
    fprintf(stderr, "Expected:\n%sreceived:\n%s", expected, actual);

  while(bnodes.count)
    RASQAL_FREE(char*, bnodes.labels[--bnodes.count]);
  raptor_free_stringbuffer(sb);
  return rc;
}


static int
test_grouped(rasqal_world* world, const char* program)
{
  int failures = 0;
  int i;

  for(i = 0; grouped_tests[i].query; i++) {
    static const char prefix[] = "PREFIX : <http://example.org/> ";
    const char* text = grouped_tests[i].query;
    rasqal_query* query = rasqal_new_query(world, QUERY_LANGUAGE, NULL);
    unsigned char* string;
    int failed;
    int run;

    string = RASQAL_MALLOC(unsigned char*, sizeof(prefix) + strlen(text));
    strcpy((char*)string, prefix);
    strcat((char*)string, text);
    failed = rasqal_query_prepare(query, string, NULL);

    /* Planning changes the aggregates so check that the query can be reused */
    for(run = 0; run < 2 && !failed; run++) {
      rasqal_query_results* results = rasqal_query_execute(query);

      failed = !results ||
               check_grouped_results(results, grouped_tests[i].triples);
      if(results)
        rasqal_free_query_results(results);
    }

    if(failed) {
      fprintf(stderr, "%s: grouped query '%s' FAILED\n", program, text);
      failures++;
    }
    rasqal_free_query(query);
    RASQAL_FREE(char*, string);
  }

  return failures;
}


int
main(int argc, char **argv) {
  const char *program = rasqal_basename(argv[0]);
  raptor_uri *base_uri = NULL;
  unsigned char *uri_string;
  const char *query_language_name = QUERY_LANGUAGE;
  const char *query_format = QUERY_FORMAT;
  const char *data_file = QUERY_DATA;
  const int expected_count = QUERY_EXPECTED_COUNT;
  int failures = 0;
  rasqal_world *world = NULL;
  rasqal_query *query = NULL;
  rasqal_query_results *results = NULL;
  unsigned char *data_dir_string;
  unsigned char *query_string;
  int count = 0;
#if defined(RASQAL_DEBUG) && RASQAL_DEBUG > 1
  raptor_serializer* serializer=NULL;
#endif
  size_t qs_len;

  world = rasqal_new_world();
  if(!world || rasqal_world_open(world)) {
    fprintf(stderr, "%s: rasqal_world init failed\n", program);
    failures++;
    goto done;
  }
  
  if(argc != 2) {
    fprintf(stderr, "USAGE: %s <path to data directory>\n", program);
    failures++;
    goto done;
  }

  printf("%s: testing grouped queries\n", program);
  failures += test_grouped(world, program);

  uri_string = raptor_uri_filename_to_uri_string("");
  base_uri = raptor_new_uri(world->raptor_world_ptr, uri_string);
  raptor_free_memory(uri_string);

  data_dir_string = raptor_uri_filename_to_uri_string(argv[1]);

  qs_len = strlen((const char*)data_dir_string) + strlen(data_file) + strlen(query_format);
  query_string = RASQAL_MALLOC(unsigned char*, qs_len + 1);
  PRAGMA_IGNORE_WARNING_FORMAT_NONLITERAL_START
  raptor_snprintf((char*)query_string, qs_len, query_format, data_dir_string, data_file);
  PRAGMA_IGNORE_WARNING_END
  raptor_free_memory(data_dir_string);

  query = rasqal_new_query(world, query_language_name, NULL);
  if(!query) {
    fprintf(stderr, "%s: creating query in language %s FAILED\n", 
            program, query_language_name);
    failures++;
    goto done;
  }
  
  printf("%s: preparing %s query\n", program, query_language_name);
  if(rasqal_query_prepare(query, query_string, base_uri)) {
    fprintf(stderr, "%s: %s query prepare '%s' FAILED\n", program, 
            query_language_name, query_string);
    failures++;
    goto done;
  }
  
  RASQAL_FREE(char*, query_string);
  
  printf("%s: executing query\n", program);
  results = rasqal_query_execute(query);
  if(!results) {
    fprintf(stderr, "%s: query execution FAILED\n", program);
    failures++;
    goto done;
  }
  
  printf("%s: checking query results\n", program);
  if(!rasqal_query_results_is_graph(results)) {
    fprintf(stderr, "%s: query results is not a graph\n", program);
    failures++;
    goto done;
  }

#if defined(RASQAL_DEBUG) && RASQAL_DEBUG > 1
  serializer = raptor_new_serializer("ntriples");
  raptor_serialize_start_to_file_handle(serializer, base_uri, stdout);
#endif

  count = 0;
  while(results) {
    raptor_statement* triple = rasqal_query_results_get_triple(results);
    if(!triple)
      break;
    count++;
    
#if defined(RASQAL_DEBUG) && RASQAL_DEBUG > 1
    raptor_serialize_statement(serializer, triple);
#endif
    if(rasqal_query_results_next_triple(results))
      break;
  }
  
#if defined(RASQAL_DEBUG) && RASQAL_DEBUG > 1
  raptor_serialize_end(serializer);
  raptor_free_serializer(serializer);
#endif

  if(count != expected_count) {
    printf("%s: query execution FAILED returning %d triples, expected %d\n", 
           program, count, expected_count);
    failures++;
    goto done;
  }


  done:
  if(results)
    rasqal_free_query_results(results);

  if(query)
    rasqal_free_query(query);
  
  if(base_uri)
    raptor_free_uri(base_uri);

  rasqal_free_world(world);

  return failures;
}

#endif
