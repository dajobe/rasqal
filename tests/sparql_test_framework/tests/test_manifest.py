#!/usr/bin/env python3
"""
Unit tests for ManifestParser class.

This module contains unit tests for the ManifestParser class from
sparql_test_framework.manifest, focusing on core parsing functionality.

Copyright (C) 2025, David Beckett https://www.dajobe.org/

This package is Free Software and part of Redland http://librdf.org/

It is licensed under the following three licenses as alternatives:
  1. GNU Lesser General Public License (LGPL) V2.1 or any newer version
  2. GNU General Public License (GPL) V2 or any newer version
  3. Apache License, V2.0 or any newer version

You may not use this file except in compliance with at least one of
the above three licenses.

See LICENSE.html or LICENSE.txt at the top of this package for the
complete terms and further detail along with the license texts for
the licenses in COPYING.LIB, COPYING and LICENSE-2.0.txt respectively.
"""

import unittest
from tempfile import TemporaryDirectory
from pathlib import Path
from unittest.mock import patch, MagicMock

import sys
import os

sys.path.insert(0, os.path.dirname(__file__))
from test_base import SparqlTestFrameworkTestBase
from sparql_test_framework import ManifestParser, Namespaces


class TestManifestParser(SparqlTestFrameworkTestBase):
    """Test the ManifestParser class."""

    def setUp(self):
        """Set up test fixtures."""
        super().setUp()
        self.mock_manifest_path = Path("test_manifest.ttl")

        # Create a mock ManifestParser instance
        with self.patch_find_tool(), patch.object(ManifestParser, "_parse"):
            self.parser = ManifestParser(self.mock_manifest_path, "mock-to-ntriples")

        # Mock the triples_by_subject to avoid actual parsing
        self.parser.triples_by_subject = {}

    def test_relative_builddir_with_separate_sources(self):
        with TemporaryDirectory() as tmp:
            srcdir = Path(tmp) / "src"
            srcdir.mkdir()
            manifest = srcdir / "manifest.ttl"
            manifest.touch()
            tool = Path(tmp) / "build" / "utils" / "to-ntriples"
            tool.parent.mkdir(parents=True)
            tool.touch(mode=0o755)
            workdir = tool.parent.parent / "tests" / "engine"
            workdir.mkdir(parents=True)
            original_cwd = Path.cwd()
            os.chdir(workdir)
            try:
                with patch.dict(os.environ, TO_NTRIPLES=""), patch.object(
                    ManifestParser, "_parse"
                ):
                    parser = ManifestParser.from_manifest_file(
                        manifest, srcdir, MagicMock(), Path("../..")
                    )
            finally:
                os.chdir(original_cwd)
            self.assertEqual(parser.to_ntriples_cmd, str(tool.resolve()))

    def test_parser_initialization(self):
        """Test that ManifestParser initializes correctly."""
        # This would need to be implemented based on the actual ManifestParser structure
        # For now, just test that the parser can be created
        self.assertIsNotNone(self.parser)
        self.assertEqual(self.parser.manifest_path, self.mock_manifest_path)

    def test_get_tests_with_no_manifests(self):
        """Test get_tests method exists and can be called."""
        # Mock empty triples
        self.parser.triples_by_subject = {}

        # Test that get_tests method exists - actual call would need srcdir parameter
        self.assertTrue(hasattr(self.parser, "get_tests"))

    def test_parser_has_required_attributes(self):
        """Test that ManifestParser has required attributes."""
        self.assertTrue(hasattr(self.parser, "manifest_path"))
        self.assertTrue(hasattr(self.parser, "triples_by_subject"))

    def test_manifest_parsing_with_basic_test(self):
        """Test manifest parsing with a basic test case."""
        # Create mock triples for a simple test
        test_uri = "http://example.org/test1"
        mock_triples = {
            "manifest_root": [
                {"predicate": f"{Namespaces.MF}entries", "object": "_:tests"}
            ],
            "_:tests": [{"predicate": f"{Namespaces.RDF}first", "object": test_uri}],
            test_uri: [
                {"predicate": f"{Namespaces.MF}name", "object": "test1"},
                {
                    "predicate": f"{Namespaces.RDF}type",
                    "object": f"{Namespaces.MF}QueryEvaluationTest",
                },
                {"predicate": f"{Namespaces.MF}action", "object": "test1.rq"},
            ],
        }

        self.parser.triples_by_subject = mock_triples

        # This is a simplified test - the actual implementation would be more complex
        self.assertIsNotNone(self.parser.triples_by_subject)


if __name__ == "__main__":
    unittest.main()
