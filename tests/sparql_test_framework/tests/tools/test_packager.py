#!/usr/bin/env python3
"""
Unit tests for TestPackager.

This module contains unit tests for the TestPackager class
from sparql_test_framework.tools.packager.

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

import os
import shutil
import tempfile
import unittest
from unittest.mock import patch
from pathlib import Path

from test_base import SparqlTestFrameworkTestBase
from sparql_test_framework.tools.packager import TestPackager
from sparql_test_framework.utils import find_tool, run_command

PREFIXES = """\
@prefix mf: <http://www.w3.org/2001/sw/DataAccess/tests/test-manifest#> .
@prefix qt: <http://www.w3.org/2001/sw/DataAccess/tests/test-query#> .
"""


class TestTestPackager(SparqlTestFrameworkTestBase):
    """Test the TestPackager class."""

    def test_packager_can_be_imported(self):
        """Test that TestPackager can be imported successfully."""
        from sparql_test_framework.tools.packager import TestPackager

        self.assertIsNotNone(TestPackager)

    def test_packager_initialization(self):
        """Test TestPackager can be initialized."""
        packager = TestPackager()
        self.assertIsNotNone(packager)

    def test_packager_has_required_methods(self):
        """Test that TestPackager has required methods."""
        packager = TestPackager()
        self.assertTrue(hasattr(packager, "extract_files_from_manifest"))
        self.assertTrue(hasattr(packager, "package_files"))


class TestPackagerIncludedManifests(SparqlTestFrameworkTestBase):
    """Test packaging of manifests that use mf:include."""

    def setUp(self):
        super().setUp()
        tool = find_tool("to-ntriples", os.environ.get("RASQAL_TOP_BUILDDIR"))
        if not tool:
            self.fail(
                "to-ntriples not found. Build it first or set "
                "RASQAL_TOP_BUILDDIR to the build root."
            )
        env = patch.dict(os.environ, {"TO_NTRIPLES": str(Path(tool).resolve())})
        env.start()
        self.addCleanup(env.stop)

        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.tmpdir = Path(tmp.name)
        self.srcdir = self.tmpdir / "src"

    def write(self, name, content=""):
        """Write a file below the source directory."""
        path = self.srcdir / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(content)

    def write_including_manifest(self, name, *includes):
        """Write a manifest that only includes other manifests."""
        items = " ".join(f"<{include}>" for include in includes)
        self.write(name, f"{PREFIXES}<> a mf:Manifest ; mf:include ( {items} ) .\n")

    def write_test_manifest(self, dirname):
        """Write a manifest with one query test, and the files it uses."""
        self.write(
            f"{dirname}/manifest.ttl",
            f"""{PREFIXES}<> a mf:Manifest ; mf:entries ( <#t1> ) .
<#t1> a mf:QueryEvaluationTest ; mf:name "t1" ;
  mf:action [ qt:query <q.rq> ; qt:data <d.ttl> ] ;
  mf:result <r.srx> .
""",
        )
        for name in ("q.rq", "d.ttl", "r.srx"):
            self.write(f"{dirname}/{name}", name)

    def package(self, srcdir, name, manifests=("manifest.ttl",)):
        """Package srcdir, returning the new directory and the file count."""
        distdir = self.tmpdir / name
        distdir.mkdir()
        # Automake distributes the top-level manifests itself, via EXTRA_DIST
        for manifest in manifests:
            shutil.copy2(srcdir / manifest, distdir / manifest)
        count = TestPackager().package_files(
            [srcdir / manifest for manifest in manifests], srcdir, distdir
        )
        return distdir, count

    def files(self, directory):
        """Return the relative paths of all files below a directory."""
        return {
            path.relative_to(directory).as_posix()
            for path in directory.rglob("*")
            if path.is_file()
        }

    def test_skipped_tests_keep_their_files(self):
        """The files of tests that Rasqal cannot run are packaged too."""
        self.write(
            "manifest.ttl",
            f"""{PREFIXES}
@prefix sd: <http://www.w3.org/ns/sparql-service-description#> .
@prefix sparql: <http://www.w3.org/ns/sparql#> .
<> a mf:Manifest ; mf:entries ( <#t1> <#t2> ) .
<#t1> a mf:QueryEvaluationTest ; mf:name "t1" ; mf:result <r.srx> ;
  mf:action [ qt:query <q.rq> ; qt:data <d.ttl> ; sparql:entailmentRegime <urn:x> ] .
<#t2> a mf:ProtocolTest ; mf:name "t2" ; mf:action [] .
""",
        )
        for name in ("q.rq", "d.ttl", "r.srx", "unused"):
            self.write(name, name)
        distdir, count = self.package(self.srcdir, "dist")
        self.assertEqual(
            self.files(distdir), {"manifest.ttl", "q.rq", "d.ttl", "r.srx"}
        )
        self.assertEqual(count, 3)

    def test_repackaging_a_distribution_keeps_all_files(self):
        """Packaging an unpacked distribution gives the same files (#189)."""
        # Reach a/ both directly and through another including manifest
        self.write_including_manifest("manifest.ttl", "group.ttl", "a/manifest.ttl")
        self.write_including_manifest("group.ttl", "a/manifest.ttl", "b/manifest.ttl")
        self.write_test_manifest("a")
        self.write_test_manifest("b")
        # Neither of these is reachable from the packaged manifest
        self.write("a/notes.txt")
        self.write_test_manifest("unused")

        first, first_count = self.package(self.srcdir, "first")
        second, second_count = self.package(first, "second")

        expected = {"manifest.ttl", "group.ttl"} | {
            f"{dirname}/{name}"
            for dirname in ("a", "b")
            for name in ("manifest.ttl", "q.rq", "d.ttl", "r.srx")
        }
        self.assertEqual(self.files(first), expected)
        self.assertEqual(self.files(second), expected)
        self.assertEqual(first_count, second_count)

    def test_included_manifests_are_parsed_once(self):
        """Collecting included manifests does not parse them again."""
        self.write_including_manifest("manifest.ttl", "group.ttl")
        self.write_including_manifest("group.ttl", "a/manifest.ttl")
        self.write_test_manifest("a")

        with patch(
            "sparql_test_framework.manifest.run_command", wraps=run_command
        ) as run:
            self.package(self.srcdir, "dist")

        parsed = [Path(call.args[0][1]).name for call in run.call_args_list]
        self.assertEqual(parsed, ["manifest.ttl", "group.ttl", "manifest.ttl"])

    def test_only_changed_files_warn_when_overwritten(self):
        """Files that EXTRA_DIST already distributed do not cause warnings."""
        self.write_including_manifest("manifest.ttl", "a/manifest.ttl")
        self.write_test_manifest("a")
        distdir, count = self.package(self.srcdir, "dist")
        manifests = [self.srcdir / "manifest.ttl"]
        packager = TestPackager()

        with patch.object(packager.logger, "warning") as warning:
            again = packager.package_files(manifests, self.srcdir, distdir)
            warning.assert_not_called()
            self.assertEqual(again, count)

            # Change the bytes but keep the size and timestamps, then also
            # make the file unreadable
            stale = distdir / "a/manifest.ttl"
            content = stale.read_bytes()
            for mode in (0o644, 0):
                with self.subTest(mode=oct(mode)):
                    warning.reset_mock()
                    stat = stale.stat()
                    stale.write_bytes(content[::-1])
                    os.utime(stale, ns=(stat.st_atime_ns, stat.st_mtime_ns))
                    stale.chmod(mode)
                    again = packager.package_files(manifests, self.srcdir, distdir)
                    warning.assert_called_once_with(
                        f"Overwriting existing file: {stale}"
                    )
                    self.assertEqual(again, count)
                    self.assertEqual(stale.read_bytes(), content)

    def test_include_without_tests_is_packaged(self):
        """An included manifest is packaged even if it yields no tests."""
        self.write_including_manifest("manifest.ttl", "empty/manifest.ttl")
        self.write(
            "empty/manifest.ttl", f"{PREFIXES}<> a mf:Manifest ; mf:entries () .\n"
        )

        distdir, _ = self.package(self.srcdir, "dist")

        self.assertEqual(self.files(distdir), {"manifest.ttl", "empty/manifest.ttl"})

    def test_unavailable_includes_are_skipped(self):
        """Missing includes and those outside srcdir are not packaged."""
        self.write_including_manifest(
            "manifest.ttl", "missing/manifest.ttl", "../outside.ttl", "a/manifest.ttl"
        )
        self.write_including_manifest("../outside.ttl")
        self.write_test_manifest("a")

        distdir, count = self.package(self.srcdir, "dist")

        self.assertEqual(
            self.files(distdir),
            {"manifest.ttl", "a/manifest.ttl", "a/q.rq", "a/d.ttl", "a/r.srx"},
        )
        self.assertEqual(count, 4)
        self.assertEqual(
            self.files(self.tmpdir) - {f"dist/{f}" for f in self.files(distdir)},
            {f"src/{f}" for f in self.files(self.srcdir)} | {"outside.ttl"},
        )


if __name__ == "__main__":
    unittest.main()
