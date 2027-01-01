"""
Lists of tests that are expected to fail

A list is a text file beside a copy of a test suite. Each line has a word, a
test and a reason:

  # A comment
  base   URI
  fail   TEST  REASON
  either TEST  REASON

TEST is the URI of the test in its manifest, relative to the base URI. A test
marked 'fail' must fail. One marked 'either' can also pass, and is for results
that depend on the libraries that Rasqal was built with.

Copyright (C) 2027, David Beckett https://www.dajobe.org/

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

from pathlib import Path
from typing import Any, Dict, List, NamedTuple
from urllib.parse import urljoin

from .test_types import TestResult


class ExpectedFailure(NamedTuple):
    """One entry of a list of expected failures."""

    line: int
    may_pass: bool
    reason: str


class ExpectedFailures:
    """The tests of a suite that are known to fail."""

    def __init__(self, path: Path):
        """
        Read a list of expected failures.

        Args:
            path: The file with the list

        Raises:
            OSError: If the file cannot be read
            ValueError: If a line of it is not valid
        """
        self.path = path
        self.entries: Dict[str, ExpectedFailure] = {}
        base = ""
        lines = path.read_text(encoding="utf-8").splitlines()
        for number, line in enumerate(lines, 1):
            fields = line.split(None, 2)
            if not fields or fields[0].startswith("#"):
                continue
            if fields[0] == "base" and len(fields) == 2:
                base = fields[1]
                continue
            if fields[0] not in ("fail", "either") or len(fields) != 3:
                raise ValueError(
                    f"{path}:{number}: expected 'fail TEST REASON', "
                    f"'either TEST REASON' or 'base URI'"
                )
            uri = urljoin(base, fields[1])
            if uri in self.entries:
                raise ValueError(
                    f"{path}:{number}: {uri} is also on line {self.entries[uri].line}"
                )
            self.entries[uri] = ExpectedFailure(number, fields[0] == "either", fields[2])

    def apply(self, results: List[Dict[str, Any]], all_tests: bool = True) -> List[str]:
        """
        Change the results of the listed tests to say whether they are expected.

        Args:
            results: Test result summaries, which are changed
            all_tests: Whether the results are those of the whole suite

        Returns:
            Messages about entries that have to be removed from the list
        """
        problems = []
        unused = dict(self.entries)
        for result in results:
            # Two manifests can have tests with the same URI
            entry = self.entries.get(result["uri"])
            if entry is None:
                continue
            unused.pop(result["uri"], None)
            where = f"{self.path}:{entry.line}"
            if result["result"] == TestResult.FAILED.value:
                # A test without a proper result did not fail as expected
                if not (result.get("abnormal") or result.get("comparison_error")):
                    result["result"] = TestResult.XFAILED.value
                    result["is_success"] = True
                    result["detail_message"] = entry.reason
            elif result["result"] == TestResult.SKIPPED.value:
                problems.append(f"{where}: {result['uri']} is skipped: remove it")
            elif not entry.may_pass:
                message = f"passed, but is expected to fail: remove it from {where}"
                result["result"] = TestResult.FAILED.value
                result["is_success"] = False
                result["stderr"] = result["detail_message"] = message
        if all_tests:
            problems += [
                f"{self.path}:{entry.line}: no test has the URI {uri}: remove it"
                for uri, entry in unused.items()
            ]
        return problems
