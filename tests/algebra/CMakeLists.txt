# rasqal/tests/algebra/CMakeLists.txt
#
# SPARQL algebra conversion tests: the entries of manifest.ttl
#
# Copyright (C) 2026, David Beckett https://www.dajobe.org/
#
# This package is Free Software and part of Redland https://librdf.org/
#
# It is licensed under the following three licenses as alternatives:
#   1. GNU Lesser General Public License (LGPL) V2.1 or any newer version
#   2. GNU General Public License (GPL) V2 or any newer version
#   3. Apache License, V2.0 or any newer version
#
# You may not use this file except in compliance with at least one of
# the above three licenses.
#
# See LICENSE.html or LICENSE.txt at the top of this package for the
# complete terms and further detail along with the license texts for
# the licenses in COPYING.LIB, COPYING and LICENSE-2.0.txt respectively.
#

ADD_EXECUTABLE(convert_graph_pattern convert_graph_pattern.c)
TARGET_LINK_LIBRARIES(convert_graph_pattern ${rasqal_test_library})

SET(rasqal_algebra_base_uri
  "http://www.w3.org/TR/2008/REC-rdf-sparql-query-20080115/#")

FOREACH(rasqal_algebra_test
    test-01
    test-02
    test-03
    test-04
    test-05
    test-06
    test-07
    test-08
    test-09
  )
  ADD_TEST(NAME algebra-${rasqal_algebra_test}
    COMMAND ${Python3_EXECUTABLE}
            ${CMAKE_CURRENT_SOURCE_DIR}/../bin/test-algebra
            ${CMAKE_CURRENT_SOURCE_DIR}/${rasqal_algebra_test}.rq
            ${rasqal_algebra_base_uri}
  )
  SET_TESTS_PROPERTIES(algebra-${rasqal_algebra_test} PROPERTIES
    ENVIRONMENT "CONVERT_GRAPH_PATTERN=$<TARGET_FILE:convert_graph_pattern>"
    LABELS algebra
  )
ENDFOREACH()

# end rasqal/tests/algebra/CMakeLists.txt
