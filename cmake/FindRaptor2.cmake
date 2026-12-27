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
  SET(_raptor2_pc raptor2)
  IF(EXISTS "${_raptor2_library_dir}/pkgconfig/raptor2.pc")
    SET(_raptor2_pc "${_raptor2_library_dir}/pkgconfig/raptor2.pc")
  ENDIF()
  PKG_CHECK_MODULES(PC_STATIC_RAPTOR2 QUIET "${_raptor2_pc}")
  GET_FILENAME_COMPONENT(_raptor2_pc_libdir "${PC_STATIC_RAPTOR2_LIBDIR}" REALPATH)
  IF(NOT _raptor2_library_dir STREQUAL _raptor2_pc_libdir
     OR NOT "raptor2" IN_LIST PC_STATIC_RAPTOR2_STATIC_LIBRARIES)
    MESSAGE(FATAL_ERROR
      "Could not find matching pkg-config metadata and private dependencies for ${RAPTOR2_LIBRARY}. "
      "Set PKG_CONFIG_PATH to the directory containing its raptor2.pc file.")
  ENDIF()

  SET(RAPTOR2_DEFINITIONS RAPTOR_STATIC)
  FOREACH(_raptor2_lib IN LISTS PC_STATIC_RAPTOR2_STATIC_LIBRARIES)
    IF(NOT _raptor2_lib STREQUAL "raptor2")
      FIND_LIBRARY(RAPTOR2_STATIC_${_raptor2_lib}_LIBRARY
        NAMES ${_raptor2_lib} lib${_raptor2_lib}
        HINTS ${PC_STATIC_RAPTOR2_STATIC_LIBRARY_DIRS}
      )
      MARK_AS_ADVANCED(RAPTOR2_STATIC_${_raptor2_lib}_LIBRARY)
      IF(RAPTOR2_STATIC_${_raptor2_lib}_LIBRARY)
        LIST(APPEND RAPTOR2_LIBRARIES ${RAPTOR2_STATIC_${_raptor2_lib}_LIBRARY})
      ELSE()
        LIST(APPEND RAPTOR2_LIBRARIES ${_raptor2_lib})
      ENDIF()
      LIST(APPEND RAPTOR2_PC_LIBS "-l${_raptor2_lib}")
    ENDIF()
  ENDFOREACH()
  LIST(APPEND RAPTOR2_LIBRARIES ${PC_STATIC_RAPTOR2_STATIC_LDFLAGS_OTHER})
  LIST(APPEND RAPTOR2_PC_LIBS ${PC_STATIC_RAPTOR2_STATIC_LDFLAGS_OTHER})
ENDIF()

MARK_AS_ADVANCED(RAPTOR2_INCLUDE_DIR RAPTOR2_LIBRARY)

# end cmake/FindRaptor2.cmake
