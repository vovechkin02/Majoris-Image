"""Exercise clean source packaging and Debian release evidence without native codecs."""

import copy
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch
import tarfile
import zipfile

from package_evidence import PACKAGES, combine_cycles, cycle_log_hash, verify, verify_cycle_logs
from source_release import (
    EXECUTABLES,
    ROOT_DIRECTORIES,
    ROOT_FILES,
    create_archive,
    create_zip,
    source_digest,
    source_files,
    verify_zip,
)


class SourceReleaseTests(unittest.TestCase):
    """Protect release input identity and clean source archive creation."""

    def setUp(self) -> None:
        """Create a minimal source tree with the required packaging scripts."""
        work = tempfile.TemporaryDirectory()
        self.addCleanup(work.cleanup)
        self.work = Path(work.name)
        self.root = self.work / "source"
        self.root.mkdir()
        for name in ROOT_DIRECTORIES:
            (self.root / name).mkdir()
        for name in (*ROOT_FILES, *EXECUTABLES):
            path = self.root / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text("source\n", encoding="utf-8")
            path.chmod(0o755 if name in EXECUTABLES else 0o644)
        self.input = self.root / "src/codec.c"
        self.input.write_text("codec\n", encoding="utf-8")

    def test_clean_reproducible_archive(self) -> None:
        """Exclude historical builds and caches, preserving source bytes and modes."""
        baseline = source_digest(self.root)
        for name in ("build-old/test.log", "tests/__pycache__/test.pyc", "debian/tmp/output", "debian/libmajoris-image3/usr/lib/output"):
            path = self.root / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text("generated", encoding="utf-8")
        self.assertEqual(baseline, source_digest(self.root))
        first = self.work / "first.tar.gz"
        second = self.work / "second.tar.gz"
        create_archive(self.root, first)
        create_archive(self.root, second)
        self.assertEqual(first.read_bytes(), second.read_bytes())
        destination = self.work / "extracted"
        destination.mkdir()
        with tarfile.open(first) as archive:
            archive.extractall(destination, filter="data")
        # Tar archives must also retain empty required source directories.
        self.assertEqual(baseline, source_digest(destination))

    def test_clean_reproducible_zip(self) -> None:
        """Retain Unix modes, normalized directory entries, and exact source bytes in ZIPs."""
        first = self.work / "first.zip"
        second = self.work / "second.zip"
        create_zip(self.root, first)
        create_zip(self.root, second)
        self.assertEqual(first.read_bytes(), second.read_bytes())
        verify_zip(self.root, first)
        with zipfile.ZipFile(first) as archive:
            self.assertIsNone(archive.testzip())
            self.assertEqual(archive.read("src/codec.c"), self.input.read_bytes())
            self.assertEqual(archive.getinfo("debian/rules").external_attr >> 16 & 0o777, 0o755)
            self.assertEqual(archive.getinfo("src/codec.c").external_attr >> 16 & 0o777, 0o644)
            self.assertEqual(archive.getinfo("src/").external_attr >> 16 & 0o777, 0o755)

    def test_zip_verification_rejects_changed_source(self) -> None:
        """Reject source changes and source modes that differ from the archive."""
        path = self.work / "source.zip"
        create_zip(self.root, path)
        verify_zip(self.root, path)
        self.input.chmod(0o755)
        with self.assertRaisesRegex(ValueError, "mode"):
            verify_zip(self.root, path)
        self.input.chmod(0o644)
        self.input.write_text("changed\n")
        with self.assertRaisesRegex(ValueError, "content"):
            verify_zip(self.root, path)

    def test_source_and_mode_changes(self) -> None:
        """Bind the source identity to runtime source, test inputs and executable modes."""
        baseline = source_digest(self.root)
        self.input.write_text("changed\n", encoding="utf-8")
        self.assertNotEqual(baseline, source_digest(self.root))
        (self.root / "debian/rules").chmod(0o644)
        with self.assertRaises(ValueError):
            source_digest(self.root)

    def test_unsafe_source(self) -> None:
        """Reject substituted symlinks and archives written into selected source inputs."""
        with self.assertRaises(ValueError):
            create_archive(self.root, self.root / "src/source.tar.gz")
        (self.root / "src/link").symlink_to(self.input)
        with self.assertRaises(ValueError):
            source_files(self.root)

    def test_two_cycle_identity_and_logs(self) -> None:
        """Bind both successful installation records to identical inputs and logs."""
        first_log = self.work / "installed-cycle-1.log"
        second_log = self.work / "installed-cycle-2.log"
        first_log.write_text("Synthetic first cycle\n")
        second_log.write_text("Synthetic second cycle\n")
        packages = {name: {"archive_sha256": "a" * 64} for name in PACKAGES}
        first = {"source_sha256": source_digest(self.root), "packages": packages,
                 "cycle": 1, "log_sha256": cycle_log_hash(first_log)}
        second = dict(first, cycle=2, log_sha256=cycle_log_hash(second_log))
        evidence = combine_cycles(first, second)
        self.assertEqual(evidence["installation_cycles"], 2)
        verify_cycle_logs(self.work, evidence)
        with self.assertRaisesRegex(ValueError, "ordered"):
            combine_cycles(second, first)
        with self.assertRaisesRegex(ValueError, "packages"):
            combine_cycles(first, dict(second, packages={}))
        with self.assertRaisesRegex(ValueError, "source_sha256"):
            combine_cycles(first, dict(second, source_sha256="b" * 64))
        second_log.write_text("changed\n")
        with self.assertRaisesRegex(ValueError, "changed"):
            verify_cycle_logs(self.work, evidence)
        second_log.unlink()
        with self.assertRaisesRegex(ValueError, "Missing"):
            verify_cycle_logs(self.work, evidence)

    def test_package_evidence(self) -> None:
        """Require both installation cycles and all exact installed package identities."""
        identity = {"version": "2.0.1", "architecture": "amd64", "payload_inventory_sha256": "b" * 64}
        evidence = {
            "source_sha256": source_digest(self.root),
            "status": "installed_consumers_passed", "installation_cycles": 2,
            "cycle_log_sha256": {"1": "c" * 64, "2": "d" * 64},
            "packages": {name: dict(identity, archive_sha256="a" * 64) for name in PACKAGES},
        }
        with patch("package_evidence.installed_identity", return_value=identity):
            verify(self.root, evidence)
            incomplete = copy.deepcopy(evidence)
            incomplete["installation_cycles"] = 1
            with self.assertRaises(ValueError):
                verify(self.root, incomplete)
            incomplete = copy.deepcopy(evidence)
            incomplete["packages"].pop(next(iter(PACKAGES)))
            with self.assertRaises(ValueError):
                verify(self.root, incomplete)
        with patch("package_evidence.installed_identity", return_value=dict(identity, version="2.0.0")):
            with self.assertRaises(ValueError):
                verify(self.root, evidence)
        self.input.write_text("changed\n", encoding="utf-8")
        with self.assertRaises(ValueError):
            verify(self.root, evidence)


if __name__ == "__main__":
    unittest.main()
