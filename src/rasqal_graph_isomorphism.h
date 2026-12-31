/*
 * rasqal_graph_isomorphism.h - RDF Graph Isomorphism Detection Algorithms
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

#ifndef RASQAL_GRAPH_ISOMORPHISM_H
#define RASQAL_GRAPH_ISOMORPHISM_H

#include "rasqal.h"

/* Return 1 for isomorphic RDF graphs, 0 for different graphs, -1 on error. */
RASQAL_INTERNAL_API
int rasqal_graph_isomorphic(rasqal_query_results* first,
                            rasqal_query_results* second, int max_seconds);

#endif /* RASQAL_GRAPH_ISOMORPHISM_H */
