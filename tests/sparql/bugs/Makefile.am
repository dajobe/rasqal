# -*- Mode: Makefile -*-
#
# Makefile.am - automake file for Rasqal bug tests
#
# Copyright (C) 2010, David Beckett http://www.dajobe.org/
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

MANIFEST_FILE= manifest.ttl

EXTRA_PROGRAMS = rasqal_regression_test
AM_CPPFLAGS = @RASQAL_INTERNAL_CPPFLAGS@ -I$(top_builddir)/src -I$(top_srcdir)/src -I$(top_srcdir)/utils
rasqal_regression_test_SOURCES = rasqal_regression_test.c rasqal_regression_test.h \
  38.c 48.c 49.c 50.c 51.c 52.c 53.c 54.c 55.c 56.c 57.c 61.c 62.c \
  65.c 66.c 67.c 68.c 69.c 70.c 71.c 72.c 73.c 74.c 75.c 76.c \
  86.c 87.c 89.c 90.c 91.c 92.c 93.c 94.c 95.c 96.c 97.c 98.c 99.c \
  100.c 103.c 104.c 107.c 116.c 119.c 122.c 145.c 146.c 190.c 191.c
rasqal_regression_test_LDADD = $(top_builddir)/utils/librasqalcmdline.la \
  $(top_builddir)/src/librasqal.la @RASQAL_EXTERNAL_LIBS@

EXTRA_DIST= \
$(MANIFEST_FILE) 35.rq 35-result.tsv \
36.rq 36-result.tsv \
38-data.ttl 53.ttl 98.ttl \
38-select.rq 38-select-result.tsv \
38-union.rq 38-minus.rq 38-exists.rq 38-union-result.tsv \
40-serialize.rq 40-serialize-result.tsv \
62.ttl 86.ttl 145.ttl 146.ttl graph-a.ttl graph-b.ttl g1.ttl g2.ttl \
76-one.srx 76-two.srx

CLEANFILES=$(EXTRA_PROGRAMS) diff.out roqet.err roqet.out roqet.tmp result.out \
	sparql-query-plan.ttl

RECHO=/bin/echo

.PHONY: build-core build-roqet check-local

# This sequence allows parallel building of build-core and then once
# that is built, parallel building of the dependent programs: roqet

build-core:
	@(cd $(top_builddir)/src ; $(MAKE))

build-roqet: build-core
	@(cd $(top_builddir)/utils ; $(MAKE) roqet)

check-local: build-roqet
	@$(PYTHON) $(top_srcdir)/tests/bin/run-test-suites .
	@$(top_builddir)/utils/roqet$(EXEEXT) -q -W 0 -r tsv -D $(srcdir)/regress.ttl \
		- http://example.org/ < $(srcdir)/35.rq > roqet.out
	@diff -u $(srcdir)/35-result.tsv roqet.out
	@$(MAKE) rasqal_regression_test$(EXEEXT)
	@cd "$(srcdir)" && "$(abs_builddir)/rasqal_regression_test$(EXEEXT)"

get-testsuites-list:
	@echo "sparql-query"

get-testsuite-sparql-query:
	@PYTHONPATH=$(top_srcdir)/tests $(PYTHON3) $(top_srcdir)/tests/bin/create-test-plan \
		--suite-name sparql-query \
		--srcdir $(srcdir) \
		--builddir $(top_builddir) \
		--test-type PositiveTest \
		--action-template "$(PYTHON3) $(top_srcdir)/tests/bin/run-sparql-tests -s {srcdir} --manifest-file {srcdir}/$(MANIFEST_FILE) --test-case {test_id}" \
		--manifest-file $(srcdir)/$(MANIFEST_FILE)

dist-hook:
	$(PYTHON3) $(top_srcdir)/tests/bin/bundle-test-files \
		--manifest-file $(srcdir)/$(MANIFEST_FILE) \
		--srcdir $(srcdir) \
		--distdir $(distdir)
