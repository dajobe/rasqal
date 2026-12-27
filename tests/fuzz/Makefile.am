# -*- Mode: Makefile -*-
#
# Makefile.am - automake file for Rasqal fuzz targets
#

EXTRA_DIST = README.md stage-seeds.sh \
	dict/sparql.dict \
	dict/results_xml.dict \
	dict/results_srj.dict \
	dict/results_csv.dict \
	dict/results_tsv.dict \
	dict/results_rdfxml.dict \
	dict/results_turtle.dict

if ENABLE_FUZZING

AM_CPPFLAGS = -I$(top_srcdir)/src -I$(top_builddir)/src @RASQAL_INTERNAL_CPPFLAGS@ -DRASQAL_USE_LIBFUZZER=1
AM_CFLAGS = $(MEM) $(FUZZ_CFLAGS)
AM_LDFLAGS = -static $(FUZZ_LDFLAGS)

FUZZ_LDADD = $(top_builddir)/src/librasqal.la $(MEM_LIBS)

noinst_PROGRAMS = \
	fuzz_sparql \
	fuzz_sparql10 \
	fuzz_results_xml \
	fuzz_results_csv \
	fuzz_results_tsv \
	fuzz_results_rdfxml \
	fuzz_results_turtle

if RASQAL_RESULT_FORMAT_SRJ
noinst_PROGRAMS += fuzz_results_srj
endif

fuzz_sparql_SOURCES = fuzz_query.c
fuzz_sparql_CPPFLAGS = $(AM_CPPFLAGS) -DFUZZ_QUERY_LANGUAGE=\"sparql\"
fuzz_sparql_LDADD = $(FUZZ_LDADD)

fuzz_sparql10_SOURCES = fuzz_query.c
fuzz_sparql10_CPPFLAGS = $(AM_CPPFLAGS) -DFUZZ_QUERY_LANGUAGE=\"sparql10\"
fuzz_sparql10_LDADD = $(FUZZ_LDADD)

fuzz_results_xml_SOURCES = fuzz_results.c
fuzz_results_xml_CPPFLAGS = $(AM_CPPFLAGS) -DFUZZ_RESULTS_FORMAT_NAME=\"xml\" -DFUZZ_RESULTS_TEST_BOOLEAN=1
fuzz_results_xml_LDADD = $(FUZZ_LDADD)

fuzz_results_srj_SOURCES = fuzz_results.c
fuzz_results_srj_CPPFLAGS = $(AM_CPPFLAGS) -DFUZZ_RESULTS_FORMAT_NAME=\"srj\" -DFUZZ_RESULTS_TEST_BOOLEAN=1
fuzz_results_srj_LDADD = $(FUZZ_LDADD)

fuzz_results_csv_SOURCES = fuzz_results.c
fuzz_results_csv_CPPFLAGS = $(AM_CPPFLAGS) -DFUZZ_RESULTS_FORMAT_NAME=\"csv\"
fuzz_results_csv_LDADD = $(FUZZ_LDADD)

fuzz_results_tsv_SOURCES = fuzz_results.c
fuzz_results_tsv_CPPFLAGS = $(AM_CPPFLAGS) -DFUZZ_RESULTS_FORMAT_NAME=\"tsv\"
fuzz_results_tsv_LDADD = $(FUZZ_LDADD)

fuzz_results_rdfxml_SOURCES = fuzz_results.c
fuzz_results_rdfxml_CPPFLAGS = $(AM_CPPFLAGS) -DFUZZ_RESULTS_FORMAT_NAME=\"rdfxml\"
fuzz_results_rdfxml_LDADD = $(FUZZ_LDADD)

fuzz_results_turtle_SOURCES = fuzz_results.c
fuzz_results_turtle_CPPFLAGS = $(AM_CPPFLAGS) -DFUZZ_RESULTS_FORMAT_NAME=\"turtle\"
fuzz_results_turtle_LDADD = $(FUZZ_LDADD)

$(top_builddir)/src/librasqal.la:
	cd $(top_builddir)/src && $(MAKE) $(AM_MAKEFLAGS) librasqal.la

# Number of parallel libFuzzer jobs. 0 runs one job in the foreground with its
# output on the terminal instead of in logs/NAME/fuzz-*.log
FUZZ_WORKERS ?= 8
FUZZ_TIME ?= 300
FUZZ_MAX_LEN ?= 4096

.PHONY: fuzz-run \
	fuzz-sparql fuzz-sparql10 fuzz-results-xml fuzz-results-srj \
	fuzz-results-csv fuzz-results-tsv fuzz-results-rdfxml fuzz-results-turtle

# Shared rule that stages seeds for, and runs, one harness. It is invoked by
# the fuzz-<name> targets below, which set:
#   FUZZ_NAME   harness name without the fuzz_ prefix
#   FUZZ_DICT   dictionary name in dict/ without the .dict suffix
#   FUZZ_SEEDS  quoted filename patterns of the test files to use as seeds
fuzz-run:
	@if test -z "$(FUZZ_NAME)"; then \
	  echo "fuzz-run: use one of the fuzz-<name> targets" >&2; exit 1; \
	fi
	@mkdir -p $(abs_builddir)/artifacts/$(FUZZ_NAME) \
	  $(abs_builddir)/corpus/$(FUZZ_NAME) \
	  $(abs_builddir)/logs/$(FUZZ_NAME)
	@$(SHELL) $(abs_srcdir)/stage-seeds.sh $(abs_top_srcdir)/tests \
	  $(abs_builddir)/seeds/$(FUZZ_NAME) $(FUZZ_SEEDS)
	cd $(abs_builddir)/logs/$(FUZZ_NAME) && \
	$(abs_builddir)/fuzz_$(FUZZ_NAME) \
	  -max_total_time=$(FUZZ_TIME) \
	  -timeout=10 \
	  -max_len=$(FUZZ_MAX_LEN) \
	  -jobs=$(FUZZ_WORKERS) -workers=$(FUZZ_WORKERS) \
	  -rss_limit_mb=4096 \
	  -use_value_profile=1 \
	  -print_final_stats=1 \
	  -dict=$(abs_srcdir)/dict/$(FUZZ_DICT).dict \
	  -artifact_prefix=$(abs_builddir)/artifacts/$(FUZZ_NAME)/ \
	  $(abs_builddir)/corpus/$(FUZZ_NAME) \
	  $(abs_builddir)/seeds/$(FUZZ_NAME)

fuzz-sparql: fuzz_sparql
	@$(MAKE) $(AM_MAKEFLAGS) fuzz-run FUZZ_NAME=sparql FUZZ_DICT=sparql FUZZ_SEEDS="'*.rq' '*.ru'"

fuzz-sparql10: fuzz_sparql10
	@$(MAKE) $(AM_MAKEFLAGS) fuzz-run FUZZ_NAME=sparql10 FUZZ_DICT=sparql FUZZ_SEEDS="'*.rq' '*.ru'"

fuzz-results-xml: fuzz_results_xml
	@$(MAKE) $(AM_MAKEFLAGS) fuzz-run FUZZ_NAME=results_xml FUZZ_DICT=results_xml FUZZ_SEEDS="'*.srx'"

if RASQAL_RESULT_FORMAT_SRJ
fuzz-results-srj: fuzz_results_srj
	@$(MAKE) $(AM_MAKEFLAGS) fuzz-run FUZZ_NAME=results_srj FUZZ_DICT=results_srj FUZZ_SEEDS="'*.srj'"
else
fuzz-results-srj:
	@echo "fuzz-results-srj: SRJ support is not enabled" >&2; exit 1
endif

fuzz-results-csv: fuzz_results_csv
	@$(MAKE) $(AM_MAKEFLAGS) fuzz-run FUZZ_NAME=results_csv FUZZ_DICT=results_csv FUZZ_SEEDS="'*.csv'"

fuzz-results-tsv: fuzz_results_tsv
	@$(MAKE) $(AM_MAKEFLAGS) fuzz-run FUZZ_NAME=results_tsv FUZZ_DICT=results_tsv FUZZ_SEEDS="'*.tsv'"

fuzz-results-rdfxml: fuzz_results_rdfxml
	@$(MAKE) $(AM_MAKEFLAGS) fuzz-run FUZZ_NAME=results_rdfxml FUZZ_DICT=results_rdfxml FUZZ_SEEDS="'*.rdf'"

fuzz-results-turtle: fuzz_results_turtle
	@$(MAKE) $(AM_MAKEFLAGS) fuzz-run FUZZ_NAME=results_turtle FUZZ_DICT=results_turtle FUZZ_SEEDS="'*.ttl'"

endif
