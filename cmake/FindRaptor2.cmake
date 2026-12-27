# cmake/FindRaptor2.cmake
#
# Find the Raptor RDF Syntax Library, version 2.
#
# pkg-config is used when it is available.  Otherwise, or to choose another
# installation, set RAPTOR2_ROOT (variable or environment) to the prefix
# Raptor was installed in.
#
# Input:
#   RAPTOR2_USE_STATIC_LIBS - Raptor is a static library: also link the
#                             libraries it needs and define RAPTOR_STATIC
#
# Outputs:
#   Raptor2_FOUND        - TRUE if Raptor was found
#   RAPTOR2_VERSION      - Its version, such as 2.0.16
#   RAPTOR2_INCLUDE_DIRS - Directories for raptor2.h
#   RAPTOR2_LIBRARIES    - Libraries to link with
#   RAPTOR2_DEFINITIONS  - Compile definitions needed to use it
#   RAPTOR2_PC_LIBS      - The private libraries as pkg-config flags

FIND_PACKAGE(PkgConfig QUIET)
IF(PKG_CONFIG_FOUND)
  PKG_CHECK_MODULES(PC_RAPTOR2 QUIET raptor2)
ENDIF()

FIND_PATH(RAPTOR2_INCLUDE_DIR
  NAMES raptor2.h
  HINTS ${RAPTOR2_ROOT} ENV RAPTOR2_ROOT ${PC_RAPTOR2_INCLUDE_DIRS}
  PATH_SUFFIXES raptor2 include/raptor2
)

IF(RAPTOR2_USE_STATIC_LIBS AND NOT MSVC)
  SET(_raptor2_saved_library_suffixes ${CMAKE_FIND_LIBRARY_SUFFIXES})
  SET(CMAKE_FIND_LIBRARY_SUFFIXES ${CMAKE_STATIC_LIBRARY_SUFFIX})
  FIND_LIBRARY(RAPTOR2_STATIC_LIBRARY
    NAMES raptor2
    HINTS ${RAPTOR2_ROOT} ENV RAPTOR2_ROOT ${PC_RAPTOR2_LIBRARY_DIRS}
    PATH_SUFFIXES lib
  )
  SET(CMAKE_FIND_LIBRARY_SUFFIXES ${_raptor2_saved_library_suffixes})
  SET(RAPTOR2_LIBRARY ${RAPTOR2_STATIC_LIBRARY})
  MARK_AS_ADVANCED(RAPTOR2_STATIC_LIBRARY)
ELSE()
  FIND_LIBRARY(RAPTOR2_LIBRARY
    NAMES raptor2
    HINTS ${RAPTOR2_ROOT} ENV RAPTOR2_ROOT ${PC_RAPTOR2_LIBRARY_DIRS}
    PATH_SUFFIXES lib
  )
ENDIF()

SET(RAPTOR2_VERSION)
IF(RAPTOR2_INCLUDE_DIR AND EXISTS "${RAPTOR2_INCLUDE_DIR}/raptor2.h")
  FILE(STRINGS "${RAPTOR2_INCLUDE_DIR}/raptor2.h" _raptor2_version_line
    REGEX "^#define[ \t]+RAPTOR_VERSION_STRING[ \t]+\"[0-9.]+\"")
  STRING(REGEX REPLACE "^#define[ \t]+RAPTOR_VERSION_STRING[ \t]+\"([0-9.]+)\".*"
    "\\1" RAPTOR2_VERSION "${_raptor2_version_line}")
  UNSET(_raptor2_version_line)
ENDIF()

INCLUDE(FindPackageHandleStandardArgs)
FIND_PACKAGE_HANDLE_STANDARD_ARGS(Raptor2
  REQUIRED_VARS RAPTOR2_LIBRARY RAPTOR2_INCLUDE_DIR
  VERSION_VAR RAPTOR2_VERSION
)

SET(RAPTOR2_INCLUDE_DIRS ${RAPTOR2_INCLUDE_DIR})
SET(RAPTOR2_LIBRARIES ${RAPTOR2_LIBRARY})
SET(RAPTOR2_DEFINITIONS)
SET(RAPTOR2_PC_LIBS)

IF(Raptor2_FOUND AND RAPTOR2_USE_STATIC_LIBS)
  IF(NOT PKG_CONFIG_FOUND)
    MESSAGE(FATAL_ERROR
      "Static Raptor requires pkg-config and the raptor2.pc file for ${RAPTOR2_LIBRARY}.")
  ENDIF()

  GET_FILENAME_COMPONENT(_raptor2_library_dir "${RAPTOR2_LIBRARY}" DIRECTORY)
  GET_FILENAME_COMPONENT(_raptor2_library_dir "${_raptor2_library_dir}" REALPATH)
  SET(_raptor2_pkg_config ${PKG_CONFIG_EXECUTABLE} ${PKG_CONFIG_ARGN})
  SET(_raptor2_saved_pkg_config_path "$ENV{PKG_CONFIG_PATH}")
  IF(EXISTS "${_raptor2_library_dir}/pkgconfig/raptor2.pc")
    IF(CMAKE_HOST_WIN32)
      SET(_raptor2_path_separator ";")
    ELSE()
      SET(_raptor2_path_separator ":")
    ENDIF()
    SET(ENV{PKG_CONFIG_PATH} "${_raptor2_library_dir}/pkgconfig")
    IF(_raptor2_saved_pkg_config_path)
      SET(ENV{PKG_CONFIG_PATH}
        "$ENV{PKG_CONFIG_PATH}${_raptor2_path_separator}${_raptor2_saved_pkg_config_path}")
    ENDIF()
  ENDIF()

  EXECUTE_PROCESS(COMMAND ${_raptor2_pkg_config} --variable=libdir raptor2
    OUTPUT_VARIABLE _raptor2_pc_libdir OUTPUT_STRIP_TRAILING_WHITESPACE
    ERROR_QUIET)
  STRING(REPLACE "\\ " " " _raptor2_pc_libdir "${_raptor2_pc_libdir}")
  GET_FILENAME_COMPONENT(_raptor2_pc_libdir "${_raptor2_pc_libdir}" REALPATH)

  # pkgconf escapes a relocated prefix when expanding -L and -I flags.
  # This handles older raptor2.pc files that leave those flags unquoted.
  IF(_raptor2_pc_libdir MATCHES " " AND _raptor2_pc_libdir STREQUAL _raptor2_library_dir)
    EXECUTE_PROCESS(COMMAND ${_raptor2_pkg_config} --define-prefix --variable=libdir raptor2
      OUTPUT_VARIABLE _raptor2_relocated_libdir OUTPUT_STRIP_TRAILING_WHITESPACE
      ERROR_QUIET)
    STRING(REPLACE "\\ " " " _raptor2_relocated_libdir "${_raptor2_relocated_libdir}")
    GET_FILENAME_COMPONENT(_raptor2_relocated_libdir "${_raptor2_relocated_libdir}" REALPATH)
    IF(_raptor2_relocated_libdir STREQUAL _raptor2_library_dir)
      LIST(APPEND _raptor2_pkg_config --define-prefix)
    ENDIF()
  ENDIF()

  # Read by module name after selecting the search path. Some pkgconf
  # versions split an absolute .pc module name at spaces.
  EXECUTE_PROCESS(COMMAND ${_raptor2_pkg_config} --static --libs raptor2
    RESULT_VARIABLE _raptor2_pc_status
    OUTPUT_VARIABLE _raptor2_static_flags OUTPUT_STRIP_TRAILING_WHITESPACE
    ERROR_QUIET)
  SET(ENV{PKG_CONFIG_PATH} "${_raptor2_saved_pkg_config_path}")
  SEPARATE_ARGUMENTS(_raptor2_static_flags UNIX_COMMAND "${_raptor2_static_flags}")
  IF(NOT _raptor2_pc_status EQUAL 0
     OR NOT _raptor2_library_dir STREQUAL _raptor2_pc_libdir
     OR NOT "-lraptor2" IN_LIST _raptor2_static_flags)
    MESSAGE(FATAL_ERROR
      "Could not find matching pkg-config metadata and private dependencies for ${RAPTOR2_LIBRARY}. "
      "Set PKG_CONFIG_PATH to the directory containing its raptor2.pc file.")
  ENDIF()

  SET(RAPTOR2_DEFINITIONS RAPTOR_STATIC)
  SET(_raptor2_static_library_dirs)
  SET(_raptor2_static_dependencies)
  FOREACH(_raptor2_flag IN LISTS _raptor2_static_flags)
    IF(_raptor2_flag MATCHES "^-L(.+)$")
      LIST(APPEND _raptor2_static_library_dirs "${CMAKE_MATCH_1}")
    ELSEIF(NOT _raptor2_flag STREQUAL "-lraptor2")
      LIST(APPEND _raptor2_static_dependencies "${_raptor2_flag}")
    ENDIF()
  ENDFOREACH()
  FOREACH(_raptor2_flag IN LISTS _raptor2_static_dependencies)
    IF(_raptor2_flag MATCHES "^-l(.+)$")
      SET(_raptor2_lib "${CMAKE_MATCH_1}")
      FIND_LIBRARY(RAPTOR2_STATIC_${_raptor2_lib}_LIBRARY
        NAMES ${_raptor2_lib} lib${_raptor2_lib}
        HINTS ${_raptor2_static_library_dirs}
      )
      MARK_AS_ADVANCED(RAPTOR2_STATIC_${_raptor2_lib}_LIBRARY)
      IF(RAPTOR2_STATIC_${_raptor2_lib}_LIBRARY)
        LIST(APPEND RAPTOR2_LIBRARIES ${RAPTOR2_STATIC_${_raptor2_lib}_LIBRARY})
      ELSE()
        LIST(APPEND RAPTOR2_LIBRARIES ${_raptor2_lib})
      ENDIF()
    ELSE()
      LIST(APPEND RAPTOR2_LIBRARIES "${_raptor2_flag}")
    ENDIF()
    LIST(APPEND RAPTOR2_PC_LIBS "${_raptor2_flag}")
  ENDFOREACH()
ENDIF()

MARK_AS_ADVANCED(RAPTOR2_INCLUDE_DIR RAPTOR2_LIBRARY)

# end cmake/FindRaptor2.cmake
