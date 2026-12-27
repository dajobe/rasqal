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

FUZZ_WORKERS ?= 8
FUZZ_TIME ?= 300
FUZZ_MAX_LEN ?= 4096

.PHONY: fuzz-sparql fuzz-sparql10 fuzz-results-xml fuzz-results-srj \
	fuzz-results-csv fuzz-results-tsv fuzz-results-rdfxml fuzz-results-turtle

fuzz-sparql: fuzz_sparql
	@mkdir -p $(abs_builddir)/artifacts/sparql \
	  $(abs_builddir)/corpus/sparql \
	  $(abs_builddir)/logs/sparql
	@$(SHELL) $(abs_srcdir)/stage-seeds.sh $(abs_top_srcdir)/tests \
	  $(abs_builddir)/seeds/sparql '*.rq' '*.ru'
	cd $(abs_builddir)/logs/sparql && \
	$(abs_builddir)/fuzz_sparql \
	  -max_total_time=$(FUZZ_TIME) \
	  -timeout=10 \
	  -max_len=$(FUZZ_MAX_LEN) \
	  -jobs=$(FUZZ_WORKERS) -workers=$(FUZZ_WORKERS) \
	  -rss_limit_mb=4096 \
	  -use_value_profile=1 \
	  -print_final_stats=1 \
	  -dict=$(abs_srcdir)/dict/sparql.dict \
	  -artifact_prefix=$(abs_builddir)/artifacts/sparql/ \
	  $(abs_builddir)/corpus/sparql \
	  $(abs_builddir)/seeds/sparql

fuzz-sparql10: fuzz_sparql10
	@mkdir -p $(abs_builddir)/artifacts/sparql10 \
	  $(abs_builddir)/corpus/sparql10 \
	  $(abs_builddir)/logs/sparql10
	@$(SHELL) $(abs_srcdir)/stage-seeds.sh $(abs_top_srcdir)/tests \
	  $(abs_builddir)/seeds/sparql10 '*.rq' '*.ru'
	cd $(abs_builddir)/logs/sparql10 && \
	$(abs_builddir)/fuzz_sparql10 \
	  -max_total_time=$(FUZZ_TIME) \
	  -timeout=10 \
	  -max_len=$(FUZZ_MAX_LEN) \
	  -jobs=$(FUZZ_WORKERS) -workers=$(FUZZ_WORKERS) \
	  -rss_limit_mb=4096 \
	  -use_value_profile=1 \
	  -print_final_stats=1 \
	  -dict=$(abs_srcdir)/dict/sparql.dict \
	  -artifact_prefix=$(abs_builddir)/artifacts/sparql10/ \
	  $(abs_builddir)/corpus/sparql10 \
	  $(abs_builddir)/seeds/sparql10

fuzz-results-xml: fuzz_results_xml
	@mkdir -p $(abs_builddir)/artifacts/results_xml \
	  $(abs_builddir)/corpus/results_xml \
	  $(abs_builddir)/logs/results_xml
	@$(SHELL) $(abs_srcdir)/stage-seeds.sh $(abs_top_srcdir)/tests \
	  $(abs_builddir)/seeds/results_xml '*.srx'
	cd $(abs_builddir)/logs/results_xml && \
	$(abs_builddir)/fuzz_results_xml \
	  -max_total_time=$(FUZZ_TIME) \
	  -timeout=10 \
	  -max_len=$(FUZZ_MAX_LEN) \
	  -jobs=$(FUZZ_WORKERS) -workers=$(FUZZ_WORKERS) \
	  -rss_limit_mb=4096 \
	  -use_value_profile=1 \
	  -print_final_stats=1 \
	  -dict=$(abs_srcdir)/dict/results_xml.dict \
	  -artifact_prefix=$(abs_builddir)/artifacts/results_xml/ \
	  $(abs_builddir)/corpus/results_xml \
	  $(abs_builddir)/seeds/results_xml

if RASQAL_RESULT_FORMAT_SRJ
fuzz-results-srj: fuzz_results_srj
	@mkdir -p $(abs_builddir)/artifacts/results_srj \
	  $(abs_builddir)/corpus/results_srj \
	  $(abs_builddir)/logs/results_srj
	@$(SHELL) $(abs_srcdir)/stage-seeds.sh $(abs_top_srcdir)/tests \
	  $(abs_builddir)/seeds/results_srj '*.srj'
	cd $(abs_builddir)/logs/results_srj && \
	$(abs_builddir)/fuzz_results_srj \
	  -max_total_time=$(FUZZ_TIME) \
	  -timeout=10 \
	  -max_len=$(FUZZ_MAX_LEN) \
	  -jobs=$(FUZZ_WORKERS) -workers=$(FUZZ_WORKERS) \
	  -rss_limit_mb=4096 \
	  -use_value_profile=1 \
	  -print_final_stats=1 \
	  -dict=$(abs_srcdir)/dict/results_srj.dict \
	  -artifact_prefix=$(abs_builddir)/artifacts/results_srj/ \
	  $(abs_builddir)/corpus/results_srj \
	  $(abs_builddir)/seeds/results_srj
endif

fuzz-results-csv: fuzz_results_csv
	@mkdir -p $(abs_builddir)/artifacts/results_csv \
	  $(abs_builddir)/corpus/results_csv \
	  $(abs_builddir)/logs/results_csv
	@$(SHELL) $(abs_srcdir)/stage-seeds.sh $(abs_top_srcdir)/tests \
	  $(abs_builddir)/seeds/results_csv '*.csv'
	cd $(abs_builddir)/logs/results_csv && \
	$(abs_builddir)/fuzz_results_csv \
	  -max_total_time=$(FUZZ_TIME) \
	  -timeout=10 \
	  -max_len=$(FUZZ_MAX_LEN) \
	  -jobs=$(FUZZ_WORKERS) -workers=$(FUZZ_WORKERS) \
	  -rss_limit_mb=4096 \
	  -use_value_profile=1 \
	  -print_final_stats=1 \
	  -dict=$(abs_srcdir)/dict/results_csv.dict \
	  -artifact_prefix=$(abs_builddir)/artifacts/results_csv/ \
	  $(abs_builddir)/corpus/results_csv \
	  $(abs_builddir)/seeds/results_csv

fuzz-results-tsv: fuzz_results_tsv
	@mkdir -p $(abs_builddir)/artifacts/results_tsv \
	  $(abs_builddir)/corpus/results_tsv \
	  $(abs_builddir)/logs/results_tsv
	@$(SHELL) $(abs_srcdir)/stage-seeds.sh $(abs_top_srcdir)/tests \
	  $(abs_builddir)/seeds/results_tsv '*.tsv'
	cd $(abs_builddir)/logs/results_tsv && \
	$(abs_builddir)/fuzz_results_tsv \
	  -max_total_time=$(FUZZ_TIME) \
	  -timeout=10 \
	  -max_len=$(FUZZ_MAX_LEN) \
	  -jobs=$(FUZZ_WORKERS) -workers=$(FUZZ_WORKERS) \
	  -rss_limit_mb=4096 \
	  -use_value_profile=1 \
	  -print_final_stats=1 \
	  -dict=$(abs_srcdir)/dict/results_tsv.dict \
	  -artifact_prefix=$(abs_builddir)/artifacts/results_tsv/ \
	  $(abs_builddir)/corpus/results_tsv \
	  $(abs_builddir)/seeds/results_tsv

fuzz-results-rdfxml: fuzz_results_rdfxml
	@mkdir -p $(abs_builddir)/artifacts/results_rdfxml \
	  $(abs_builddir)/corpus/results_rdfxml \
	  $(abs_builddir)/logs/results_rdfxml
	@$(SHELL) $(abs_srcdir)/stage-seeds.sh $(abs_top_srcdir)/tests \
	  $(abs_builddir)/seeds/results_rdfxml '*.rdf'
	cd $(abs_builddir)/logs/results_rdfxml && \
	$(abs_builddir)/fuzz_results_rdfxml \
	  -max_total_time=$(FUZZ_TIME) \
	  -timeout=10 \
	  -max_len=$(FUZZ_MAX_LEN) \
	  -jobs=$(FUZZ_WORKERS) -workers=$(FUZZ_WORKERS) \
	  -rss_limit_mb=4096 \
	  -use_value_profile=1 \
	  -print_final_stats=1 \
	  -dict=$(abs_srcdir)/dict/results_rdfxml.dict \
	  -artifact_prefix=$(abs_builddir)/artifacts/results_rdfxml/ \
	  $(abs_builddir)/corpus/results_rdfxml \
	  $(abs_builddir)/seeds/results_rdfxml

fuzz-results-turtle: fuzz_results_turtle
	@mkdir -p $(abs_builddir)/artifacts/results_turtle \
	  $(abs_builddir)/corpus/results_turtle \
	  $(abs_builddir)/logs/results_turtle
	@$(SHELL) $(abs_srcdir)/stage-seeds.sh $(abs_top_srcdir)/tests \
	  $(abs_builddir)/seeds/results_turtle '*.ttl'
	cd $(abs_builddir)/logs/results_turtle && \
	$(abs_builddir)/fuzz_results_turtle \
	  -max_total_time=$(FUZZ_TIME) \
	  -timeout=10 \
	  -max_len=$(FUZZ_MAX_LEN) \
	  -jobs=$(FUZZ_WORKERS) -workers=$(FUZZ_WORKERS) \
	  -rss_limit_mb=4096 \
	  -use_value_profile=1 \
	  -print_final_stats=1 \
	  -dict=$(abs_srcdir)/dict/results_turtle.dict \
	  -artifact_prefix=$(abs_builddir)/artifacts/results_turtle/ \
	  $(abs_builddir)/corpus/results_turtle \
	  $(abs_builddir)/seeds/results_turtle

endif
