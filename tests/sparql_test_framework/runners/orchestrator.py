"""
Test Orchestrator

This module provides the main test orchestration functionality for running
multiple test suites and coordinating their execution.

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

import argparse
import logging
import os
import re
import shutil
import subprocess
import sys
import signal
from pathlib import Path
from typing import Dict, List, Optional, Tuple, Any

from ..test_types import (
    EXIT_COMPARISON_ERROR, EXIT_FAILURE, EXIT_SUCCESS, ROQET_EXIT_WARNINGS,
    TestResult, Namespaces, TestTypeResolver,
)
from ..utils import (
    find_tool,
    run_command,
    decode_literal,
    set_preserve_files,
    get_temp_file_path,
    cleanup_temp_files,
)
from ..manifest import ManifestParser


# Configure logging
logging.basicConfig(level=logging.WARNING, format="%(levelname)s: %(message)s")
logger = logging.getLogger(__name__)


# --- Constants and Global Configuration ---

NS = Namespaces()

# Counters for test results
COUNTERS = [e.value for e in TestResult]

# Formatting constants for output
LINE_WRAP = 78
BANNER_WIDTH = LINE_WRAP - 10
INDENT_STR = "  "  # Using 2 spaces for indentation

# Global command variables - initialized once at script start
MAKE_CMD = os.environ.get("MAKE", "make")


def is_signal_termination(return_code: int) -> Tuple[bool, Optional[int]]:
    """
    Check if a process was terminated by a signal.

    Args:
        return_code: The process return code

    Returns:
        Tuple of (is_signal, signal_number)
    """
    if return_code < 0:
        # Negative return code indicates signal termination
        return True, abs(return_code)
    elif return_code > 128:
        # Exit codes > 128 often indicate signal termination
        signal_num = return_code - 128
        return True, signal_num
    else:
        return False, None


def get_signal_description(signal_num: int) -> str:
    """
    Get a human-readable description of a signal.

    Args:
        signal_num: The signal number

    Returns:
        Human-readable signal description
    """
    signal_names = {
        1: "SIGHUP (Hangup)",
        2: "SIGINT (Interrupt)",
        3: "SIGQUIT (Quit)",
        4: "SIGILL (Illegal instruction)",
        5: "SIGTRAP (Trace/breakpoint trap)",
        6: "SIGABRT (Aborted)",
        7: "SIGBUS (Bus error)",
        8: "SIGFPE (Floating point exception)",
        9: "SIGKILL (Killed)",
        10: "SIGUSR1 (User defined signal 1)",
        11: "SIGSEGV (Segmentation fault)",
        12: "SIGUSR2 (User defined signal 2)",
        13: "SIGPIPE (Broken pipe)",
        14: "SIGALRM (Alarm clock)",
        15: "SIGTERM (Terminated)",
        16: "SIGSTKFLT (Stack fault)",
        17: "SIGCHLD (Child stopped or exited)",
        18: "SIGCONT (Continue if stopped)",
        19: "SIGSTOP (Stop process)",
        20: "SIGTSTP (Stop typed at terminal)",
        21: "SIGTTIN (Terminal input for background process)",
        22: "SIGTTOU (Terminal output for background process)",
        23: "SIGURG (Urgent condition on socket)",
        24: "SIGXCPU (CPU time limit exceeded)",
        25: "SIGXFSZ (File size limit exceeded)",
        26: "SIGVTALRM (Virtual alarm clock)",
        27: "SIGPROF (Profiling timer expired)",
        28: "SIGWINCH (Window size change)",
        29: "SIGIO (I/O now possible)",
        30: "SIGPWR (Power failure restart)",
        31: "SIGSYS (Bad system call)",
    }

    return signal_names.get(signal_num, f"Signal {signal_num}")


def format_testsuite_result(
    file_handle,
    result_summary: Dict[str, List[Dict[str, Any]]],
    indent_prefix: str,
    verbose_format: bool,
):
    """
    Formats and prints the summary of a test suite's results to the given file handle.
    """
    failed_tests = result_summary.get(TestResult.FAILED.value, [])
    uxpassed_tests = result_summary.get(TestResult.UXPASSED.value, [])

    if failed_tests:
        file_handle.write(f"{indent_prefix}Failed tests:\n")
        for ftest in failed_tests:
            if verbose_format:
                file_handle.write(f"{indent_prefix}{INDENT_STR}{'=' * BANNER_WIDTH}\n")

            # Check if this is a crash and display prominently
            is_crash = ftest.get("is_crash", False)
            if is_crash:
                file_handle.write(f"{indent_prefix}{INDENT_STR}🚨 CRASH DETECTED 🚨\n")

            name_detail = ftest.get("name", "Unknown Test")
            if verbose_format:
                name_detail += (
                    f" in suite {ftest.get('testsuite_name', 'N/A')} "
                    f"in {ftest.get('dir', 'N/A')}"
                )
            file_handle.write(f"{indent_prefix}{INDENT_STR}{name_detail}\n")

            # Show crash details prominently
            if is_crash:
                exit_code = ftest.get("exit_code")
                signal = ftest.get("signal")
                if exit_code is not None:
                    if signal is not None:
                        file_handle.write(
                            f"{indent_prefix}{INDENT_STR}Exit: {exit_code} (signal {signal})\n"
                        )
                    else:
                        file_handle.write(
                            f"{indent_prefix}{INDENT_STR}Exit: {exit_code}\n"
                        )

            if (verbose_format or ftest.get("comparison_error")) and ftest.get("detail"):
                file_handle.write(f"{indent_prefix}{INDENT_STR}{ftest['detail']}\n")
            if verbose_format and ftest.get("log"):
                file_handle.write(f"{indent_prefix}{INDENT_STR}Log: {ftest['log']}\n")
            if verbose_format:
                file_handle.write(f"{indent_prefix}{INDENT_STR}{'=' * BANNER_WIDTH}\n")

    if uxpassed_tests:
        file_handle.write(f"{indent_prefix}Unexpectedly passed tests:\n")
        for utest in uxpassed_tests:
            name_detail = utest.get("name", "Unknown Test")
            if verbose_format:
                name_detail += (
                    f" in suite {utest.get('testsuite_name', 'N/A')} "
                    f"in {utest.get('dir', 'N/A')}"
                )
            file_handle.write(f"{indent_prefix}{INDENT_STR}{name_detail}\n")

    # Add counts summary (like original improve.py)
    passed_count = len(result_summary.get(TestResult.PASSED.value, []))
    failed_count = len(result_summary.get(TestResult.FAILED.value, []))
    skipped_count = len(result_summary.get(TestResult.SKIPPED.value, []))
    xfailed_count = len(result_summary.get(TestResult.XFAILED.value, []))
    uxpassed_count = len(result_summary.get(TestResult.UXPASSED.value, []))

    # Count crashes separately
    crash_count = sum(1 for test in failed_tests if test.get("is_crash", False))
    normal_fail_count = failed_count - crash_count

    # Build the summary line
    summary_parts = [
        f"Passed: {passed_count}",
        f"Failed: {failed_count}",
        f"Skipped: {skipped_count}",
        f"Xfailed: {xfailed_count}",
    ]

    # Only show UXPASSED if there are any
    if uxpassed_count > 0:
        summary_parts.append(f"Uxpassed: {uxpassed_count}")

    file_handle.write(f"{indent_prefix}{'    '.join(summary_parts)}\n")

    # Show crash breakdown on separate line if there were crashes
    if crash_count > 0:
        file_handle.write(
            f"{indent_prefix}  Failed breakdown: {crash_count} crashes, {normal_fail_count} normal failures\n"
        )


class Testsuite:
    """
    Represents a single test suite, handling its preparation and execution.
    """

    def __init__(self, directory: Path, name: str, args: argparse.Namespace):
        self.directory = directory
        self.name = name
        self.args = args
        self.description: str = ""
        self.path_for_suite: Optional[str] = None
        self.tests: List[Dict[str, Any]] = []
        self.plan_file: Optional[Path] = None
        self._original_env_path: Optional[str] = None
        self.abort_requested: bool = False

    def prepare(self) -> Dict[str, Any]:
        """
        Prepares the test suite by generating its plan file using 'make' and
        then parsing that plan file.
        """
        # Use shared temp file system for plan files
        self.plan_file = get_temp_file_path(
            f"{self.name}-plan.ttl", prefix="rasqal_plan"
        )

        if not self.args.prepared:
            # Original logic: Generate plan file by calling make
            try:
                if self.plan_file.exists():
                    self.plan_file.unlink()
            except OSError as e:
                logger.warning(
                    f"Could not remove existing plan file {self.plan_file}: {e}"
                )

            make_cmd_list = [MAKE_CMD, f"get-testsuite-{self.name}"]
            logger.debug(
                f"Running command to generate plan in {self.directory}: {' '.join(make_cmd_list)}"
            )

            try:
                logger.debug(
                    f"PATH before subprocess.run: {os.environ.get('PATH', '(not set)')}"
                )
                process = subprocess.run(
                    make_cmd_list,
                    cwd=self.directory,
                    stdout=subprocess.PIPE,
                    stderr=subprocess.PIPE,
                    text=True,
                    check=False,
                    encoding="utf-8",
                )

                # Filter out g?make[<NUMBER>] lines from stdout
                filtered_lines = []
                if process.stdout:
                    for line in process.stdout.splitlines():
                        if not re.match(r"^g?make\[\d+\]", line):
                            filtered_lines.append(line)
                    filtered_output = "\n".join(filtered_lines)
                    if filtered_lines and not filtered_output.endswith("\n"):
                        filtered_output += "\n"
                else:
                    filtered_output = ""

                # Debug output
                logger.debug(f"Process returncode: {process.returncode}")
                logger.debug(
                    f"Process stdout length: {len(process.stdout) if process.stdout else 0}"
                )
                logger.debug(f"Process stderr: {process.stderr}")
                logger.debug(f"Filtered output length: {len(filtered_output)}")
                logger.debug(f"Filtered output 200 chars: {filtered_output[:200]}")

                # Write filtered output to plan file
                with self.plan_file.open("w", encoding="utf-8") as f_out:
                    f_out.write(filtered_output)

                if process.returncode != EXIT_SUCCESS:
                    details = (
                        f"'{' '.join(make_cmd_list)}' failed (exit {process.returncode}) "
                        f"in {self.directory}."
                    )
                    if process.stderr:
                        details += f"\nStderr:\n{process.stderr.strip()}"
                    return {"status": "fail", "details": details}

                if not self.plan_file.exists() or self.plan_file.stat().st_size == 0:
                    return {
                        "status": "fail",
                        "details": (
                            f"No testsuite plan file {self.plan_file} created or "
                            f"it is empty in {self.directory}."
                        ),
                    }

            except FileNotFoundError:
                return {
                    "status": "fail",
                    "details": f"'{MAKE_CMD}' not found. Please ensure 'make' is in your PATH.",
                }
            except Exception as e:
                return {
                    "status": "fail",
                    "details": f"An unexpected error occurred generating plan for {self.name}: {e}",
                }
        else:
            # If --prepared, assume plan file already exists and is up-to-date.
            if not self.plan_file.exists():
                return {
                    "status": "fail",
                    "details": f"Plan file {self.plan_file} does not exist in {self.directory}.",
                }

        # Parse the plan file
        try:
            self.tests = self._parse_plan_file(self.plan_file)
            logger.debug(f"Extracted {len(self.tests)} tests from {self.plan_file}")
        except Exception as e:
            return {
                "status": "fail",
                "details": f"Failed to parse plan file {self.plan_file}: {e}",
            }

        return {"status": "success"}

    def _parse_plan_file(self, plan_file: Path) -> List[Dict[str, Any]]:
        """
        Parses a plan file (Turtle format) and extracts test information.

        Plan files are generated by the plan generator and contain test entries
        in Turtle format with specific properties.
        """
        tests = []

        try:
            with open(plan_file, "r") as f:
                content = f.read()
        except Exception as e:
            logger.error(f"Failed to read plan file {plan_file}: {e}")
            return tests

        # Parse Turtle format to extract test entries with action commands
        import re

        # Use a more robust pattern that matches complete test entries
        # Look for entries that start with "[ a" and end with "]"
        entry_pattern = r"\[\s*a\s+[^]]+\]"
        entries = re.findall(entry_pattern, content, re.DOTALL)

        for entry in entries:
            # Extract test type, name, and action from each entry
            type_match = re.search(r"a\s+([^;]+);", entry)
            name_match = re.search(r'mf:name\s+"""([^"]*)""";', entry, re.DOTALL)
            # More robust action pattern that handles multi-line content with escaped quotes
            action_match = re.search(
                r'mf:action\s+"""((?:[^"]|"[^"]*")*)"""', entry, re.DOTALL
            )

            if type_match and name_match and action_match:
                test_type_raw = type_match.group(1).strip()
                test_name = name_match.group(1).strip()
                action = action_match.group(1).strip()

                # Determine expected result based on test type
                from ..test_types import TestTypeResolver, TestResult, Namespaces

                # Remove angle brackets and expand prefixes to get full URI
                test_type_uri = test_type_raw
                if test_type_uri.startswith("<") and test_type_uri.endswith(">"):
                    test_type_uri = test_type_uri[1:-1]
                else:
                    # Expand prefixed name to full URI
                    test_type_uri = Namespaces.prefixed_name_to_uri(test_type_uri)

                should_run, expected_result, test_category = (
                    TestTypeResolver.resolve_test_behavior(test_type_uri)
                )

                test_details = {
                    "name": test_name,
                    "testsuite_name": self.name,
                    "dir": str(self.directory),
                    "test_type": test_type_uri,
                    "action": action,
                    "expect": expected_result,
                    "is_xfail_test": (expected_result == TestResult.XFAILED),
                }

                tests.append(test_details)

        return tests

    def run(self, indent_prefix: str, script_globals: Dict[str, Any]) -> Dict[str, Any]:
        """
        Runs the test suite and returns results.
        """

        class PathManager:
            def __init__(self, original_path: str, suite_path: str):
                self.original_path = original_path
                self.suite_path = suite_path

            def __enter__(self_path_mgr):
                # Add suite path to PATH
                os.environ["PATH"] = (
                    f"{self_path_mgr.suite_path}:{self_path_mgr.original_path}"
                )
                return self_path_mgr

            def __exit__(self_path_mgr, exc_type, exc_val, exc_tb):
                # Restore original PATH
                os.environ["PATH"] = self_path_mgr.original_path

        # Store original PATH
        original_path = os.environ.get("PATH", "")

        # Determine suite path
        if self.path_for_suite:
            suite_path = self.path_for_suite
        else:
            suite_path = str(self.directory)

        # Run tests with path management
        with PathManager(original_path, suite_path):
            results = {
                TestResult.PASSED.value: [],
                TestResult.FAILED.value: [],
                TestResult.SKIPPED.value: [],
                TestResult.XFAILED.value: [],
                TestResult.UXPASSED.value: [],
            }

            # Show suite start message (like original improve.py)
            print(f"{indent_prefix}Running testsuite {self.name}")

            # Show interactive output during test execution
            column = len(indent_prefix)
            if not self.args.verbose:
                print(indent_prefix, end="", flush=True)

            for test in self.tests:
                if script_globals.get("script_aborted_by_user") or self.abort_requested:
                    break

                if self.args.dryrun:
                    # Dryrun mode: mark test as SKIPPED without running it
                    test_result = {
                        "name": test["name"],
                        "testsuite_name": self.name,
                        "dir": str(self.directory),
                        "result": TestResult.SKIPPED.value,
                        "detail": "(dryrun)",
                        "log": "",
                    }
                else:
                    try:
                        test_result = self._run_single_test(test)
                    except KeyboardInterrupt:
                        logger.warning(
                            f"\n{indent_prefix}Test execution aborted by user (SIGINT received)."
                        )
                        test_result = {
                            "name": test["name"],
                            "testsuite_name": self.name,
                            "dir": str(self.directory),
                            "result": TestResult.FAILED.value,
                            "detail": "Aborted by user.",
                            "log": "",
                        }
                        self.abort_requested = True
                        script_globals["script_aborted_by_user"] = True
                        results[TestResult.FAILED.value].append(test_result)
                        break

                if test_result:
                    result_type = test_result.get("result", TestResult.FAILED.value)
                    results[result_type].append(test_result)

                    # Show interactive output (like original improve.py)
                    if not self.args.verbose:
                        # Show status character
                        status_enum = TestResult(result_type)

                        # Check if this is a crash and show special character
                        is_crash = test_result.get("is_crash", False)
                        if is_crash:
                            print("💥", end="", flush=True)  # Show crash symbol
                        else:
                            print(status_enum.display_char(), end="", flush=True)

                        column += 1
                        if column >= LINE_WRAP:
                            print(f"\n{indent_prefix}", end="", flush=True)
                            column = len(indent_prefix)
                    else:
                        # Show verbose output
                        status_enum = TestResult(result_type)

                        # Check if this is a crash and display prominently
                        is_crash = test_result.get("is_crash", False)
                        if is_crash:
                            print(f"{indent_prefix}  🚨 {test_result['name']}: CRASH")
                            # Show crash details
                            exit_code = test_result.get("exit_code")
                            signal = test_result.get("signal")
                            if exit_code is not None:
                                if signal is not None:
                                    print(
                                        f"{indent_prefix}    Exit: {exit_code} (signal {signal})"
                                    )
                                else:
                                    print(f"{indent_prefix}    Exit: {exit_code}")
                        else:
                            detail_str = (
                                f" - {test_result.get('detail', '')}"
                                if test_result.get("detail")
                                else ""
                            )
                            print(
                                f"{indent_prefix}  {test_result['name']}: {status_enum.display_name()}{detail_str}"
                            )

                        # Show log tail for failed/unexpectedly passed tests with -vv
                        if (
                            self.args.verbose > 1
                            and status_enum in (TestResult.FAILED, TestResult.UXPASSED)
                            and test_result.get("log")
                        ):
                            log_lines = test_result["log"].splitlines()
                            log_to_show = (
                                ["..."] + log_lines[-15:]
                                if len(log_lines) > 15
                                else log_lines
                            )
                            indented_log = f"\n{indent_prefix}{INDENT_STR*2}".join(
                                log_to_show
                            )
                            print(f"{indent_prefix}{INDENT_STR*2}{indented_log}")

            # Add newline after test execution
            if not self.args.verbose:
                print()

        # Clean up the generated plan file using shared cleanup system
        # The shared cleanup_temp_files() will handle this automatically

        # Determine the overall status of this test suite (like original improve.py)
        # Only FAILED and UXPASSED count as failures
        # XFAILED and PASSED (including XFailTest that pass) are considered successes
        overall_suite_status = (
            "fail"
            if results.get(TestResult.FAILED.value)
            or results.get(TestResult.UXPASSED.value)
            else "pass"
        )

        return {
            "summary": results,
            "status": overall_suite_status,
            "abort_requested": self.abort_requested,
        }

    def _run_single_test(
        self, test_details: Dict[str, Any]
    ) -> Optional[Dict[str, Any]]:
        """
        Runs a single test defined in test_details within its test suite context.
        Returns test result with status, detail, and log.
        """
        test_name = test_details["name"]
        action_cmd = test_details["action"]
        expected_status_enum: TestResult = test_details["expect"]

        # Initialize result
        result = {
            "name": test_name,
            "testsuite_name": self.name,
            "dir": str(self.directory),
            "result": TestResult.FAILED.value,
            "detail": "",
            "log": "",
            "is_crash": False,  # New field to track if test crashed
            "exit_code": None,  # New field to track exit code
            "signal": None,  # New field to track signal if crashed
        }

        # Step 1: Prepare the command with appropriate flags
        action_cmd = CommandPreparation.prepare_command(
            action_cmd, self.args, test_details
        )

        # Step 2: Create log file path
        log_file_name, log_file_path = LogProcessor.create_log_file_path(
            test_name, self.directory, self.args
        )

        # Step 3: Debug logging
        path_prefix = (
            f"PATH={os.environ.get('PATH','(not set)')} " if self.path_for_suite else ""
        )
        if self.args.debug:
            logger.debug(f"Running test '{test_name}': {path_prefix}{action_cmd}")

        try:
            # Step 4: Execute the command
            execution_result = ProcessExecutor.execute_command(
                action_cmd, self.directory, log_file_name
            )

            # Step 5: Parse execution results
            parsed_result = ResultParser.parse_execution_result(
                execution_result["return_code"],
                execution_result["log_content"],
                action_cmd,
                test_name,
                self.args,
            )

            # Step 6: Update result with parsed data
            result.update(
                {
                    "exit_code": parsed_result["exit_code"],
                    "is_crash": parsed_result["is_crash"],
                    "signal": parsed_result["signal"],
                    "log": execution_result["log_content"],
                    "comparison_error": parsed_result.get("comparison_error", False),
                }
            )

            # Step 7: Process additional log details
            result["detail"] = LogProcessor.process_log_content(
                execution_result["log_content"],
                parsed_result["actual_run_status"],
                parsed_result["detail"],
                self.args,
            )

            actual_run_status = parsed_result["actual_run_status"]

        except Exception as e:
            result["detail"] = f"Failed to execute action '{action_cmd}': {e}"
            result["is_crash"] = True  # Execution failure is treated as a crash
            actual_run_status = TestResult.FAILED
        finally:
            # Step 8: Cleanup log file
            LogProcessor.cleanup_log_file(log_file_path, self.args)

        # run-sparql-tests passes a negative test when the query is refused
        if (
            "run-sparql-tests" in action_cmd
            and expected_status_enum == TestResult.FAILED
        ):
            expected_status_enum = TestResult.PASSED

        # Step 9: Determine final test result
        result = TestResultDeterminer.determine_final_result(
            result, expected_status_enum, actual_run_status, test_details
        )

        return result


class CommandPreparation:
    """Handles preparation of test commands with appropriate flags and options."""

    @staticmethod
    def prepare_command(
        action_cmd: str, args: argparse.Namespace, test_details: Dict[str, Any]
    ) -> str:
        """Prepare the test command with appropriate flags based on args and test type."""
        prepared_cmd = action_cmd

        # Add --use-rasqal-compare flag if enabled
        prepared_cmd = CommandPreparation._add_rasqal_compare_flag(prepared_cmd, args)

        # Add debug flags if enabled
        prepared_cmd = CommandPreparation._add_debug_flags(prepared_cmd, args)

        # Add syntax test flags if applicable
        prepared_cmd = CommandPreparation._add_syntax_test_flags(
            prepared_cmd, test_details
        )

        # Add --preserve-files flag if enabled
        prepared_cmd = CommandPreparation._add_preserve_flag(prepared_cmd, args)

        return prepared_cmd

    @staticmethod
    def _add_rasqal_compare_flag(action_cmd: str, args: argparse.Namespace) -> str:
        """Add --use-rasqal-compare flag if enabled and supported."""
        if not (hasattr(args, "use_rasqal_compare") and args.use_rasqal_compare):
            return action_cmd

        # Check if the command is a Python script that supports the flag
        if "python" in action_cmd and (
            "sparql.py" in action_cmd
            or "test_runner" in action_cmd
            or "run-sparql-tests" in action_cmd
        ):
            return action_cmd + " --use-rasqal-compare"

        return action_cmd

    @staticmethod
    def _add_debug_flags(action_cmd: str, args: argparse.Namespace) -> str:
        """Add debug flags if enabled and supported."""
        if not (hasattr(args, "debug") and args.debug > 0):
            return action_cmd

        # Check if the command is a Python script that supports debug flags
        if "python" in action_cmd and (
            "sparql.py" in action_cmd
            or "test_runner" in action_cmd
            or "run-sparql-tests" in action_cmd
        ):
            # Add -d flags based on debug level
            for _ in range(args.debug):
                action_cmd += " -d"

        return action_cmd

    @staticmethod
    def _add_syntax_test_flags(action_cmd: str, test_details: Dict[str, Any]) -> str:
        """Add syntax test flags if this is an actual syntax test."""
        test_type = test_details.get("test_type", "")
        if not test_type:
            return action_cmd

        # Check if this is actually a syntax test type from the manifest
        from ..test_types import SYNTAX_TEST_TYPES

        is_actual_syntax_test = test_type in SYNTAX_TEST_TYPES

        if is_actual_syntax_test and action_cmd.startswith("roqet"):
            # For actual syntax tests, add -n (dryrun) and -W 0 (no warnings) flags
            return action_cmd + " -n -W 0"

        return action_cmd

    @staticmethod
    def _add_preserve_flag(action_cmd: str, args: argparse.Namespace) -> str:
        """Add --preserve-files flag if enabled and supported."""
        if not (hasattr(args, "preserve") and args.preserve):
            return action_cmd

        # Check if the command is a Python script that supports the flag
        if "python" in action_cmd and (
            "sparql.py" in action_cmd
            or "test_runner" in action_cmd
            or "run-sparql-tests" in action_cmd
        ):
            return action_cmd + " --preserve"

        return action_cmd


class ProcessExecutor:
    """Handles subprocess execution for test commands."""

    @staticmethod
    def execute_command(
        action_cmd: str, directory: Path, log_file_name: str, path_prefix: str = ""
    ) -> Dict[str, Any]:
        """Execute the test command and return execution results."""
        import subprocess
        import os
        from pathlib import Path

        full_cmd_for_shell = f'{action_cmd} > "{log_file_name}" 2>&1'

        logger.debug(
            f"PATH before subprocess.run: {os.environ.get('PATH', '(not set)')}"
        )

        process = subprocess.run(
            full_cmd_for_shell,
            cwd=directory,
            shell=True,
            text=True,
            check=False,
            encoding="utf-8",
        )

        log_file_path = directory / log_file_name

        execution_result = {
            "return_code": process.returncode,
            "log_content": "",
            "log_exists": log_file_path.exists(),
        }

        if log_file_path.exists():
            execution_result["log_content"] = log_file_path.read_text(encoding="utf-8")

        return execution_result


class ResultParser:
    """Handles parsing of test execution results and crash detection."""

    @staticmethod
    def parse_execution_result(
        return_code: int,
        log_content: str,
        action_cmd: str,
        test_name: str,
        args: argparse.Namespace,
    ) -> Dict[str, Any]:
        """Parse execution results and determine test status."""

        result = {
            "exit_code": return_code,
            "is_crash": False,
            "signal": None,
            "detail": "",
            "actual_run_status": TestResult.FAILED,
        }

        # Detect crashes and abnormal exits
        sparql_runner = "run-sparql-tests" in action_cmd
        is_signal, signal_num = is_signal_termination(return_code)
        if is_signal:
            result.update(ResultParser._handle_signal_termination(signal_num))
        elif return_code == EXIT_SUCCESS or (
            not sparql_runner and return_code == ROQET_EXIT_WARNINGS
        ):
            result["actual_run_status"] = TestResult.PASSED
        else:
            result["detail"] = f"Action '{action_cmd}' exited with code {return_code}"

        # Parse special run-sparql-tests output if applicable
        if sparql_runner and return_code == EXIT_COMPARISON_ERROR:
            result["comparison_error"] = True
            # The log is for display only. Even an empty log must fail the test.
            if log_content.strip():
                result["detail"] = "\n".join(log_content.strip().splitlines()[-5:])
        elif sparql_runner and return_code == EXIT_SUCCESS:
            parsed_result = ResultParser._parse_run_sparql_tests_output(
                log_content, test_name
            )
            if parsed_result:
                result.update(parsed_result)

        # Add crash details if crash occurred
        if result["is_crash"]:
            result["detail"] = ResultParser._add_crash_details(
                result["detail"], log_content, signal_num, args
            )

        return result

    @staticmethod
    def _handle_signal_termination(signal_num: int) -> Dict[str, Any]:
        """Handle signal termination and format crash details."""

        result = {
            "is_crash": True,
            "signal": signal_num,
            "actual_run_status": TestResult.FAILED,
        }

        signal_desc = get_signal_description(signal_num)
        if signal_num == 11:  # SIGSEGV
            result["detail"] = f"CRASH: Segmentation fault ({signal_desc})"
        elif signal_num == 6:  # SIGABRT
            result["detail"] = f"CRASH: Aborted ({signal_desc})"
        elif signal_num == 9:  # SIGKILL
            result["detail"] = f"CRASH: Killed ({signal_desc})"
        elif signal_num == 15:  # SIGTERM
            result["detail"] = f"CRASH: Terminated ({signal_desc})"
        else:
            result["detail"] = f"CRASH: Terminated by {signal_desc}"

        return result

    @staticmethod
    def _parse_run_sparql_tests_output(
        log_content: str, test_name: str
    ) -> Optional[Dict[str, Any]]:
        """Parse run-sparql-tests output to determine actual test result."""

        logger.debug(f"Parsing run-sparql-tests output for test {test_name}")

        if "INFO: ✓ XFAILED:" in log_content:
            return {
                "actual_run_status": TestResult.XFAILED,
                "detail": "Test failed as expected (XFail test)",
            }
        elif "INFO: ⚠ UXPASSED:" in log_content:
            return {
                "actual_run_status": TestResult.UXPASSED,
                "detail": "Test passed unexpectedly (XFail test)",
            }
        elif "INFO: - SKIPPED:" in log_content:
            return {"actual_run_status": TestResult.SKIPPED, "detail": ""}
        elif "INFO: ✓ PASSED:" in log_content:
            return {
                "actual_run_status": TestResult.PASSED,
                "detail": "Test passed as expected",
            }
        elif "INFO: ✗ FAILED:" in log_content:
            return {"actual_run_status": TestResult.FAILED, "detail": "Test failed"}
        else:
            logger.debug(f"No pattern found for test {test_name}, using fallback")
            return None

    @staticmethod
    def _add_crash_details(
        detail: str, log_content: str, signal_num: int, args: argparse.Namespace
    ) -> str:
        """Add detailed crash information to the result detail."""
        log_lines = log_content.splitlines()
        if not log_lines:
            return detail

        # Show more log context for crashes when --crash-details is enabled
        if hasattr(args, "crash_details") and args.crash_details:
            # Show last 20 lines for detailed crash reporting
            last_lines = log_lines[-20:] if len(log_lines) > 20 else log_lines
            detail += (
                f"\nDetailed crash output (last {len(last_lines)} lines):\n"
                + "\n".join(last_lines)
            )

            # Try to identify potential crash patterns
            crash_patterns = []
            for line in last_lines:
                if any(
                    pattern in line.lower()
                    for pattern in [
                        "segfault",
                        "segmentation fault",
                        "bus error",
                        "abort",
                        "core dumped",
                        "stack trace",
                    ]
                ):
                    crash_patterns.append(line.strip())

            if crash_patterns:
                detail += f"\nCrash indicators found:\n" + "\n".join(crash_patterns)
        else:
            # Show last 10 lines for normal crash reporting
            last_lines = log_lines[-10:] if len(log_lines) > 10 else log_lines
            detail += f"\nLast output before crash:\n" + "\n".join(last_lines)

        return detail


class LogProcessor:
    """Handles log file processing and cleanup for test execution."""

    @staticmethod
    def create_log_file_path(
        test_name: str, directory: Path, args: argparse.Namespace
    ) -> Tuple[str, Path]:
        """Create a log file path for the test."""
        import re
        import tempfile
        import os
        from pathlib import Path

        name_slug = re.sub(r"[^\w.-]", "-", test_name) if test_name else "unnamed-test"

        if hasattr(args, "preserve") and args.preserve:
            log_file_name = f"{name_slug}.log"
            log_file_path = directory / log_file_name
            return log_file_name, log_file_path
        else:
            # Create a temporary file in /tmp
            fd, path_str = tempfile.mkstemp(
                prefix=f"{name_slug}-", suffix=".log", dir="/tmp"
            )
            os.close(fd)
            log_file_path = Path(path_str)
            # log_file_name should be the full path for redirection
            return str(log_file_path), log_file_path

    @staticmethod
    def cleanup_log_file(log_file_path: Path, args: argparse.Namespace) -> None:
        """Clean up the log file after test execution."""
        if hasattr(args, "preserve") and args.preserve:
            return

        try:
            if log_file_path.exists():
                log_file_path.unlink()
        except OSError as e_unlink:
            logger.warning(
                f"Could not remove test log file {log_file_path}: {e_unlink}"
            )

    @staticmethod
    def process_log_content(
        log_content: str,
        actual_run_status: TestResult,
        detail: str,
        args: argparse.Namespace,
    ) -> str:
        """Process log content and add additional details if needed."""
        if actual_run_status == TestResult.FAILED and args.verbose and not detail:
            log_lines = log_content.splitlines()
            if log_lines:
                return detail + "\nLog tail:\n" + "\n".join(log_lines[-5:])
        return detail


class TestResultDeterminer:
    """Handles determination of final test results based on expected vs actual outcomes."""

    @staticmethod
    def determine_final_result(
        result: Dict[str, Any],
        expected_status_enum: TestResult,
        actual_run_status: TestResult,
        test_details: Dict[str, Any],
    ) -> Dict[str, Any]:
        """Determine the final test result and update the result dictionary."""
        from ..test_types import TestTypeResolver

        # A broken comparison cannot satisfy an expected failure in the plan.
        if result.get("comparison_error"):
            result["result"] = TestResult.FAILED.value
            return result

        # Use centralized test result determination logic
        final_result, detail = TestTypeResolver.determine_test_result(
            expected_status_enum, actual_run_status
        )

        result["result"] = final_result.value
        if detail:
            result["detail"] = result.get("detail", "") + " (" + detail + ")"

        return result


class TestOrchestrator:
    """Main test orchestrator for coordinating multiple test suites."""

    def __init__(self):
        self.args = None
        self.script_globals = {}

    def setup_argument_parser(self) -> argparse.ArgumentParser:
        """Setup argument parser for the orchestrator."""
        parser = argparse.ArgumentParser(
            description="Run Rasqal test suites",
            formatter_class=argparse.RawDescriptionHelpFormatter,
            epilog="""
Examples:
  %(prog)s /path/to/test/directory
  %(prog)s /path/to/test/directory sparql11
  %(prog)s --prepared /path/to/test/directory
            """,
        )

        parser.add_argument(
            "directory",
            type=Path,
            help="Directory containing test suites",
        )
        parser.add_argument(
            "testsuites",
            nargs="*",
            help="Optional list of specific test suites to run within the specified DIR. "
            "If not provided, all known test suites in DIR will be run.",
        )
        parser.add_argument(
            "--prepared",
            action="store_true",
            help="Assume test suite plan files are already prepared",
        )
        parser.add_argument(
            "-v",
            "--verbose",
            action="count",
            default=0,
            help="Enable extra verbosity when running tests (use multiple -v for more detail).\n"
            "  -v: Show each test name and its status on a new line.\n"
            "  -vv: In addition to -v, show tail of test logs for failed/unexpectedly passed tests.",
        )
        parser.add_argument(
            "-d",
            "--debug",
            action="count",
            default=0,
            help="Enable extra debugging output (use multiple -d for more detail).\n"
            "  -d: DEBUG level for logger.\n"
            "  -dd: More internal debugging for parsing and execution details.",
        )
        parser.add_argument(
            "-n",
            "--dryrun",
            action="store_true",
            help="Do not run tests, just simulate the process and show what would be done.",
        )
        parser.add_argument(
            "-r",
            "--recursive",
            action="store_true",
            help="Run all testsuites found below the given DIR (requires Makefiles in subdirectories).",
        )
        parser.add_argument(
            "--use-rasqal-compare",
            action="store_true",
            help="Check for rasqal-compare (experimental). Graph results use the internal RDF comparison.",
        )
        parser.add_argument(
            "--crash-details",
            action="store_true",
            help="Show enhanced crash details including stack traces and memory information when available",
        )
        parser.add_argument(
            "--preserve",
            action="store_true",
            help="Preserve temporary files in the current working directory.",
        )

        return parser

    def process_arguments(self, args: argparse.Namespace) -> None:
        """Process arguments and setup orchestrator state."""
        self.args = args

        # Setup logging (like original improve.py)
        if args.debug > 0:
            logging.getLogger().setLevel(logging.DEBUG)
        elif args.verbose > 0:
            logging.getLogger().setLevel(logging.INFO)
        else:
            logging.getLogger().setLevel(logging.WARNING)

        # Set global preserve files flag for shared temp file system
        set_preserve_files(getattr(args, "preserve", False))

        # Check for RASQAL_COMPARE_ENABLE environment variable
        if os.environ.get("RASQAL_COMPARE_ENABLE", "").lower() == "yes":
            if not args.use_rasqal_compare:
                args.use_rasqal_compare = True
                logger.warning(
                    "RASQAL_COMPARE_ENABLE=yes: automatically enabling --use-rasqal-compare"
                )

        # Log when --use-rasqal-compare is enabled (either explicitly or via environment variable)
        if args.use_rasqal_compare:
            logger.warning(
                "--use-rasqal-compare enabled. Graph results use the internal RDF comparison."
            )

    def get_testsuites_from_dir(self, directory: Path) -> List[str]:
        """Get list of available test suites from directory."""
        suites = []

        # First check if make is available
        try:
            subprocess.run([MAKE_CMD, "--version"], capture_output=True, check=True)
        except (subprocess.CalledProcessError, FileNotFoundError):
            logger.error(
                f"'{MAKE_CMD}' not found. Please ensure 'make' is in your PATH."
            )
            return []

        # Try to get initial make working
        try:
            subprocess.run([MAKE_CMD], cwd=directory, capture_output=True, check=False)
        except Exception as e_init:
            logger.error(f"Error running initial '{MAKE_CMD}' in {directory}: {e_init}")
            return []

        # Use make get-testsuites-list to discover test suites
        make_cmd_list = [MAKE_CMD, "get-testsuites-list"]
        logger.debug(
            f"Running command to get testsuites list in {directory}: {' '.join(make_cmd_list)}"
        )

        try:
            process = subprocess.run(
                make_cmd_list,
                cwd=directory,
                capture_output=True,
                text=True,
                encoding="utf-8",
                check=False,
            )

            if process.returncode != EXIT_SUCCESS:
                logger.warning(
                    f"'{' '.join(make_cmd_list)}' target failed in {directory} "
                    f"(exit code {process.returncode}). Stderr: {process.stderr.strip()}"
                )
                return []

            lines = process.stdout.splitlines()
            for line in reversed(lines):
                line_strip = line.strip()
                if line_strip and "ing directory" not in line_strip:
                    return line_strip.split()
            return []

        except Exception as e:
            logger.error(
                f"An unexpected error occurred running get-testsuites-list in {directory}: {e}"
            )
            return []

    def process_directory(
        self,
        directory_path: Path,
        specified_testsuites: Optional[List[str]],
    ) -> Tuple[Dict[str, List[Dict[str, Any]]], int, bool]:
        """
        Process a directory containing test suites.
        """
        if not directory_path.exists():
            logger.error(f"Directory {directory_path} does not exist")
            return {}, 1, False

        if not directory_path.is_dir():
            logger.error(f"{directory_path} is not a directory")
            return {}, 1, False

        # Get available test suites
        available_suites = self.get_testsuites_from_dir(directory_path)
        if not available_suites:
            logger.info(f"No test suites found in {directory_path}")
            return (
                {
                    TestResult.PASSED.value: [],
                    TestResult.FAILED.value: [],
                    TestResult.SKIPPED.value: [],
                    TestResult.XFAILED.value: [],
                    TestResult.UXPASSED.value: [],
                },
                0,
                False,
            )

        # Determine which suites to run
        suites_to_run = (
            specified_testsuites if specified_testsuites else available_suites
        )

        # Validate specified suites
        invalid_suites = [s for s in suites_to_run if s not in available_suites]
        if invalid_suites:
            logger.error(f"Invalid test suites: {invalid_suites}")
            logger.error(f"Available suites: {available_suites}")
            return {}, 1, False

        # Run test suites
        all_results = {
            TestResult.PASSED.value: [],
            TestResult.FAILED.value: [],
            TestResult.SKIPPED.value: [],
            TestResult.XFAILED.value: [],
            TestResult.UXPASSED.value: [],
        }

        total_failures = 0
        abort_requested = False

        for suite_name in suites_to_run:
            if abort_requested:
                break

            logger.info(f"Running test suite: {suite_name}")

            suite = Testsuite(directory_path, suite_name, self.args)

            # Prepare the suite
            prep_result = suite.prepare()
            if prep_result["status"] != "success":
                logger.error(
                    f"Failed to prepare suite {suite_name}: {prep_result['details']}"
                )
                total_failures += 1
                continue

            # Run the suite
            suite_results = suite.run("  ", self.script_globals)

            # Show per-suite summary by default (like original improve.py)
            print(f"  Summary for suite {suite_name}:")
            format_testsuite_result(
                sys.stdout, suite_results["summary"], "    ", self.args.verbose
            )
            if not self.args.verbose:
                print()

            # Aggregate results
            for result_type in all_results:
                all_results[result_type].extend(suite_results["summary"][result_type])

            # Check for failures (only count actual FAILED tests)
            failed_count = len(suite_results["summary"][TestResult.FAILED.value])
            if failed_count > 0:
                total_failures += failed_count

            # Check for abort
            if suite_results["abort_requested"]:
                abort_requested = True

        return all_results, total_failures, abort_requested

    def main(self) -> int:
        """Main entry point for test orchestration."""
        parser = self.setup_argument_parser()
        args = parser.parse_args()
        self.process_arguments(args)

        # Determine test suites to run (like original improve.py)
        specified_suites = args.testsuites if args.testsuites else None

        # Process the directory
        results, failures, aborted = self.process_directory(
            args.directory, specified_suites
        )

        # Directory summary (like original improve.py)
        if results:
            print(f"\n  Testsuites summary for directory {args.directory}:")
            format_testsuite_result(sys.stdout, results, "    ", self.args.verbose)
            print()

        # Total summary (like original improve.py)
        print("---")
        print("Total of all Testsuites (completed):")
        format_testsuite_result(sys.stdout, results, "  ", self.args.verbose)

        # Add crash summary if there were any crashes
        if results:
            failed_tests = results.get(TestResult.FAILED.value, [])
            crash_count = sum(1 for test in failed_tests if test.get("is_crash", False))
            if crash_count > 0:
                print("\n🚨 CRASH SUMMARY 🚨")
                print(f"  Total crashes: {crash_count}")

                # Group crashes by signal type
                signal_counts = {}
                for test in failed_tests:
                    if test.get("is_crash", False):
                        signal = test.get("signal")
                        if signal:
                            signal_desc = get_signal_description(signal)
                            signal_counts[signal_desc] = (
                                signal_counts.get(signal_desc, 0) + 1
                            )

                if signal_counts:
                    print("  Crashes by signal type:")
                    for signal_desc, count in sorted(signal_counts.items()):
                        print(f"    {signal_desc}: {count}")

                print(
                    "  Note: Crashes indicate serious issues that need immediate attention!"
                )
                print(
                    "  Consider running with --debug flags for more detailed crash information."
                )
                print(
                    "  Use --crash-details for enhanced crash reporting with more context."
                )

        # Clean up temporary files
        cleanup_temp_files()

        return EXIT_FAILURE if failures else EXIT_SUCCESS


def main():
    """Main entry point for test orchestration."""
    orchestrator = TestOrchestrator()
    return orchestrator.main()


if __name__ == "__main__":
    sys.exit(main())
