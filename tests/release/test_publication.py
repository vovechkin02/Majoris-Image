"""Exercise publication gates with synthetic evidence, not real qualification results."""

import json
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

from package_evidence import PACKAGES
from publication import (
    maintainer,
    review,
    verify_log,
    verify_packages,
    verify_performance_log,
    verify_source_archive,
)
from qualify import (CORE_TESTS, GTK_TESTS, RASTER_BENCHMARKS, RASTER_SAMPLES, RELEASE_TESTS,
                     THUMBNAIL_BENCHMARK, THUMBNAIL_PHASES, THUMBNAIL_SAMPLES,
                     read_raster_measurements, read_thumbnail_measurements)
from source_release import (
    EXECUTABLES,
    ROOT_DIRECTORIES,
    ROOT_FILES,
    create_archive,
    create_zip,
    source_digest,
)
from target_qualification import sha256


class PublicationTests(unittest.TestCase):
    """Protect the final source, software, target and artifact identity checks."""

    def setUp(self) -> None:
        """Create an isolated source and synthetic release artifacts."""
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
            path.write_text("synthetic source\n", encoding="utf-8")
            path.chmod(0o755 if name in EXECUTABLES else 0o644)
        self.contact = "Synthetic reviewer <release@qualification.localdomain>"
        self.control = self.root / "debian/control"
        self.control.write_text(f"Maintainer: {self.contact}\n")
        self.changelog = self.root / "debian/changelog"
        self.changelog.write_text(f" -- {self.contact}  Wed, 09 Dec 2026 12:00:00 +0000\n")
        self.artifacts = self.work / "release-artifacts"
        self.logs = self.work / "meson-logs"
        self.target = self.work / "target"
        for directory in (self.artifacts, self.logs, self.target):
            directory.mkdir()
        self.archive = self.artifacts / "source.tar.gz"
        create_archive(self.root, self.archive)
        create_zip(self.root, self.artifacts / "source.zip")
        self.log = self.logs / "testlog-qualification.json"
        mandatory = CORE_TESTS | GTK_TESTS | RELEASE_TESTS
        self.rows = [{"name": name, "result": "OK", "returncode": 0} for name in sorted(mandatory)]
        self.write_log()
        packages = {}
        for name in sorted(PACKAGES):
            archive = self.artifacts / f"{name}.deb"
            archive.write_text(name)
            packages[name] = {"archive_sha256": sha256(archive)}
        self.software = {"status": "software_qualified", "source_sha256": source_digest(self.root),
                         "required_tests_passed": len(mandatory), "packages": packages,
                         "qualification_log_sha256": sha256(self.log)}
        self.software["cycle_log_sha256"] = {}
        for cycle in ("1", "2"):
            path = self.logs / f"installed-cycle-{cycle}.log"
            path.write_text(f"Synthetic cycle {cycle}\n")
            self.software["cycle_log_sha256"][cycle] = sha256(path)
        self.performance = self.logs / "performance-qualification.json"
        self.performance_rows = [
            {"name": name, "result": "OK", "returncode": 0,
             "stdout": "\n".join(f"Raster-phase {phase} elapsed_us=1000 peak_rss_kib=2000"
                                 for phase in phases * RASTER_SAMPLES)}
            for name, phases in sorted(RASTER_BENCHMARKS.items())
        ]
        self.performance_rows.append({
            "name": THUMBNAIL_BENCHMARK, "result": "OK", "returncode": 0,
            "stdout": "\n".join(
                f"Thumbnail-phase {phase} elapsed_us=1000 worker_starts={THUMBNAIL_PHASES[phase]}"
                for phase in tuple(THUMBNAIL_PHASES) * THUMBNAIL_SAMPLES
            ),
        })
        self.performance.write_text("\n".join(json.dumps(row) for row in self.performance_rows))
        self.software["performance_workloads"] = "executed_not_compared"
        self.software["performance_evidence"] = {
            "log": self.performance.name, "sha256": sha256(self.performance),
            "benchmarks": sorted(RASTER_BENCHMARKS.keys() | {THUMBNAIL_BENCHMARK}),
            "raster_measurements": read_raster_measurements(self.performance),
            "thumbnail_measurements": read_thumbnail_measurements(self.performance),
        }
        self.software_path = self.logs / "release-evidence.json"
        self.software_path.write_text(json.dumps(self.software))
        (self.target / "software-evidence.json").write_bytes(self.software_path.read_bytes())
        self.target_result = {"status": "recorded_target_checks_passed", "synthetic": True}
        (self.target / "target-evidence.json").write_text(json.dumps(self.target_result))

    def write_log(self) -> None:
        """Write the synthetic Meson records in their actual newline-delimited format."""
        self.log.write_text("\n".join(json.dumps(row) for row in self.rows))

    def test_maintainer(self) -> None:
        """Reject placeholder and inconsistent maintainer information."""
        self.assertEqual(maintainer(self.root), self.contact)
        self.control.write_text("Maintainer: Majoris contributors <packages@majoris.invalid>\n")
        with self.assertRaisesRegex(ValueError, "authorized"):
            maintainer(self.root)
        self.control.write_text(f"Maintainer: {self.contact}\n")
        self.changelog.write_text(" -- Other <other@qualification.localdomain>  date\n")
        with self.assertRaisesRegex(ValueError, "signer"):
            maintainer(self.root)

    def test_source_archive(self) -> None:
        """Check archived bytes and modes rather than accepting a filename or old digest."""
        verify_source_archive(self.root, self.archive)
        (self.root / "README.md").write_text("changed source\n")
        with self.assertRaisesRegex(ValueError, "differs"):
            verify_source_archive(self.root, self.archive)
        (self.root / "README.md").write_text("synthetic source\n")
        (self.root / "README.md").chmod(0o755)
        with self.assertRaisesRegex(ValueError, "mode"):
            verify_source_archive(self.root, self.archive)

    def test_log(self) -> None:
        """Reject replaced logs and skipped required corpus or other mandatory tests."""
        verify_log(self.log, self.software)
        missing = self.rows.pop()
        self.write_log()
        with self.assertRaisesRegex(ValueError, "log changed"):
            verify_log(self.log, self.software)
        self.software["qualification_log_sha256"] = sha256(self.log)
        with self.assertRaisesRegex(ValueError, "incomplete"):
            verify_log(self.log, self.software)
        missing.update(result="SKIP", returncode=77)
        self.rows.append(missing)
        self.write_log()
        self.software["qualification_log_sha256"] = sha256(self.log)
        with self.assertRaisesRegex(ValueError, "incomplete"):
            verify_log(self.log, self.software)

    def test_performance_log(self) -> None:
        """Reject substituted or incomplete benchmark evidence and changed timings."""
        self.assertEqual(verify_performance_log(self.logs, self.software), sha256(self.performance))
        self.performance_rows[0]["stdout"] = ""
        self.performance.write_text("\n".join(json.dumps(row) for row in self.performance_rows))
        with self.assertRaisesRegex(ValueError, "Performance log changed"):
            verify_performance_log(self.logs, self.software)
        self.software["performance_evidence"]["sha256"] = sha256(self.performance)
        with self.assertRaisesRegex(ValueError, "raster phases"):
            verify_performance_log(self.logs, self.software)

    def test_thumbnail_performance_log(self) -> None:
        """Reject changed thumbnail evidence even when the new log digest is supplied."""
        thumbnail = self.performance_rows[-1]
        thumbnail["stdout"] = thumbnail["stdout"].replace("elapsed_us=1000", "elapsed_us=2000")
        self.performance.write_text("\n".join(json.dumps(row) for row in self.performance_rows))
        self.software["performance_evidence"]["sha256"] = sha256(self.performance)
        with self.assertRaisesRegex(ValueError, "Thumbnail measurements changed"):
            verify_performance_log(self.logs, self.software)
        thumbnail["stdout"] = thumbnail["stdout"].replace("worker_starts=0", "worker_starts=1")
        self.performance.write_text("\n".join(json.dumps(row) for row in self.performance_rows))
        self.software["performance_evidence"]["sha256"] = sha256(self.performance)
        with self.assertRaisesRegex(ValueError, "Invalid thumbnail measurement"):
            verify_performance_log(self.logs, self.software)

    def test_packages(self) -> None:
        """Detect substituted and missing production packages by exact archive hash."""
        with patch("publication.command", side_effect=lambda *args: Path(args[2]).stem):
            self.assertEqual(len(verify_packages(self.artifacts, self.software)), 5)
            archive = self.artifacts / "libmajoris-image4.deb"
            archive.write_text("substituted")
            with self.assertRaisesRegex(ValueError, "changed"):
                verify_packages(self.artifacts, self.software)
            archive.unlink()
            with self.assertRaisesRegex(ValueError, "Missing"):
                verify_packages(self.artifacts, self.software)

    def test_candidate_is_not_publishable(self) -> None:
        """Reject candidate evidence even when it is renamed to the release report path."""
        candidate = dict(self.software, status="candidate_software_checked")
        (self.logs / "release-evidence.json").write_text(json.dumps(candidate))
        with self.assertRaisesRegex(ValueError, "Missing or stale software qualification"):
            review(self.root, self.artifacts, self.logs, self.target, "Synthetic reviewer")

    def test_final_review(self) -> None:
        """Require target revalidation and bind the approved artifacts without publishing."""
        with patch("publication.validate", return_value=self.target_result), patch(
            "publication.command", side_effect=lambda *args: Path(args[2]).stem
        ):
            result = review(self.root, self.artifacts, self.logs, self.target, "Synthetic reviewer")
            self.assertEqual(result["status"], "publication_checks_passed")
            self.assertFalse(result["publication_performed"])
            self.assertEqual(result["source_sha256"], self.software["source_sha256"])
            (self.target / "target-evidence.json").write_text("{}")
            with self.assertRaisesRegex(ValueError, "Target evidence changed"):
                review(self.root, self.artifacts, self.logs, self.target, "Synthetic reviewer")
            (self.target / "software-evidence.json").write_text("{}")
            with self.assertRaisesRegex(ValueError, "different software"):
                review(self.root, self.artifacts, self.logs, self.target, "Synthetic reviewer")


if __name__ == "__main__":
    unittest.main()
