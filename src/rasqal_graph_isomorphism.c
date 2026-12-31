/*
 * rasqal_graph_isomorphism.c - RDF graph isomorphism
 *
 * Copyright (C) 2025-2026, David Beckett http://www.dajobe.org/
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

#ifdef WIN32
#include <win32_rasqal_config.h>
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef HAVE_STRINGS_H
#include <strings.h>
#endif
#include <time.h>

#include "rasqal.h"
#include "rasqal_internal.h"
#include "rasqal_graph_isomorphism.h"

#ifndef STANDALONE

/* A graph is a set of triples. The set owns the statements, including
 * the terms referenced by the blank node index and its incident arcs. */
typedef struct {
  raptor_avltree* triples;
  raptor_avltree* labels;
  raptor_sequence* nodes;
} rasqal_graph;


typedef struct rasqal_graph_node_s rasqal_graph_node;

struct rasqal_graph_node_s {
  raptor_term* term;
  raptor_sequence* arcs;
  rasqal_graph_node* match;
  int queued;
  int component_start;
  int start;
  int end;
  int next;
};


typedef struct {
  raptor_statement* triple;
  rasqal_graph_node* neighbor;
  int outgoing;
} rasqal_graph_arc;


static void
rasqal_graph_free_statement(void* data)
{
  raptor_free_statement((raptor_statement*)data);
}


static void
rasqal_graph_free_arc(void* data)
{
  RASQAL_FREE(rasqal_graph_arc, data);
}


static void
rasqal_graph_free_node(void* data)
{
  rasqal_graph_node* node = (rasqal_graph_node*)data;

  if(node->arcs)
    raptor_free_sequence(node->arcs);
  RASQAL_FREE(rasqal_graph_node, node);
}


static void
rasqal_graph_clear(rasqal_graph* graph)
{
  if(graph->nodes)
    raptor_free_sequence(graph->nodes);
  if(graph->labels)
    raptor_free_avltree(graph->labels);
  if(graph->triples)
    raptor_free_avltree(graph->triples);
}


/* Older Raptor versions compare literal strings up to the first NUL
 * and language tags case-sensitively. Use the counted lexical form. */
static int
rasqal_graph_compare_object(const raptor_term* a, const raptor_term* b)
{
  const raptor_term_literal_value* x;
  const raptor_term_literal_value* y;
  int rc;

  if(a->type != RAPTOR_TERM_TYPE_LITERAL || b->type != RAPTOR_TERM_TYPE_LITERAL)
    return raptor_term_compare(a, b);

  x = &a->value.literal;
  y = &b->value.literal;
  if(x->string_len != y->string_len)
    return x->string_len < y->string_len ? -1 : 1;
  rc = memcmp(x->string, y->string, x->string_len);
  if(rc)
    return rc;
  if(x->language && y->language) {
    rc = rasqal_strcasecmp((const char*)x->language, (const char*)y->language);
    if(rc)
      return rc;
  } else if(x->language || y->language)
    return x->language ? 1 : -1;
  if(!x->datatype || !y->datatype)
    return !!x->datatype - !!y->datatype;
  return raptor_uri_compare(x->datatype, y->datatype);
}


static int
rasqal_graph_compare_triples(const void* left, const void* right)
{
  const raptor_statement* a = (const raptor_statement*)left;
  const raptor_statement* b = (const raptor_statement*)right;
  int rc = raptor_term_compare(a->subject, b->subject);

  if(!rc)
    rc = raptor_term_compare(a->predicate, b->predicate);
  return rc ? rc : rasqal_graph_compare_object(a->object, b->object);
}


static int
rasqal_graph_compare_labels(const void* left, const void* right)
{
  const rasqal_graph_node* a = (const rasqal_graph_node*)left;
  const rasqal_graph_node* b = (const rasqal_graph_node*)right;

  return raptor_term_compare(a->term, b->term);
}


static rasqal_graph_node*
rasqal_graph_get_node(rasqal_graph* graph, raptor_term* term)
{
  rasqal_graph_node key;
  rasqal_graph_node* node;

  key.term = term;
  node = (rasqal_graph_node*)raptor_avltree_search(graph->labels, &key);
  if(node)
    return node;

  node = RASQAL_CALLOC(rasqal_graph_node*, 1, sizeof(*node));
  if(!node)
    return NULL;
  node->term = term;
  node->arcs = raptor_new_sequence(rasqal_graph_free_arc, NULL);
  if(!node->arcs) {
    rasqal_graph_free_node(node);
    return NULL;
  }
  if(raptor_avltree_add(graph->labels, node) ||
     raptor_sequence_push(graph->nodes, node))
    return NULL;
  return node;
}


static int
rasqal_graph_add_arc(rasqal_graph_node* node, raptor_statement* triple,
                     rasqal_graph_node* neighbor, int outgoing)
{
  rasqal_graph_arc* arc = RASQAL_MALLOC(rasqal_graph_arc*, sizeof(*arc));

  if(!arc)
    return 1;
  arc->triple = triple;
  arc->neighbor = neighbor;
  arc->outgoing = outgoing;
  return raptor_sequence_push(node->arcs, arc);
}


static int
rasqal_graph_index_triple(int depth, void* data, void* user_data)
{
  rasqal_graph* graph = (rasqal_graph*)user_data;
  raptor_statement* st = (raptor_statement*)data;
  rasqal_graph_node* s = NULL;
  rasqal_graph_node* o = NULL;

  if(st->subject->type == RAPTOR_TERM_TYPE_BLANK) {
    s = rasqal_graph_get_node(graph, st->subject);
    if(!s)
      return 0;
  }
  if(st->object->type == RAPTOR_TERM_TYPE_BLANK) {
    o = rasqal_graph_get_node(graph, st->object);
    if(!o)
      return 0;
  }
  if(s && rasqal_graph_add_arc(s, st, o, 1))
    return 0;
  if(o && rasqal_graph_add_arc(o, st, s, 0))
    return 0;
  return 1;
}


static int
rasqal_graph_check_ground(int depth, void* data, void* user_data)
{
  raptor_statement* st = (raptor_statement*)data;

  return st->subject->type == RAPTOR_TERM_TYPE_BLANK ||
         st->object->type == RAPTOR_TERM_TYPE_BLANK ||
         raptor_avltree_search((raptor_avltree*)user_data, st) != NULL;
}


/* A node signature is its sorted list of arcs, ignoring the identity
 * of blank neighbors. Equal signatures only identify possible matches. */
static int
rasqal_graph_compare_arcs(const void* left, const void* right)
{
  const rasqal_graph_arc* a = *(rasqal_graph_arc* const*)left;
  const rasqal_graph_arc* b = *(rasqal_graph_arc* const*)right;
  int rc;

  if(a->outgoing != b->outgoing)
    return a->outgoing - b->outgoing;
  rc = raptor_term_compare(a->triple->predicate, b->triple->predicate);
  if(rc)
    return rc;
  if(a->neighbor || b->neighbor)
    return !!a->neighbor - !!b->neighbor;
  if(a->outgoing)
    return rasqal_graph_compare_object(a->triple->object, b->triple->object);
  return raptor_term_compare(a->triple->subject, b->triple->subject);
}


static int
rasqal_graph_compare_nodes(const void* left, const void* right)
{
  const rasqal_graph_node* a = *(rasqal_graph_node* const*)left;
  const rasqal_graph_node* b = *(rasqal_graph_node* const*)right;
  int count = raptor_sequence_size(a->arcs);
  int rc = count - raptor_sequence_size(b->arcs);
  int i;

  for(i = 0; !rc && i < count; i++) {
    rasqal_graph_arc* x = (rasqal_graph_arc*)raptor_sequence_get_at(a->arcs, i);
    rasqal_graph_arc* y = (rasqal_graph_arc*)raptor_sequence_get_at(b->arcs, i);
    rc = rasqal_graph_compare_arcs(&x, &y);
  }
  return rc;
}


static rasqal_graph_node*
rasqal_graph_node_at(rasqal_graph* graph, int i)
{
  return (rasqal_graph_node*)raptor_sequence_get_at(graph->nodes, i);
}


static int
rasqal_graph_read(rasqal_graph* graph, rasqal_query_results* results)
{
  int i;

  graph->triples = raptor_new_avltree(rasqal_graph_compare_triples,
                                      rasqal_graph_free_statement, 0);
  graph->labels = raptor_new_avltree(rasqal_graph_compare_labels,
                                     rasqal_graph_free_node, 0);
  graph->nodes = raptor_new_sequence(NULL, NULL);
  if(!graph->triples || !graph->labels || !graph->nodes ||
     rasqal_query_results_collect_graph(results, graph->triples) ||
     !raptor_avltree_visit(graph->triples, rasqal_graph_index_triple, graph))
    return 1;

  for(i = 0; i < raptor_sequence_size(graph->nodes); i++)
    raptor_sequence_sort(rasqal_graph_node_at(graph, i)->arcs,
                         rasqal_graph_compare_arcs);
  raptor_sequence_sort(graph->nodes, rasqal_graph_compare_nodes);
  return 0;
}


/* Check each edge as soon as both endpoints are mapped, including loops.
 * The node signatures already account for all edges with one blank end. */
static int
rasqal_graph_edges_match(rasqal_graph_node* node, rasqal_graph* target)
{
  int i;

  for(i = 0; i < raptor_sequence_size(node->arcs); i++) {
    rasqal_graph_arc* arc;
    raptor_statement key;
    raptor_term* other;

    arc = (rasqal_graph_arc*)raptor_sequence_get_at(node->arcs, i);
    if(!arc->neighbor || !arc->neighbor->match)
      continue;
    other = arc->neighbor->match->term;
    key.subject = arc->outgoing ? node->match->term : other;
    key.predicate = arc->triple->predicate;
    key.object = arc->outgoing ? other : node->match->term;
    if(!raptor_avltree_search(target->triples, &key))
      return 0;
  }
  return 1;
}


/* Partition both sorted lists into identical ranges of candidates. */
static int
rasqal_graph_partition(rasqal_graph* a, rasqal_graph* b, int count)
{
  int i, start, end;

  for(start = 0; start < count; start = end) {
    rasqal_graph_node* first = rasqal_graph_node_at(a, start);
    for(end = start; end < count; end++) {
      rasqal_graph_node* x = rasqal_graph_node_at(a, end);
      rasqal_graph_node* y = rasqal_graph_node_at(b, end);
      if(rasqal_graph_compare_nodes(&x, &y))
        return 0;
      if(rasqal_graph_compare_nodes(&first, &x))
        break;
    }
    for(i = start; i < end; i++) {
      rasqal_graph_node* x = rasqal_graph_node_at(a, i);
      x->next = x->start = start;
      x->end = end;
    }
  }

  return 1;
}


/* Search connected nodes together so that a wrong choice can be rejected
 * before trying permutations of the rest of the graph. */
static void
rasqal_graph_order(rasqal_graph* a, rasqal_graph_node** order, int count)
{
  int i, head = 0, tail = 0;

  for(i = 0; i < count; i++) {
    rasqal_graph_node* root = rasqal_graph_node_at(a, i);
    if(root->queued)
      continue;
    root->component_start = 1;
    root->queued = 1;
    order[tail++] = root;
    while(head < tail) {
      rasqal_graph_node* x = order[head++];
      int j;
      for(j = 0; j < raptor_sequence_size(x->arcs); j++) {
        rasqal_graph_arc* arc;
        arc = (rasqal_graph_arc*)raptor_sequence_get_at(x->arcs, j);
        if(arc->neighbor && !arc->neighbor->queued) {
          arc->neighbor->queued = 1;
          order[tail++] = arc->neighbor;
        }
      }
    }
  }
}


/* Iterative backtracking. Each side records its partner so the mapping
 * is one-to-one. Equal set sizes and inclusion then imply equality. */
static int
rasqal_graph_match(rasqal_graph* a, rasqal_graph* b, int max_seconds)
{
  int count = raptor_sequence_size(a->nodes);
  rasqal_graph_node** order;
  int i = 0;
  int result = 0;
  clock_t begun;

  if(count < 0)
    return -1;
  if(count != raptor_sequence_size(b->nodes) ||
     raptor_avltree_size(a->triples) != raptor_avltree_size(b->triples) ||
     !raptor_avltree_visit(a->triples, rasqal_graph_check_ground, b->triples))
    return 0;
  if(!count)
    return 1;
  if(!rasqal_graph_partition(a, b, count))
    return 0;

  order = RASQAL_CALLOC(rasqal_graph_node**, RASQAL_GOOD_CAST(size_t, count),
                        sizeof(*order));
  if(!order)
    return -1;
  rasqal_graph_order(a, order, count);
  begun = clock();
  while(i < count) {
    rasqal_graph_node* x = order[i];

    if(max_seconds > 0 && (clock() - begun) / CLOCKS_PER_SEC >= max_seconds) {
      result = -1;
      goto cleanup;
    }
    if(x->match) {
      x->match->match = NULL;
      x->match = NULL;
    }
    while(x->next < x->end) {
      rasqal_graph_node* y = rasqal_graph_node_at(b, x->next++);
      if(y->match)
        continue;
      x->match = y;
      if(rasqal_graph_edges_match(x, b)) {
        y->match = x;
        break;
      }
      x->match = NULL;
    }
    if(x->match)
      i++;
    else {
      /* A fully matched component has no edges to other blank nodes
       * on either side. Swapping it with an identical component cannot
       * change whether the remaining components match. */
      if(x->component_start)
        goto cleanup;
      x->next = x->start;
      i--;
    }
  }
  result = 1;

  cleanup:
  RASQAL_FREE(rasqal_graph_node**, order);
  return result;
}


int
rasqal_graph_isomorphic(rasqal_query_results* first,
                        rasqal_query_results* second, int max_seconds)
{
  rasqal_graph a = { NULL, NULL, NULL };
  rasqal_graph b = { NULL, NULL, NULL };
  int result = -1;

  if(!first || !second)
    return -1;
  if(!rasqal_graph_read(&a, first)) {
    if(first == second)
      result = 1;
    else if(!rasqal_graph_read(&b, second))
      result = rasqal_graph_match(&a, &b, max_seconds);
  }

  rasqal_graph_clear(&b);
  rasqal_graph_clear(&a);
  return result;
}


#else /* STANDALONE */

/* A second comparison should succeed for stored graphs and fail for
 * consumed streams. */
static int
check_graphs(rasqal_world* world, const char* name, rasqal_query_results* first,
             rasqal_query_results* second, int expected, int stored)
{
  rasqal_query_results_compare* compare;
  int pass;
  int failed = 0;

  if(!first || !second)
    return 1;
  compare = rasqal_new_query_results_compare(world, first, second);
  if(!compare)
    return 1;
  for(pass = 0; pass < 2; pass++) {
    rasqal_query_results_compare_result* result;
    result = rasqal_query_results_compare_execute(compare);
    if(pass && !stored) {
      if(result) {
        fprintf(stderr, "%s: accepted a consumed graph stream\n", name);
        failed = 1;
      }
    } else if(!result || result->equal != expected) {
      fprintf(stderr, "%s (pass %d): expected %d, got %d\n", name, pass + 1,
              expected, result ? result->equal : -1);
      failed = 1;
    }
    if(result)
      rasqal_free_query_results_compare_result(result);
  }
  rasqal_free_query_results_compare(compare);
  return failed;
}


static int
check_pair(rasqal_world* world, raptor_uri* base, const char* name,
           const char* a, const char* b, int expected)
{
  rasqal_query_results* first;
  rasqal_query_results* second;
  int failed;

  first = rasqal_new_query_results_from_string(world, RASQAL_QUERY_RESULTS_GRAPH,
                                               base, a, 0);
  second = rasqal_new_query_results_from_string(world, RASQAL_QUERY_RESULTS_GRAPH,
                                                base, b, 0);
  failed = check_graphs(world, name, first, second, expected, 1);
  failed |= check_graphs(world, name, second, first, expected, 1);
  if(first)
    rasqal_free_query_results(first);
  if(second)
    rasqal_free_query_results(second);
  return failed;
}


static int
check_construct(rasqal_world* world, raptor_uri* base, int stored, int equal)
{
  const unsigned char* text = (const unsigned char*)
    "CONSTRUCT { <urn:s> <urn:p> ?x } WHERE { VALUES ?x { 'a' 'b' } }";
  const char* graph = equal ? "<urn:s> <urn:p> 'b', 'a' ."
                            : "<urn:s> <urn:p> 'c', 'b' .";
  rasqal_query* query = rasqal_new_query(world, "sparql", NULL);
  rasqal_query_results* actual = NULL;
  rasqal_query_results* expected = NULL;
  int failed = 1;

  if(!query || rasqal_query_prepare(query, text, base))
    goto cleanup;
  rasqal_query_set_store_results(query, stored);
  actual = rasqal_query_execute(query);
  expected = rasqal_new_query_results_from_string(world,
      RASQAL_QUERY_RESULTS_GRAPH, base, graph, 0);
  failed = check_graphs(world, stored ? "stored CONSTRUCT" : "streaming CONSTRUCT",
                        actual, expected, equal, stored);

  cleanup:
  if(actual)
    rasqal_free_query_results(actual);
  if(expected)
    rasqal_free_query_results(expected);
  if(query)
    rasqal_free_query(query);
  return failed;
}


int
main(int argc, char** argv)
{
  static const struct {
    const char* name;
    const char* a;
    const char* b;
    int equal;
  } cases[] = {
    { "empty", "", "", 1 },
    { "missing", "<s> <p> 'a' .", "", 0 },
    { "ground", "<s> <p> 'a' .", "<s> <p> 'b' .", 0 },
    { "language", "<s> <p> 'a'@en .", "<s> <p> 'a'@fr .", 0 },
    { "language case", "<s> <p> 'a'@en .", "<s> <p> 'a'@EN .", 1 },
    { "datatype", "<s> <p> '1'^^<d> .", "<s> <p> '1'^^<e> .", 0 },
    { "set", "<s> <p> 'a', 'a', 'b' .", "<s> <p> 'b', 'a' .", 1 },
    { "renamed and reordered", "_:a <p> 'x', _:b . _:b <q> _:a .",
      "_:c <q> _:d . _:d <p> _:c, 'x', 'x' .", 1 },
    { "different predicates", "_:a <p> _:b .", "_:b <q> _:a .", 0 },
    { "mixed ground and blank", "<s> <p> 'a' . _:x <q> 'c' .",
      "_:y <q> 'c' . <s> <p> 'b' .", 0 },
    { "loop", "_:a <p> _:a .", "_:b <p> _:b .", 1 },
    { "shared blank", "<s> <p> _:a, _:b . _:a <q> _:a .",
      "<s> <p> _:x, _:y . _:x <q> _:y .", 0 },
    { "anchored blanks", "_:a <p> 'x' . _:b <p> 'y' . _:a <q> _:b .",
      "_:a <p> 'x' . _:b <p> 'y' . _:b <q> _:a .", 0 },
    { "one ring versus two triangles",
      "_:a <p> _:b . _:b <p> _:c . _:c <p> _:d . "
      "_:d <p> _:e . _:e <p> _:f . _:f <p> _:a .",
      "_:a <p> _:b . _:b <p> _:c . _:c <p> _:a . "
      "_:d <p> _:e . _:e <p> _:f . _:f <p> _:d .", 0 },
    { "backtracking",
      "_:a <p> _:b . _:b <p> _:a . _:c <p> _:d . _:d <p> _:e . _:e <p> _:c .",
      "_:a <p> _:b . _:b <p> _:c . _:c <p> _:a . _:d <p> _:e . _:e <p> _:d .", 1 }
  };
  rasqal_world* world = rasqal_new_world();
  raptor_uri* base;
  int failures = 0;
  size_t i;
  static char graph[32000];
  size_t length = 0;

  if(!world)
    return 1;
  if(rasqal_world_open(world)) {
    rasqal_free_world(world);
    return 1;
  }
  base = raptor_new_uri(rasqal_world_get_raptor(world),
                        (const unsigned char*)"http://example.org/");
  if(!base) {
    rasqal_free_world(world);
    return 1;
  }

  for(i = 0; i < sizeof(cases) / sizeof(cases[0]); i++)
    failures += check_pair(world, base, cases[i].name, cases[i].a,
                           cases[i].b, cases[i].equal);

  /* Exercise the old large-graph path with a difference in the last triple. */
  for(i = 0; i < 1000; i++)
    length += (size_t)raptor_snprintf(graph + length, sizeof(graph) - length,
                                      "<s%d> <p> 'a' .\n", (int)i);
  {
    rasqal_query_results* a;
    rasqal_query_results* b;
    a = rasqal_new_query_results_from_string(world, RASQAL_QUERY_RESULTS_GRAPH,
                                             base, graph, length);
    strcpy(graph + length - strlen("'a' .\n"), "'b' .\n");
    b = rasqal_new_query_results_from_string(world, RASQAL_QUERY_RESULTS_GRAPH,
                                             base, graph, length);
    failures += check_graphs(world, "large graph", a, b, 0, 1);
    if(a)
      rasqal_free_query_results(a);
    if(b)
      rasqal_free_query_results(b);
  }

  for(i = 0; i <= 1; i++) {
    failures += check_construct(world, base, (int)i, 1);
    failures += check_construct(world, base, (int)i, 0);
  }
  raptor_free_uri(base);
  rasqal_free_world(world);
  return failures != 0;
}
#endif
