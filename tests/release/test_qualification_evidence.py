"""Verify that the release gate rejects incomplete or ambiguous Meson evidence."""

import json
import tempfile
import unittest
from pathlib import Path

from qualify import CORE_TESTS, GTK_TESTS, qualification_logs, read_test_results


class QualificationEvidenceTests(unittest.TestCase):
    """Exercise the actual qualification log reader without a native build."""

    def setUp(self) -> None:
        """Create an isolated evidence directory for each test."""
        self.directory = tempfile.TemporaryDirectory()
        self.addCleanup(self.directory.cleanup)
        self.path = Path(self.directory.name) / "testlog-qualification.json"

    def write(self, *records: dict) -> None:
        """Write the given records using Meson's newline-delimited JSON format."""
        self.path.write_text("\n".join(json.dumps(record) for record in records))

    def test_valid_result(self) -> None:
        """Retain the actual pass, failure, and skip results without promoting skips."""
        self.write(
            {"name": "majoris-image:unit / pass", "result": "OK", "returncode": 0},
            {"name": "majoris-image:unit / skip", "result": "SKIP", "returncode": 77},
            {"name": "majoris-image:integration / fail", "result": "FAIL", "returncode": 1},
        )
        self.assertEqual(read_test_results(self.path), {"pass": "OK", "skip": "SKIP", "fail": "FAIL"})

    def test_duplicate_result(self) -> None:
        """Reject a later pass that would mask an earlier failure of the same test."""
        self.write(
            {"name": "project:unit / example", "result": "FAIL", "returncode": 1},
            {"name": "project:integration / example", "result": "OK", "returncode": 0},
        )
        with self.assertRaises(ValueError):
            read_test_results(self.path)

    def test_missing_or_invalid_fields(self) -> None:
        """Do not accept malformed, incomplete or contradictory result records."""
        for record in ({}, {"name": "test", "result": "OK"},
                       {"name": "test", "result": "OK", "returncode": 1},
                       {"name": "test", "result": "OK", "returncode": False},
                       {"name": "test", "result": None}):
            with self.subTest(record=record):
                self.write(record)
                with self.assertRaises(ValueError):
                    read_test_results(self.path)

    def test_truncated_or_empty_log(self) -> None:
        """Reject both a partial JSON record and an empty log."""
        for contents in ("", '{"name": "test"'):
            self.path.write_text(contents)
            with self.assertRaises(ValueError):
                read_test_results(self.path)

    def test_fresh_log_paths(self) -> None:
        """Only accept the two supported current-build Meson log paths."""
        root = Path(self.directory.name)
        self.assertEqual(qualification_logs(root), (
            root / "meson-logs/qualification.json", root / "meson-logs/testlog-qualification.json"))

    def test_recent_regressions_are_mandatory(self) -> None:
        """Prevent omission of the recent product-scope correctness regressions."""
        self.assertTrue({
            "HDR and wide-gamut presentation references", "Descriptive metadata carrier integrity",
            "Original-resolution crop and geometry fidelity", "Bounded APNG container timing",
            "Release qualification evidence policy",
            "Actual application and physical display evidence policy",
        } <= CORE_TESTS)
        self.assertIn("Consumer HDR crop and selected-frame export", GTK_TESTS)


if __name__ == "__main__":
    unittest.main()
