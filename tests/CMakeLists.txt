# rasqal/tests/CMakeLists.txt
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

INCLUDE_DIRECTORIES(BEFORE
  ${CMAKE_BINARY_DIR}/src
  ${CMAKE_SOURCE_DIR}/src
)
INCLUDE_DIRECTORIES(
  ${RAPTOR2_INCLUDE_DIRS}
  ${rasqal_external_include_dirs}
)
ADD_DEFINITIONS(-DRASQAL_INTERNAL=1)
FOREACH(rasqal_definition IN LISTS RAPTOR2_DEFINITIONS)
  ADD_DEFINITIONS(-D${rasqal_definition})
ENDFOREACH()

# The Python test framework accepts overrides for the tool paths.
# Helpers that invoke roqet directly use the built tools through PATH.
SET(RASQAL_TEST_TOOLS_ENVIRONMENT
  "ROQET=$<TARGET_FILE:roqet>"
  "TO_NTRIPLES=$<TARGET_FILE:to-ntriples>"
  "RASQAL_COMPARE=$<TARGET_FILE:rasqal-compare>"
)
IF(WIN32)
  SET(RASQAL_PATH_SEPARATOR ";")
ELSE()
  SET(RASQAL_PATH_SEPARATOR ":")
ENDIF()

ADD_SUBDIRECTORY(engine)

# The rest are run by the Python test framework
IF(Python3_Interpreter_FOUND)

ADD_SUBDIRECTORY(algebra)

# RASQAL_RUN_SPARQL_TESTS(<test name> <source directory> <option>...)
#
# Add a test that runs run-sparql-tests with the built utilities.
FUNCTION(RASQAL_RUN_SPARQL_TESTS TEST_NAME SUITE_DIR)
  ADD_TEST(NAME ${TEST_NAME}
    COMMAND ${CMAKE_COMMAND} -E env
            "PATH=$<TARGET_FILE_DIR:roqet>${RASQAL_PATH_SEPARATOR}$ENV{PATH}"
            ${Python3_EXECUTABLE}
            ${CMAKE_CURRENT_SOURCE_DIR}/bin/run-sparql-tests
            --srcdir ${SUITE_DIR}
            ${ARGN}
  )
  SET_TESTS_PROPERTIES(${TEST_NAME} PROPERTIES
    ENVIRONMENT "${RASQAL_TEST_TOOLS_ENVIRONMENT}"
    LABELS sparql
  )
ENDFUNCTION()

# RASQAL_SPARQL_TEST_SUITE(<directory> [<manifest file>])
#
# Run the query tests of a manifest in tests/sparql/<directory> with roqet,
# as the sparql-query test suite of its Makefile.am does.
FUNCTION(RASQAL_SPARQL_TEST_SUITE DIRECTORY)
  IF(ARGC GREATER 1)
    SET(MANIFEST ${ARGV1})
  ELSE()
    SET(MANIFEST manifest.n3)
  ENDIF()
  GET_FILENAME_COMPONENT(MANIFEST_NAME ${MANIFEST} NAME_WE)
  IF(MANIFEST_NAME STREQUAL "manifest")
    SET(TEST_NAME sparql-${DIRECTORY})
  ELSE()
    SET(TEST_NAME sparql-${DIRECTORY}-${MANIFEST_NAME})
  ENDIF()
  SET(SUITE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/sparql/${DIRECTORY})
  RASQAL_RUN_SPARQL_TESTS(${TEST_NAME} ${SUITE_DIR}
    --manifest-file ${SUITE_DIR}/${MANIFEST}
  )
ENDFUNCTION()

RASQAL_SPARQL_TEST_SUITE(simple)
RASQAL_SPARQL_TEST_SUITE(part1)
RASQAL_SPARQL_TEST_SUITE(examples)
RASQAL_SPARQL_TEST_SUITE(bound)
RASQAL_SPARQL_TEST_SUITE(syntax)
RASQAL_SPARQL_TEST_SUITE(survey manifest.ttl)
RASQAL_SPARQL_TEST_SUITE(SyntaxFull manifest.ttl)
RASQAL_SPARQL_TEST_SUITE(sort manifest.ttl)
RASQAL_SPARQL_TEST_SUITE(ValueTesting)
RASQAL_SPARQL_TEST_SUITE(regex)
RASQAL_SPARQL_TEST_SUITE(Expr1)
RASQAL_SPARQL_TEST_SUITE(Expr2)
RASQAL_SPARQL_TEST_SUITE(ExprBuiltins manifest.ttl)
RASQAL_SPARQL_TEST_SUITE(ExprEquals)
RASQAL_SPARQL_TEST_SUITE(bugs manifest.ttl)
RASQAL_SPARQL_TEST_SUITE(aggregate manifest-good.n3)
RASQAL_SPARQL_TEST_SUITE(bind manifest.ttl)
RASQAL_SPARQL_TEST_SUITE(exists manifest.ttl)
RASQAL_SPARQL_TEST_SUITE(negation manifest.ttl)
RASQAL_SPARQL_TEST_SUITE(values manifest.ttl)
RASQAL_SPARQL_TEST_SUITE(sparql11 manifest.ttl)
RASQAL_SPARQL_TEST_SUITE(federated manifest.ttl)
RASQAL_SPARQL_TEST_SUITE(warnings manifest.ttl)
RASQAL_SPARQL_TEST_SUITE(errors manifest.ttl)
RASQAL_SPARQL_TEST_SUITE(csv-tsv manifest.ttl)
RASQAL_SPARQL_TEST_SUITE(filter-unbound manifest.ttl)
IF(RASQAL_RESULT_FORMAT_SRJ)
  RASQAL_SPARQL_TEST_SUITE(srj)
  RASQAL_SPARQL_TEST_SUITE(srj manifest-writer.ttl)
ENDIF()

# The W3C SPARQL 1.0 tests
SET(W3C_TESTS_DIR ${CMAKE_CURRENT_SOURCE_DIR}/sparql/test-suite-archive)
SET(W3C_TEST_JOBS 4)
RASQAL_RUN_SPARQL_TESTS(sparql-w3c-sparql10 ${W3C_TESTS_DIR}/data-r2
  --quiet
  --jobs ${W3C_TEST_JOBS}
  --manifest-file ${W3C_TESTS_DIR}/data-r2/manifest-evaluation.ttl
  --manifest-file ${W3C_TESTS_DIR}/data-r2/manifest-syntax.ttl
  --expected-failures ${W3C_TESTS_DIR}/expected-failures.txt
)
SET_TESTS_PROPERTIES(sparql-w3c-sparql10 PROPERTIES PROCESSORS ${W3C_TEST_JOBS})

ELSE(Python3_Interpreter_FOUND)
  MESSAGE(STATUS "Python 3 was not found: not running the SPARQL test suites")
ENDIF(Python3_Interpreter_FOUND)

# end rasqal/tests/CMakeLists.txt
