# -*- Mode: Makefile -*-
#
# Makefile.am - automake file for Rasqal SPARQL Federated Query tests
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

SPARQL_MANIFEST_FILE= manifest.ttl

TEST_EXTENSIONS = .test
TESTS = service-no-net.test service-variable-endpoint.test

AM_TESTS_ENVIRONMENT = \
  ROQET='$(abs_top_builddir)/utils/roqet'; export ROQET; \
  SERVICE_NO_NET_PYTHON='$(PYTHON3)'; export SERVICE_NO_NET_PYTHON;

EXTRA_DIST= \
$(SPARQL_MANIFEST_FILE) $(TESTS) service-no-net.py \
service-variable-endpoint.py

CLEANFILES=sparql-parser-positive-plan.ttl

build-sparql-parser-test:
	@(cd $(top_builddir)/src ; $(MAKE) sparql_parser_test)

check-local: build-sparql-parser-test
	@$(PYTHON) $(top_srcdir)/tests/bin/run-test-suites .

get-testsuites-list:
	@echo "sparql-parser-positive"

get-testsuite-sparql-parser-positive:
	@PYTHONPATH=$(top_srcdir)/tests $(PYTHON3) $(top_srcdir)/tests/bin/create-test-plan \
		--suite-name sparql-parser-positive \
		--srcdir $(srcdir) \
		--builddir $(top_builddir) \
		--test-type PositiveTest \
		--action-template "$(top_builddir)/src/sparql_parser_test -i sparql11 {abs_srcdir}/{query_file}" \		--manifest-file $(srcdir)/$(SPARQL_MANIFEST_FILE)

dist-hook:
	$(PYTHON3) $(top_srcdir)/tests/bin/bundle-test-files \
		--manifest-file $(srcdir)/$(SPARQL_MANIFEST_FILE) \
		--srcdir $(srcdir) \
		--distdir $(distdir)
