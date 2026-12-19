/* -*- Mode: c; c-basic-offset: 2 -*-
 *
 * rasqal_bnode.c - Solution-local BNODE(string) bindings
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

typedef struct {
  rasqal_literal* node;
  size_t length;
  unsigned char key[];
} rasqal_bnode_entry;


struct rasqal_bnode_bindings_s {
  int usage;
  rasqal_bnode_bindings* parent; /* retained and immutable */
  raptor_sequence* entries;
};


static void
rasqal_free_bnode_entry(void* data)
{
  rasqal_bnode_entry* entry = (rasqal_bnode_entry*)data;
  rasqal_free_literal(entry->node);
  RASQAL_FREE(rasqal_bnode_entry, entry);
}


/**
 * rasqal_new_bnode_bindings_from_bnode_bindings:
 * @bindings: bindings to share, or NULL
 *
 * INTERNAL - Retain a reference without copying any keys.
 *
 * Return value: the same bindings with an additional reference, or NULL
 */
rasqal_bnode_bindings*
rasqal_new_bnode_bindings_from_bnode_bindings(rasqal_bnode_bindings* bindings)
{
  if(bindings)
    bindings->usage++;
  return bindings;
}


/**
 * rasqal_free_bnode_bindings:
 * @bindings: bindings to release, or NULL
 *
 * INTERNAL - Release one reference and free any unreferenced parents.
 */
void
rasqal_free_bnode_bindings(rasqal_bnode_bindings* bindings)
{
  while(bindings && !--bindings->usage) {
    rasqal_bnode_bindings* parent = bindings->parent;
    raptor_free_sequence(bindings->entries);
    RASQAL_FREE(rasqal_bnode_bindings, bindings);
    bindings = parent;
  }
}


static int
rasqal_bnode_bindings_add(rasqal_bnode_bindings* bindings, const unsigned char* key,
                          size_t length, rasqal_literal* node)
{
  rasqal_bnode_entry* entry;

  if(length > (size_t)-1 - sizeof(*entry))
    return 1;
  entry = RASQAL_MALLOC(rasqal_bnode_entry*, sizeof(*entry) + length);
  if(!entry)
    return 1;
  entry->node = rasqal_new_literal_from_literal(node);
  entry->length = length;
  memcpy(entry->key, key, length);
  return raptor_sequence_push(bindings->entries, entry);
}


/* Retain parent only after the new sequence has been allocated. */
static rasqal_bnode_bindings*
rasqal_new_bnode_bindings(rasqal_bnode_bindings* parent)
{
  rasqal_bnode_bindings* bindings;

  bindings = RASQAL_MALLOC(rasqal_bnode_bindings*, sizeof(*bindings));
  if(!bindings)
    return NULL;
  bindings->usage = 1;
  bindings->entries = raptor_new_sequence(rasqal_free_bnode_entry, NULL);
  if(!bindings->entries) {
    RASQAL_FREE(rasqal_bnode_bindings, bindings);
    return NULL;
  }
  bindings->parent = rasqal_new_bnode_bindings_from_bnode_bindings(parent);
  return bindings;
}


static rasqal_literal*
rasqal_bnode_bindings_get(const rasqal_bnode_bindings* bindings,
                          const unsigned char* key, size_t length)
{
  for(; bindings; bindings = bindings->parent) {
    int i;
    for(i = 0; i < raptor_sequence_size(bindings->entries); i++) {
      rasqal_bnode_entry* entry;
      entry = (rasqal_bnode_entry*)raptor_sequence_get_at(bindings->entries, i);
      if(entry->length == length && !memcmp(entry->key, key, length))
        return entry->node;
    }
  }
  return NULL;
}


/**
 * rasqal_bnode_scope_init:
 * @scope: caller-allocated scope
 * @inherited: bindings borrowed from the input solution, or NULL
 *
 * INTERNAL - Initialize a scope without allocating local bindings.
 *
 * The caller must keep @inherited alive and unchanged until it calls
 * rasqal_bnode_scope_clear(). The scope owns any local bindings it adds.
 */
void
rasqal_bnode_scope_init(rasqal_bnode_scope* scope,
                        rasqal_bnode_bindings* inherited)
{
  scope->inherited = inherited;
  scope->local = NULL;
}


/**
 * rasqal_bnode_scope_clear:
 * @scope: initialized scope
 *
 * INTERNAL - Release local bindings and forget the borrowed input bindings.
 */
void
rasqal_bnode_scope_clear(rasqal_bnode_scope* scope)
{
  rasqal_free_bnode_bindings(scope->local);
  scope->local = NULL;
  scope->inherited = NULL;
}


/**
 * rasqal_bnode_scope_get:
 * @scope: evaluation scope
 * @key: non-NULL key bytes
 * @length: key length in bytes, possibly zero
 *
 * INTERNAL - Look up a local or inherited key without allocating.
 *
 * Use rasqal_new_literal_from_literal() to keep the result after clearing
 * the scope.
 *
 * Return value: a borrowed blank node literal, or NULL if absent
 */
rasqal_literal*
rasqal_bnode_scope_get(const rasqal_bnode_scope* scope,
                       const unsigned char* key, size_t length)
{
  if(!scope || !key)
    return NULL;
  return rasqal_bnode_bindings_get(scope->local ? scope->local : scope->inherited,
                                   key, length);
}


/**
 * rasqal_bnode_scope_add:
 * @scope: evaluation scope
 * @key: non-NULL key bytes
 * @length: key length in bytes, possibly zero
 * @node: blank node literal owned by the caller
 *
 * INTERNAL - Copy the key and retain a reference to @node.
 *
 * The first successful insertion allocates local bindings. Finish all
 * insertions before calling rasqal_new_bnode_bindings_from_scope().
 * A duplicate key or other failure leaves the scope unchanged.
 *
 * Return value: zero on success, nonzero on failure
 */
int
rasqal_bnode_scope_add(rasqal_bnode_scope* scope, const unsigned char* key,
                       size_t length, rasqal_literal* node)
{
  rasqal_bnode_bindings* local;

  if(!scope || !key || !node || rasqal_bnode_scope_get(scope, key, length))
    return 1;
  local = scope->local;
  if(local) {
    /* Published bindings must remain immutable. */
    if(local->usage != 1)
      return 1;
    return rasqal_bnode_bindings_add(local, key, length, node);
  }

  local = rasqal_new_bnode_bindings(scope->inherited);
  if(!local)
    return 1;
  if(rasqal_bnode_bindings_add(local, key, length, node)) {
    rasqal_free_bnode_bindings(local);
    return 1;
  }
  scope->local = local;
  return 0;
}


/**
 * rasqal_new_bnode_bindings_from_scope:
 * @scope: evaluation scope after the last insertion
 *
 * INTERNAL - Retain the visible bindings for an output row.
 *
 * The caller must still clear @scope and release the returned reference
 * with rasqal_free_bnode_bindings() when finished with it.
 *
 * Return value: an owned reference, or NULL for an empty scope
 */
rasqal_bnode_bindings*
rasqal_new_bnode_bindings_from_scope(const rasqal_bnode_scope* scope)
{
  return rasqal_new_bnode_bindings_from_bnode_bindings(
      scope->local ? scope->local : scope->inherited);
}


/**
 * rasqal_new_blank_literal:
 * @world: rasqal world
 *
 * INTERNAL - Generate a fresh blank node independently of any scope.
 *
 * Return value: a caller-owned literal, or NULL on failure
 */
rasqal_literal*
rasqal_new_blank_literal(rasqal_world* world)
{
  unsigned char* id = rasqal_world_generate_bnodeid(world, NULL);
  if(!id)
    return NULL;
  return rasqal_new_simple_literal(world, RASQAL_LITERAL_BLANK, id);
}

#else /* STANDALONE */

int main(void);

static int
test_bnode_bindings(rasqal_world* world)
{
  const unsigned char key[] = { 'a', 0, 'b' };
  rasqal_bnode_scope root, child, sibling;
  rasqal_bnode_bindings *parent, *output, *shared;
  rasqal_literal* first = rasqal_new_blank_literal(world);
  rasqal_literal* second = rasqal_new_blank_literal(world);
  int failures = 0;

  rasqal_bnode_scope_init(&root, NULL);
  if(rasqal_bnode_scope_get(&root, key, 0) || root.local ||
     !rasqal_bnode_scope_add(&root, key, (size_t)-1, first) || root.local ||
     rasqal_bnode_scope_add(&root, key, 0, first) ||
     rasqal_bnode_scope_add(&root, key, sizeof(key), second) ||
     rasqal_bnode_scope_get(&root, key, 1)) {
    fprintf(stderr, "BNODE counted keys or lazy allocation failed\n");
    failures++;
  }

  parent = rasqal_new_bnode_bindings_from_scope(&root);
  if(!rasqal_bnode_scope_add(&root, key, 1, first)) {
    fprintf(stderr, "Published BNODE bindings accepted an insertion\n");
    failures++;
  }
  rasqal_bnode_scope_clear(&root);
  rasqal_bnode_scope_init(&child, parent);
  rasqal_bnode_scope_init(&sibling, parent);
  if(!rasqal_bnode_scope_add(&child, key, 0, second) || child.local ||
     rasqal_bnode_scope_add(&child, key, 1, second) ||
     rasqal_bnode_scope_get(&child, key, 0) != first ||
     rasqal_bnode_scope_get(&sibling, key, 1) || sibling.local) {
    fprintf(stderr, "BNODE inheritance or child isolation failed\n");
    failures++;
  }

  shared = rasqal_new_bnode_bindings_from_scope(&sibling);
  output = rasqal_new_bnode_bindings_from_scope(&child);
  rasqal_bnode_scope_clear(&sibling);
  rasqal_bnode_scope_clear(&child);
  if(shared != parent || output == parent) {
    fprintf(stderr, "BNODE output sharing failed\n");
    failures++;
  }
  rasqal_free_bnode_bindings(shared);
  rasqal_free_bnode_bindings(parent);
  if(first)
    rasqal_free_literal(first);
  if(second)
    rasqal_free_literal(second);

  /* The output now owns both the new entry and its ancestor chain. */
  rasqal_bnode_scope_init(&child, output);
  if(rasqal_bnode_scope_get(&child, key, 0) != first ||
     rasqal_bnode_scope_get(&child, key, 1) != second ||
     rasqal_bnode_scope_get(&child, key, sizeof(key)) != second) {
    fprintf(stderr, "BNODE output lost retained literals\n");
    failures++;
  }
  rasqal_bnode_scope_clear(&child);
  rasqal_free_bnode_bindings(output);
  return failures;
}


int
main(void)
{
  rasqal_world* world = rasqal_new_world();
  int failures;

  if(!world)
    return 1;
  if(rasqal_world_open(world)) {
    rasqal_free_world(world);
    return 1;
  }

  failures = test_bnode_bindings(world);
  rasqal_free_world(world);
  return failures;
}

#endif /* STANDALONE */
