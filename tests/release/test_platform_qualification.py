"""Verify external RAW fixture identities without native dependencies."""

import hashlib
import tempfile
import unittest
from pathlib import Path

from verify_raw_fixtures import verify


class RawPreflightTests(unittest.TestCase):
    """Verify external fixtures cannot be silently omitted or substituted."""

    def test_matching_fixture_passes(self) -> None:
        """A licensed, checksummed local fixture is a valid preflight sample."""
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            sample = root / "sample.DNG"
            sample.write_bytes(b"synthetic-raw-test")
            fields = ["sample.DNG", "Synthetic", "DNG", "100", "50", "top, left",
                      "true", "12", hashlib.sha256(sample.read_bytes()).hexdigest(),
                      "CC0-1.0", "https://example.invalid/source"]
            manifest = root / "manifest.tsv"
            manifest.write_text("\t".join(fields) + "\n", encoding="utf-8")
            report = verify(root, manifest, expected_count=1)
            self.assertEqual(report["status"], "verified")
            self.assertEqual(report["verified"], 1)
            sample.write_bytes(b"tampered")
            self.assertEqual(verify(root, manifest, expected_count=1)["status"],
                             "blocked")

    def test_missing_fixture_is_blocked(self) -> None:
        """A missing RAW archive may not count as successful interoperability."""
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            manifest = root / "manifest.tsv"
            manifest.write_text("", encoding="utf-8")
            self.assertEqual(verify(root, manifest, expected_count=9)["status"],
                             "blocked")

    def test_symlink_is_rejected(self) -> None:
        """The qualification must not follow substituted or out-of-tree inputs."""
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            backing = root / "backing.bin"
            backing.write_bytes(b"real")
            (root / "sample.DNG").symlink_to(backing)
            fields = ["sample.DNG", "Synthetic", "DNG", "100", "50", "top, left",
                      "true", "12", hashlib.sha256(backing.read_bytes()).hexdigest(),
                      "CC0-1.0", "https://example.invalid/source"]
            manifest = root / "manifest.tsv"
            manifest.write_text("\t".join(fields) + "\n", encoding="utf-8")
            self.assertEqual(verify(root, manifest, expected_count=1)["status"],
                             "blocked")


if __name__ == "__main__":
    unittest.main()
