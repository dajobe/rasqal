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
CMakeLists.txt \
cmake/FindRaptor2.cmake \
cmake/FindYAJL.cmake \
cmake/RasqalDependencies.cmake \
libfsp/scripts/postprocess-flex.py \
libfsp/scripts/postprocess-bison.py \
README README.md      LICENSE.txt \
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

# HTML pages in the distribution that are generated from man pages
HTML_MAN_PAGES = utils/roqet.html utils/rasqal-compare.html

# Refuse to distribute an HTML man page without any sections, which a groff
# without working HTML output can leave behind.  This checks the copies in
# the distribution so it also finds old pages that make did not rebuild.
dist-hook:
	@for page in $(HTML_MAN_PAGES); do \
	  grep "<h2" "$(distdir)/$$page" >/dev/null || { \
	    echo "ERROR: $$page is empty or has no man page sections." >&2; \
	    echo "Delete it, then run make dist in maintainer mode with a groff that supports -Txhtml." >&2; \
	    exit 1; \
	  }; \
	done

# Check the extracted archive for paths that exceed the v7 tar limit.
.PHONY: distcheck-hook
distcheck-hook:
	@base=tests/sparql/sparql11-test-suite/syntax-query; \
	for suffix in .rq _escaped.rq; do \
	  file=$$base/1val1STRING_LITERAL1_with_UTF8_boundaries$$suffix; \
	  cmp "$(srcdir)/$$file" "$(distdir)/$$file" || exit 1; \
	done

if MAINTAINER_MODE

# Create text and Markdown files from HTML sources
LYNX=lynx
PANDOC=pandoc
HTML_TO_TEXT=TERM=vt100 $(LYNX) -dump -nolist

SUFFIXES = .html .txt

.html.txt:
	$(HTML_TO_TEXT) $< > $@

$(srcdir)/README: $(srcdir)/README.html
	$(HTML_TO_TEXT) $< > $@

# Edit README.html and commit the generated README.md for GitHub.
README_BASE_URL = https://librdf.org/rasqal/
$(srcdir)/README.md: $(srcdir)/README.html $(top_srcdir)/scripts/fix-readme-html.py \
                     $(srcdir)/Makefile.am
	@set -e; trap 'rm -f "$@.html" "$@.tmp"' 0; \
	$(PYTHON3) "$(top_srcdir)/scripts/fix-readme-html.py" \
	  --base-url "$(README_BASE_URL)" \
	  --link utils/rasqal-compare.html utils/rasqal-compare.1 \
	  --link INSTALL.html INSTALL.html \
	  --link 'INSTALL.html#sec-cmake' INSTALL.html \
	  "$<" > "$@.html"; \
	$(PANDOC) --from=html --to=gfm --wrap=auto --columns=80 "$@.html" --output="$@.tmp"; \
	mv "$@.tmp" "$@"

$(srcdir)/NEWS: $(srcdir)/NEWS.html
	$(HTML_TO_TEXT) $< > $@

endif

# Some people need a little help ;-)
test: check

.PHONY: benchmarks
benchmarks: all
	$(MAKE) -C tests/performance benchmarks
