# -*- Mode: Makefile -*-
#
# Makefile.am - automake file for Rasqal performance benchmarks
#
# Copyright (C) 2026, David Beckett http://www.dajobe.org/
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

AM_CPPFLAGS = @RASQAL_INTERNAL_CPPFLAGS@ -I$(top_srcdir)/src
AM_CFLAGS = $(MEM)
LIBS = @RASQAL_INTERNAL_LIBS@ $(MEM_LIBS)

EXTRA_DIST = README.md SRJ-BENCHMARK.md
EXTRA_PROGRAMS = reuse_benchmark srj_benchmark

reuse_benchmark_SOURCES = reuse_benchmark.c
reuse_benchmark_LDADD = $(top_builddir)/src/librasqal.la
reuse_benchmark_LDFLAGS = @RAPTOR2_LIBS@

srj_benchmark_SOURCES = srj_benchmark.c
srj_benchmark_LDADD = $(top_builddir)/src/librasqal.la
srj_benchmark_LDFLAGS = @RAPTOR2_LIBS@

CLEANFILES = $(EXTRA_PROGRAMS)

.PHONY: benchmarks
if RASQAL_RESULT_FORMAT_SRJ
benchmarks: $(EXTRA_PROGRAMS)
else
benchmarks: reuse_benchmark$(EXEEXT)
	@echo "Skipping srj_benchmark (requires YAJL)"
endif
