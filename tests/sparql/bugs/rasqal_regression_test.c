/* -*- Mode: c; c-basic-offset: 2 -*-
 *
 * rasqal_regression_test.c - SPARQL query regression tests
 *
 * Copyright (C) 2026, David Beckett http://www.dajobe.org/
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
 */

#ifdef HAVE_CONFIG_H
#include <rasqal_config.h>
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <rasqal.h>
#include "rasqal_internal.h"
#include "rasqalcmdline.h"
#include "rasqal_regression_test.h"


static const regression_test fixtures_36[] = {
  { "triple quotes", FILE_QUERY, NULL, "36.rq", "36-result.tsv" },
  TEST_END
};

static const regression_test fixtures_40[] = {
  { "Boolean spelling", FILE_QUERY, "40.ttl", "40-serialize.rq",
    "40-serialize-result.tsv" },
  TEST_END
};

static const struct {
  const char* issue;
  const regression_test* tests;
  unsigned int warning_level;
} suites[] = {
  /* The lexer fixture uses constant projections, which trigger unrelated
   * unused-variable diagnostics. Keep its original warning level. */
  { "36", fixtures_36, 0 },
  { "40", fixtures_40, 100 },
  { "38", tests_38, 100 },
  /* Top-level projection expressions trigger unused-variable warnings. */
  { "38", tests_38_aliases, 0 },
  { "48", tests_48, 100 },
  { "49", tests_49, 100 },
  { "50", tests_50, 100 },
  { "51", tests_51, 100 },
  { "52", tests_52, 100 },
  { "53", tests_53, 0 },
  /* Aggregate aliases trigger unrelated unused-variable warnings. */
  { "54", tests_54, 0 },
  { "55", tests_55, 0 },
  { "56", tests_56, 0 },
  { "57", tests_57, 0 },
  { "61", tests_61, 0 },
  { "62", tests_62, 0 },
  { "65", tests_65, 0 },
  { "66", tests_66, 0 },
  { "67", tests_67, 0 },
  { "68", tests_68, 0 },
  { "69", tests_69, 0 },
  { "70", tests_70, 0 },
  { "71", tests_71, 0 },
  { "72", tests_72, 0 },
  { "73", tests_73, 0 },
  { "74", tests_74, 0 },
  { "75", tests_75, 0 },
  { "76", tests_76, 0 },
  { "86", tests_86, 0 },
  { "87", tests_87, 0 },
  { "89", tests_89, 0 },
  { "90", tests_90, 0 },
  { "91", tests_91, 0 },
  { "92", tests_92, 0 },
  { "93", tests_93, 0 },
  { "94", tests_94, 0 },
  { "95", tests_95, 0 },
  { "96", tests_96, 0 },
  { "97", tests_97, 0 },
  { "98", tests_98, 0 },
  { "99", tests_99, 0 },
  { "100", tests_100, 100 },
  /* Constant aggregates leave ?z unused and projected aliases warn. */
  { "100", tests_100_style_warnings, 0 },
  { "103", tests_103, 0 },
  { "104", tests_104, 0 },
  { "107", tests_107, 100 },
  { "116", tests_116, 0 },
  { "119", tests_119, 0 },
  { "122", tests_122, 0 },
  { "145", tests_145, 0 },
  { "146", tests_146, 0 },
  { "190", tests_190, 0 },
  { "191", tests_191, 0 },
  { NULL, NULL, 0 }
};


/* Tests that leave variables unused or unbound on purpose, usually to check
 * that names are private to a subquery.  Each must give exactly these
 * warnings, in any order. */
static const struct {
  const char* issue;
  const char* name; /* without any " (*)" */
  const char* warnings; /* each followed by a space */
} expected_warnings[] = {
  { "38", "select", "hidden:unused shared:unused " },
  { "38", "union", "hidden:unused " },
  { "38", "projection order", "first:unused second:unused " },
  { "38", "private name in BIND", "h:unused " },
  { "38", "private name in projection", "h:unused h:unbound " },
  { "38", "private name in FILTER", "h:unused " },
  { "38", "private name in OPTIONAL", "h:unused " },
  { "38", "blank node in BIND input", "h:unused " },
  { "38", "blank node in FILTER input", "h:unused " },
  { "38", "blank node in OPTIONAL input", "h:unused " },
  { "38", "independent outer binding", "h:unused " },
  { "49", "private trailing variable", "shared:unused v:unused " },
  { "49", "exported trailing variable", "shared:unused " },
  { "49", "private name in UNION", "s:unused v:unused " },
  { "49", "independent outer join", "s:unused v:unused " },
  { "49", "projection alias", "s:unused x:unused " },
  { "49", "trailing VALUES after HAVING before projection",
    "o:unused p:unused " },
  { "49", "ORDER BY and LIMIT", "s:unused " },
  { "49", "DISTINCT", "s:unused v:unused " },
  { "107", "Plain projection stays unbound beside a grouping alias",
    "c:unbound " },
  { NULL, NULL, NULL }
};


static const char*
get_expected_warnings(const char* issue, const char* name)
{
  int i;

  for(i = 0; expected_warnings[i].issue; i++) {
    size_t len = strlen(expected_warnings[i].name);

    if(!strcmp(issue, expected_warnings[i].issue) &&
       !strncmp(name, expected_warnings[i].name, len) &&
       (!name[len] || !strcmp(name + len, " (*)")))
      return expected_warnings[i].warnings;
  }
  return "";
}


typedef struct {
  char expected[64]; /* warnings not seen yet */
  int failed;
} diagnostic_state;


/* Remove an expected warning from the list */
static int
is_expected_warning(diagnostic_state* state, const char* text)
{
  const char* kind;
  char warning[48];
  char name[32];
  size_t len;
  char* p;

  if(strstr(text, " was bound but is unused in the query"))
    kind = "unused";
  else if(strstr(text, " is never bound in the query"))
    kind = "unbound";
  else
    return 0;
  if(sscanf(text, "Variable %31s", name) != 1)
    return 0;

  snprintf(warning, sizeof(warning), "%s:%s ", name, kind);
  len = strlen(warning);
  for(p = state->expected; p; p = strchr(p, ' ')) {
    if(*p == ' ')
      p++;
    if(!strncmp(p, warning, len)) {
      memmove(p, p + len, strlen(p + len) + 1);
      return 1;
    }
  }
  return 0;
}


typedef struct {
  const char* expected; /* NULL once seen */
  int count;
} error_state;


static void
expected_error(void* data, raptor_log_message* message)
{
  error_state* errors = (error_state*)data;

  if(message->level != RAPTOR_LOG_LEVEL_ERROR &&
     message->level != RAPTOR_LOG_LEVEL_FATAL)
    return;

  errors->count++;
  if(errors->expected && strstr(message->text, errors->expected))
    errors->expected = NULL;
}


static void
regression_log(void* data, raptor_log_message* message)
{
  diagnostic_state* state = (diagnostic_state*)data;

  if(message->level == RAPTOR_LOG_LEVEL_WARN &&
     is_expected_warning(state, message->text))
    return;

  if(message->level == RAPTOR_LOG_LEVEL_WARN ||
     message->level == RAPTOR_LOG_LEVEL_ERROR ||
     message->level == RAPTOR_LOG_LEVEL_FATAL) {
    fprintf(stderr, "%s: %s\n", raptor_log_level_get_label(message->level),
            message->text);
    state->failed = 1;
  }
}


/* Use a stable graph name so the expected TSV is independent of srcdir. */
static int
add_graph(rasqal_world* world, rasqal_query* query, const char* filename,
          const char* graph_name)
{
  raptor_world* rworld = rasqal_world_get_raptor(world);
  unsigned char* uri = raptor_uri_filename_to_uri_string(filename);
  raptor_uri* source;
  raptor_uri* name = NULL;
  rasqal_data_graph* graph;

  if(!uri)
    return 1;
  source = raptor_new_uri(rworld, uri);
  raptor_free_memory(uri);
  if(!source)
    return 1;
  if(graph_name) {
    name = raptor_new_uri(rworld, (const unsigned char*)graph_name);
    if(!name) {
      raptor_free_uri(source);
      return 1;
    }
  }
  graph = rasqal_new_data_graph_from_uri(world, source, name,
              name ? RASQAL_DATA_GRAPH_NAMED : RASQAL_DATA_GRAPH_BACKGROUND,
              NULL, "turtle", NULL);
  if(name)
    raptor_free_uri(name);
  raptor_free_uri(source);
  return !graph || rasqal_query_add_data_graph(query, graph);
}


/* Replace a prepared query with one parsed from its written form. */
static rasqal_query*
reparse_written_query(rasqal_world* world, rasqal_query* query,
                      void** written_p)
{
  raptor_iostream* stream;
  rasqal_query* reparsed = NULL;
  size_t len = 0;
  int rc = 1;

  stream = raptor_new_iostream_to_string(rasqal_world_get_raptor(world),
                                         written_p, &len, rasqal_alloc_memory);
  if(stream) {
    rc = rasqal_query_write(stream, query, NULL, NULL);
    raptor_free_iostream(stream);
  }
  rasqal_free_query(query);
  if(rc || !*written_p)
    return NULL;

  reparsed = rasqal_new_query(world, "sparql", NULL);
  if(reparsed &&
     rasqal_query_prepare(reparsed, (const unsigned char*)*written_p, NULL)) {
    rasqal_free_query(reparsed);
    reparsed = NULL;
  }
  return reparsed;
}


static void
describe_bindings(raptor_stringbuffer* sb, rasqal_bindings* bindings)
{
  raptor_stringbuffer_append_decimal(sb,
                                     raptor_sequence_size(bindings->variables));
  raptor_stringbuffer_append_string(sb, (const unsigned char*)"x", 1);
  raptor_stringbuffer_append_decimal(sb, raptor_sequence_size(bindings->rows));
  raptor_stringbuffer_append_string(sb, (const unsigned char*)";", 1);
}


static void
describe_values_patterns(raptor_stringbuffer* sb, rasqal_graph_pattern* gp)
{
  rasqal_graph_pattern* sub_gp;
  int i;

  if(gp->op == RASQAL_GRAPH_PATTERN_OPERATOR_VALUES)
    describe_bindings(sb, gp->bindings);
  for(i = 0; (sub_gp = rasqal_graph_pattern_get_sub_graph_pattern(gp, i)); i++)
    describe_values_patterns(sb, sub_gp);
}


/* A single empty row does not change the solutions, so executing a query
 * cannot show that its VALUES block survived. */
static int
check_values(rasqal_query* query, const char* expected)
{
  raptor_stringbuffer* sb = raptor_new_stringbuffer();
  const char* actual;
  int rc;

  if(!sb)
    return 1;
  describe_values_patterns(sb, rasqal_query_get_query_graph_pattern(query));
  if(query->bindings) {
    raptor_stringbuffer_append_string(sb, (const unsigned char*)"trailing ", 1);
    describe_bindings(sb, query->bindings);
  }
  actual = (const char*)raptor_stringbuffer_as_string(sb);
  /* NULL when there are no VALUES blocks */
  if(!actual)
    actual = "";
  rc = strcmp(actual, expected);
  if(rc)
    fprintf(stderr, "Expected VALUES %s received %s\n", expected,
            *actual ? actual : "none");
  raptor_free_stringbuffer(sb);
  return rc;
}


static int
run_test(rasqal_world* world, const char* issue, const regression_test* test)
{
  rasqal_query* query = NULL;
  rasqal_query_results* results = NULL;
  raptor_iostream* stream;
  unsigned char* query_file = NULL;
  unsigned char* result_file = NULL;
  const unsigned char* text = (const unsigned char*)test->query;
  const char* expected = test->expected;
  size_t expected_len = strlen(expected);
  void* actual = NULL;
  void* written = NULL;
  size_t actual_len = 0;
  /* The log handler refers to this until the query is freed */
  error_state errors = { NULL, 0 };
  int failed = 1;
  diagnostic_state diagnostic = { "", 0 };
  int rc;

  strncpy(diagnostic.expected, get_expected_warnings(issue, test->name),
          sizeof(diagnostic.expected) - 1);
  rasqal_world_set_log_handler(world, &diagnostic, regression_log);
  if(test->kind == FILE_QUERY) {
    query_file = rasqal_cmdline_read_file_string(world, test->query,
                                                  "query", NULL);
    result_file = rasqal_cmdline_read_file_string(world, test->expected,
                                                   "expected TSV", &expected_len);
    if(!query_file || !result_file)
      goto tidy;
    text = query_file;
    expected = (const char*)result_file;
  }

  query = rasqal_new_query(world, "sparql", NULL);
  if(!query)
    goto tidy;
  if(test->kind == INVALID_QUERY) {
    errors.expected = expected;
    rasqal_world_set_log_handler(world, &errors, expected_error);
    rc = rasqal_query_prepare(query, text, NULL);
    failed = !rc || errors.expected || errors.count != 1;
    if(failed)
      fprintf(stderr, "Expected one error \"%s\" received %d%s%s\n", expected,
              errors.count, errors.expected ? " without it" : "",
              rc ? "" : ", query accepted");
    if(test->line && query->locator.line != test->line) {
      fprintf(stderr, "Expected error on line %d received %d\n", test->line,
              query->locator.line);
      failed = 1;
    }
    goto tidy;
  }
  if(rasqal_query_prepare(query, text, NULL))
    goto tidy;
  if(test->kind == WRITTEN_QUERY) {
    query = reparse_written_query(world, query, &written);
    if(!query || check_values(query, test->values))
      goto tidy;
  }
  if(test->kind == SELF_GRAPH_QUERY || test->kind == REVERSED_SELF_GRAPH_QUERY) {
    int first = test->kind == SELF_GRAPH_QUERY ? 0 : 1;
    static const char* const files[] = { "g1.ttl", "g2.ttl" };
    static const char* const names[] = {
      "http://example.org/g1.ttl", "http://example.org/g2.ttl"
    };

    if(add_graph(world, query, files[first], names[first]) ||
       add_graph(world, query, files[1 - first], names[1 - first]) ||
       (test->data && add_graph(world, query, test->data, NULL)))
      goto tidy;
  } else if(test->kind == GRAPH_PAIR_QUERY) {
    if(add_graph(world, query, "graph-a.ttl", "http://example.org/graph") ||
       add_graph(world, query, "graph-b.ttl", "http://example.org/other"))
      goto tidy;
  } else if(test->data) {
    int named = test->kind == NAMED_GRAPH_QUERY ||
                test->kind == TWO_NAMED_GRAPHS_QUERY;
    if(add_graph(world, query, test->data,
                 named ? "http://example.org/graph" : NULL))
      goto tidy;
    if(test->kind == DEFAULT_AND_NAMED_QUERY &&
       add_graph(world, query, "graph-a.ttl", "http://example.org/graph"))
      goto tidy;
    if(test->kind == TWO_NAMED_GRAPHS_QUERY &&
       add_graph(world, query, test->data, "http://example.org/other"))
      goto tidy;
  }
  results = rasqal_query_execute(query);
  if(!results)
    goto tidy;

  stream = raptor_new_iostream_to_string(rasqal_world_get_raptor(world),
                                         &actual, &actual_len, rasqal_alloc_memory);
  if(!stream)
    goto tidy;
  rc = rasqal_query_results_write(stream, results, "tsv", NULL, NULL, NULL);
  raptor_free_iostream(stream);
  if(rc || !actual)
    goto tidy;

  if(actual_len != expected_len || memcmp(actual, expected, expected_len)) {
    fprintf(stderr, "Expected (%lu bytes):\n%sReceived (%lu bytes):\n%s",
            (unsigned long)expected_len, expected,
            (unsigned long)actual_len, (const char*)actual);
    goto tidy;
  }
  failed = 0;

  tidy:
  if(actual)
    rasqal_free_memory(actual);
  if(results)
    rasqal_free_query_results(results);
  if(query)
    rasqal_free_query(query);
  rasqal_world_set_log_handler(world, NULL, NULL);
  if(diagnostic.expected[0]) {
    fprintf(stderr, "Expected warnings: %s\n",
            diagnostic.expected);
    diagnostic.failed = 1;
  }
  if(failed || diagnostic.failed)
    fprintf(stderr, "#%s %s failed\n%s\n", issue, test->name,
            written ? (const unsigned char*)written : text);
  if(written)
    rasqal_free_memory(written);
  if(query_file)
    rasqal_free_memory(query_file);
  if(result_file)
    rasqal_free_memory(result_file);
  return failed || diagnostic.failed;
}


int
main(int argc, char** argv)
{
  rasqal_world* world;
  int i;
  int count = 0;
  int failures = 0;

  if(argc > 2) {
    fprintf(stderr, "Usage: %s [issue-number]\n", argv[0]);
    return 1;
  }
  world = rasqal_new_world();
  if(!world || rasqal_world_open(world)) {
    if(world)
      rasqal_free_world(world);
    return 1;
  }
  for(i = 0; suites[i].issue; i++) {
    const regression_test* test;

    if(argc == 2 && strcmp(argv[1], suites[i].issue))
      continue;
    rasqal_world_set_warning_level(world, suites[i].warning_level);
    for(test = suites[i].tests; test->name; test++) {
      failures += run_test(world, suites[i].issue, test);
      count++;
    }
  }
  rasqal_free_world(world);
  if(!count) {
    fprintf(stderr, "No regression tests for issue %s\n", argv[1]);
    return 1;
  }
  fprintf(stderr, "%d regression test%s, %d failed\n",
          count, count == 1 ? "" : "s", failures);
  return failures != 0;
}
