"""Verify that the release gate rejects incomplete or ambiguous Meson evidence."""

import argparse
import json
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

from qualify import (CORE_TESTS, GTK_TESTS, qualification_logs, read_test_results,
                     verify_release_inputs)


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

    def test_release_preflight(self) -> None:
        """Validate fixtures before package mutation without recording successful tests."""
        root = Path(self.directory.name)
        build = root / "build"
        info = build / "meson-info"
        info.mkdir(parents=True)
        (info / "meson-info.json").write_text(json.dumps({"directories": {"source": str(root)}}))
        options = {"raw_fixtures": str(root / "raw"), "image_corpus": str(root / "images.tsv")}
        parser = argparse.ArgumentParser()
        with patch("qualify.verify_profile", return_value=options), patch(
            "qualify.verify_raw", return_value={"status": "verified", "verified": 9}
        ), patch("qualify.verify_manifest", return_value=[object()] * 5) as corpus, patch(
            "qualify.source_digest", return_value="a" * 64
        ):
            verify_release_inputs(root, build, parser)
            corpus.assert_called_once_with(root / "images.tsv")
            self.assertFalse((build / "meson-logs/release-evidence.json").exists())
            corpus.side_effect = ValueError("missing corpus category")
            with self.assertRaises(SystemExit):
                verify_release_inputs(root, build, parser)
            options["image_corpus"] = "relative.tsv"
            with self.assertRaises(SystemExit):
                verify_release_inputs(root, build, parser)

    def test_release_preflight_raw_and_source(self) -> None:
        """Reject missing RAW fixtures and builds configured against a different tree."""
        root = Path(self.directory.name)
        build = root / "build"
        info = build / "meson-info"
        info.mkdir(parents=True)
        config = info / "meson-info.json"
        config.write_text(json.dumps({"directories": {"source": str(root)}}))
        options = {"raw_fixtures": str(root / "raw"), "image_corpus": str(root / "images.tsv")}
        parser = argparse.ArgumentParser()
        with patch("qualify.verify_profile", return_value=options), patch(
            "qualify.verify_raw", return_value={"status": "blocked", "reason": "missing"}
        ), patch("qualify.verify_manifest") as corpus:
            with self.assertRaises(SystemExit):
                verify_release_inputs(root, build, parser)
            corpus.assert_not_called()
            config.write_text(json.dumps({"directories": {"source": str(root / "other")}}))
            with self.assertRaises(SystemExit):
                verify_release_inputs(root, build, parser)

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
