# -*- Mode: Makefile -*-
#
# Makefile.am - automake file for Rasqal RDF query language library
#
# Copyright (C) 2003-2010, David Beckett http://www.dajobe.org/
# Copyright (C) 2003-2005, University of Bristol, UK http://www.bristol.ac.uk/
# 
# This package is Free Software and part of Redland http://librdf.org/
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

bin_SCRIPTS = rasqal-config
lib_LTLIBRARIES = librasqal.la

# Private to rasqal-compare and its tests.  The graph matcher is test-only.
noinst_LTLIBRARIES = librasqalcompare.la
librasqalcompare_la_SOURCES = rasqal_query_results_compare.c rasqal_query_results_compare.h

nodist_pkginclude_HEADERS = rasqal.h

noinst_HEADERS = rasqal_internal.h rasqal_graph_isomorphism.h \
win32_rasqal_config.h sv_config.h

man_MANS = rasqal-config.1

TESTS_ENVIRONMENT= \
  CARTESIAN_DATA_FILE=$(top_srcdir)/data/cartesian.nt \
  MULTI_VALUE_DATA_FILE=$(top_srcdir)/data/multi-value-test.nt \
  RDF_DATA_FILE=$(top_srcdir)/data/dc.rdf \
  NT_DATA_FILE=$(top_srcdir)/data/one.nt \
  SPARQL_QUERY_FILE=$(top_srcdir)/tests/sparql/examples/ex11_1.rq \
  SERVICE_RESULTS_FILE="$(abs_srcdir)/service-results.srx"

TESTS=rasqal_algebra_test$(EXEEXT) \
rasqal_bnode_test$(EXEEXT) \
rasqal_expr_test$(EXEEXT)	\
rasqal_expr_exists_test$(EXEEXT) strcasecmp_test$(EXEEXT) \
rasqal_decimal_test$(EXEEXT) rasqal_datetime_test$(EXEEXT)	\
rasqal_variable_test$(EXEEXT) rasqal_rowsource_empty_test$(EXEEXT) \
rasqal_rowsource_exists_test$(EXEEXT) \
rasqal_rowsource_union_test$(EXEEXT) \
rasqal_rowsource_minus_test$(EXEEXT) \
rasqal_rowsource_rowsequence_test$(EXEEXT) \
rasqal_rowsource_project_test$(EXEEXT) \
rasqal_rowsource_join_test$(EXEEXT) \
rasqal_query_test$(EXEEXT) \
rasqal_query_large_test$(EXEEXT) \
rasqal_rowsource_triples_test$(EXEEXT) \
rasqal_row_compatible_test$(EXEEXT) \
rasqal_rowsource_groupby_test$(EXEEXT) \
rasqal_rowsource_aggregation_test$(EXEEXT) \
rasqal_literal_test$(EXEEXT) \
rasqal_regex_test$(EXEEXT) \
rasqal_random_test$(EXEEXT) \
rasqal_uuid_test$(EXEEXT) \
rasqal_uuid_fail_test$(EXEEXT) \
rasqal_xsd_datatypes_test$(EXEEXT) \
rasqal_query_results_test$(EXEEXT) \
rasqal_service_alloc_test$(EXEEXT) \
rasqal_query_results_compare_test$(EXEEXT) \
rasqal_query_results_compare_cases_test$(EXEEXT) \
rasqal_graph_isomorphism_test$(EXEEXT) \
rasqal_expr_unbound_test$(EXEEXT) \
rasqal_solutions_compatible_test$(EXEEXT) \
rasqal_triples_source_test$(EXEEXT) \
rasqal_variable_resolution_test$(EXEEXT) \
rasqal_variable_correlation_map_test$(EXEEXT)

# The standalone drivers are also used by the SPARQL test suites.
# Build a separate scanner and parser for allocation failure injection.
if RASQAL_QUERY_SPARQL
TESTS += sparql_lexer_test$(EXEEXT) sparql_parser_test$(EXEEXT) \
  sparql_lexer_alloc_test$(EXEEXT)
endif

BROKEN_TESTS=rasqal_rowsource_service_test$(EXEEXT)

EXTRA_PROGRAMS=$(TESTS) $(BROKEN_TESTS)

CLEANFILES=$(TESTS) \
*.plist \
git-version.h

MAINTAINERCLEANFILES= \
sparql_lexer.c sparql_lexer.h \
sparql_parser.c sparql_parser.h sparql_parser.output

MEM=@MEM@
MEM_LIBS=@MEM_LIBS@

AM_CFLAGS= @RASQAL_INTERNAL_CPPFLAGS@ @STANDARD_CFLAGS@ $(MEM)
LIBS= @RASQAL_INTERNAL_LIBS@ @RASQAL_EXTERNAL_LIBS@ $(MEM_LIBS)

ANALYZE = clang
ANALYZE_FLAGS = "--analyze"
# Based on COMPILE target
ANALYZE_COMMAND = $(ANALYZE) \
	$(DEFS) $(DEFAULT_INCLUDES) $(INCLUDES) $(AM_CPPFLAGS) \
	$(CPPFLAGS) $(AM_CFLAGS) $(CFLAGS) \
	$(ANALYZE_FLAGS)

librasqal_la_SOURCES = \
rasqal_algebra.c \
rasqal_expr.c rasqal_expr_evaluate.c \
rasqal_expr_datetimes.c rasqal_expr_numerics.c rasqal_expr_strings.c \
rasqal_general.c rasqal_query.c rasqal_query_results.c \
rasqal_engine.c rasqal_raptor.c rasqal_literal.c rasqal_formula.c \
rasqal_graph_pattern.c rasqal_map.c rasqal_feature.c \
rasqal_result_formats.c rasqal_xsd_datatypes.c rasqal_decimal.c \
rasqal_datetime.c rasqal_rowsource.c rasqal_format_sparql_xml.c \
rasqal_variable.c rasqal_variable_correlation_map.c \
rasqal_query_scope.c rasqal_variable_resolution.c \
rasqal_rowsource_empty.c rasqal_rowsource_exists.c \
rasqal_rowsource_extend.c \
rasqal_rowsource_union.c rasqal_rowsource_minus.c \
rasqal_rowsource_rowsequence.c rasqal_query_transform.c rasqal_row.c rasqal_bnode.c \
rasqal_engine_algebra.c rasqal_triples_source.c \
rasqal_rowsource_triples.c rasqal_rowsource_filter.c \
rasqal_rowsource_sort.c rasqal_engine_sort.c \
rasqal_rowsource_project.c rasqal_rowsource_join.c \
rasqal_rowsource_graph.c rasqal_rowsource_distinct.c \
rasqal_rowsource_groupby.c rasqal_rowsource_aggregation.c \
rasqal_rowsource_having.c rasqal_rowsource_slice.c \
rasqal_rowsource_bindings.c rasqal_rowsource_values.c rasqal_rowsource_service.c \
rasqal_rowsource_service_endpoint.c \
rasqal_row_compatible.c rasqal_format_table.c rasqal_query_write.c \
rasqal_format_json.c rasqal_format_sv.c rasqal_format_html.c \
rasqal_format_rdf.c \
rasqal_update.c \
rasqal_triple.c rasqal_data_graph.c rasqal_prefix.c \
rasqal_solution_modifier.c rasqal_projection.c rasqal_bindings.c \
rasqal_service.c \
rasqal_dataset.c \
rasqal_random.c \
rasqal_digest.c \
rasqal_iostream.c \
rasqal_regex.c \
rasqal_double.c

if RASQAL_QUERY_SPARQL
librasqal_la_SOURCES += sparql_lexer.c sparql_lexer.h \
sparql_parser.c sparql_parser.h sparql_common.h
endif

if RASQAL_RESULT_FORMAT_SRJ
librasqal_la_SOURCES += rasqal_format_srj.c
endif

if STRCASECMP
librasqal_la_SOURCES += strcasecmp.c
endif
if TIMEGM
librasqal_la_SOURCES += timegm.c
endif
if GETTIMEOFDAY
librasqal_la_SOURCES += gettimeofday.c
endif

if RASQAL_DIGEST_INTERNAL
librasqal_la_SOURCES += rasqal_digest_md5.c rasqal_digest_sha1.c
endif

nodist_librasqal_la_SOURCES =

if MAINTAINER_MODE
nodist_librasqal_la_SOURCES += git-version.h

# Generate the header before the first compile records its dependencies.
rasqal_general.lo: git-version.h
endif

librasqal_la_LDFLAGS = -version-info @RASQAL_LIBTOOL_VERSION@
librasqal_la_LIBADD = @LTLIBOBJS@ @RASQAL_INTERNAL_LIBS@ @RASQAL_EXTERNAL_LIBS@ $(MEM_LIBS)
librasqal_la_DEPENDENCIES = @LTLIBOBJS@ @RASQAL_INTERNAL_LIBS@

AM_CFLAGS += -DSV_CONFIG -I$(top_srcdir)/libsv
librasqal_la_LIBADD += $(top_builddir)/libsv/libsv.la
librasqal_la_DEPENDENCIES += $(top_builddir)/libsv/libsv.la

$(top_builddir)/libsv/libsv.la:
	cd $(top_builddir)/libsv && $(MAKE) libsv.la

if RASQAL_MTWIST

AM_CFLAGS += -DMTWIST_CONFIG -I$(top_srcdir)/libmtwist
librasqal_la_LIBADD += $(top_builddir)/libmtwist/libmtwist.la
librasqal_la_DEPENDENCIES += $(top_builddir)/libmtwist/libmtwist.la

$(top_builddir)/libmtwist/libmtwist.la:
	cd $(top_builddir)/libmtwist && $(MAKE) libmtwist.la

endif

if GETOPT
$(top_builddir)/libgetopt/libgetopt.la:
	cd $(top_builddir)/libgetopt && $(MAKE) libgetopt.la
endif


EXTRA_DIST= \
CMakeLists.txt \
rasqal_config_cmake.h.in \
win32_rasqal_config_cmake.h.in \
service-results.srx \
sparql_lexer.l sparql_parser.y \
rasqal-config.in \
$(man_MANS) \
rasqal_query_test.c \
rasqal_query_large_test.c \
mtwist_config.h

LEX=@LEX@
YACC=@YACC@

# Create some text files from HTML sources
LYNX=lynx
HTML_TO_TEXT=TERM=vt100 $(LYNX) -dump -nolist

SUFFIXES = .html .txt

if MAINTAINER_MODE
sparql_lexer.c: $(srcdir)/sparql_lexer.l sparql_parser.c $(top_srcdir)/libfsp/scripts/postprocess-flex.py
	$(AM_V_GEN) \
	set -e; \
	trap 'rm -f sparql_lexer.c sparql_lexer.h sparql_lexer.t' 0; \
	$(LEX) -o$@ $(srcdir)/sparql_lexer.l; \
	for file in sparql_lexer.c sparql_lexer.h; do \
	  $(PYTHON3) $(top_srcdir)/libfsp/scripts/postprocess-flex.py -c rasqal_config.h -g HAVE_CONFIG_H $$file > sparql_lexer.t || exit 1; \
	  mv -f sparql_lexer.t $$file; \
	done; \
	trap - 0

sparql_lexer.h: sparql_lexer.c ; @exit 0

sparql_parser.c: $(srcdir)/sparql_parser.y $(top_srcdir)/libfsp/scripts/postprocess-bison.py
	$(AM_V_GEN) \
	set -e; \
	trap 'rm -f sparql_parser.c sparql_parser.h' 0; \
	$(BISON) -o $@ $(srcdir)/sparql_parser.y; \
	$(PYTHON3) $(top_srcdir)/libfsp/scripts/postprocess-bison.py $@; \
	trap - 0

sparql_parser.h: sparql_parser.c ; @exit 0

# sparql_parser.c includes sparql_lexer.h, which is generated after it, so
# a parallel make must wait for it before compiling any of these
sparql_parser.lo \
sparql_lexer_alloc_test-sparql_parser.$(OBJEXT) \
sparql_parser_test-sparql_parser.$(OBJEXT): sparql_lexer.h

endif


sparql_lexer_test_SOURCES = sparql_lexer.c
sparql_lexer_test_CPPFLAGS = -DSTANDALONE
sparql_lexer_test_LDADD = librasqal.la

sparql_lexer_alloc_test_SOURCES = sparql_parser.c sparql_lexer.c
sparql_lexer_alloc_test_CPPFLAGS = -DRASQAL_LEXER_ALLOC_TEST
sparql_lexer_alloc_test_LDADD = librasqal.la

sparql_parser_test_SOURCES = sparql_parser.c
sparql_parser_test_CPPFLAGS = -DSTANDALONE
sparql_parser_test_LDADD = librasqal.la
if GETOPT
sparql_parser_test_CPPFLAGS += -I$(top_srcdir)/getopt
sparql_parser_test_LDADD += $(top_builddir)/getopt/libgetopt.la
endif

rasqal_bnode_test_SOURCES = rasqal_bnode.c
rasqal_bnode_test_CPPFLAGS = -DSTANDALONE
rasqal_bnode_test_LDADD = librasqal.la

rasqal_expr_test_SOURCES = rasqal_expr.c
rasqal_expr_test_CPPFLAGS = -DSTANDALONE
rasqal_expr_test_LDADD = librasqal.la

rasqal_expr_exists_test_SOURCES = rasqal_expr_exists_test.c
rasqal_expr_exists_test_CPPFLAGS = -DSTANDALONE
rasqal_expr_exists_test_LDADD = librasqal.la

strcasecmp_test_SOURCES = strcasecmp.c
strcasecmp_test_CPPFLAGS = -DSTANDALONE
strcasecmp_test_LDADD = librasqal.la

rasqal_query_test_SOURCES = rasqal_query_test.c
rasqal_query_test_CPPFLAGS = -DSTANDALONE
rasqal_query_test_LDADD = librasqal.la

rasqal_query_large_test_SOURCES = rasqal_query_large_test.c
rasqal_query_large_test_LDADD = librasqal.la

rasqal_decimal_test_SOURCES = rasqal_decimal.c
rasqal_decimal_test_CPPFLAGS = -DSTANDALONE
rasqal_decimal_test_LDADD = librasqal.la

rasqal_datetime_test_SOURCES = rasqal_datetime.c
rasqal_datetime_test_CPPFLAGS = -DSTANDALONE
rasqal_datetime_test_LDADD = librasqal.la

rasqal_algebra_test_SOURCES = rasqal_algebra.c
rasqal_algebra_test_CPPFLAGS = -DSTANDALONE
rasqal_algebra_test_LDADD = librasqal.la

rasqal_variable_correlation_map_test_SOURCES = rasqal_variable_correlation_map.c
rasqal_variable_correlation_map_test_CPPFLAGS = -DSTANDALONE
rasqal_variable_correlation_map_test_LDADD = librasqal.la

rasqal_variable_test_SOURCES = rasqal_variable.c
rasqal_variable_test_CPPFLAGS = -DSTANDALONE
rasqal_variable_test_LDADD = librasqal.la

rasqal_variable_resolution_test_SOURCES = rasqal_variable_resolution.c
rasqal_variable_resolution_test_CPPFLAGS = -DSTANDALONE
rasqal_variable_resolution_test_LDADD = librasqal.la

rasqal_rowsource_aggregation_test_SOURCES = rasqal_rowsource_aggregation.c
rasqal_rowsource_aggregation_test_CPPFLAGS = -DSTANDALONE
rasqal_rowsource_aggregation_test_LDADD = librasqal.la

rasqal_rowsource_empty_test_SOURCES = rasqal_rowsource_empty.c
rasqal_rowsource_empty_test_CPPFLAGS = -DSTANDALONE
rasqal_rowsource_empty_test_LDADD = librasqal.la

rasqal_rowsource_exists_test_SOURCES = rasqal_rowsource_exists.c
rasqal_rowsource_exists_test_CPPFLAGS = -DSTANDALONE
rasqal_rowsource_exists_test_LDADD = librasqal.la

rasqal_rowsource_groupby_test_SOURCES = rasqal_rowsource_groupby.c
rasqal_rowsource_groupby_test_CPPFLAGS = -DSTANDALONE
rasqal_rowsource_groupby_test_LDADD = librasqal.la

rasqal_rowsource_minus_test_SOURCES = rasqal_rowsource_minus.c
rasqal_rowsource_minus_test_CPPFLAGS = -DSTANDALONE
rasqal_rowsource_minus_test_LDADD = librasqal.la

rasqal_rowsource_union_test_SOURCES = rasqal_rowsource_union.c
rasqal_rowsource_union_test_CPPFLAGS = -DSTANDALONE
rasqal_rowsource_union_test_LDADD = librasqal.la

rasqal_rowsource_rowsequence_test_SOURCES = rasqal_rowsource_rowsequence.c
rasqal_rowsource_rowsequence_test_CPPFLAGS = -DSTANDALONE
rasqal_rowsource_rowsequence_test_LDADD = librasqal.la

rasqal_rowsource_triples_test_SOURCES = rasqal_rowsource_triples.c
rasqal_rowsource_triples_test_CPPFLAGS = -DSTANDALONE
rasqal_rowsource_triples_test_LDADD = librasqal.la

rasqal_rowsource_project_test_SOURCES = rasqal_rowsource_project.c
rasqal_rowsource_project_test_CPPFLAGS = -DSTANDALONE
rasqal_rowsource_project_test_LDADD = librasqal.la

rasqal_rowsource_join_test_SOURCES = rasqal_rowsource_join.c
rasqal_rowsource_join_test_CPPFLAGS = -DSTANDALONE
rasqal_rowsource_join_test_LDADD = librasqal.la

rasqal_rowsource_service_test_SOURCES = rasqal_rowsource_service.c
rasqal_rowsource_service_test_CPPFLAGS = -DSTANDALONE
rasqal_rowsource_service_test_LDADD = librasqal.la

rasqal_row_compatible_test_SOURCES = rasqal_row_compatible.c
rasqal_row_compatible_test_CPPFLAGS = -DSTANDALONE
rasqal_row_compatible_test_LDADD = librasqal.la

rasqal_solutions_compatible_test_SOURCES = rasqal_solutions_compatible_test.c
rasqal_solutions_compatible_test_LDADD = librasqal.la

rasqal_triples_source_test_SOURCES = rasqal_triples_source_test.c
rasqal_triples_source_test_LDADD = librasqal.la

rasqal_literal_test_SOURCES = rasqal_literal.c
rasqal_literal_test_CPPFLAGS = -DSTANDALONE
rasqal_literal_test_LDADD = librasqal.la

rasqal_regex_test_SOURCES = rasqal_regex.c
rasqal_regex_test_CPPFLAGS = -DSTANDALONE
rasqal_regex_test_LDADD = librasqal.la

rasqal_expr_unbound_test_SOURCES = rasqal_expr_unbound_test.c
rasqal_expr_unbound_test_LDADD = librasqal.la

rasqal_random_test_SOURCES = rasqal_random.c
rasqal_random_test_CPPFLAGS = -DSTANDALONE
rasqal_random_test_LDADD = librasqal.la

rasqal_uuid_test_SOURCES = rasqal_uuid_test.c
rasqal_uuid_test_LDADD = librasqal.la

# Uses its own copies of the UUID code and the entropy source, built so
# that the source can be made to fail.
rasqal_uuid_fail_test_SOURCES = rasqal_uuid_fail_test.c \
rasqal_expr_numerics.c rasqal_random.c
rasqal_uuid_fail_test_CPPFLAGS = -DRASQAL_RANDOM_FAIL_TEST
rasqal_uuid_fail_test_LDADD = librasqal.la

rasqal_xsd_datatypes_test_SOURCES = rasqal_xsd_datatypes.c
rasqal_xsd_datatypes_test_CPPFLAGS = -DSTANDALONE
rasqal_xsd_datatypes_test_LDADD = librasqal.la



rasqal_query_results_test_SOURCES = rasqal_query_results.c
rasqal_query_results_test_CPPFLAGS = -DSTANDALONE
rasqal_query_results_test_LDADD = librasqal.la

rasqal_service_alloc_test_SOURCES = rasqal_service_alloc_test.c \
rasqal_service.c rasqal_query_results.c rasqal_general.c
rasqal_service_alloc_test_CPPFLAGS = -DRASQAL_SERVICE_ALLOC_TEST
if BUILD_STATIC_LIBRARY
# Do not also load the shared library since it has the same objects
rasqal_service_alloc_test_LDFLAGS = -static
else
# The shared library has to be loaded, so use the constants it exports
rasqal_service_alloc_test_CPPFLAGS += -DRASQAL_CONSTANTS_FROM_LIBRARY
endif
rasqal_service_alloc_test_LDADD = librasqal.la

# Query result comparison tests
rasqal_query_results_compare_test_SOURCES = rasqal_query_results_compare.c
rasqal_query_results_compare_test_CPPFLAGS = -DSTANDALONE
rasqal_query_results_compare_test_LDADD = librasqalcompare.la librasqal.la

rasqal_query_results_compare_cases_test_SOURCES = rasqal_query_results_compare_test.c
rasqal_query_results_compare_cases_test_LDADD = librasqalcompare.la librasqal.la

rasqal_graph_isomorphism_test_SOURCES = rasqal_graph_isomorphism.c
rasqal_graph_isomorphism_test_CPPFLAGS = -DSTANDALONE
rasqal_graph_isomorphism_test_LDADD = librasqal.la

$(top_builddir)/../raptor/src/libraptor.la:
	cd $(top_builddir)/../raptor/src && $(MAKE) $(AM_MAKEFLAGS) libraptor.la


if MAINTAINER_MODE
git-version.h: check-version

# Always run this in maintainer mode but do not always change git-version.h
.PHONY: check-version
check-version:
	@file="git-version.h" ; \
	if test -d ../.git; then \
	  git_version=`cd .. && git rev-parse HEAD`; \
	else \
	  git_version="unknown"; \
	fi; \
	$(RECHO) "GIT version $$git_version"; \
	tmp="$$file$$$$.tmp"; \
	$(RECHO) "#define GIT_VERSION \"$$git_version\"" > $$tmp; \
        if test -f $$file; then \
          if cmp $$file $$tmp >/dev/null 2>&1; then \
	    rm $$tmp; \
	  else \
	    mv $$tmp $$file; \
          fi; \
	else \
	  mv $$tmp $$file; \
	fi

# Run Clang static analyzer over sources.
analyze: $(SOURCES)
	@list='$(SOURCES)'; \
	result=0; \
	for file in $$list; do \
	  if echo $$file | grep '\.c$$' >/dev/null 2>&1; then \
	    $(RECHO) "Analyzing $$file"; \
	    $(ANALYZE_COMMAND) $(srcdir)/$$file; \
	    status=$$?; \
	    if test $$status != 0; then \
	      result=1; \
	    fi; \
	  fi; \
	done; \
	set -e; exit $$result
endif
