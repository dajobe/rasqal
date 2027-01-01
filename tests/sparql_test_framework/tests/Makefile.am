# -*- Mode: Makefile -*-
#
# Makefile.am - automake file for SPARQL Test Framework unit tests
#
# Copyright (C) 2025, David Beckett https://www.dajobe.org/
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


# Files to be cleaned up by automake
CLEANFILES = \
diff.out roqet.err roqet.out roqet.tmp result.out

.PHONY: check-framework-unit check-framework-unit-quick

# Core module test files
CORE_TESTS = \
	__init__.py \
	test_base.py \
	test_config.py \
	test_config_builder.py \
	test_comparison_debug_classes.py \
	test_data_models.py \
	test_execution.py \
	test_expected_failures.py \
	test_integration.py \
	test_manifest.py \
	test_manifest_parser.py \
	test_orchestrator_comprehensive.py \
	test_rasqal_compare_integration.py \
	test_test_type_resolver.py \
	test_types.py \
	test_types_configuration.py \
	test_utils.py

# Runner test files
RUNNER_TESTS = \
	runners/__init__.py \
	runners/test_algebra.py \
	runners/test_csv_tsv.py \
	runners/test_format_base.py \
	runners/test_orchestrator.py \
	runners/test_query_executor.py \
	runners/test_rdf_results.py \
	runners/test_sparql.py

# Tool test files
TOOL_TESTS = \
	tools/__init__.py \
	tools/test_packager.py \
	tools/test_plan_generator.py

# All test files for distribution
EXTRA_DIST = \
	$(CORE_TESTS) \
	$(RUNNER_TESTS) \
	$(TOOL_TESTS)

# Test execution targets
TEST_ENV = RASQAL_TOP_BUILDDIR="$(abs_top_builddir)" \
	PYTHONPATH="$(top_srcdir)/tests:$(srcdir)/../../..:$$PYTHONPATH"

check-framework-unit: $(EXTRA_DIST)
	@echo "Running SPARQL Test Framework unit tests..."
	@$(TEST_ENV) python3 -m unittest discover -s $(srcdir) -p "test_*.py" -v
	-rm -f $(CLEANFILES)

check-framework-unit-quick: $(EXTRA_DIST)
	@echo "Running SPARQL Test Framework unit tests (quick mode)..."
	@$(TEST_ENV) python3 -m unittest discover -s $(srcdir) -p "test_*.py"
	-rm -f $(CLEANFILES)

# Integration with main test suite
check-local: check-framework-unit
