# rasqal/utils/CMakeLists.txt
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
  ${CMAKE_CURRENT_SOURCE_DIR}/../src
  ${CMAKE_CURRENT_SOURCE_DIR}
)
INCLUDE_DIRECTORIES(${RAPTOR2_INCLUDE_DIRS})

FOREACH(rasqal_definition IN LISTS RAPTOR2_DEFINITIONS)
  ADD_DEFINITIONS(-D${rasqal_definition})
ENDFOREACH()

# The utilities use the internal API, for example roqet's --store-results.
# Windows DLLs do not export those functions, so use the same private
# archive as the tests for a Windows shared build.
ADD_DEFINITIONS(-DRASQAL_INTERNAL=1)
SET(rasqal_cli_library rasqal)
IF(WIN32 AND BUILD_SHARED_LIBS)
  SET(rasqal_cli_library ${rasqal_test_library})
ENDIF()

IF(NOT HAVE_GETOPT AND NOT HAVE_GETOPT_LONG)
  INCLUDE_DIRECTORIES(${CMAKE_CURRENT_SOURCE_DIR}/../getopt)
  SET(getopt_sources
    ${CMAKE_CURRENT_SOURCE_DIR}/../getopt/getopt.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../getopt/rasqal_getopt.h
  )
ENDIF(NOT HAVE_GETOPT AND NOT HAVE_GETOPT_LONG)

# Shared by the command line utilities
ADD_LIBRARY(rasqalcmdline STATIC
  options.c
  read_files.c
  results.c
  rasqalcmdline.h
)
TARGET_LINK_LIBRARIES(rasqalcmdline ${rasqal_cli_library})

ADD_EXECUTABLE(roqet roqet.c ${getopt_sources})
TARGET_LINK_LIBRARIES(roqet rasqalcmdline)

ADD_EXECUTABLE(rasqal-compare rasqal-compare.c ${getopt_sources}
  $<TARGET_OBJECTS:rasqal_compare_objects>)
TARGET_LINK_LIBRARIES(rasqal-compare rasqalcmdline)

# Used by the SPARQL test suites to read RDF graph results
ADD_EXECUTABLE(to-ntriples to-ntriples.c)
TARGET_LINK_LIBRARIES(to-ntriples ${RAPTOR2_LIBRARIES})

# Test the roqet result formats, as check-local in Makefile.am does
IF(Python3_Interpreter_FOUND)
  ADD_TEST(NAME roqet-formats
    COMMAND ${Python3_EXECUTABLE}
            ${CMAKE_CURRENT_SOURCE_DIR}/test-roqet-formats.py
            $<TARGET_FILE:roqet>
  )
  SET_TESTS_PROPERTIES(roqet-formats PROPERTIES LABELS utils)
ENDIF()

INSTALL(FILES
  roqet.1
  rasqal-compare.1
  DESTINATION ${CMAKE_INSTALL_MANDIR}/man1
)
INSTALL(TARGETS roqet rasqal-compare DESTINATION ${CMAKE_INSTALL_BINDIR})

# end rasqal/utils/CMakeLists.txt
