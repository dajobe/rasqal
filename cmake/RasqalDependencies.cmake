# cmake/RasqalDependencies.cmake
#
# Find the libraries Rasqal can use and choose between them, with the
# same order and defaults as configure.ac.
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
# Options (cache variables):
#   RASQAL_REGEX             - auto, pcre2, pcre, posix or none
#   RASQAL_DIGEST            - auto, mhash, gcrypt, internal or none
#   RASQAL_UUID              - auto, libuuid, ossp, libc, internal or none
#   RASQAL_DECIMAL           - auto, mpfr, gmp or none
#   RASQAL_RANDOM            - auto, mtwist, gmp, random_r, rand_r, random
#                              or rand
#   RASQAL_RESULT_FORMAT_SRJ - build the SPARQL Results JSON format (YAJL)
#   RASQAL_XML2              - look for the libxml2 XML Schema headers
#
# "auto" takes the first one that is available.  Naming one that is not
# available is an error.
#
# Outputs:
#   The variables substituted into src/rasqal_config_cmake.h.in
#   RASQAL_*_LIBRARY (REGEX, DIGEST, UUID, DECIMAL, RANDOM) - what was chosen
#   RASQAL_MTWIST                - TRUE to compile libmtwist into the library
#   RASQAL_DIGEST_INTERNAL       - TRUE to compile the internal digests
#   rasqal_external_include_dirs - Include directories for the chosen ones
#   rasqal_external_definitions  - Compile options for the chosen ones
#   rasqal_external_libraries    - Libraries to link the chosen ones
#   rasqal_pc_libs               - The same as pkg-config Libs.private flags

INCLUDE(CheckCSourceCompiles)
INCLUDE(CheckFunctionExists)
INCLUDE(CheckIncludeFile)
INCLUDE(CMakeParseArguments)
INCLUDE(CMakePushCheckState)

FIND_PACKAGE(PkgConfig QUIET)

SET(rasqal_external_include_dirs)
SET(rasqal_external_definitions)
SET(rasqal_external_libraries)
SET(rasqal_pc_libs)


# RASQAL_PC_LIB_FLAGS(<output> <library>...)
#
# Turn libraries, as given to TARGET_LINK_LIBRARIES, into flags for the
# Libs.private line of a pkg-config file.
FUNCTION(RASQAL_PC_LIB_FLAGS OUTPUT)
  SET(_dirs)
  SET(_flags)
  FOREACH(_lib IN LISTS ARGN)
    IF(_lib MATCHES "^-")
      LIST(APPEND _flags "${_lib}")
    ELSEIF(IS_ABSOLUTE "${_lib}")
      GET_FILENAME_COMPONENT(_dir "${_lib}" DIRECTORY)
      GET_FILENAME_COMPONENT(_name "${_lib}" NAME)
      SET(_stem)
      IF(_name MATCHES "^lib(.+)\\.(a|so|dylib|tbd|dll\\.a)$")
        SET(_stem "${CMAKE_MATCH_1}")
      ELSEIF(_name MATCHES "^(.+)\\.lib$")
        SET(_stem "${CMAKE_MATCH_1}")
      ENDIF()
      IF(_stem)
        # A -L for a default directory could hide a library of a later one
        LIST(FIND CMAKE_C_IMPLICIT_LINK_DIRECTORIES "${_dir}" _implicit)
        IF(_implicit EQUAL -1)
          LIST(APPEND _dirs "-L\"${_dir}\"")
        ENDIF()
        LIST(APPEND _flags "-l${_stem}")
      ELSE()
        LIST(APPEND _flags "\"${_lib}\"")
      ENDIF()
    ELSE()
      LIST(APPEND _flags "-l${_lib}")
    ENDIF()
  ENDFOREACH()
  IF(_dirs)
    LIST(REMOVE_DUPLICATES _dirs)
  ENDIF()
  STRING(JOIN " " _result ${_dirs} ${_flags})
  SET(${OUTPUT} "${_result}" PARENT_SCOPE)
ENDFUNCTION()


# RASQAL_FIND_LIBRARY(<prefix> [PKG_CONFIG <module>...]
#                     HEADER <header> [PATH_SUFFIXES <suffix>...]
#                     NAMES <library name>...)
#
# Find a library with pkg-config or, without it, by its header and name.
# Sets <prefix>_FOUND, <prefix>_VERSION (pkg-config only),
# <prefix>_INCLUDE_DIRS, <prefix>_CFLAGS_OTHER, <prefix>_LIBRARIES and
# <prefix>_PC_LIBS.
FUNCTION(RASQAL_FIND_LIBRARY PREFIX)
  CMAKE_PARSE_ARGUMENTS(ARG "" "HEADER" "PKG_CONFIG;NAMES;PATH_SUFFIXES" ${ARGN})

  SET(_found FALSE)
  SET(_version)
  SET(_include_dirs)
  SET(_cflags_other)
  SET(_libraries)
  SET(_pc_libs)

  IF(PKG_CONFIG_FOUND AND ARG_PKG_CONFIG)
    PKG_CHECK_MODULES(PC_${PREFIX} QUIET ${ARG_PKG_CONFIG})
  ENDIF()

  IF(PC_${PREFIX}_FOUND)
    SET(_found TRUE)
    SET(_version "${PC_${PREFIX}_VERSION}")
    SET(_include_dirs ${PC_${PREFIX}_INCLUDE_DIRS})
    SET(_cflags_other ${PC_${PREFIX}_CFLAGS_OTHER})
    SET(_libraries ${PC_${PREFIX}_LINK_LIBRARIES})
  ELSE()
    FIND_PATH(${PREFIX}_INCLUDE_DIR
      NAMES ${ARG_HEADER}
      PATH_SUFFIXES ${ARG_PATH_SUFFIXES}
    )
    FIND_LIBRARY(${PREFIX}_LIBRARY NAMES ${ARG_NAMES})
    MARK_AS_ADVANCED(${PREFIX}_INCLUDE_DIR ${PREFIX}_LIBRARY)
    IF(${PREFIX}_INCLUDE_DIR AND ${PREFIX}_LIBRARY)
      SET(_found TRUE)
      SET(_include_dirs ${${PREFIX}_INCLUDE_DIR})
      SET(_libraries ${${PREFIX}_LIBRARY})
    ENDIF()
  ENDIF()
  RASQAL_PC_LIB_FLAGS(_pc_libs ${_libraries})

  SET(${PREFIX}_FOUND ${_found} PARENT_SCOPE)
  SET(${PREFIX}_VERSION "${_version}" PARENT_SCOPE)
  SET(${PREFIX}_INCLUDE_DIRS "${_include_dirs}" PARENT_SCOPE)
  SET(${PREFIX}_CFLAGS_OTHER "${_cflags_other}" PARENT_SCOPE)
  SET(${PREFIX}_LIBRARIES "${_libraries}" PARENT_SCOPE)
  SET(${PREFIX}_PC_LIBS "${_pc_libs}" PARENT_SCOPE)
ENDFUNCTION()


# RASQAL_CHECK_LIBRARY(<prefix> <result variable> <source>)
#
# Check that a C program using the library <prefix> found by
# RASQAL_FIND_LIBRARY compiles and links.
MACRO(RASQAL_CHECK_LIBRARY PREFIX VARIABLE SOURCE)
  CMAKE_PUSH_CHECK_STATE()
  LIST(APPEND CMAKE_REQUIRED_INCLUDES ${${PREFIX}_INCLUDE_DIRS})
  LIST(APPEND CMAKE_REQUIRED_LIBRARIES ${${PREFIX}_LIBRARIES})
  LIST(APPEND CMAKE_REQUIRED_DEFINITIONS ${${PREFIX}_CFLAGS_OTHER})
  CHECK_C_SOURCE_COMPILES("${SOURCE}" ${VARIABLE})
  CMAKE_POP_CHECK_STATE()
ENDMACRO()


# RASQAL_USE_LIBRARY(<prefix>)
#
# Build and link Rasqal with the library <prefix>.
MACRO(RASQAL_USE_LIBRARY PREFIX)
  LIST(APPEND rasqal_external_include_dirs ${${PREFIX}_INCLUDE_DIRS})
  LIST(APPEND rasqal_external_definitions ${${PREFIX}_CFLAGS_OTHER})
  LIST(APPEND rasqal_external_libraries ${${PREFIX}_LIBRARIES})
  IF(${PREFIX}_PC_LIBS)
    LIST(APPEND rasqal_pc_libs "${${PREFIX}_PC_LIBS}")
  ENDIF()
ENDMACRO()


# RASQAL_CHOOSE(<output> <option> <description> <candidate>...)
#
# Choose the value of the cache variable <option> or, if that is "auto",
# the first <candidate> that is available.  The candidate <name> is
# available when the variable rasqal_have_<option>_<name> is true.
FUNCTION(RASQAL_CHOOSE OUTPUT OPTION DESCRIPTION)
  SET(_choice)
  IF(${OPTION} STREQUAL "auto")
    FOREACH(_candidate IN LISTS ARGN)
      IF(rasqal_have_${OPTION}_${_candidate})
        SET(_choice ${_candidate})
        BREAK()
      ENDIF()
    ENDFOREACH()
  ELSE()
    LIST(FIND ARGN "${${OPTION}}" _index)
    IF(_index EQUAL -1)
      STRING(JOIN ", " _candidates auto ${ARGN})
      MESSAGE(FATAL_ERROR
        "Unsupported ${OPTION}=${${OPTION}}. Use one of: ${_candidates}.")
    ENDIF()
    IF(NOT rasqal_have_${OPTION}_${${OPTION}})
      MESSAGE(FATAL_ERROR
        "${OPTION}=${${OPTION}} was requested but it is not available.")
    ENDIF()
    SET(_choice ${${OPTION}})
  ENDIF()
  MESSAGE(STATUS "${DESCRIPTION}: ${_choice}")
  SET(${OUTPUT} ${_choice} PARENT_SCOPE)
ENDFUNCTION()


################################################################

# Regex library: PCRE2, PCRE or POSIX

SET(RASQAL_REGEX auto CACHE STRING
  "Regex library (auto, pcre2, pcre, posix or none)")
SET_PROPERTY(CACHE RASQAL_REGEX PROPERTY STRINGS auto pcre2 pcre posix none)

SET(PCRE2_MIN_VERSION 10.37)
RASQAL_FIND_LIBRARY(PCRE2
  PKG_CONFIG "libpcre2-8>=${PCRE2_MIN_VERSION}"
  HEADER pcre2.h
  NAMES pcre2-8
)
IF(PCRE2_FOUND AND NOT PCRE2_VERSION)
  # Found without pkg-config, so take the version from the header
  FILE(STRINGS "${PCRE2_INCLUDE_DIRS}/pcre2.h" _pcre2_version_lines
    REGEX "^#define[ \t]+PCRE2_(MAJOR|MINOR)[ \t]+[0-9]+")
  STRING(REGEX REPLACE ".*PCRE2_MAJOR[ \t]+([0-9]+).*" "\\1"
    _pcre2_major "${_pcre2_version_lines}")
  STRING(REGEX REPLACE ".*PCRE2_MINOR[ \t]+([0-9]+).*" "\\1"
    _pcre2_minor "${_pcre2_version_lines}")
  SET(PCRE2_VERSION "${_pcre2_major}.${_pcre2_minor}")
  IF(PCRE2_VERSION VERSION_LESS PCRE2_MIN_VERSION)
    MESSAGE(STATUS
      "PCRE2 ${PCRE2_VERSION} is too old - need ${PCRE2_MIN_VERSION}")
    SET(PCRE2_FOUND FALSE)
  ENDIF()
ENDIF()
IF(PCRE2_FOUND)
  RASQAL_CHECK_LIBRARY(PCRE2 HAVE_REGEX_PCRE2 "
#define PCRE2_CODE_UNIT_WIDTH 8
#include <pcre2.h>
int main(void) {
  int error;
  PCRE2_SIZE offset;
  pcre2_code* re = pcre2_compile((PCRE2_SPTR)\"abc\", PCRE2_ZERO_TERMINATED,
                                 0, &error, &offset, NULL);
  pcre2_code_free(re);
  return 0;
}")
ENDIF()

RASQAL_FIND_LIBRARY(PCRE
  PKG_CONFIG "libpcre>=3.9"
  HEADER pcre.h
  NAMES pcre
)
IF(PCRE_FOUND)
  RASQAL_CHECK_LIBRARY(PCRE HAVE_REGEX_PCRE "
#include <pcre.h>
int main(void) {
  const char* error;
  int offset;
  pcre* re = pcre_compile(\"abc\", 0, &error, &offset, NULL);
  return re == NULL;
}")
ENDIF()

IF(HAVE_REGEX_H)
  CHECK_C_SOURCE_COMPILES("
#include <sys/types.h>
#include <regex.h>
int main(void) {
  regex_t reg;
  const char* pat = \"abc\";
  return regcomp(&reg, pat, 0);
}" HAVE_REGEX_POSIX)
ENDIF()

SET(rasqal_have_RASQAL_REGEX_pcre2 ${HAVE_REGEX_PCRE2})
SET(rasqal_have_RASQAL_REGEX_pcre ${HAVE_REGEX_PCRE})
SET(rasqal_have_RASQAL_REGEX_posix ${HAVE_REGEX_POSIX})
SET(rasqal_have_RASQAL_REGEX_none TRUE)
RASQAL_CHOOSE(RASQAL_REGEX_LIBRARY RASQAL_REGEX "Regex library"
  pcre2 pcre posix none)

IF(RASQAL_REGEX_LIBRARY STREQUAL "pcre2")
  SET(RASQAL_REGEX_PCRE2 1)
  RASQAL_USE_LIBRARY(PCRE2)
ELSEIF(RASQAL_REGEX_LIBRARY STREQUAL "pcre")
  SET(RASQAL_REGEX_PCRE 1)
  RASQAL_USE_LIBRARY(PCRE)
ELSEIF(RASQAL_REGEX_LIBRARY STREQUAL "posix")
  SET(RASQAL_REGEX_POSIX 1)
ELSE()
  SET(RASQAL_REGEX_NONE 1)
  MESSAGE(WARNING
    "No regex library - SPARQL REGEX() and REPLACE() will not work")
ENDIF()


################################################################

# Message digest library: mhash, gcrypt or internal routines

SET(RASQAL_DIGEST auto CACHE STRING
  "Message digest library (auto, mhash, gcrypt, internal or none)")
SET_PROPERTY(CACHE RASQAL_DIGEST PROPERTY STRINGS
  auto mhash gcrypt internal none)

RASQAL_FIND_LIBRARY(MHASH
  HEADER mhash.h
  NAMES mhash
)
IF(MHASH_FOUND)
  SET(HAVE_MHASH_H 1)
  RASQAL_CHECK_LIBRARY(MHASH RASQAL_HAVE_DIGEST_MHASH "
#include <mhash.h>
int main(void) {
  MHASH m = mhash_init(MHASH_MD5);
  return m == MHASH_FAILED;
}")
ENDIF()

RASQAL_FIND_LIBRARY(GCRYPT
  PKG_CONFIG libgcrypt
  HEADER gcrypt.h
  NAMES gcrypt
)
IF(GCRYPT_FOUND)
  SET(HAVE_GCRYPT_H 1)
  RASQAL_CHECK_LIBRARY(GCRYPT RASQAL_HAVE_DIGEST_GCRYPT "
#include <gcrypt.h>
int main(void) {
  gcry_md_hd_t hash;
  gcry_md_open(&hash, GCRY_MD_MD5, 0);
  return 0;
}")
ENDIF()

SET(rasqal_have_RASQAL_DIGEST_mhash ${RASQAL_HAVE_DIGEST_MHASH})
SET(rasqal_have_RASQAL_DIGEST_gcrypt ${RASQAL_HAVE_DIGEST_GCRYPT})
SET(rasqal_have_RASQAL_DIGEST_internal TRUE)
SET(rasqal_have_RASQAL_DIGEST_none TRUE)
RASQAL_CHOOSE(RASQAL_DIGEST_LIBRARY RASQAL_DIGEST "Message digest library"
  mhash gcrypt internal none)

SET(RASQAL_DIGEST_INTERNAL)
IF(RASQAL_DIGEST_LIBRARY STREQUAL "mhash")
  SET(RASQAL_DIGEST_MHASH 1)
  RASQAL_USE_LIBRARY(MHASH)
ELSEIF(RASQAL_DIGEST_LIBRARY STREQUAL "gcrypt")
  SET(RASQAL_DIGEST_GCRYPT 1)
  RASQAL_USE_LIBRARY(GCRYPT)
ELSEIF(RASQAL_DIGEST_LIBRARY STREQUAL "internal")
  SET(RASQAL_DIGEST_INTERNAL 1)
ELSE()
  SET(RASQAL_DIGEST_NONE 1)
  MESSAGE(WARNING
    "No message digest library - the SPARQL hash functions will not work")
ENDIF()


################################################################

# YAJL for the SPARQL Results JSON (SRJ) format

FIND_PACKAGE(YAJL)
IF(YAJL_FOUND)
  SET(HAVE_YAJL_YAJL_PARSE_H 1)
ENDIF()

SET(RASQAL_RESULT_FORMAT_SRJ ${YAJL_FOUND} CACHE BOOL
  "Build the SPARQL Results JSON (SRJ) result format (needs YAJL).")
IF(RASQAL_RESULT_FORMAT_SRJ)
  IF(NOT YAJL_FOUND)
    MESSAGE(FATAL_ERROR
      "RASQAL_RESULT_FORMAT_SRJ is ON but the YAJL library was not found.")
  ENDIF()
  # rasqal_format_srj.c uses the YAJL 2.x API when HAVE_YAJL2 is defined
  # and the incompatible 1.x API otherwise.
  IF(YAJL_VERSION_MAJOR AND NOT YAJL_VERSION_MAJOR LESS 2)
    SET(HAVE_YAJL2 1)
  ENDIF()
  LIST(APPEND rasqal_external_include_dirs ${YAJL_INCLUDE_DIRS})
  LIST(APPEND rasqal_external_libraries ${YAJL_LIBRARIES})
  RASQAL_PC_LIB_FLAGS(_yajl_pc_libs ${YAJL_LIBRARIES})
  LIST(APPEND rasqal_pc_libs "${_yajl_pc_libs}")
ENDIF()
MESSAGE(STATUS "SRJ result format: ${RASQAL_RESULT_FORMAT_SRJ}")


################################################################

# UUID library: libuuid, OSSP uuid, the C library or internal routines

SET(RASQAL_UUID auto CACHE STRING
  "UUID library (auto, libuuid, ossp, libc, internal or none)")
SET_PROPERTY(CACHE RASQAL_UUID PROPERTY STRINGS
  auto libuuid ossp libc internal none)

RASQAL_FIND_LIBRARY(LIBUUID
  PKG_CONFIG uuid
  HEADER uuid.h
  PATH_SUFFIXES uuid
  NAMES uuid
)
IF(LIBUUID_FOUND)
  # OSSP uuid has the same header name and must not be taken for libuuid
  RASQAL_CHECK_LIBRARY(LIBUUID RASQAL_HAVE_UUID_LIBUUID "
#include <uuid.h>
#if defined(UUID_LEN_BIN) && defined(UUID_VERSION)
#error OSSP uuid
#endif
int main(void) {
  uuid_t data;
  uuid_clear(data);
  return 0;
}")
ENDIF()

RASQAL_FIND_LIBRARY(OSSP_UUID
  PKG_CONFIG ossp-uuid
  HEADER uuid.h
  PATH_SUFFIXES ossp
  NAMES ossp-uuid
)
IF(OSSP_UUID_FOUND)
  RASQAL_CHECK_LIBRARY(OSSP_UUID RASQAL_HAVE_UUID_OSSP "
#include <uuid.h>
int main(void) {
  uuid_t* data;
  uuid_create(&data);
  return 0;
}")
ENDIF()

CHECK_INCLUDE_FILE(uuid/uuid.h HAVE_UUID_UUID_H)
IF(HAVE_UUID_UUID_H)
  CHECK_C_SOURCE_COMPILES("
#include <uuid/uuid.h>
int main(void) {
  uuid_t data;
  uuid_clear(data);
  return 0;
}" RASQAL_HAVE_UUID_LIBC)
ENDIF()

SET(rasqal_have_RASQAL_UUID_libuuid ${RASQAL_HAVE_UUID_LIBUUID})
SET(rasqal_have_RASQAL_UUID_ossp ${RASQAL_HAVE_UUID_OSSP})
SET(rasqal_have_RASQAL_UUID_libc ${RASQAL_HAVE_UUID_LIBC})
SET(rasqal_have_RASQAL_UUID_internal TRUE)
SET(rasqal_have_RASQAL_UUID_none TRUE)
RASQAL_CHOOSE(RASQAL_UUID_LIBRARY RASQAL_UUID "UUID library"
  libuuid ossp libc internal none)

IF(RASQAL_UUID_LIBRARY STREQUAL "libuuid")
  SET(RASQAL_UUID_LIBUUID 1)
  RASQAL_USE_LIBRARY(LIBUUID)
ELSEIF(RASQAL_UUID_LIBRARY STREQUAL "ossp")
  SET(RASQAL_UUID_OSSP 1)
  RASQAL_USE_LIBRARY(OSSP_UUID)
ELSEIF(RASQAL_UUID_LIBRARY STREQUAL "libc")
  SET(RASQAL_UUID_LIBC 1)
ELSEIF(RASQAL_UUID_LIBRARY STREQUAL "internal")
  SET(RASQAL_UUID_INTERNAL 1)
ELSE()
  SET(RASQAL_UUID_NONE 1)
  MESSAGE(WARNING "No UUID library - SPARQL UUID() and STRUUID() will not work")
ENDIF()


################################################################

# Decimal library: MPFR, GNU MP or none

SET(RASQAL_DECIMAL auto CACHE STRING
  "Decimal library (auto, mpfr, gmp or none)")
SET_PROPERTY(CACHE RASQAL_DECIMAL PROPERTY STRINGS auto mpfr gmp none)

RASQAL_FIND_LIBRARY(GMP
  PKG_CONFIG gmp
  HEADER gmp.h
  NAMES gmp
)
IF(GMP_FOUND)
  SET(HAVE_GMP_H 1)
  RASQAL_CHECK_LIBRARY(GMP RASQAL_HAVE_GMP "
#include <gmp.h>
int main(void) {
  mpz_t n;
  mpz_init(n);
  return 0;
}")
  RASQAL_CHECK_LIBRARY(GMP RASQAL_HAVE_GMP_RANDOM "
#include <gmp.h>
int main(void) {
  gmp_randstate_t r;
  unsigned int ui = 12345;
  mpz_t iresult;
  mpz_t n;
  mpf_t fresult;

  gmp_randinit_default(r);

  gmp_randseed_ui(r, ui);
  mpz_init(iresult);
  mpz_init_set_ui(n, 12345);
  mpz_urandomm(iresult, r, n);
  mpz_clear(iresult);

  mpf_init(fresult);
  mpf_urandomb(fresult, r, 5);
  mpf_clear(fresult);
  mpz_clear(n);

  gmp_randclear(r);
  return 0;
}")
  RASQAL_CHECK_LIBRARY(GMP HAVE_GMP_VERSION "
#include <gmp.h>
int main(void) {
  const char* v = gmp_version;
  return v == 0;
}")
ENDIF()

RASQAL_FIND_LIBRARY(MPFR
  PKG_CONFIG mpfr
  HEADER mpfr.h
  NAMES mpfr
)
IF(MPFR_FOUND)
  SET(HAVE_MPFR_H 1)
  # mpfr.h includes gmp.h
  LIST(APPEND MPFR_INCLUDE_DIRS ${GMP_INCLUDE_DIRS})
  # mpfr_snprintf() is the newest function used: MPFR 2.4.0
  RASQAL_CHECK_LIBRARY(MPFR RASQAL_HAVE_MPFR "
#include <stdio.h>
#include <mpfr.h>
int main(void) {
  char buf[32];
  mpfr_t f;
  mpfr_init(f);
  mpfr_snprintf(buf, sizeof(buf), \"%Rf\", f);
  mpfr_clear(f);
  return 0;
}")
ENDIF()

SET(rasqal_have_RASQAL_DECIMAL_mpfr ${RASQAL_HAVE_MPFR})
SET(rasqal_have_RASQAL_DECIMAL_gmp ${RASQAL_HAVE_GMP})
SET(rasqal_have_RASQAL_DECIMAL_none TRUE)
RASQAL_CHOOSE(RASQAL_DECIMAL_LIBRARY RASQAL_DECIMAL "Decimal library"
  mpfr gmp none)

IF(RASQAL_DECIMAL_LIBRARY STREQUAL "mpfr")
  SET(RASQAL_DECIMAL_MPFR 1)
  RASQAL_USE_LIBRARY(MPFR)
ELSEIF(RASQAL_DECIMAL_LIBRARY STREQUAL "gmp")
  SET(RASQAL_DECIMAL_GMP 1)
  RASQAL_USE_LIBRARY(GMP)
ELSE()
  SET(RASQAL_DECIMAL_NONE 1)
ENDIF()


################################################################

# Random number generator

SET(RASQAL_RANDOM auto CACHE STRING
  "Random numbers (auto, mtwist, gmp, random_r, rand_r, random or rand)")
SET_PROPERTY(CACHE RASQAL_RANDOM PROPERTY STRINGS
  auto mtwist gmp random_r rand_r random rand)

SET(rasqal_have_RASQAL_RANDOM_mtwist TRUE)
SET(rasqal_have_RASQAL_RANDOM_gmp ${RASQAL_HAVE_GMP_RANDOM})
IF(HAVE_INITSTATE_R AND HAVE_RANDOM_R)
  SET(rasqal_have_RASQAL_RANDOM_random_r TRUE)
ENDIF()
SET(rasqal_have_RASQAL_RANDOM_rand_r ${HAVE_RAND_R})
IF(HAVE_INITSTATE AND HAVE_RANDOM)
  SET(rasqal_have_RASQAL_RANDOM_random TRUE)
ENDIF()
IF(HAVE_SRAND AND HAVE_RAND)
  SET(rasqal_have_RASQAL_RANDOM_rand TRUE)
ENDIF()
RASQAL_CHOOSE(RASQAL_RANDOM_LIBRARY RASQAL_RANDOM "Random numbers"
  mtwist gmp random_r rand_r random rand)

SET(RASQAL_MTWIST FALSE)
IF(RASQAL_RANDOM_LIBRARY STREQUAL "mtwist")
  SET(RANDOM_ALGO_MTWIST 1)
  SET(RASQAL_MTWIST TRUE)
ELSEIF(RASQAL_RANDOM_LIBRARY STREQUAL "gmp")
  SET(RANDOM_ALGO_GMP_RAND 1)
  IF(NOT RASQAL_DECIMAL_LIBRARY STREQUAL "gmp")
    RASQAL_USE_LIBRARY(GMP)
  ENDIF()
ELSEIF(RASQAL_RANDOM_LIBRARY STREQUAL "random_r")
  SET(RANDOM_ALGO_RANDOM_R 1)
ELSEIF(RASQAL_RANDOM_LIBRARY STREQUAL "rand_r")
  SET(RANDOM_ALGO_RAND_R 1)
ELSEIF(RASQAL_RANDOM_LIBRARY STREQUAL "random")
  SET(RANDOM_ALGO_RANDOM 1)
ELSE()
  SET(RANDOM_ALGO_RAND 1)
ENDIF()


################################################################

# libxml2 XML Schema headers

OPTION(RASQAL_XML2 "Look for the libxml2 XML Schema headers" ON)
IF(RASQAL_XML2)
  FIND_PACKAGE(LibXml2 2.6.8)
  IF(LIBXML2_FOUND)
    CMAKE_PUSH_CHECK_STATE()
    LIST(APPEND CMAKE_REQUIRED_INCLUDES ${LIBXML2_INCLUDE_DIR})
    CHECK_INCLUDE_FILE(libxml/xmlschemas.h HAVE_LIBXML_XMLSCHEMAS_H)
    CHECK_INCLUDE_FILE(libxml/xmlschemastypes.h HAVE_LIBXML_XMLSCHEMASTYPES_H)
    CHECK_INCLUDE_FILE(libxml/schemasInternals.h HAVE_LIBXML_SCHEMASINTERNALS_H)
    CMAKE_POP_CHECK_STATE()
  ENDIF()
ELSE()
  # Hide the cached results of an earlier run with the option ON
  SET(HAVE_LIBXML_XMLSCHEMAS_H 0)
  SET(HAVE_LIBXML_XMLSCHEMASTYPES_H 0)
  SET(HAVE_LIBXML_SCHEMASINTERNALS_H 0)
ENDIF()

# end cmake/RasqalDependencies.cmake
