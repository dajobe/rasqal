# rasqal/src/CMakeLists.txt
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

# The build directory is first so the rasqal.h and rasqal_config.h made
# by CMake are used.  libsv and libmtwist include <sv_config.h> and
# <mtwist_config.h> from this directory, which rename their symbols to
# rasqal_sv_* and rasqal_mtwist_*.
INCLUDE_DIRECTORIES(BEFORE
  ${CMAKE_CURRENT_BINARY_DIR}
  ${CMAKE_CURRENT_SOURCE_DIR}
  ${CMAKE_CURRENT_SOURCE_DIR}/../libsv
)
INCLUDE_DIRECTORIES(
  ${RAPTOR2_INCLUDE_DIRS}
  ${rasqal_external_include_dirs}
)

ADD_DEFINITIONS(-DRASQAL_INTERNAL=1 -DSV_CONFIG)
ADD_COMPILE_OPTIONS(${rasqal_external_definitions})
FOREACH(rasqal_definition IN LISTS RAPTOR2_DEFINITIONS)
  ADD_DEFINITIONS(-D${rasqal_definition})
ENDFOREACH()

# A Windows static library must not mark the public API as DLL exports
IF(NOT BUILD_SHARED_LIBS)
  ADD_DEFINITIONS(-DRASQAL_STATIC)
ENDIF()

SET(rasqal_sv_sources
  ${CMAKE_CURRENT_SOURCE_DIR}/../libsv/sv.c
  ${CMAKE_CURRENT_SOURCE_DIR}/../libsv/option.c
  ${CMAKE_CURRENT_SOURCE_DIR}/../libsv/write.c
  ${CMAKE_CURRENT_SOURCE_DIR}/../libsv/read.c
)

# Internal Mersenne Twister random numbers
IF(RASQAL_MTWIST)
  ADD_DEFINITIONS(-DMTWIST_CONFIG)
  INCLUDE_DIRECTORIES(BEFORE ${CMAKE_CURRENT_SOURCE_DIR}/../libmtwist)
  SET(rasqal_mtwist_sources
    ${CMAKE_CURRENT_SOURCE_DIR}/../libmtwist/mt.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../libmtwist/seed.c
  )
ENDIF()

# ** SPARQL lexer and parser **

IF(RASQAL_BUILD_PARSERS)
  SET(rasqal_sparql_lexer_source ${CMAKE_CURRENT_BINARY_DIR}/sparql_lexer.c)
  SET(rasqal_sparql_lexer_header ${CMAKE_CURRENT_BINARY_DIR}/sparql_lexer.h)
  SET(rasqal_sparql_parser_source ${CMAKE_CURRENT_BINARY_DIR}/sparql_parser.c)
  SET(rasqal_sparql_parser_header ${CMAKE_CURRENT_BINARY_DIR}/sparql_parser.h)

  SET(rasqal_fsp_scripts_dir ${CMAKE_CURRENT_SOURCE_DIR}/../libfsp/scripts)

  # The generators run in their own directory with the output names of
  # src/Makefile.am.  The results are copied here only once all steps
  # have worked, the .c file last, so a failure leaves nothing that
  # looks up to date.
  SET(rasqal_generate_dir ${CMAKE_CURRENT_BINARY_DIR}/generate)
  FILE(MAKE_DIRECTORY ${rasqal_generate_dir})

  # Generate the SPARQL parser
  ADD_CUSTOM_COMMAND(
    OUTPUT ${rasqal_sparql_parser_source} ${rasqal_sparql_parser_header}
    COMMAND ${BISON_EXECUTABLE} -o sparql_parser.c
            ${CMAKE_CURRENT_SOURCE_DIR}/sparql_parser.y
    COMMAND ${Python3_EXECUTABLE}
            ${rasqal_fsp_scripts_dir}/postprocess-bison.py sparql_parser.c
    COMMAND ${CMAKE_COMMAND} -E copy sparql_parser.h
            ${rasqal_sparql_parser_header}
    COMMAND ${CMAKE_COMMAND} -E copy sparql_parser.c
            ${rasqal_sparql_parser_source}
    DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/sparql_parser.y
            ${rasqal_fsp_scripts_dir}/postprocess-bison.py
    WORKING_DIRECTORY ${rasqal_generate_dir}
    VERBATIM)

  # Generate the SPARQL lexer, after the parser as src/Makefile.am does
  ADD_CUSTOM_COMMAND(
    OUTPUT ${rasqal_sparql_lexer_source} ${rasqal_sparql_lexer_header}
    COMMAND ${FLEX_EXECUTABLE} -osparql_lexer.c
            ${CMAKE_CURRENT_SOURCE_DIR}/sparql_lexer.l
    COMMAND ${Python3_EXECUTABLE}
            ${rasqal_fsp_scripts_dir}/postprocess-flex.py
            -c rasqal_config.h -g HAVE_CONFIG_H
            -o ${rasqal_sparql_lexer_header}
            sparql_lexer.h
    COMMAND ${Python3_EXECUTABLE}
            ${rasqal_fsp_scripts_dir}/postprocess-flex.py
            -c rasqal_config.h -g HAVE_CONFIG_H
            -o ${rasqal_sparql_lexer_source}
            sparql_lexer.c
    DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/sparql_lexer.l
            ${rasqal_sparql_parser_source}
            ${rasqal_fsp_scripts_dir}/postprocess-flex.py
    WORKING_DIRECTORY ${rasqal_generate_dir}
    VERBATIM)

  # Every target that compiles a generated source depends on this, so
  # that the generators run once and not once for each of them.
  ADD_CUSTOM_TARGET(rasqal_parser_sources DEPENDS
    ${rasqal_sparql_parser_source} ${rasqal_sparql_parser_header}
    ${rasqal_sparql_lexer_source} ${rasqal_sparql_lexer_header}
  )
ELSE()
  # Use the pre-generated parser sources shipped in release tarballs
  SET(rasqal_sparql_lexer_source ${CMAKE_CURRENT_SOURCE_DIR}/sparql_lexer.c)
  SET(rasqal_sparql_lexer_header ${CMAKE_CURRENT_SOURCE_DIR}/sparql_lexer.h)
  SET(rasqal_sparql_parser_source ${CMAKE_CURRENT_SOURCE_DIR}/sparql_parser.c)
  SET(rasqal_sparql_parser_header ${CMAKE_CURRENT_SOURCE_DIR}/sparql_parser.h)
ENDIF()

SET(rasqal_sparql_sources
  ${rasqal_sparql_lexer_source}
  ${rasqal_sparql_lexer_header}
  ${rasqal_sparql_parser_source}
  ${rasqal_sparql_parser_header}
  sparql_common.h
)

# ** Sources that depend on the configuration **

IF(RASQAL_RESULT_FORMAT_SRJ)
  SET(rasqal_format_srj_sources rasqal_format_srj.c)
ENDIF()

# On Windows rasqal_config.h uses _stricmp() when that is all there is
IF(NOT HAVE_STRCASECMP AND NOT HAVE_STRICMP AND NOT (WIN32 AND HAVE__STRICMP))
  SET(rasqal_strcasecmp_sources strcasecmp.c)
ENDIF()

IF(NOT HAVE_TIMEGM)
  SET(rasqal_timegm_sources timegm.c)
ENDIF()

# Windows only version
IF(NOT HAVE_GETTIMEOFDAY)
  SET(rasqal_gettimeofday_sources gettimeofday.c)
ENDIF()

IF(RASQAL_DIGEST_INTERNAL)
  SET(rasqal_digest_sources rasqal_digest_md5.c rasqal_digest_sha1.c)
ENDIF()

IF(BUILD_SHARED_LIBS)
  SET(LIB_TYPE SHARED)
ELSE(BUILD_SHARED_LIBS)
  SET(LIB_TYPE STATIC)
ENDIF(BUILD_SHARED_LIBS)

SET(rasqal_sources
  rasqal_algebra.c
  rasqal_expr.c
  rasqal_expr_evaluate.c
  rasqal_expr_datetimes.c
  rasqal_expr_numerics.c
  rasqal_expr_strings.c
  rasqal_general.c
  rasqal_query.c
  rasqal_query_results.c
  rasqal_engine.c
  rasqal_raptor.c
  rasqal_literal.c
  rasqal_formula.c
  rasqal_graph_pattern.c
  rasqal_map.c
  rasqal_feature.c
  rasqal_result_formats.c
  rasqal_xsd_datatypes.c
  rasqal_decimal.c
  rasqal_datetime.c
  rasqal_rowsource.c
  rasqal_format_sparql_xml.c
  rasqal_variable.c
  rasqal_variable_correlation_map.c
  rasqal_query_scope.c
  rasqal_variable_resolution.c
  rasqal_rowsource_empty.c
  rasqal_rowsource_exists.c
  rasqal_rowsource_extend.c
  rasqal_rowsource_union.c
  rasqal_rowsource_minus.c
  rasqal_rowsource_rowsequence.c
  rasqal_query_transform.c
  rasqal_row.c
  rasqal_bnode.c
  rasqal_engine_algebra.c
  rasqal_triples_source.c
  rasqal_rowsource_triples.c
  rasqal_rowsource_filter.c
  rasqal_rowsource_sort.c
  rasqal_engine_sort.c
  rasqal_rowsource_project.c
  rasqal_rowsource_join.c
  rasqal_rowsource_graph.c
  rasqal_rowsource_distinct.c
  rasqal_rowsource_groupby.c
  rasqal_rowsource_aggregation.c
  rasqal_rowsource_having.c
  rasqal_rowsource_slice.c
  rasqal_rowsource_bindings.c
  rasqal_rowsource_values.c
  rasqal_rowsource_service.c
  rasqal_rowsource_service_endpoint.c
  rasqal_row_compatible.c
  rasqal_format_table.c
  rasqal_query_write.c
  rasqal_format_json.c
  rasqal_format_sv.c
  rasqal_format_html.c
  rasqal_format_rdf.c
  rasqal_update.c
  rasqal_triple.c
  rasqal_data_graph.c
  rasqal_prefix.c
  rasqal_solution_modifier.c
  rasqal_projection.c
  rasqal_bindings.c
  rasqal_service.c
  rasqal_dataset.c
  rasqal_random.c
  rasqal_digest.c
  rasqal_iostream.c
  rasqal_regex.c
  rasqal_double.c
  ${rasqal_sparql_sources}
  ${rasqal_format_srj_sources}
  ${rasqal_strcasecmp_sources}
  ${rasqal_timegm_sources}
  ${rasqal_gettimeofday_sources}
  ${rasqal_digest_sources}
  ${rasqal_sv_sources}
  ${rasqal_mtwist_sources}
)

# Compile the implementation once.  The installed library consumes the
# objects directly, while the tests of a shared library build use the
# non-installed archive so internal symbols remain linkable on platforms
# where a shared library does not export them.
ADD_LIBRARY(rasqal_objects OBJECT ${rasqal_sources})
SET_TARGET_PROPERTIES(rasqal_objects PROPERTIES POSITION_INDEPENDENT_CODE ON)
IF(RASQAL_BUILD_PARSERS)
  ADD_DEPENDENCIES(rasqal_objects rasqal_parser_sources)
ENDIF()

# The entropy source of rasqal_random.c
IF(WIN32)
  SET(rasqal_system_libraries bcrypt)
ENDIF()

# Raptor is part of the public API; the rest are private
SET(rasqal_private_libraries
  ${rasqal_external_libraries}
  ${RASQAL_MATH_LIBRARIES}
  ${rasqal_system_libraries}
)

ADD_LIBRARY(rasqal ${LIB_TYPE} $<TARGET_OBJECTS:rasqal_objects>)
TARGET_LINK_LIBRARIES(rasqal
  PUBLIC ${RAPTOR2_LIBRARIES}
  PRIVATE ${rasqal_private_libraries}
)
TARGET_COMPILE_DEFINITIONS(rasqal INTERFACE ${RAPTOR2_DEFINITIONS})
IF(NOT BUILD_SHARED_LIBS)
  TARGET_COMPILE_DEFINITIONS(rasqal INTERFACE RASQAL_STATIC)
ENDIF()

IF(BUILD_SHARED_LIBS)
  # Match libtool -version-info CURRENT:REVISION:AGE.
  # Linux uses (current - age).age.revision, so the soname has
  # current - age.  On macOS both Mach-O versions start at current + 1.
  MATH(EXPR rasqal_soversion
    "${RASQAL_LIBTOOL_CURRENT} - ${RASQAL_LIBTOOL_AGE}")
  MATH(EXPR rasqal_macho_version "${RASQAL_LIBTOOL_CURRENT} + 1")
  SET_TARGET_PROPERTIES(
    rasqal
    PROPERTIES
    VERSION ${rasqal_soversion}.${RASQAL_LIBTOOL_AGE}.${RASQAL_LIBTOOL_REVISION}
    SOVERSION ${rasqal_soversion}
    MACHO_COMPATIBILITY_VERSION ${rasqal_macho_version}.0.0
    MACHO_CURRENT_VERSION ${rasqal_macho_version}.${RASQAL_LIBTOOL_REVISION}.0
  )

  ADD_LIBRARY(rasqal_impl STATIC $<TARGET_OBJECTS:rasqal_objects>)
  TARGET_LINK_LIBRARIES(rasqal_impl
    PUBLIC ${RAPTOR2_LIBRARIES} ${rasqal_private_libraries}
  )
  # Its users must not import the public API from a Windows DLL
  TARGET_COMPILE_DEFINITIONS(rasqal_impl INTERFACE RASQAL_STATIC)
  SET(rasqal_test_library rasqal_impl)
ELSE()
  SET(rasqal_test_library rasqal)
ENDIF()
SET(rasqal_test_library ${rasqal_test_library} PARENT_SCOPE)

# Private to rasqal-compare and its tests.  The graph matcher is test-only.
ADD_LIBRARY(rasqal_compare_objects OBJECT rasqal_query_results_compare.c)
IF(WIN32)
  TARGET_COMPILE_DEFINITIONS(rasqal_compare_objects PRIVATE RASQAL_STATIC)
ENDIF()

# ** Tests **
#
# These are the TESTS of src/Makefile.am.  Most are a library source
# compiled again with STANDALONE defined to give it a main().

SET(rasqal_tests_environment
  "CARTESIAN_DATA_FILE=${CMAKE_SOURCE_DIR}/data/cartesian.nt"
  "MULTI_VALUE_DATA_FILE=${CMAKE_SOURCE_DIR}/data/multi-value-test.nt"
  "RDF_DATA_FILE=${CMAKE_SOURCE_DIR}/data/dc.rdf"
  "NT_DATA_FILE=${CMAKE_SOURCE_DIR}/data/one.nt"
  "SPARQL_QUERY_FILE=${CMAKE_SOURCE_DIR}/tests/sparql/examples/ex11_1.rq"
  "SERVICE_RESULTS_FILE=${CMAKE_CURRENT_SOURCE_DIR}/service-results.srx"
)

# RASQAL_ADD_UNIT_TEST(<name> [DEFINITIONS <definition>...]
#                      SOURCES <source>...)
FUNCTION(RASQAL_ADD_UNIT_TEST NAME)
  CMAKE_PARSE_ARGUMENTS(ARG "" "" "DEFINITIONS;SOURCES" ${ARGN})
  ADD_EXECUTABLE(${NAME} ${ARG_SOURCES})
  TARGET_LINK_LIBRARIES(${NAME} ${rasqal_test_library})
  IF(ARG_DEFINITIONS)
    TARGET_COMPILE_DEFINITIONS(${NAME} PRIVATE ${ARG_DEFINITIONS})
  ENDIF()
  ADD_TEST(NAME ${NAME} COMMAND ${NAME})
  SET_TESTS_PROPERTIES(${NAME} PROPERTIES
    ENVIRONMENT "${rasqal_tests_environment}"
    LABELS unit
    # Automake exit status for a skipped test
    SKIP_RETURN_CODE 77
  )
ENDFUNCTION()

# Library sources with a test main()
FOREACH(rasqal_test_module
    algebra
    bnode
    expr
    decimal
    datetime
    variable
    rowsource_empty
    rowsource_exists
    rowsource_union
    rowsource_minus
    rowsource_rowsequence
    rowsource_project
    rowsource_join
    rowsource_triples
    row_compatible
    rowsource_groupby
    rowsource_aggregation
    literal
    regex
    random
    xsd_datatypes
    query_results
    graph_isomorphism
    variable_resolution
    variable_correlation_map
  )
  RASQAL_ADD_UNIT_TEST(rasqal_${rasqal_test_module}_test
    DEFINITIONS STANDALONE
    SOURCES rasqal_${rasqal_test_module}.c
  )
ENDFOREACH()

# The test calls strcasecmp() itself
IF(HAVE_STRCASECMP)
  RASQAL_ADD_UNIT_TEST(strcasecmp_test DEFINITIONS STANDALONE SOURCES strcasecmp.c)
ENDIF()

# Tests with their own source file
RASQAL_ADD_UNIT_TEST(rasqal_expr_exists_test
  DEFINITIONS STANDALONE
  SOURCES rasqal_expr_exists_test.c
)
RASQAL_ADD_UNIT_TEST(rasqal_query_test
  DEFINITIONS STANDALONE
  SOURCES rasqal_query_test.c
)
RASQAL_ADD_UNIT_TEST(rasqal_query_large_test SOURCES rasqal_query_large_test.c)
RASQAL_ADD_UNIT_TEST(rasqal_uuid_test SOURCES rasqal_uuid_test.c)
RASQAL_ADD_UNIT_TEST(rasqal_expr_unbound_test
  SOURCES rasqal_expr_unbound_test.c)
RASQAL_ADD_UNIT_TEST(rasqal_solutions_compatible_test
  SOURCES rasqal_solutions_compatible_test.c
)
RASQAL_ADD_UNIT_TEST(rasqal_triples_source_test
  SOURCES rasqal_triples_source_test.c)

RASQAL_ADD_UNIT_TEST(rasqal_query_results_compare_test
  DEFINITIONS STANDALONE
  SOURCES rasqal_query_results_compare.c $<TARGET_OBJECTS:rasqal_compare_objects>
)
RASQAL_ADD_UNIT_TEST(rasqal_query_results_compare_cases_test
  SOURCES rasqal_query_results_compare_test.c $<TARGET_OBJECTS:rasqal_compare_objects>
)

# Uses its own copies of the UUID code and the entropy source, built so
# that the source can be made to fail.
RASQAL_ADD_UNIT_TEST(rasqal_uuid_fail_test
  DEFINITIONS RASQAL_RANDOM_FAIL_TEST
  SOURCES rasqal_uuid_fail_test.c
  rasqal_expr_numerics.c
  rasqal_random.c
)

# Uses its own copies of these sources, built to make allocations fail.
# It is linked with a static library, so the rest come from that.
RASQAL_ADD_UNIT_TEST(rasqal_service_alloc_test
  DEFINITIONS RASQAL_SERVICE_ALLOC_TEST
  SOURCES rasqal_service_alloc_test.c
  rasqal_service.c
  rasqal_query_results.c
  rasqal_general.c
)

# The standalone drivers are also used by the SPARQL test suites.
# A separate scanner and parser are built for allocation failure
# injection.
RASQAL_ADD_UNIT_TEST(sparql_lexer_test
  DEFINITIONS STANDALONE
  SOURCES ${rasqal_sparql_lexer_source}
)

IF(NOT HAVE_GETOPT AND NOT HAVE_GETOPT_LONG)
  SET(rasqal_getopt_sources ${CMAKE_CURRENT_SOURCE_DIR}/../getopt/getopt.c)
ENDIF()
RASQAL_ADD_UNIT_TEST(sparql_parser_test
  DEFINITIONS STANDALONE
  SOURCES ${rasqal_sparql_parser_source} ${rasqal_getopt_sources}
)
IF(rasqal_getopt_sources)
  TARGET_INCLUDE_DIRECTORIES(sparql_parser_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/../getopt)
ENDIF()

RASQAL_ADD_UNIT_TEST(sparql_lexer_alloc_test
  DEFINITIONS RASQAL_LEXER_ALLOC_TEST
  SOURCES ${rasqal_sparql_parser_source} ${rasqal_sparql_lexer_source}
)

IF(RASQAL_BUILD_PARSERS)
  ADD_DEPENDENCIES(sparql_lexer_test rasqal_parser_sources)
  ADD_DEPENDENCIES(sparql_parser_test rasqal_parser_sources)
  ADD_DEPENDENCIES(sparql_lexer_alloc_test rasqal_parser_sources)
ENDIF()

# ** Installation **

# Generate pkg-config metadata file from the template of the Autotools
# build.  Raptor is found through Requires, so Libs.private has the
# other libraries.  The prefix is filled in when installing, so that it
# is the one given to "cmake --install --prefix" if that is used.
SET(prefix "@prefix@")
SET(exec_prefix "\${prefix}")
IF(IS_ABSOLUTE "${CMAKE_INSTALL_LIBDIR}")
  SET(libdir "${CMAKE_INSTALL_LIBDIR}")
ELSE()
  SET(libdir "\${exec_prefix}/${CMAKE_INSTALL_LIBDIR}")
ENDIF()
IF(IS_ABSOLUTE "${CMAKE_INSTALL_INCLUDEDIR}")
  SET(includedir "${CMAKE_INSTALL_INCLUDEDIR}")
ELSE()
  SET(includedir "\${prefix}/${CMAKE_INSTALL_INCLUDEDIR}")
ENDIF()
SET(PACKAGE rasqal)
SET(PKGCONFIG_REQUIRES)
SET(LIBS)
SET(PKGCONFIG_LIBS)
SET(RASQAL_PC_CFLAGS "")
IF(WIN32 AND NOT BUILD_SHARED_LIBS)
  STRING(APPEND RASQAL_PC_CFLAGS " -DRASQAL_STATIC")
ENDIF()
IF(WIN32 AND RAPTOR2_USE_STATIC_LIBS)
  STRING(APPEND RASQAL_PC_CFLAGS " -DRAPTOR_STATIC")
ENDIF()
RASQAL_PC_LIB_FLAGS(rasqal_pc_system_libs
  ${RASQAL_MATH_LIBRARIES} ${rasqal_system_libraries})
STRING(JOIN " " RASQAL_EXTERNAL_LIBS
  ${RAPTOR2_PC_LIBS} ${rasqal_pc_libs} ${rasqal_pc_system_libs})
CONFIGURE_FILE(
  ${CMAKE_CURRENT_SOURCE_DIR}/../rasqal.pc.in
  ${CMAKE_CURRENT_BINARY_DIR}/rasqal.pc.in
  @ONLY
)

INSTALL(FILES
  ${CMAKE_CURRENT_BINARY_DIR}/rasqal.h
  DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/rasqal
)

INSTALL(CODE "
  SET(prefix \"\${CMAKE_INSTALL_PREFIX}\")
  CONFIGURE_FILE(
    \"${CMAKE_CURRENT_BINARY_DIR}/rasqal.pc.in\"
    \"${CMAKE_CURRENT_BINARY_DIR}/rasqal.pc\"
    @ONLY
  )
")
INSTALL(FILES
  ${CMAKE_CURRENT_BINARY_DIR}/rasqal.pc
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/pkgconfig
)

INSTALL(FILES
  ${CMAKE_CURRENT_SOURCE_DIR}/../docs/librasqal.3
  DESTINATION ${CMAKE_INSTALL_MANDIR}/man3
)

INSTALL(
  TARGETS rasqal
  ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
  LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
  RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)

# end rasqal/src/CMakeLists.txt
