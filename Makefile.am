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

noinst_SCRIPTS = rasqal-src-config

ACLOCAL_AMFLAGS = -I build

SUBDIRS = libsv
if RASQAL_MTWIST
SUBDIRS += libmtwist
endif
if GETOPT
SUBDIRS += getopt
endif
SUBDIRS += src utils tests docs data win32 scripts

DIST_SUBDIRS=libsv libmtwist getopt src utils tests docs data win32 scripts

pkgconfigdir = $(libdir)/pkgconfig
pkgconfig_DATA = rasqal.pc


EXTRA_DIST=\
libfsp/scripts/postprocess-flex.py \
libfsp/scripts/postprocess-bison.py \
README                LICENSE.txt \
README.html NEWS.html LICENSE.html INSTALL.html \
RELEASE.html \
LICENSE-2.0.txt NOTICE \
rasqal.rdf.in \
autogen.sh \
rasqal-src-config.in \
rasqal.spec.in \
$(man_MANS) \
rasqal.pc.in

DISTCHECK_CONFIGURE_FLAGS=--enable-gtk-doc

# Automake's tar | gzip pipeline hides archiver failures on POSIX shells.
AUTOMAKE_OPTIONS = -Wno-override
dist-gzip: distdir
	@rc=0; tardir=$(distdir); \
	$(am__tar) >$(distdir).tar.tmp \
	  && eval GZIP= gzip $(GZIP_ENV) -c <$(distdir).tar.tmp >$(distdir).tar.gz.tmp \
	  && mv -f $(distdir).tar.gz.tmp $(distdir).tar.gz \
	  || rc=$$?; \
	rm -f $(distdir).tar.tmp $(distdir).tar.gz.tmp; \
	test "$$rc" = 0 || exit "$$rc"
	$(am__post_remove_distdir)

# Check the extracted archive for paths that exceed the v7 tar limit.
.PHONY: distcheck-hook
distcheck-hook:
	@base=tests/sparql/sparql11-test-suite/syntax-query; \
	for suffix in .rq _escaped.rq; do \
	  file=$$base/1val1STRING_LITERAL1_with_UTF8_boundaries$$suffix; \
	  cmp "$(srcdir)/$$file" "$(distdir)/$$file" || exit 1; \
	done

if MAINTAINER_MODE

# Create some text files from HTML sources
LYNX=lynx
HTML_TO_TEXT=TERM=vt100 $(LYNX) -dump -nolist

SUFFIXES = .html .txt

.html.txt:
	$(HTML_TO_TEXT) $< > $@

$(srcdir)/README: $(srcdir)/README.html
	$(HTML_TO_TEXT) $< > $@

$(srcdir)/NEWS: $(srcdir)/NEWS.html
	$(HTML_TO_TEXT) $< > $@

endif

# Some people need a little help ;-)
test: check

.PHONY: benchmarks
benchmarks: all
	$(MAKE) -C tests/performance benchmarks
