# -*- Mode: Makefile -*-
#
# Makefile.am - automake file for the W3C SPARQL 1.0 tests
#
# Copyright (C) 2027, David Beckett https://www.dajobe.org/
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

EXTRA_DIST = \
	UPSTREAM.txt \
	expected-failures.txt \
	data-r2/LICENSE \
	data-r2/README \
	data-r2/manifest-evaluation.ttl \
	data-r2/manifest-syntax.ttl

CLEANFILES = diff.out roqet.err roqet.out roqet.tmp result.out

# Tests to run at the same time
W3C_TEST_JOBS = 4

.PHONY: build-core build-tools

build-core:
	@(cd $(top_builddir)/src ; $(MAKE))

build-tools: build-core
	@(cd $(top_builddir)/utils ; $(MAKE) roqet to-ntriples)

check-local: build-tools
	@echo "Running the W3C SPARQL 1.0 tests"
	@$(PYTHON3) $(top_srcdir)/tests/bin/run-sparql-tests --quiet \
		--jobs $(W3C_TEST_JOBS) \
		--srcdir $(srcdir)/data-r2 \
		--manifest-file $(srcdir)/data-r2/manifest-evaluation.ttl \
		--manifest-file $(srcdir)/data-r2/manifest-syntax.ttl \
		--expected-failures $(srcdir)/expected-failures.txt

# The files that the tests use
dist-hook:
	$(PYTHON3) $(top_srcdir)/tests/bin/bundle-test-files \
		--manifest-file $(srcdir)/data-r2/manifest-evaluation.ttl \
		--manifest-file $(srcdir)/data-r2/manifest-syntax.ttl \
		--srcdir $(srcdir)/data-r2 \
		--distdir $(distdir)/data-r2
