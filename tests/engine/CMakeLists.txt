# rasqal/tests/engine/CMakeLists.txt
#
# Query engine tests: the commands of manifest.ttl and manifest-limit.ttl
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

SET(rasqal_data_dir ${CMAKE_SOURCE_DIR}/data)

FOREACH(rasqal_engine_test
    rasqal_order_test
    rasqal_graph_test
    rasqal_construct_test
    rasqal_limit_test
    rasqal_triples_test
    rasqal_reuse_test
    rasqal_now_test
    rasqal_stored_graph_test
  )
  ADD_EXECUTABLE(${rasqal_engine_test} ${rasqal_engine_test}.c)
  TARGET_LINK_LIBRARIES(${rasqal_engine_test} ${rasqal_test_library})
ENDFOREACH()

# The data directory argument ends with a / as it is made into a base URI
ADD_TEST(NAME rasqal_reuse_test COMMAND rasqal_reuse_test)
ADD_TEST(NAME rasqal_now_test COMMAND rasqal_now_test)
ADD_TEST(NAME rasqal_stored_graph_test COMMAND rasqal_stored_graph_test)
ADD_TEST(NAME rasqal_order_test COMMAND rasqal_order_test ${rasqal_data_dir}/)
ADD_TEST(NAME rasqal_graph_test COMMAND rasqal_graph_test ${rasqal_data_dir}/)
ADD_TEST(NAME rasqal_construct_test
  COMMAND rasqal_construct_test ${rasqal_data_dir}/)
ADD_TEST(NAME rasqal_triples_test
  COMMAND rasqal_triples_test ${rasqal_data_dir}/)
ADD_TEST(NAME rasqal_limit_test
  COMMAND rasqal_limit_test ${rasqal_data_dir}/letters.nt)

SET_TESTS_PROPERTIES(
  rasqal_reuse_test
  rasqal_now_test
  rasqal_stored_graph_test
  rasqal_order_test
  rasqal_graph_test
  rasqal_construct_test
  rasqal_triples_test
  rasqal_limit_test
  PROPERTIES
  LABELS engine
)

# end rasqal/tests/engine/CMakeLists.txt
