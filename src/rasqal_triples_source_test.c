/* -*- Mode: c; c-basic-offset: 2 -*-
 *
 * rasqal_triples_source_test.c - Test queries over an external triples source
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

/*
 * The built-in triples source unsets the variables that a triple pattern
 * is going to bind.  Other triples sources, such as the one in librdf,
 * instead match any variable that has a value.  This registers a source
 * like that, to check the query engine never leaves an old value in a
 * variable which is about to be bound.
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

#include "rasqal.h"
#include "rasqal_internal.h"

#ifndef RASQAL_QUERY_SPARQL
int
main(int argc, char **argv)
{
  const char *program = rasqal_basename(argv[0]);
  fprintf(stderr, "%s: SPARQL query language not available, skipping test\n",
          program);
  return 0;
}
#else

#define NS "http://example.org/"
#define PREFIX "PREFIX : <" NS ">\n"

#define ROWS_SIZE 1024

/* subject, predicate, object and graph name or NULL for the default graph.
 * As with librdf, a pattern outside GRAPH matches triples in any graph.
 */
static const char* const test_data[][4] = {
  { "n0", "next",    "n1",  NULL },
  { "n1", "next",    "n2",  NULL },
  { "n1", "next",    "n4",  NULL },
  { "n5", "next",    "n6",  NULL },
  { "n2", "next",    "n3",  NULL },
  { "n4", "next",    "n3",  NULL },
  { "n7", "next",    "n0",  NULL },
  { "n1", "blocked", "yes", NULL },
  { "n4", "blocked", "yes", NULL },
  { "n0", "self",    "n1",  NULL },
  { "n0", "self",    "n0",  NULL },
  { "n4", "self",    "n4",  NULL },
  { "n0", "color",   "red", NULL },
  { "n1", "color",   "red", NULL },
  { "n1", "color",   "blue", NULL },
  { "n1", "in",      "n2",  "g1" },
  { "n2", "in",      "n3",  "g1" },
  { "g1", "in",      "n4",  "g1" },
  { "n1", "in",      "n3",  "g2" },
  { "n3", "in",      "g2",  "g2" },
  { "g1", "in",      "n1",  "g2" },
  { "loop", "loop",  "n1",  NULL },
  { "n5", "loop",    "loop", NULL },
  { "n1", "loop",    "n2",  "g1" },
  { "same", "same",  "same", "g1" },
  { "n2", "loop",    "n2",  "g2" }
};

#define TRIPLES_COUNT (sizeof(test_data) / sizeof(test_data[0]))

static const char* const test_graphs[] = { "g1", "g2" };

#define GRAPHS_COUNT (sizeof(test_graphs) / sizeof(test_graphs[0]))


/* Expected rows are the names of the values separated by spaces with '-'
 * for unbound, each ending in a newline, in the order they are returned.
 */
static const struct {
  const char* name;
  const char* query;
  const char* expected;
} tests[] = {
  { "one pattern",
    "SELECT ?a ?b WHERE { ?a :next ?b }",
    "n0 n1\nn1 n2\nn1 n4\nn5 n6\nn2 n3\nn4 n3\nn7 n0\n" },
  { "join",
    "SELECT ?a ?b ?c WHERE { ?a :next ?b . ?b :next ?c }",
    "n0 n1 n2\nn0 n1 n4\nn1 n2 n3\nn1 n4 n3\nn7 n0 n1\n" },
  { "join in the other order",
    "SELECT ?a ?b ?c WHERE { ?b :next ?c . ?a :next ?b }",
    "n7 n0 n1\nn0 n1 n2\nn0 n1 n4\nn1 n2 n3\nn1 n4 n3\n" },
  { "join of three patterns",
    "SELECT ?a ?b ?c ?d WHERE { ?a :next ?b . ?b :next ?c . ?c :next ?d }",
    "n0 n1 n2 n3\nn0 n1 n4 n3\nn7 n0 n1 n2\nn7 n0 n1 n4\n" },
  { "join on a subject",
    "SELECT ?a ?b ?x WHERE { ?a :next ?b . ?a :color ?x }",
    "n0 n1 red\nn1 n2 red\nn1 n2 blue\nn1 n4 red\nn1 n4 blue\n" },
  { "join of three patterns on a subject",
    "SELECT ?a ?x ?b ?y WHERE { ?a :color ?x . ?a :next ?b . ?a :blocked "
    "?y }",
    "n1 red n2 yes\nn1 red n4 yes\nn1 blue n2 yes\nn1 blue n4 yes\n" },
  { "join on an unbound predicate",
    "SELECT ?a ?p ?b WHERE { ?a :color :red . ?a ?p ?b . ?b :blocked :yes "
    "}",
    "n0 next n1\nn0 self n1\nn1 next n4\n" },
  { "cartesian product",
    "SELECT ?a ?x ?c WHERE { ?a :color ?x . ?c :blocked ?y }",
    "n0 red n1\nn0 red n4\nn1 red n1\nn1 red n4\nn1 blue n1\nn1 blue n4\n" },
  { "cartesian product of three patterns",
    "SELECT ?a ?b ?c WHERE { ?a :blocked ?x . ?b :blocked ?y . ?c :color "
    ":red }",
    "n1 n1 n0\nn1 n1 n1\nn1 n4 n0\nn1 n4 n1\nn4 n1 n0\nn4 n1 n1\n"
    "n4 n4 n0\nn4 n4 n1\n" },
  { "join with constant patterns",
    "SELECT ?a ?b ?c WHERE { ?a :next ?b . ?c :self :n0 . ?c :self :n1 }",
    "n0 n1 n0\nn1 n2 n0\nn1 n4 n0\nn5 n6 n0\nn2 n3 n0\nn4 n3 n0\n"
    "n7 n0 n0\n" },
  { "same variable twice",
    "SELECT ?a WHERE { ?a :self ?a }",
    "n0\nn4\n" },
  { "same variable twice then join",
    "SELECT ?a ?b WHERE { ?a :self ?a . ?a :next ?b }",
    "n0 n1\nn4 n3\n" },
  { "join then same variable twice",
    "SELECT ?a ?b ?c WHERE { ?a :next ?b . ?c :self ?c }",
    "n0 n1 n0\nn0 n1 n4\nn1 n2 n0\nn1 n2 n4\nn1 n4 n0\nn1 n4 n4\n"
    "n5 n6 n0\nn5 n6 n4\nn2 n3 n0\nn2 n3 n4\nn4 n3 n0\nn4 n3 n4\n"
    "n7 n0 n0\nn7 n0 n4\n" },
  { "join of groups",
    "SELECT ?a ?b ?c WHERE { { ?a :next ?b } { ?b :next ?c } }",
    "n0 n1 n2\nn0 n1 n4\nn1 n2 n3\nn1 n4 n3\nn7 n0 n1\n" },
  { "join of groups with joins",
    "SELECT ?a ?b ?c ?x WHERE { { ?a :next ?b . ?b :next ?c } { ?b :next "
    "?c . ?b :color ?x } }",
    "n0 n1 n2 red\nn0 n1 n2 blue\nn0 n1 n4 red\nn0 n1 n4 blue\n"
    "n7 n0 n1 red\n" },
  { "join of a subquery",
    "SELECT ?a ?b ?c WHERE { ?a :next ?b { SELECT ?b ?c WHERE { ?b :next "
    "?c . ?c :next ?d } } }",
    "n0 n1 n2\nn0 n1 n4\nn7 n0 n1\nn7 n0 n1\n" },
  { "OPTIONAL",
    "SELECT ?a ?b ?x WHERE { ?a :next ?b OPTIONAL { ?b :blocked ?x } }",
    "n0 n1 yes\nn1 n2 -\nn1 n4 yes\nn5 n6 -\nn2 n3 -\nn4 n3 -\nn7 n0 -\n" },
  { "OPTIONAL with a join",
    "SELECT ?a ?b ?c ?d WHERE { ?a :next ?b OPTIONAL { ?b :next ?c . ?c "
    ":next ?d } }",
    "n0 n1 n2 n3\nn0 n1 n4 n3\nn1 n2 - -\nn1 n4 - -\nn5 n6 - -\n"
    "n2 n3 - -\nn4 n3 - -\nn7 n0 n1 n2\nn7 n0 n1 n4\n" },
  { "UNION",
    "SELECT ?a ?b WHERE { { ?a :next ?b } UNION { ?a :self ?b } }",
    "n0 n1\nn1 n2\nn1 n4\nn5 n6\nn2 n3\nn4 n3\nn7 n0\nn0 n1\nn0 n0\n"
    "n4 n4\n" },
  { "UNION of joins",
    "SELECT ?a ?b ?c WHERE { { ?a :next ?b . ?b :next ?c } UNION { ?a "
    ":self ?b . ?b :color ?c } }",
    "n0 n1 n2\nn0 n1 n4\nn1 n2 n3\nn1 n4 n3\nn7 n0 n1\nn0 n1 red\n"
    "n0 n1 blue\nn0 n0 red\n" },
  { "MINUS",
    "SELECT ?a ?b WHERE { ?a :next ?b MINUS { ?a :blocked ?x } }",
    "n0 n1\nn5 n6\nn2 n3\nn7 n0\n" },
  { "MINUS with a join",
    "SELECT ?a ?b WHERE { ?a :next ?b MINUS { ?a :next ?c . ?c :next ?d } "
    "}",
    "n5 n6\nn2 n3\nn4 n3\n" },
  { "EXISTS",
    "SELECT ?a ?b WHERE { ?a :next ?b FILTER EXISTS { ?b :next ?c } }",
    "n0 n1\nn1 n2\nn1 n4\nn7 n0\n" },
  { "EXISTS with a join",
    "SELECT ?a ?b WHERE { ?a :next ?b FILTER EXISTS { ?b :next ?c . ?c "
    ":next ?d } }",
    "n0 n1\nn7 n0\n" },
  { "NOT EXISTS",
    "SELECT ?a ?b WHERE { ?a :next ?b FILTER NOT EXISTS { ?b :next ?c } }",
    "n5 n6\nn2 n3\nn4 n3\n" },
  { "NOT EXISTS with a join",
    "SELECT ?a ?b WHERE { ?a :next ?b FILTER NOT EXISTS { ?b :next ?c . ?c "
    ":next ?d } }",
    "n1 n2\nn1 n4\nn5 n6\nn2 n3\nn4 n3\n" },
  { "EXISTS with the same variable twice",
    "SELECT ?a WHERE { ?a :blocked ?x FILTER EXISTS { ?z :self ?z } }",
    "n1\nn4\n" },
  { "EXISTS with the same variable twice and no match",
    "SELECT ?a WHERE { ?a :blocked ?x FILTER EXISTS { ?z :next ?z } }",
    "" },
  { "NOT EXISTS with the same variable twice",
    "SELECT ?a WHERE { ?a :blocked ?x FILTER NOT EXISTS { ?z :self ?z } }",
    "" },
  { "NOT EXISTS with the same variable twice and no match",
    "SELECT ?a WHERE { ?a :blocked ?x FILTER NOT EXISTS { ?z :next ?z } }",
    "n1\nn4\n" },
  { "EXISTS with the same subject and predicate",
    "SELECT ?a ?b WHERE { ?a :next ?b FILTER EXISTS { ?z ?z ?b } }",
    "n0 n1\n" },
  { "EXISTS with the same predicate and object",
    "SELECT ?a ?b WHERE { ?a :next ?b FILTER EXISTS { ?a ?z ?z } }",
    "n5 n6\n" },
  { "EXISTS with the same variable three times",
    "SELECT ?g ?a WHERE { GRAPH ?g { ?a :loop ?b FILTER EXISTS { ?z ?z ?z } "
    "} }",
    "g1 n1\n" },
  { "EXISTS with the same variable bound outside",
    "SELECT ?a ?b WHERE { ?a :next ?b FILTER EXISTS { ?b :self ?b } }",
    "n1 n4\nn7 n0\n" },
  { "EXISTS with the same variable twice in GRAPH",
    "SELECT ?g ?a WHERE { GRAPH ?g { ?a :loop ?b FILTER EXISTS { ?z :loop "
    "?z } } }",
    "g2 n2\n" },
  { "NOT EXISTS with the same variable twice in GRAPH",
    "SELECT ?g ?a WHERE { GRAPH ?g { ?a :loop ?b FILTER NOT EXISTS { ?z "
    ":loop ?z } } }",
    "g1 n1\n" },
  { "EXISTS with the same variable twice then used again",
    "SELECT ?a WHERE { ?a :blocked ?x FILTER EXISTS { ?z :self ?z } FILTER "
    "EXISTS { ?z :color :blue } }",
    "n1\nn4\n" },
  { "GRAPH",
    "SELECT ?g ?a ?b WHERE { GRAPH ?g { ?a :in ?b } }",
    "g1 n1 n2\ng1 n2 n3\ng1 g1 n4\ng2 n1 n3\ng2 n3 g2\ng2 g1 n1\n" },
  { "GRAPH with a join",
    "SELECT ?g ?a ?b ?c WHERE { GRAPH ?g { ?a :in ?b . ?b :in ?c } }",
    "g1 n1 n2 n3\ng2 n1 n3 g2\ng2 g1 n1 n3\n" },
  { "GRAPH with the graph as subject",
    "SELECT ?g ?b WHERE { GRAPH ?g { ?g :in ?b } }",
    "g1 n4\n" },
  { "GRAPH joined on the graph",
    "SELECT ?g ?a ?b ?c WHERE { GRAPH ?g { ?a :in ?b } GRAPH ?g { ?b :in "
    "?c } }",
    "g1 n1 n2 n3\ng2 n1 n3 g2\ng2 g1 n1 n3\n" },
  { "GRAPH with a fixed graph",
    "SELECT ?a ?b ?c WHERE { ?a :next ?b GRAPH :g1 { ?b :in ?c } }",
    "n0 n1 n2\nn1 n2 n3\n" },
  { "three patterns then OPTIONAL",
    "SELECT ?a ?c ?x WHERE { ?a :next ?b . ?c :blocked ?y . ?a :color ?x "
    "OPTIONAL { ?a :self ?d } }",
    "n0 n1 red\nn0 n1 red\nn0 n4 red\nn0 n4 red\nn1 n1 red\nn1 n1 blue\n"
    "n1 n4 red\nn1 n4 blue\nn1 n1 red\nn1 n1 blue\nn1 n4 red\n"
    "n1 n4 blue\n" },
  { "three patterns joined with a UNION",
    "SELECT ?a ?c ?x WHERE { ?a :next ?b . ?c :blocked ?y . ?a :color ?x { "
    "?a :self ?d } UNION { ?c :self ?a } }",
    "n0 n1 red\nn0 n1 red\nn0 n4 red\nn0 n4 red\n" }
};

#define TESTS_COUNT (sizeof(tests) / sizeof(tests[0]))


/* The triples, shared by all queries */
typedef struct {
  /* the graph name is NULL in the default graph */
  rasqal_literal* terms[TRIPLES_COUNT][4];
} test_store;


/* User data for one triples source */
typedef struct {
  test_store* store;
} test_source;


/* User data for matching one triple pattern */
typedef struct {
  test_store* store;
  /* terms to match, or NULL to match anything */
  rasqal_literal* match[4];
  /* current triple; TRIPLES_COUNT at the end */
  size_t index;
} test_match;


static int
test_term_equals(rasqal_literal* l1, rasqal_literal* l2)
{
  int error = 0;

  return rasqal_literal_equals_flags(l1, l2, RASQAL_COMPARE_RDF, &error) &&
         !error;
}


/* Move to the first matching triple at or after the current one */
static void
test_match_find(test_match* tm)
{
  for(; tm->index < TRIPLES_COUNT; tm->index++) {
    int i;

    for(i = 0; i < 4; i++) {
      rasqal_literal* l = tm->store->terms[tm->index][i];

      if(tm->match[i] && (!l || !test_term_equals(tm->match[i], l)))
        break;
    }
    if(i == 4)
      return;
  }
}


static rasqal_triple_parts
test_bind_match(rasqal_triples_match* rtm, void *user_data,
                rasqal_variable *bindings[4], rasqal_triple_parts parts)
{
  static const rasqal_triple_parts part_flags[4] = {
    RASQAL_TRIPLE_SUBJECT, RASQAL_TRIPLE_PREDICATE, RASQAL_TRIPLE_OBJECT,
    RASQAL_TRIPLE_ORIGIN
  };
  test_match* tm = (test_match*)user_data;
  rasqal_literal** terms = tm->store->terms[tm->index];
  int result = 0;
  int i;

  for(i = 0; i < 4; i++) {
    int j;

    if(!bindings[i] || !(parts & part_flags[i]))
      continue;

    /* A variable used twice must have the same value */
    for(j = 0; j < i; j++) {
      if(bindings[j] == bindings[i])
        break;
    }
    if(j < i) {
      if(!terms[i] || !test_term_equals(terms[i], terms[j]))
        return RASQAL_TRIPLE_NONE;
      continue;
    }

    rasqal_variable_set_value(bindings[i],
                              rasqal_new_literal_from_literal(terms[i]));
    result |= (int)part_flags[i];
  }

  return (rasqal_triple_parts)result;
}


static void
test_next_match(rasqal_triples_match* rtm, void *user_data)
{
  test_match* tm = (test_match*)user_data;

  if(tm->index < TRIPLES_COUNT) {
    tm->index++;
    test_match_find(tm);
  }
}


static int
test_is_end(rasqal_triples_match* rtm, void *user_data)
{
  return ((test_match*)user_data)->index >= TRIPLES_COUNT;
}


static void
test_finish_match(rasqal_triples_match* rtm, void *user_data)
{
  int i;

  if(!user_data)
    return;

  for(i = 0; i < 4; i++) {
    if(((test_match*)user_data)->match[i])
      rasqal_free_literal(((test_match*)user_data)->match[i]);
  }
  RASQAL_FREE(test_match*, user_data);
}


static int
test_init_triples_match(rasqal_triples_match* rtm, rasqal_triples_source* rts,
                        void *user_data, rasqal_triple_meta *m,
                        rasqal_triple *t)
{
  rasqal_literal* terms[4];
  test_match* tm;
  int i;

  rtm->bind_match = test_bind_match;
  rtm->next_match = test_next_match;
  rtm->is_end = test_is_end;
  rtm->finish = test_finish_match;

  tm = RASQAL_CALLOC(test_match*, 1, sizeof(*tm));
  if(!tm)
    return 1;
  rtm->user_data = tm;
  tm->store = ((test_source*)user_data)->store;

  terms[0] = t->subject;
  terms[1] = t->predicate;
  terms[2] = t->object;
  terms[3] = t->origin;
  for(i = 0; i < 4; i++) {
    rasqal_variable* v = NULL;

    if(terms[i])
      v = rasqal_literal_as_variable(terms[i]);

    m->bindings[i] = v;
    /* Like librdf, match the value of any variable that has one without
     * looking at m->parts
     */
    if(!v)
      /* NULL when there is no graph */
      tm->match[i] = rasqal_new_literal_from_literal(terms[i]);
    else if(v->value)
      tm->match[i] = rasqal_new_literal_from_literal(v->value);
  }

  test_match_find(tm);

  return 0;
}


static int
test_triple_present(rasqal_triples_source* rts, void *user_data,
                    rasqal_triple *t)
{
  test_match tm;

  tm.store = ((test_source*)user_data)->store;
  tm.match[0] = t->subject;
  tm.match[1] = t->predicate;
  tm.match[2] = t->object;
  tm.match[3] = t->origin;
  tm.index = 0;
  test_match_find(&tm);

  return tm.index < TRIPLES_COUNT;
}


static void
test_free_triples_source(void *user_data)
{
}


static int
test_new_triples_source(rasqal_query* query, void *factory_user_data,
                        void *user_data, rasqal_triples_source* rts)
{
  ((test_source*)user_data)->store = (test_store*)factory_user_data;

  rts->version = 1;
  rts->init_triples_match = test_init_triples_match;
  rts->triple_present = test_triple_present;
  rts->free_triples_source = test_free_triples_source;

  return 0;
}


static int
test_register_factory(rasqal_triples_source_factory *factory)
{
  factory->version = 1;
  factory->user_data_size = sizeof(test_source);
  factory->new_triples_source = test_new_triples_source;

  return 0;
}


static void
test_store_clear(test_store* store)
{
  size_t i;
  int j;

  for(i = 0; i < TRIPLES_COUNT; i++) {
    for(j = 0; j < 4; j++) {
      if(store->terms[i][j])
        rasqal_free_literal(store->terms[i][j]);
    }
  }
}


static raptor_uri*
test_new_uri(rasqal_world* world, const char* name)
{
  char buffer[64];

  snprintf(buffer, sizeof(buffer), "%s%s", NS, name);
  return raptor_new_uri(rasqal_world_get_raptor(world),
                        (const unsigned char*)buffer);
}


static int
test_store_init(test_store* store, rasqal_world* world)
{
  size_t i;
  int j;

  memset(store, 0, sizeof(*store));

  for(i = 0; i < TRIPLES_COUNT; i++) {
    for(j = 0; j < 4; j++) {
      raptor_uri* uri;

      if(!test_data[i][j])
        continue;

      uri = test_new_uri(world, test_data[i][j]);
      if(!uri)
        return 1;
      /* takes ownership of uri */
      store->terms[i][j] = rasqal_new_uri_literal(world, uri);
      if(!store->terms[i][j])
        return 1;
    }
  }

  return 0;
}


/* Append the current row to the rows string. Returns non-0 on failure */
static int
append_row(char* rows, rasqal_query_results* results)
{
  int count = rasqal_query_results_get_bindings_count(results);
  int i;

  for(i = 0; i < count; i++) {
    rasqal_literal* l = rasqal_query_results_get_binding_value(results, i);
    const char* value = "-";
    size_t len = strlen(rows);

    if(l) {
      value = (const char*)rasqal_literal_as_string(l);
      if(!value)
        return 1;
      if(!strncmp(value, NS, strlen(NS)))
        value += strlen(NS);
    }

    if(len + strlen(value) + 2 > ROWS_SIZE)
      return 1;
    snprintf(rows + len, ROWS_SIZE - len, "%s%c", value,
             (i == count - 1) ? '\n' : ' ');
  }

  return 0;
}


/* Add the named graphs so that GRAPH ?g can use them */
static int
add_graphs(rasqal_world* world, rasqal_query* query)
{
  size_t i;

  for(i = 0; i < GRAPHS_COUNT; i++) {
    raptor_uri* uri = test_new_uri(world, test_graphs[i]);
    rasqal_data_graph* dg;

    if(!uri)
      return 1;
    dg = rasqal_new_data_graph_from_uri(world, uri, uri,
                                        RASQAL_DATA_GRAPH_NAMED,
                                        NULL, NULL, NULL);
    raptor_free_uri(uri);
    if(!dg || rasqal_query_add_data_graph(query, dg))
      return 1;
  }

  return 0;
}


/* Execute a prepared query and check the rows. Returns non-0 on failure */
static int
check_rows(rasqal_query* query, const char* program, const char* name,
           const char* expected)
{
  rasqal_query_results* results;
  char rows[ROWS_SIZE];
  int rc = 1;

  rows[0] = '\0';

  results = rasqal_query_execute(query);
  if(!results) {
    fprintf(stderr, "%s: %s: failed to execute query\n", program, name);
    return 1;
  }

  while(!rasqal_query_results_finished(results)) {
    if(append_row(rows, results)) {
      fprintf(stderr, "%s: %s: failed to read a row\n", program, name);
      goto tidy;
    }
    rasqal_query_results_next(results);
  }

  if(strcmp(rows, expected)) {
    fprintf(stderr, "%s: %s: FAILED - returned rows\n%sexpected rows\n%s",
            program, name, rows, expected);
    goto tidy;
  }

  rc = 0;

  tidy:
  rasqal_free_query_results(results);

  return rc;
}


/* Returns non-0 on failure */
static int
run_test(rasqal_world* world, const char* program, size_t test_index)
{
  const char* name = tests[test_index].name;
  rasqal_query* query;
  char query_string[512];
  int rc = 1;
  int i;

  snprintf(query_string, sizeof(query_string), "%s%s", PREFIX,
           tests[test_index].query);

  query = rasqal_new_query(world, "sparql", NULL);
  if(!query ||
     rasqal_query_prepare(query, (const unsigned char*)query_string, NULL) ||
     add_graphs(world, query)) {
    fprintf(stderr, "%s: %s: failed to prepare query\n", program, name);
    goto tidy;
  }

  /* The first execution must not leave values that change the second */
  for(i = 0; i < 2; i++) {
    if(check_rows(query, program, name, tests[test_index].expected))
      goto tidy;
  }

  printf("%s: %s: OK\n", program, name);
  rc = 0;

  tidy:
  if(query)
    rasqal_free_query(query);

  return rc;
}


int
main(int argc, char **argv)
{
  const char *program = rasqal_basename(argv[0]);
  rasqal_world* world;
  test_store store;
  int failures = 0;
  size_t i;

  world = rasqal_new_world();
  if(!world || rasqal_world_open(world)) {
    fprintf(stderr, "%s: rasqal_world init failed\n", program);
    if(world)
      rasqal_free_world(world);
    return 1;
  }

  if(test_store_init(&store, world) ||
     rasqal_set_triples_source_factory(world, test_register_factory, &store)) {
    fprintf(stderr, "%s: triples source init failed\n", program);
    failures++;
  } else {
    for(i = 0; i < TESTS_COUNT; i++)
      failures += run_test(world, program, i);
  }

  test_store_clear(&store);
  rasqal_free_world(world);

  if(failures)
    fprintf(stderr, "%s: %d tests FAILED\n", program, failures);

  return failures;
}

#endif
