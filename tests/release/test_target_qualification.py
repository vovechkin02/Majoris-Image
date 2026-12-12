"""Test target evidence validation without claiming application or hardware measurements."""

import hashlib
import json
import os
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

from qualify import (CORE_TESTS, GTK_TESTS, RELEASE_TESTS, RASTER_BENCHMARKS, RASTER_SAMPLES,
                     read_raster_measurements)
from test_compare_performance import reference, set_measurement_samples
from target_qualification import (
    APPLICATION_CASES, DISPLAY_FIELDS, capture_application, mapped_imagekit_libraries, prepare, read_json, sha256, validate,
)


class TargetQualificationTests(unittest.TestCase):
    """Exercise recorded target evidence using deliberately synthetic test records."""

    def setUp(self) -> None:
        """Prepare an isolated worksheet with mocked source and installed identities."""
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.work = Path(temporary.name)
        self.root = self.work / "source"
        self.root.mkdir()
        self.directory = self.work / "evidence"
        self.digest = "a" * 64
        source = patch("target_qualification.source_digest", return_value=self.digest)
        source.start()
        self.addCleanup(source.stop)
        harness = patch("target_qualification.benchmark_harness_hash", return_value="h" * 64)
        harness.start()
        self.addCleanup(harness.stop)
        packages = patch("target_qualification.verify_packages")
        packages.start()
        self.addCleanup(packages.stop)
        software = self.make_software("software.json")
        prepare(self.root, software, self.directory)
        self.record_path = self.directory / "target-record.json"
        self.record = read_json(self.record_path)
        (self.directory / "observations.log").write_text("Synthetic unit-test observations only\n")

    def make_software(self, name: str, *, candidate: bool = False) -> Path:
        """Construct complete synthetic logs for candidate or release policy tests only."""
        directory = self.work / name.removesuffix(".json")
        directory.mkdir()
        mandatory = CORE_TESTS | GTK_TESTS | RELEASE_TESTS
        if candidate:
            mandatory -= {"Real-camera RAW decoding", "Real-world still-image fidelity"}
        log = directory / "testlog-qualification.json"
        rows = [{"name": test, "result": "OK", "returncode": 0}
                for test in sorted(mandatory)]
        log.write_text("\n".join(json.dumps(row) for row in rows))
        performance = directory / "performance-qualification.json"
        benchmarks = [
            {"name": test, "result": "OK", "returncode": 0,
             "stdout": "\n".join(f"Raster-phase {phase} elapsed_us=1000 peak_rss_kib=2000"
                                 for phase in phases * RASTER_SAMPLES)}
            for test, phases in sorted(RASTER_BENCHMARKS.items())
        ]
        performance.write_text("\n".join(json.dumps(row) for row in benchmarks))
        cycles = {}
        for cycle in ("1", "2"):
            path = directory / f"installed-cycle-{cycle}.log"
            path.write_text(f"Synthetic test cycle {cycle}\n")
            cycles[cycle] = sha256(path)
        software = directory / name
        software.write_text(json.dumps({
            "status": "candidate_software_checked" if candidate else "software_qualified",
            "source_sha256": self.digest, "required_tests_passed": len(mandatory),
            "qualification_log_sha256": sha256(log), "cycle_log_sha256": cycles,
            "performance_workloads": "executed_not_compared",
            "performance_evidence": {
                "log": performance.name, "sha256": sha256(performance),
                "benchmarks": sorted(row["name"] for row in benchmarks),
                "raster_measurements": read_raster_measurements(performance),
            },
        }))
        return software

    def write(self) -> None:
        """Persist the current synthetic worksheet."""
        self.record_path.write_text(json.dumps(self.record))

    def complete_record(self) -> None:
        """Populate all evidence slots using mock measurements for validation tests."""
        self.record.update(operator="Unit test", session="Synthetic session")
        for name, app in self.record["applications"].items():
            filename = f"{name}-runtime.json"
            app.update(revision="synthetic", binary_sha256="b" * 64,
                       runtime_evidence=filename)
            libraries = {"libmajoris-image.so.5": "/usr/lib/libmajoris-image.so.5"}
            if name != "media":
                libraries["libmajoris-image-gtk4.so.5"] = "/usr/lib/libmajoris-image-gtk4.so.5"
            (self.directory / filename).write_text(json.dumps({
                "application": name, "revision": "synthetic", "pid": 1,
                "executable": "/usr/bin/synthetic", "binary_sha256": "b" * 64,
                "source_sha256": self.digest,
                "software_sha256": self.record["software_sha256"],
                "mapped_libraries": libraries,
            }))
            app["performance"].update(workload="synthetic", sample_ms=[10, 11, 12],
                                      median_limit_ms=20, peak_rss_mib=100,
                                      rss_limit_mib=150, evidence="observations.log")
            for row in app["scenarios"]:
                row.update(result="passed", notes="Synthetic", evidence="observations.log")
        for display in self.record["displays"]:
            display.update(dict.fromkeys(DISPLAY_FIELDS, "Synthetic"))
            display["measurement_evidence"] = "observations.log"
            for row in display["scenarios"]:
                row.update(result="passed", notes="Synthetic", evidence="observations.log")
            for row in display["measurements"]:
                hdr = row["file"].startswith(("pq-", "hlg-"))
                status = ("HDR_SUBMITTED" if hdr and display["mode"] == "hdr" and row["policy"] == "automatic"
                          else "SDR_TONE_MAPPED" if hdr else "SDR")
                row.update(presentation_status=status, target=[100, 0.31, 0.33],
                           measured=[101, 0.31, 0.33], tolerance=[2, 0.01, 0.01])
        matched = {"candidate_release_source_sha256": self.digest,
                   "reference_release_source_sha256": "b" * 64,
                   "harness_sha256": "h" * 64,
                   "status": "passed_cpu_and_gpu", "cpu_performance_qualification": "passed",
                   "gpu_candidate_build": True,
                   "physical_gpu_qualification": {"qualification": "measured", "exit_code": 0,
                                                  "failure_reason": None, "gpu_samples": 3,
                                                  "gpu_memory_peak_mib": 50}}
        for label in ("baseline", "candidate"):
            filename = f"{label}-measurements.json"
            report = reference()
            report.update(source_sha256="b" * 64 if label == "baseline" else self.digest,
                          harness_sha256="h" * 64)
            (self.directory / filename).write_text(json.dumps(report))
            self.record[f"matched_{label}_measurements"] = filename
        matched["measurement_sha256"] = {
            label: sha256(self.directory / self.record[f"matched_{label}_measurements"])
            for label in ("baseline", "candidate")
        }
        (self.directory / "matched.json").write_text(json.dumps(matched))
        self.record["matched_performance"] = "matched.json"
        self.write()

    def test_live_library_identity(self) -> None:
        """Match installed paths and reject substituted or simultaneously loaded builds."""
        link = self.work / "libmajoris-image.so.5"
        library = self.work / "libmajoris-image.so.5.0.1"
        library.write_bytes(b"synthetic library")
        link.symlink_to(library)
        identity = library.stat()
        device = f"{os.major(identity.st_dev):x}:{os.minor(identity.st_dev):x}"
        maps = f"1000-2000 r-xp 00000000 {device} {identity.st_ino} {library}\n"
        with patch("target_qualification.command", return_value=str(link)):
            self.assertEqual(mapped_imagekit_libraries("media", maps), {link.name: str(library)})
            with self.assertRaisesRegex(ValueError, "does not map installed"):
                mapped_imagekit_libraries("media", maps.replace(str(library), "/tmp/" + library.name))
            with self.assertRaisesRegex(ValueError, "installed file identity"):
                mapped_imagekit_libraries("media", maps.replace(
                    f" {identity.st_ino} ", f" {identity.st_ino + 1} "))
            with self.assertRaisesRegex(ValueError, "Multiple builds"):
                mapped_imagekit_libraries("media", maps + maps.replace(str(library), "/tmp/" + library.name))

    def test_paintbrush_is_required(self) -> None:
        """Require actual mutable-canvas application evidence, not just example tests."""
        self.assertIn("paintbrush", APPLICATION_CASES)
        self.complete_record()
        del self.record["applications"]["paintbrush"]
        self.record_path.write_text(json.dumps(self.record))
        with self.assertRaisesRegex(ValueError, "Missing application records"):
            validate(self.root, self.directory)

    @unittest.skipUnless(sys.platform == "linux", "Live process capture requires procfs")
    def test_recapture_clears_old_observations(self) -> None:
        """Never pair previously passed workflows with a new application capture."""
        self.complete_record()
        (self.directory / "target-evidence.json").write_text("old evidence")
        with patch("target_qualification.mapped_imagekit_libraries", return_value={
            "libmajoris-image.so.5": "/usr/lib/libmajoris-image.so.5",
            "libmajoris-image-gtk4.so.5": "/usr/lib/libmajoris-image-gtk4.so.5",
        }):
            capture_application(self.root, self.directory, "photos", os.getpid(), "new revision")
        current = read_json(self.record_path)
        app = current["applications"]["photos"]
        self.assertEqual(app["revision"], "new revision")
        self.assertTrue(all(row["result"] == "not_tested" and not row["evidence"]
                            for row in app["scenarios"]))
        self.assertEqual(app["performance"]["sample_ms"], [])
        self.assertIsNone(app["performance"]["peak_rss_mib"])
        self.assertEqual(current["applications"]["files"], self.record["applications"]["files"])
        self.assertFalse((self.directory / "target-evidence.json").exists())
        with self.assertRaisesRegex(ValueError, "Scenario not passed"):
            validate(self.root, self.directory)

    def test_unfilled_record_is_blocked(self) -> None:
        """Generated reference patches and blank records cannot qualify a target."""
        with self.assertRaises(ValueError):
            validate(self.root, self.directory)

    def test_complete_record(self) -> None:
        """Complete synthetic evidence passes only the record validator."""
        self.complete_record()
        report = validate(self.root, self.directory)
        self.assertEqual(report["status"], "recorded_target_checks_passed")
        self.assertEqual(report["measurement_count"], 72)
        self.assertTrue(report["operator_review_required"])
        self.assertIn("observations.log", report["attachments"])

    def test_candidate_integration_is_not_publication(self) -> None:
        """Require actual application records and keep candidate results nonpublishable."""
        software = self.make_software("candidate.json", candidate=True)
        with self.assertRaisesRegex(ValueError, "Software qualification"):
            prepare(self.root, software, self.work / "incorrect-profile")
        self.directory = self.work / "candidate-evidence"
        prepare(self.root, software, self.directory, candidate=True)
        self.record_path = self.directory / "target-record.json"
        self.record = read_json(self.record_path)
        (self.directory / "observations.log").write_text("Synthetic unit test only\n")
        with self.assertRaises(ValueError):
            validate(self.root, self.directory, candidate=True)
        self.complete_record()
        self.record["displays"] = []
        self.record["matched_performance"] = ""
        self.write()
        result = validate(self.root, self.directory, candidate=True)
        self.assertEqual(result["status"], "recorded_candidate_integration_checks_passed")
        self.assertFalse(result["publication_eligible"])
        with self.assertRaisesRegex(ValueError, "Software qualification"):
            validate(self.root, self.directory)
        del self.record["applications"]["files"]
        self.write()
        with self.assertRaisesRegex(ValueError, "Missing application records"):
            validate(self.root, self.directory, candidate=True)

    def test_candidate_source_log_required_and_preserved(self) -> None:
        """Do not prepare from status-only evidence or accept a substituted copied log."""
        software = self.make_software("candidate-log.json", candidate=True)
        log = software.parent / "testlog-qualification.json"
        original = log.read_bytes()
        log.unlink()
        directory = self.work / "candidate-log-evidence"
        with self.assertRaisesRegex(ValueError, "fresh software qualification log"):
            prepare(self.root, software, directory, candidate=True)
        log.write_bytes(original)
        prepare(self.root, software, directory, candidate=True)
        copied = directory / "software-logs/installed-cycle-2.log"
        copied.write_text("changed")
        with self.assertRaisesRegex(ValueError, "Installation cycle log changed"):
            validate(self.root, directory, candidate=True)

    def test_matched_raw_evidence_required(self) -> None:
        """Reject changed evidence and recompute all matched workloads from raw samples."""
        self.complete_record()
        candidate = self.directory / self.record["matched_candidate_measurements"]
        matched_path = self.directory / "matched.json"
        report = read_json(candidate)
        del report["workloads"]["png-level-9"]
        candidate.write_text(json.dumps(report))
        with self.assertRaisesRegex(ValueError, "attachments differ"):
            validate(self.root, self.directory)
        matched = read_json(matched_path)
        matched["measurement_sha256"]["candidate"] = sha256(candidate)
        matched_path.write_text(json.dumps(matched))
        with self.assertRaisesRegex(ValueError, "Raw matched performance"):
            validate(self.root, self.directory)
        report = reference()
        report.update(source_sha256=self.digest, harness_sha256="h" * 64)
        set_measurement_samples(report, "export-24mp", [200.0] * 7)
        candidate.write_text(json.dumps(report))
        matched["measurement_sha256"]["candidate"] = sha256(candidate)
        matched_path.write_text(json.dumps(matched))
        with self.assertRaisesRegex(ValueError, "Raw matched performance"):
            validate(self.root, self.directory)

    def test_matched_raw_source_identity_required(self) -> None:
        """A rehashed measurement from another source or harness is not current evidence."""
        self.complete_record()
        candidate = self.directory / self.record["matched_candidate_measurements"]
        matched_path = self.directory / "matched.json"
        original = read_json(candidate)
        for field in ("source_sha256", "harness_sha256"):
            report = dict(original, **{field: "d" * 64})
            candidate.write_text(json.dumps(report))
            matched = read_json(matched_path)
            matched["measurement_sha256"]["candidate"] = sha256(candidate)
            matched_path.write_text(json.dumps(matched))
            with self.assertRaisesRegex(ValueError, "Raw measurement source or harness"):
                validate(self.root, self.directory)

    def test_missing_measurement_or_wrong_presentation(self) -> None:
        """Reject omitted measurements and unexpected HDR fallback."""
        self.complete_record()
        rows = self.record["displays"][1]["measurements"]
        rows[0]["presentation_status"] = "SDR_TONE_MAPPED"
        self.write()
        with self.assertRaisesRegex(ValueError, "Unexpected presentation"):
            validate(self.root, self.directory)
        rows.pop()
        self.write()
        with self.assertRaisesRegex(ValueError, "Missing or duplicate patch"):
            validate(self.root, self.directory)

    def test_out_of_tolerance_or_nonfinite_measurement(self) -> None:
        """Reject inaccurate and nonfinite readings instead of trusting a pass label."""
        self.complete_record()
        row = self.record["displays"][0]["measurements"][0]
        for measured in ([150, 0.31, 0.33], [float("nan"), 0.31, 0.33]):
            with self.subTest(measured=measured):
                row["measured"] = measured
                self.write()
                with self.assertRaises(ValueError):
                    validate(self.root, self.directory)

    def test_stale_and_substituted_evidence(self) -> None:
        """Reject changed software evidence, altered patches and out-of-tree attachments."""
        self.complete_record()
        self.record["software_sha256"] = "c" * 64
        self.write()
        with self.assertRaisesRegex(ValueError, "different software"):
            validate(self.root, self.directory)
        # Restore the original software fingerprint from the initial evidence file.
        self.record["software_sha256"] = hashlib.sha256(
            (self.directory / "software-evidence.json").read_bytes()).hexdigest()
        self.complete_record()
        self.record["applications"]["photos"]["runtime_evidence"] = "../software.json"
        self.write()
        with self.assertRaisesRegex(ValueError, "relative"):
            validate(self.root, self.directory)
        self.record["applications"]["photos"]["runtime_evidence"] = "photos-runtime.json"
        self.write()
        (self.directory / "patches/pq-203-nits.png").write_bytes(b"changed")
        with self.assertRaisesRegex(ValueError, "Reference patch changed"):
            validate(self.root, self.directory)

    def test_application_budget_and_gpu_evidence(self) -> None:
        """Reject failed app budgets and noncandidate or unmeasured GPU evidence."""
        self.complete_record()
        perf = self.record["applications"]["files"]["performance"]
        perf["median_limit_ms"] = 1
        self.write()
        with self.assertRaisesRegex(ValueError, "exceeds recorded budget"):
            validate(self.root, self.directory)
        perf["median_limit_ms"] = 20
        self.write()
        path = self.directory / "matched.json"
        matched = read_json(path)
        for change in ({"gpu_candidate_build": False}, {"candidate_release_source_sha256": "d" * 64},
                       {"physical_gpu_qualification": {"qualification": "not_measured"}}):
            with self.subTest(change=change):
                path.write_text(json.dumps(dict(matched, **change)))
                with self.assertRaisesRegex(ValueError, "Current matched CPU"):
                    validate(self.root, self.directory)


if __name__ == "__main__":
    unittest.main()
