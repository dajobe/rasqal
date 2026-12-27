# rasqal/CMakeLists.txt
#
# This file allows building Rasqal with the CMake configuration tool.
# Download CMake in source or binary form from https://cmake.org/
#
# The Autotools build (configure.ac and the Makefile.am files) is the
# one used to make releases.  This build follows it, and the layout of
# the CMake build of Raptor.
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

# 3.12 is the floor for FIND_PACKAGE(Python3); 3.17 for the MACHO_*
# library version properties that keep macOS dylib metadata compatible
# with the autotools build.
CMAKE_MINIMUM_REQUIRED(VERSION 3.17)

IF(CMAKE_CURRENT_BINARY_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  MESSAGE(FATAL_ERROR "Use a separate build directory, for example: cmake -S . -B build-cmake")
ENDIF()

IF(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/src/rasqal.h")
  MESSAGE(FATAL_ERROR
    "The source tree already contains src/rasqal.h from an in-source build. "
    "Use a clean Git checkout or a fresh extraction of the release archive for CMake.")
ENDIF()

# configure.ac is the one place the version numbers are written.
SET_PROPERTY(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS configure.ac)
FUNCTION(RASQAL_CONFIGURE_AC_VALUE OUTPUT REGEX)
  FILE(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/configure.ac" _lines
    REGEX "${REGEX}")
  LIST(LENGTH _lines _count)
  IF(NOT _count EQUAL 1)
    MESSAGE(FATAL_ERROR
      "Expected one line matching ${REGEX} in configure.ac, found ${_count}")
  ENDIF()
  STRING(REGEX REPLACE "${REGEX}" "\\1" _value "${_lines}")
  SET(${OUTPUT} "${_value}" PARENT_SCOPE)
ENDFUNCTION()

RASQAL_CONFIGURE_AC_VALUE(VERSION
  "^AC_INIT\\(.Rasqal RDF Query Library.,.([0-9]+\\.[0-9]+\\.[0-9]+).,.*")
RASQAL_CONFIGURE_AC_VALUE(RASQAL_LIBTOOL_VERSION
  "^RASQAL_LIBTOOL_VERSION=([0-9]+:[0-9]+:[0-9]+)$")
RASQAL_CONFIGURE_AC_VALUE(RAPTOR_MIN_VERSION
  "^RAPTOR2_MIN_VERSION=([0-9]+\\.[0-9]+\\.[0-9]+)$")
RASQAL_CONFIGURE_AC_VALUE(RAPTOR2_PARSER_ERROR_COUNT_VERSION
  "^RAPTOR2_PARSER_ERROR_COUNT_VERSION=([0-9]+\\.[0-9]+\\.[0-9]+)$")

STRING(REPLACE "." ";" RASQAL_VERSION_LIST "${VERSION}")
LIST(GET RASQAL_VERSION_LIST 0 RASQAL_VERSION_MAJOR)
LIST(GET RASQAL_VERSION_LIST 1 RASQAL_VERSION_MINOR)
LIST(GET RASQAL_VERSION_LIST 2 RASQAL_VERSION_RELEASE)
MATH(EXPR RASQAL_VERSION_DECIMAL "${RASQAL_VERSION_MAJOR} * 10000 + ${RASQAL_VERSION_MINOR} * 100 + ${RASQAL_VERSION_RELEASE}")

# Libtool -version-info CURRENT:REVISION:AGE
STRING(REPLACE ":" ";" RASQAL_LIBTOOL_VERSION_LIST "${RASQAL_LIBTOOL_VERSION}")
LIST(GET RASQAL_LIBTOOL_VERSION_LIST 0 RASQAL_LIBTOOL_CURRENT)
LIST(GET RASQAL_LIBTOOL_VERSION_LIST 1 RASQAL_LIBTOOL_REVISION)
LIST(GET RASQAL_LIBTOOL_VERSION_LIST 2 RASQAL_LIBTOOL_AGE)

PROJECT(Rasqal VERSION ${VERSION} LANGUAGES C)

INCLUDE( GNUInstallDirs )

LIST(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

OPTION(RASQAL_REGENERATE_PARSERS
  "Force regeneration of parser sources with Python 3, Bison, and Flex"
  OFF)

SET(BUILD_SHARED_LIBS ON CACHE BOOL
  "Build shared libraries instead of static ones.")

OPTION(RAPTOR2_USE_STATIC_LIBS
  "Raptor is a static library: link what it needs and define RAPTOR_STATIC"
  OFF)

################################################################

# The bundled libraries are git submodules

FOREACH(RASQAL_SUBMODULE_FILE libsv/sv.c libmtwist/mt.c)
  IF(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${RASQAL_SUBMODULE_FILE}")
    MESSAGE(FATAL_ERROR
      "${RASQAL_SUBMODULE_FILE} is missing. In a Git checkout run: "
      "git submodule update --init --recursive")
  ENDIF()
ENDFOREACH()

################################################################

# Parser sources
#
# Release tarballs ship the bison/flex generated SPARQL lexer and parser
# (src/sparql_lexer.c, src/sparql_parser.c and their headers), so flex
# and bison are only needed when they are regenerated.
SET(RASQAL_HAVE_PREBUILT_PARSERS FALSE)
IF(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/src/sparql_lexer.c
   AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/src/sparql_lexer.h
   AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/src/sparql_parser.c
   AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/src/sparql_parser.h)
  SET(RASQAL_HAVE_PREBUILT_PARSERS TRUE)
ENDIF()

IF(RASQAL_REGENERATE_PARSERS OR NOT RASQAL_HAVE_PREBUILT_PARSERS)
  SET(RASQAL_BUILD_PARSERS TRUE)
ELSE()
  SET(RASQAL_BUILD_PARSERS FALSE)
ENDIF()

# Python 3 also runs the SPARQL test suites
IF(RASQAL_BUILD_PARSERS)
  IF(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/libfsp/scripts/postprocess-flex.py")
    MESSAGE(FATAL_ERROR
      "libfsp/scripts/postprocess-flex.py is missing. In a Git checkout "
      "run: git submodule update --init --recursive")
  ENDIF()
  FIND_PACKAGE(Python3 REQUIRED COMPONENTS Interpreter)
  FIND_PACKAGE(BISON 3.4 REQUIRED)
  FIND_PACKAGE(FLEX 2.6.4 REQUIRED)
  IF(FLEX_VERSION VERSION_GREATER_EQUAL "2.6.5" AND FLEX_VERSION VERSION_LESS "2.7.3")
    MESSAGE(FATAL_ERROR
      "Flex ${FLEX_VERSION} is unsupported. Flex 2.6.5 through 2.7.2 can lose "
      "NUL bytes in batch scanners. Use Flex 2.6.4 or 2.7.3 or later.")
  ENDIF()
  MESSAGE(STATUS "Rasqal: regenerating the SPARQL lexer and parser (bison/flex/python3 required)")
ELSE()
  FIND_PACKAGE(Python3 COMPONENTS Interpreter)
  MESSAGE(STATUS "Rasqal: using the pre-generated parser sources in src/ (-DRASQAL_REGENERATE_PARSERS=ON forces regeneration)")
ENDIF()

################################################################

# Configuration checks

INCLUDE(CheckIncludeFile)
INCLUDE(CheckFunctionExists)
INCLUDE(CheckCSourceCompiles)
INCLUDE(CMakePushCheckState)
INCLUDE(TestBigEndian)

# The same extensions as AC_USE_SYSTEM_EXTENSIONS turns on in configure;
# src/rasqal_config_cmake.h.in defines them for the sources.
IF(NOT MSVC)
  LIST(APPEND CMAKE_REQUIRED_DEFINITIONS
    -D_ALL_SOURCE=1
    -D_DARWIN_C_SOURCE=1
    -D_GNU_SOURCE=1
    -D_NETBSD_SOURCE=1
    -D_OPENBSD_SOURCE=1
    -D__EXTENSIONS__=1
  )
ENDIF()

CHECK_INCLUDE_FILE(errno.h		HAVE_ERRNO_H)
CHECK_INCLUDE_FILE(fcntl.h		HAVE_FCNTL_H)
CHECK_INCLUDE_FILE(float.h		HAVE_FLOAT_H)
CHECK_INCLUDE_FILE(getopt.h		HAVE_GETOPT_H)
CHECK_INCLUDE_FILE(limits.h		HAVE_LIMITS_H)
CHECK_INCLUDE_FILE(math.h		HAVE_MATH_H)
CHECK_INCLUDE_FILE(regex.h		HAVE_REGEX_H)
CHECK_INCLUDE_FILE(stddef.h		HAVE_STDDEF_H)
CHECK_INCLUDE_FILE(stdint.h		HAVE_STDINT_H)
CHECK_INCLUDE_FILE(stdio.h		HAVE_STDIO_H)
CHECK_INCLUDE_FILE(stdlib.h		HAVE_STDLIB_H)
CHECK_INCLUDE_FILE(string.h		HAVE_STRING_H)
CHECK_INCLUDE_FILE(strings.h		HAVE_STRINGS_H)
CHECK_INCLUDE_FILE(sys/random.h		HAVE_SYS_RANDOM_H)
CHECK_INCLUDE_FILE(sys/time.h		HAVE_SYS_TIME_H)
CHECK_INCLUDE_FILE(sys/types.h		HAVE_SYS_TYPES_H)
CHECK_INCLUDE_FILE(time.h		HAVE_TIME_H)
CHECK_INCLUDE_FILE(unistd.h		HAVE_UNISTD_H)

CHECK_FUNCTION_EXISTS(access		HAVE_ACCESS)
CHECK_FUNCTION_EXISTS(_access		HAVE__ACCESS)
CHECK_FUNCTION_EXISTS(getopt		HAVE_GETOPT)
CHECK_FUNCTION_EXISTS(getopt_long	HAVE_GETOPT_LONG)
CHECK_FUNCTION_EXISTS(stricmp		HAVE_STRICMP)
CHECK_FUNCTION_EXISTS(_stricmp		HAVE__STRICMP)
CHECK_FUNCTION_EXISTS(strcasecmp	HAVE_STRCASECMP)
CHECK_FUNCTION_EXISTS(initstate_r	HAVE_INITSTATE_R)
CHECK_FUNCTION_EXISTS(initstate		HAVE_INITSTATE)
CHECK_FUNCTION_EXISTS(random_r		HAVE_RANDOM_R)
CHECK_FUNCTION_EXISTS(random		HAVE_RANDOM)
CHECK_FUNCTION_EXISTS(rand_r		HAVE_RAND_R)
CHECK_FUNCTION_EXISTS(rand		HAVE_RAND)
CHECK_FUNCTION_EXISTS(srand		HAVE_SRAND)
CHECK_FUNCTION_EXISTS(gettimeofday	HAVE_GETTIMEOFDAY)
CHECK_FUNCTION_EXISTS(gmtime_r		HAVE_GMTIME_R)
CHECK_FUNCTION_EXISTS(timegm		HAVE_TIMEGM)
# Operating system entropy sources, used for UUIDs
CHECK_FUNCTION_EXISTS(getrandom		HAVE_GETRANDOM)
CHECK_FUNCTION_EXISTS(getentropy	HAVE_GETENTROPY)
CHECK_FUNCTION_EXISTS(arc4random_buf	HAVE_ARC4RANDOM_BUF)

IF(DEFINED CMAKE_C_BYTE_ORDER)
  IF(CMAKE_C_BYTE_ORDER STREQUAL "BIG_ENDIAN")
    SET(WORDS_BIGENDIAN 1)
  ENDIF()
ELSE()
  TEST_BIG_ENDIAN(WORDS_BIGENDIAN)
ENDIF()

CHECK_C_SOURCE_COMPILES("
#include <stdio.h>
int main(void) { const char *name = __FUNCTION__; return !name[0]; }"
  HAVE___FUNCTION__
)

CMAKE_PUSH_CHECK_STATE()
IF(HAVE_GETOPT_H)
  LIST(APPEND CMAKE_REQUIRED_DEFINITIONS -DHAVE_GETOPT_H=1)
ENDIF()
IF(HAVE_UNISTD_H)
  LIST(APPEND CMAKE_REQUIRED_DEFINITIONS -DHAVE_UNISTD_H=1)
ENDIF()
CHECK_C_SOURCE_COMPILES("
#ifdef HAVE_GETOPT_H
#include <getopt.h>
#endif
#ifdef HAVE_UNISTD_H
#include <unistd.h>
#endif
int main(void) { int x = optind; return x; }"
  RASQAL_HAVE_OPTIND_DECLARATION
)
CMAKE_POP_CHECK_STATE()
IF(NOT RASQAL_HAVE_OPTIND_DECLARATION)
  SET(NEED_OPTIND_DECLARATION 1)
ENDIF()

CHECK_C_SOURCE_COMPILES("
#include <time.h>
int main(void) { struct tm my_time; my_time.tm_gmtoff = 0; return (int)my_time.tm_gmtoff; }"
  HAVE_TM_GMTOFF
)
CHECK_C_SOURCE_COMPILES("
#include <time.h>
int main(void) { struct tm my_time; my_time.__tm_gmtoff = 0; return (int)my_time.__tm_gmtoff; }"
  HAVE_TM___GMTOFF
)

# ceil, floor and round are always needed
CHECK_C_SOURCE_COMPILES("
#include <math.h>
#include <stdlib.h>
int main(int argc, char *argv[]) {
  double t = strtod(argv[argc - 1], NULL);
  return (int)(ceil(t) * floor(t) * round(t));
}"
  RASQAL_HAVE_MATH_IN_LIBC
)
SET(RASQAL_MATH_LIBRARIES)
IF(NOT RASQAL_HAVE_MATH_IN_LIBC)
  CMAKE_PUSH_CHECK_STATE()
  LIST(APPEND CMAKE_REQUIRED_LIBRARIES m)
  CHECK_C_SOURCE_COMPILES("
#include <math.h>
#include <stdlib.h>
int main(int argc, char *argv[]) {
  double t = strtod(argv[argc - 1], NULL);
  return (int)(ceil(t) * floor(t) * round(t));
}"
    RASQAL_HAVE_MATH_IN_LIBM
  )
  CMAKE_POP_CHECK_STATE()
  IF(NOT RASQAL_HAVE_MATH_IN_LIBM)
    MESSAGE(FATAL_ERROR
      "Could not find ceil, floor, round in default libs or with -lm")
  ENDIF()
  SET(RASQAL_MATH_LIBRARIES m)
ENDIF()

################################################################

# Third-party libraries/dependencies

IF(POLICY CMP0144)
  CMAKE_POLICY(SET CMP0144 NEW)
ENDIF()
FIND_PACKAGE(Raptor2 ${RAPTOR_MIN_VERSION} REQUIRED)

STRING(REPLACE "." ";" RAPTOR_VERSION_LIST "${RAPTOR2_VERSION}")
LIST(GET RAPTOR_VERSION_LIST 0 RAPTOR_VERSION_MAJOR)
LIST(GET RAPTOR_VERSION_LIST 1 RAPTOR_VERSION_MINOR)
LIST(GET RAPTOR_VERSION_LIST 2 RAPTOR_VERSION_RELEASE)
MATH(EXPR RAPTOR_VERSION_DEC "${RAPTOR_VERSION_MAJOR} * 10000 + ${RAPTOR_VERSION_MINOR} * 100 + ${RAPTOR_VERSION_RELEASE}")

CMAKE_PUSH_CHECK_STATE()
LIST(APPEND CMAKE_REQUIRED_LIBRARIES ${RAPTOR2_LIBRARIES})
IF(RAPTOR2_USE_STATIC_LIBS)
  LIST(APPEND CMAKE_REQUIRED_INCLUDES ${RAPTOR2_INCLUDE_DIRS})
  LIST(APPEND CMAKE_REQUIRED_DEFINITIONS -DRAPTOR_STATIC)
  UNSET(RASQAL_STATIC_RAPTOR_LINKS CACHE)
  CHECK_C_SOURCE_COMPILES("
#include <raptor2.h>
int main(void) {
  raptor_world* world = raptor_new_world();
  if(!world)
    return 1;
  raptor_free_world(world);
  return 0;
}"
    RASQAL_STATIC_RAPTOR_LINKS
  )
  IF(NOT RASQAL_STATIC_RAPTOR_LINKS)
    MESSAGE(FATAL_ERROR
      "Could not link the static Raptor library at ${RAPTOR2_LIBRARY} with its pkg-config dependencies. "
      "Check that the archive and the libraries listed in its raptor2.pc support this toolchain.")
  ENDIF()
ENDIF()
UNSET(HAVE_RAPTOR_PARSER_GET_ERROR_COUNT CACHE)
CHECK_FUNCTION_EXISTS(raptor_parser_get_error_count
  HAVE_RAPTOR_PARSER_GET_ERROR_COUNT)
CMAKE_POP_CHECK_STATE()

SET(RAPTOR_PC_MIN_VERSION ${RAPTOR_MIN_VERSION})
IF(HAVE_RAPTOR_PARSER_GET_ERROR_COUNT)
  SET(RAPTOR_PC_MIN_VERSION ${RAPTOR2_PARSER_ERROR_COUNT_VERSION})
ENDIF()

INCLUDE(RasqalDependencies)

################################################################

# Generated headers
#
# Both are written to the build tree, which comes first on the include path.

SET(RASQAL_QUERY_SPARQL 1)

CONFIGURE_FILE(
  src/rasqal_config_cmake.h.in
  src/rasqal_config.h
  @ONLY
)

# The sources include this after rasqal_config.h when WIN32 is defined
IF(WIN32)
  CONFIGURE_FILE(
    src/win32_rasqal_config_cmake.h.in
    src/win32_rasqal_config.h
    @ONLY
  )
ENDIF()

# rasqal.h.in wants 0 or 1 for these two, not defined or undefined
FUNCTION(RASQAL_CONFIGURE_RASQAL_H)
  FOREACH(RASQAL_HEADER_VARIABLE HAVE_SYS_TIME_H HAVE_TIME_H)
    IF(${RASQAL_HEADER_VARIABLE})
      SET(${RASQAL_HEADER_VARIABLE} 1)
    ELSE()
      SET(${RASQAL_HEADER_VARIABLE} 0)
    ENDIF()
  ENDFOREACH()
  CONFIGURE_FILE(
    src/rasqal.h.in
    src/rasqal.h
    @ONLY
  )
ENDFUNCTION()
RASQAL_CONFIGURE_RASQAL_H()

################################################################

MESSAGE(STATUS "
################################################################
Rasqal Configuration Summary
################################################################

    https://librdf.org/rasqal/

    Rasqal version              ${VERSION}
    Shared library version      ${RASQAL_LIBTOOL_VERSION} (libtool)

    Host OS                     ${CMAKE_SYSTEM_NAME}
    Host architecture           ${CMAKE_SYSTEM_PROCESSOR}

    General flags:
      CC                        ${CMAKE_C_COMPILER}
      CFLAGS                    ${CMAKE_C_FLAGS}
      LDFLAGS                   ${CMAKE_EXE_LINKER_FLAGS}
      Shared library            ${BUILD_SHARED_LIBS}

    Installation prefix:        ${CMAKE_INSTALL_PREFIX}

    Raptor version              ${RAPTOR2_VERSION}
    Raptor library              ${RAPTOR2_LIBRARY}
    Regex library               ${RASQAL_REGEX_LIBRARY}
    Message digest library      ${RASQAL_DIGEST_LIBRARY}
    UUID library                ${RASQAL_UUID_LIBRARY}
    Decimal library             ${RASQAL_DECIMAL_LIBRARY}
    Random approach             ${RASQAL_RANDOM_LIBRARY}
    SRJ result format (YAJL)    ${RASQAL_RESULT_FORMAT_SRJ}

    Parser sources              regenerate: ${RASQAL_BUILD_PARSERS}
      Python                    ${Python3_EXECUTABLE}
      Bison                     ${BISON_EXECUTABLE}
      Flex                      ${FLEX_EXECUTABLE}
")

################################################################

ADD_DEFINITIONS(-DHAVE_CONFIG_H)
IF(MSVC)
  ADD_COMPILE_OPTIONS(/utf-8)
ENDIF()

# Register tests for every generator, including the Windows Ninja build.
ENABLE_TESTING()

ADD_SUBDIRECTORY(src)
ADD_SUBDIRECTORY(utils)
ADD_SUBDIRECTORY(tests)

# end rasqal/CMakeLists.txt
