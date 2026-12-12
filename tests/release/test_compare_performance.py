#!/usr/bin/env python3
"""Verify fail-closed performance comparison without requiring the native toolchain."""

import copy
import hashlib
import json
import math
import statistics
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

from compare_performance import CONSUMER_WORKLOADS, MEMORY_WORKLOADS, REQUIRED_WORKLOADS, compare
from collect_performance import (
    PNG_TIMINGS, RASTER_MEMORY, RASTER_TIMINGS,
    benchmark_harness_hash, parse_viewer_report, record_raster_workloads,
    summarize_apng, summarize_consumer,
)
from prepare_baseline import HARNESS_FILES
from collect_performance import verify_build_source, verify_measurement_identity
from qualify import RASTER_BENCHMARKS, parse_raster_phases


def reference() -> dict:
    """Construct complete, unit-qualified workloads with stable output hashes."""
    values = {}
    for name in REQUIRED_WORKLOADS:
        values[name] = {
            "fixture_sha256": "fixture-" + name,
            "output_sha256": (
                hashlib.sha256(name.encode()).hexdigest()
                if name in (*CONSUMER_WORKLOADS, *PNG_TIMINGS) else
                "output-" + name if name.startswith("animation-") else None
            ),
            "count": 7, "median_value": 100.0, "mad_value": 0.0,
            "unit": "KiB" if name in MEMORY_WORKLOADS else "seconds",
            "samples": [100.0] * 7,
            "min_value": 100.0, "max_value": 100.0, "p95_value": 100.0,
        }
        if name in PNG_TIMINGS:
            values[name]["encoded_bytes"] = [1000] * 7
    return {
        "schema": 3, "status": "measured_not_compared",
        "version": "2.0.1", "harness_sha256": "same-test-harness",
        "environment": {"system": "test-linux", "machine": "amd64",
                        "cpu_model": "same-cpu", "meson": "1.0", "valac": "0.5"},
        "build_options": {"glycin": "enabled"},
        "compilers": {"vala": "same"}, "codecs": {"glycin": "same"},
        "workloads": values,
    }


def set_measurement_samples(result: dict, name: str, samples: list[float]) -> None:
    """Supply independent samples and correctly recomputed summary statistics."""
    record = result["workloads"][name]
    ordered = sorted(samples)
    median = statistics.median(samples)
    record.update({
        "count": len(samples), "samples": samples,
        "median_value": median,
        "mad_value": statistics.median(abs(item - median) for item in samples),
        "min_value": ordered[0], "max_value": ordered[-1],
        "p95_value": ordered[math.ceil(len(samples) * 0.95) - 1],
    })


class RasterMeasurementTests(unittest.TestCase):
    """Exercise matched raster evidence without inventing native timing results."""

    def test_configured_measurement_build_identity(self) -> None:
        """Reject another source or build directory before running any workload."""
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary) / "source"
            build = Path(temporary) / "build"
            info = build / "meson-info"
            info.mkdir(parents=True)
            configuration = {"directories": {"source": str(root), "build": str(build)}}
            (info / "meson-info.json").write_text(json.dumps(configuration))
            (info / "intro-projectinfo.json").write_text(json.dumps({"version": "0.1.43"}))
            self.assertEqual(verify_build_source(root, build), "0.1.43")
            with self.assertRaisesRegex(ValueError, "different source"):
                verify_build_source(root / "other", build)
            configuration["directories"]["build"] = str(build / "other")
            (info / "meson-info.json").write_text(json.dumps(configuration))
            with self.assertRaisesRegex(ValueError, "different source"):
                verify_build_source(root, build)

    def test_raw_measurement_identity(self) -> None:
        """Missing or substituted raw source fingerprints cannot qualify a target."""
        report = {"source_sha256": "a" * 64, "harness_sha256": "b" * 64}
        verify_measurement_identity(report, "a" * 64, "b" * 64)
        for invalid in ({}, dict(report, source_sha256="c" * 64),
                        dict(report, harness_sha256="c" * 64)):
            with self.assertRaisesRegex(ValueError, "source or harness"):
                verify_measurement_identity(invalid, "a" * 64, "b" * 64)

    def test_raster_phase_order_and_peak(self) -> None:
        """Reject duplicates, malformed rows and decreasing process high water."""
        phases = ("export", "import")
        first = "Raster-phase export elapsed_us=10 peak_rss_kib=100"
        second = "Raster-phase import elapsed_us=20 peak_rss_kib=120"
        valid = first + "\n" + second
        self.assertEqual(parse_raster_phases(valid, phases, 1)["import"],
                         [{"elapsed_us": 20, "peak_rss_kib": 120}])
        for output in (first, second + "\n" + first, valid + "\n" + second,
                       valid.replace("120", "90"), valid + "\nRaster-phase bad"):
            with self.assertRaises(ValueError):
                parse_raster_phases(output, phases, 1)

    def test_matched_raster_collection(self) -> None:
        """Require separate worker peaks, every phase and PNG pixel/size evidence."""
        phase_groups = list(RASTER_BENCHMARKS.values())
        raster, canvas = ["\n".join(
            f"Raster-phase {phase} elapsed_us=1000 peak_rss_kib=2000"
            for phase in phases) for phases in phase_groups]
        worker = "\nImageKit-worker-memory peak_rss_kib=3000"
        png = "\n".join(f"PNG-level {level} elapsed_us=1200 bytes=100 pixels_sha256="
                        + "a" * 64 for level in (0, 1, 3, 6, 9))
        root = Path("/test-source")
        with (patch("collect_performance.artifact", return_value=Path("/test-bin")),
              patch("collect_performance.shutil.which", return_value="/usr/bin/xvfb-run"),
              patch("collect_performance.execute", side_effect=[raster + worker] * 3 +
                    [canvas] * 3 + [png] * 3)):
            result = record_raster_workloads(root, root, root, 3)
        self.assertEqual(set(result), set(RASTER_TIMINGS + RASTER_MEMORY + PNG_TIMINGS))
        self.assertEqual(result["raster-worker-peak-rss"]["samples"], [3000] * 3)
        self.assertEqual(result["png-level-6"]["encoded_bytes"], [100] * 3)
        with (patch("collect_performance.artifact", return_value=Path("/test-bin")),
              patch("collect_performance.shutil.which", return_value="/usr/bin/xvfb-run"),
              patch("collect_performance.execute", return_value=raster)):
            with self.assertRaisesRegex(RuntimeError, "Missing completed raster worker"):
                record_raster_workloads(root, root, root, 3)


class ViewerReportParsingTests(unittest.TestCase):
    """Validate the benchmark collector's Linux high-water parsing contract."""

    @staticmethod
    def output(peaks: list[int], tiled: bool = False, resource_peak: int | None = None) -> str:
        """Generate a six-cycle viewer report with independent peak observations."""
        usage = resource_peak if resource_peak is not None else max(peaks)
        rows = ["Viewer-memory initial_rss_kib=100",
                "Viewer-peak stage=initial cycle=0 vmhwm_kib=100 rusage_kib=100"]
        for cycle, peak in enumerate(peaks, start=1):
            rows.append(f"Viewer-lifetime cycle={cycle} released_viewers=8")
            if tiled:
                rows.append(f"Viewer-tiles cycle={cycle} ready_viewers=8")
            for stage in ("live", "settled"):
                rows.append(f"Viewer-peak stage={stage} cycle={cycle} "
                            f"vmhwm_kib={peak} rusage_kib={usage}")
            rows.append(
                f"Viewer-memory cycle={cycle} live_rss_kib=600 "
                f"settled_rss_kib=150 peak_rss_kib={peak}"
            )
        rows.append(f"Viewer-peak stage=final cycle=6 vmhwm_kib={peaks[-1]} rusage_kib={usage}")
        rows.append("Viewer-memory final_rss_kib=150 retained_delta_kib=50")
        return "\n".join(rows)

    def test_captures_transient_process_peak(self) -> None:
        """A decoded-image peak remains visible even after sampled RSS falls."""
        retained, live, peak = parse_viewer_report(
            self.output([2_000] * 6, tiled=True), "viewer-large", True
        )
        self.assertEqual((retained, live, peak), (50.0, 600.0, 2_000.0))

    def test_missing_high_water_is_rejected(self) -> None:
        """A benchmark without VmHWM evidence cannot count as an RSS run."""
        stdout = self.output([2_000] * 6).replace(" peak_rss_kib=2000", "")
        with self.assertRaisesRegex(RuntimeError, "six ordered"):
            parse_viewer_report(stdout, "viewer", False)

    def test_nonmonotonic_vmhwm_has_independent_evidence(self) -> None:
        """A declining procfs peak retains actual kernel readings, not fabricated RSS."""
        output = self.output([2000, 1000, 1500, 1000, 1000, 1800], resource_peak=2200)
        self.assertEqual(parse_viewer_report(output, "viewer", False), (50, 600, 2200))

    def test_inherited_resource_peak_does_not_inflate_measurement(self) -> None:
        """A stable pre-exec resource high-water value is not viewer RSS."""
        output = self.output([2000] * 6, resource_peak=3000).replace(
            "cycle=0 vmhwm_kib=100 rusage_kib=100",
            "cycle=0 vmhwm_kib=100 rusage_kib=3000")
        self.assertEqual(parse_viewer_report(output, "viewer", False), (50, 600, 2000))

    def test_missing_independent_peak_is_rejected(self) -> None:
        """A lower raw VmHWM is not excused without complete resource accounting."""
        output = self.output([2000] * 6).replace(
            "Viewer-peak stage=live cycle=2 vmhwm_kib=2000 rusage_kib=2000", "")
        with self.assertRaisesRegex(RuntimeError, "Missing or unordered"):
            parse_viewer_report(output, "viewer", False)

    def test_inconsistent_raw_peak_is_rejected(self) -> None:
        """The per-cycle peak must agree with its original raw observations."""
        output = self.output([2000] * 6).replace("peak_rss_kib=2000", "peak_rss_kib=1999")
        with self.assertRaisesRegex(RuntimeError, "Inconsistent raw Linux"):
            parse_viewer_report(output, "viewer", False)

    def test_tampered_retained_delta_is_rejected(self) -> None:
        """Retained memory is recomputed from the initial and final observations."""
        output = self.output([2000] * 6).replace("retained_delta_kib=50", "retained_delta_kib=0")
        with self.assertRaisesRegex(RuntimeError, "Inconsistent viewer RSS delta"):
            parse_viewer_report(output, "viewer", False)

    def test_high_water_smaller_than_live_is_rejected(self) -> None:
        """A maximum resident-memory counter cannot be below sampled live RSS."""
        with self.assertRaisesRegex(RuntimeError, "Inconsistent Linux"):
            parse_viewer_report(self.output([200] * 6), "viewer", False)

    def test_missing_viewer_finalization_is_rejected(self) -> None:
        """Peak readings cannot override a failure to release all viewers."""
        stdout = self.output([2_000] * 6).replace(
            "released_viewers=8", "released_viewers=7"
        )
        with self.assertRaisesRegex(RuntimeError, "finalized"):
            parse_viewer_report(stdout, "viewer", False)

    def test_missing_tiled_viewer_evidence_is_rejected(self) -> None:
        """A tiled measurement must prove tiles actually rendered."""
        with self.assertRaisesRegex(RuntimeError, "did not render tiles"):
            parse_viewer_report(self.output([2_000] * 6), "viewer-large", True)


class ApngMeasurementTests(unittest.TestCase):
    """Require backend-specific profiling and all-frame identity per observation."""

    @staticmethod
    def record(backend: str) -> dict:
        """Construct three independently complete ten-frame observations."""
        stages = ("glycin-frame-advance",) if backend == "Glycin" else (
            "sandbox-launch", "worker-operation", "output-read")
        return {
            "animation_all_sha256": "a" * 64, "fixture_sha256": "b" * 64,
            "samples": [{"animation_all_sha256": "a" * 64,
                         "animation_frame_backends": [backend] * 10,
                         "wall_seconds": 1.0,
                         "phases": {stage: {"events": 10, "us": 100} for stage in stages}}
                        for _ in range(3)],
        }

    def test_native_apng_needs_no_glycin_events(self) -> None:
        """Native APNG frames qualify using native worker profiles."""
        result = summarize_apng("animation-apng-10", self.record("apng-native"), 3)
        self.assertEqual(result["frame_backends"], ["apng-native"] * 10)
        self.assertEqual(result["stages"]["glycin-frame-advance"]["median_events"], 0)

    def test_glycin_apng_uses_frame_advance(self) -> None:
        """Fallback APNG frames require actual advancement profiles."""
        result = summarize_apng("animation-apng-10", self.record("Glycin"), 3)
        self.assertEqual(result["frame_backends"], ["Glycin"] * 10)

    def test_missing_profile_in_one_sample_is_rejected(self) -> None:
        """A median event count cannot conceal an incomplete independent run."""
        record = self.record("apng-native")
        record["samples"][1]["phases"]["worker-operation"]["events"] = 9
        with self.assertRaisesRegex(RuntimeError, "worker-operation"):
            summarize_apng("animation-apng-10", record, 3)

    def test_incomplete_frame_routes_or_fingerprint_rejected(self) -> None:
        """Partial frame evidence and changed decoded pixels cannot qualify."""
        record = self.record("apng-native")
        record["samples"][1]["animation_frame_backends"].pop()
        with self.assertRaisesRegex(RuntimeError, "frame evidence"):
            summarize_apng("animation-apng-10", record, 3)
        record = self.record("apng-native")
        record["samples"][1]["animation_all_sha256"] = "c" * 64
        with self.assertRaisesRegex(RuntimeError, "frame evidence"):
            summarize_apng("animation-apng-10", record, 3)


class ConsumerMeasurementTests(unittest.TestCase):
    """Exercise actual consumer sample reduction without the native toolchain."""

    def test_request_timing_excludes_validation(self) -> None:
        """Use the request phase rather than thumbnail read-back or process teardown."""
        output = "a" * 64
        fixture = "b" * 64
        record = {
            "consumer_output_sha256": output,
            "fixture_sha256": fixture,
            "samples": [
                {"phases": {"workload": {"us": elapsed, "events": 1}},
                 "consumer_output_sha256": output, "wall_seconds": 20.0}
                for elapsed in (100_000, 200_000, 300_000)
            ],
        }
        result = summarize_consumer("thumbnail", record, 3)
        self.assertEqual(result["median_value"], 0.2)
        self.assertEqual(result["fixture_sha256"], fixture)
        self.assertEqual(result["output_sha256"], output)
        with self.assertRaisesRegex(RuntimeError, "Incomplete"):
            summarize_consumer("thumbnail", record, 4)
        record["samples"][0]["consumer_output_sha256"] = "c" * 64
        with self.assertRaisesRegex(RuntimeError, "Invalid consumer measurement"):
            summarize_consumer("thumbnail", record, 3)


class PerformanceComparisonTests(unittest.TestCase):
    """Exercise release-gate decisions independently of measured native workloads."""

    def test_matched_baseline_passes(self) -> None:
        """Equivalent timings under identical conditions qualify successfully."""
        earlier = reference()
        self.assertEqual(compare(earlier, copy.deepcopy(earlier))["status"], "passed")

    def test_missing_consumer_fingerprint_is_inconclusive(self) -> None:
        """Matching timing alone cannot qualify an ordinary image request."""
        earlier = reference()
        current = copy.deepcopy(earlier)
        for report in (earlier, current):
            report["workloads"]["thumbnail"]["output_sha256"] = None
        result = compare(earlier, current)
        self.assertEqual(result["status"], "inconclusive")
        self.assertIn("Missing consumer-output", result["workloads"]["thumbnail"]["reason"])

    def test_changed_consumer_output_is_inconclusive(self) -> None:
        """Faster decoding cannot compensate for changed displayed pixels."""
        earlier = reference()
        current = copy.deepcopy(earlier)
        current["workloads"]["jpeg"]["output_sha256"] = "different"
        self.assertEqual(compare(earlier, current)["status"], "inconclusive")

    def test_blocked_reference_with_valid_workloads_is_inconclusive(self) -> None:
        """A blocked collector cannot qualify even with copied workload data."""
        earlier = reference()
        current = copy.deepcopy(earlier)
        earlier["status"] = "blocked"
        self.assertEqual(compare(earlier, current)["status"], "inconclusive")

    def test_blocked_candidate_with_valid_workloads_is_inconclusive(self) -> None:
        """A failed candidate collector cannot qualify using populated records."""
        earlier = reference()
        current = copy.deepcopy(earlier)
        current["status"] = "blocked"
        self.assertEqual(compare(earlier, current)["status"], "inconclusive")

    def test_unknown_collection_status_is_inconclusive(self) -> None:
        """Only the collector's measured-but-unqualified state is accepted."""
        earlier = reference()
        current = copy.deepcopy(earlier)
        current["status"] = "passed"
        self.assertEqual(compare(earlier, current)["status"], "inconclusive")

    def test_missing_report_status_is_inconclusive(self) -> None:
        """Absence of collection outcome is not evidence of success."""
        earlier = reference()
        current = copy.deepcopy(earlier)
        del current["status"]
        self.assertEqual(compare(earlier, current)["status"], "inconclusive")

    def test_missing_report_schema_is_inconclusive(self) -> None:
        """Reports without the v3 measurement schema cannot be compared."""
        earlier = reference()
        current = copy.deepcopy(earlier)
        del current["schema"]
        self.assertEqual(compare(earlier, current)["status"], "inconclusive")

    def test_incompatible_report_schema_is_inconclusive(self) -> None:
        """Older and future unknown schemas require explicit migration."""
        earlier = reference()
        current = copy.deepcopy(earlier)
        current["schema"] = 2
        self.assertEqual(compare(earlier, current)["status"], "inconclusive")

    def test_empty_harness_fingerprint_is_inconclusive(self) -> None:
        """Two missing harness hashes must not compare as matching."""
        earlier = reference()
        current = copy.deepcopy(earlier)
        earlier["harness_sha256"] = ""
        current["harness_sha256"] = ""
        self.assertEqual(compare(earlier, current)["status"], "inconclusive")

    def test_missing_environment_fields_are_inconclusive(self) -> None:
        """The absence of the same machine/toolchain field on both sides fails closed."""
        earlier = reference()
        current = copy.deepcopy(earlier)
        for report in (earlier, current):
            del report["environment"]["cpu_model"]
        self.assertEqual(compare(earlier, current)["status"], "inconclusive")

    def test_missing_compiler_metadata_is_inconclusive(self) -> None:
        """Identically absent compiler maps cannot establish a matched toolchain."""
        earlier = reference()
        current = copy.deepcopy(earlier)
        for report in (earlier, current):
            del report["compilers"]
        self.assertEqual(compare(earlier, current)["status"], "inconclusive")

    def test_missing_source_version_is_inconclusive(self) -> None:
        """A report must identify the source version under test."""
        earlier = reference()
        current = copy.deepcopy(earlier)
        current.pop("version")
        self.assertEqual(compare(earlier, current)["status"], "inconclusive")

    def test_wrong_environment_shape_is_inconclusive(self) -> None:
        """Malformed host metadata must be rejected rather than raising an exception."""
        earlier = reference()
        current = copy.deepcopy(earlier)
        current["environment"] = None
        self.assertEqual(compare(earlier, current)["status"], "inconclusive")

    def test_regression_fails(self) -> None:
        """A reproducible slowdown greater than the approved budget must fail."""
        earlier = reference()
        current = copy.deepcopy(earlier)
        set_measurement_samples(current, "animation-apng-100", [130.0] * 7)
        self.assertEqual(compare(earlier, current)["status"], "failed")

    def test_timing_summary_tampering_is_inconclusive(self) -> None:
        """An unchanged claimed median cannot conceal much slower raw samples."""
        earlier = reference()
        current = copy.deepcopy(earlier)
        current["workloads"]["animation-apng-100"]["samples"] = [10_000.0] * 7
        report = compare(earlier, current)
        self.assertEqual(report["status"], "inconclusive")
        self.assertIn("Inconsistent raw timing", report["workloads"]
                      ["animation-apng-100"]["reason"])

    def test_inconsistent_timing_extrema_are_inconclusive(self) -> None:
        """Tampered maximum or percentile must invalidate the timing evidence."""
        earlier = reference()
        current = copy.deepcopy(earlier)
        current["workloads"]["scheduler-4800-drain"]["max_value"] = 0.01
        self.assertEqual(compare(earlier, current)["status"], "inconclusive")

    def test_missing_raw_timing_samples_are_inconclusive(self) -> None:
        """A reported mean or median without observations cannot qualify."""
        earlier = reference()
        current = copy.deepcopy(earlier)
        del current["workloads"]["scheduler-120-queue"]["samples"]
        self.assertEqual(compare(earlier, current)["status"], "inconclusive")

    def test_nonfinite_timing_samples_are_inconclusive(self) -> None:
        """NaN and infinite duration samples must be rejected before comparison."""
        earlier = reference()
        current = copy.deepcopy(earlier)
        current["workloads"]["animation-apng-50"]["samples"][0] = math.inf
        self.assertEqual(compare(earlier, current)["status"], "inconclusive")

    def test_nonpositive_timing_samples_are_inconclusive(self) -> None:
        """Zero and negative elapsed timings cannot enter acceptance statistics."""
        earlier = reference()
        current = copy.deepcopy(earlier)
        current["workloads"]["scheduler-120-queue"]["samples"][0] = 0.0
        self.assertEqual(compare(earlier, current)["status"], "inconclusive")

    def test_missing_timing_mad_is_inconclusive(self) -> None:
        """An absent timing variability statistic invalidates the raw summary."""
        earlier = reference()
        current = copy.deepcopy(earlier)
        del current["workloads"]["scheduler-120-drain"]["mad_value"]
        self.assertEqual(compare(earlier, current)["status"], "inconclusive")

    def test_invalid_sample_count_is_inconclusive(self) -> None:
        """A malformed sample count must not raise or inadvertently qualify."""
        earlier = reference()
        current = copy.deepcopy(earlier)
        current["workloads"]["scheduler-120-drain"]["count"] = None
        self.assertEqual(compare(earlier, current)["status"], "inconclusive")

    def test_process_peak_growth_fails_with_stable_live_rss(self) -> None:
        """VmHWM spikes must fail even when sampled live RSS remains unchanged."""
        earlier = reference()
        current = copy.deepcopy(earlier)
        set_measurement_samples(earlier, "viewer-large-peak-rss", [600_000.0] * 7)
        set_measurement_samples(current, "viewer-large-peak-rss", [2_000_000.0] * 7)
        report = compare(earlier, current)
        self.assertEqual(report["status"], "failed")
        self.assertEqual(report["workloads"]["viewer-large-live-rss"]["status"],
                         "passed")

    def test_missing_high_water_workload_is_inconclusive(self) -> None:
        """The qualification cannot omit either process peak-memory workload."""
        earlier = reference()
        current = copy.deepcopy(earlier)
        del current["workloads"]["viewer-peak-rss"]
        self.assertEqual(compare(earlier, current)["status"], "inconclusive")

    def test_mismatched_sample_counts_are_inconclusive(self) -> None:
        """Baseline and candidate must use the same number of independent runs."""
        earlier = reference()
        current = copy.deepcopy(earlier)
        set_measurement_samples(current, "scheduler-120-queue", [100.0] * 5)
        self.assertEqual(compare(earlier, current)["status"], "inconclusive")

    def test_tampered_baseline_timing_is_inconclusive(self) -> None:
        """A faulty reference timing summary cannot substantiate a regression."""
        earlier = reference()
        current = copy.deepcopy(earlier)
        earlier["workloads"]["animation-apng-10"]["p95_value"] = 0.0
        self.assertEqual(compare(earlier, current)["status"], "inconclusive")

    def test_missing_workload_is_inconclusive(self) -> None:
        """Missing output cannot be silently counted as a successful benchmark."""
        earlier = reference()
        current = copy.deepcopy(earlier)
        del current["workloads"]["scheduler-4800-cancel"]
        self.assertEqual(compare(earlier, current)["status"], "inconclusive")

    def test_host_mismatch_is_inconclusive(self) -> None:
        """Measurements from different CPUs require a new matched baseline."""
        earlier = reference()
        current = copy.deepcopy(earlier)
        current["environment"]["cpu_model"] = "different-cpu"
        self.assertEqual(compare(earlier, current)["status"], "inconclusive")

    def test_harness_change_is_inconclusive(self) -> None:
        """A different benchmark methodology must never compare as equivalent."""
        earlier = reference()
        current = copy.deepcopy(earlier)
        current["harness_sha256"] = "different-test-harness"
        self.assertEqual(compare(earlier, current)["status"], "inconclusive")

    def test_host_mismatch_does_not_claim_a_regression(self) -> None:
        """A slowdown on unlike hosts is inconclusive, not a valid regression."""
        earlier = reference()
        current = copy.deepcopy(earlier)
        current["environment"]["cpu_model"] = "another-cpu"
        set_measurement_samples(current, "animation-apng-100", [140.0] * 7)
        self.assertEqual(compare(earlier, current)["status"], "inconclusive")

    def test_output_change_is_inconclusive(self) -> None:
        """A changed APNG pixel hash cannot qualify as a pure optimization."""
        earlier = reference()
        current = copy.deepcopy(earlier)
        current["workloads"]["animation-apng-50"]["output_sha256"] = "wrong"
        self.assertEqual(compare(earlier, current)["status"], "inconclusive")

    def test_unstable_samples_are_inconclusive(self) -> None:
        """High timing variance requires new measurements instead of a false pass."""
        earlier = reference()
        current = copy.deepcopy(earlier)
        set_measurement_samples(current, "scheduler-120-cancel",
                                [25.0, 25.0, 25.0, 100.0, 175.0, 175.0, 175.0])
        self.assertEqual(compare(earlier, current)["status"], "inconclusive")

    def test_viewer_rss_growth_fails(self) -> None:
        """Excessive settled host-memory growth blocks performance acceptance."""
        earlier = reference()
        current = copy.deepcopy(earlier)
        set_measurement_samples(current, "viewer-retained-rss", [70000.0] * 7)
        self.assertEqual(compare(earlier, current)["status"], "failed")

    def test_large_live_viewer_memory_growth_fails(self) -> None:
        """Excessive live memory must fail even if post-release RSS is stable."""
        earlier = reference()
        current = copy.deepcopy(earlier)
        set_measurement_samples(current, "viewer-large-live-rss", [100_000_000.0] * 7)
        self.assertEqual(compare(earlier, current)["status"], "failed")

    def test_small_live_viewer_memory_growth_fails(self) -> None:
        """Even the preview-only viewer workload must enforce its live RSS limit."""
        earlier = reference()
        current = copy.deepcopy(earlier)
        set_measurement_samples(current, "viewer-live-rss", [120.0] * 7)
        self.assertEqual(compare(earlier, current)["status"], "failed")

    def test_missing_large_viewer_is_inconclusive(self) -> None:
        """A run that skips tiled viewers cannot qualify the release."""
        earlier = reference()
        current = copy.deepcopy(earlier)
        del current["workloads"]["viewer-large-retained-rss"]
        self.assertEqual(compare(earlier, current)["status"], "inconclusive")

    def test_incorrect_units_are_inconclusive(self) -> None:
        """Seconds and KiB must not be compared as if they were equivalent."""
        earlier = reference()
        current = copy.deepcopy(earlier)
        current["workloads"]["viewer-large-live-rss"]["unit"] = "seconds"
        self.assertEqual(compare(earlier, current)["status"], "inconclusive")

    def test_missing_all_frame_fingerprint_is_inconclusive(self) -> None:
        """The absence of a complete animation digest must not pass validation."""
        earlier = reference()
        current = copy.deepcopy(earlier)
        current["workloads"]["animation-apng-100"]["output_sha256"] = None
        self.assertEqual(compare(earlier, current)["status"], "inconclusive")

    def test_excessive_absolute_live_growth_fails(self) -> None:
        """A large live-memory increase also fails its absolute growth cap."""
        earlier = reference()
        current = copy.deepcopy(earlier)
        set_measurement_samples(earlier, "viewer-large-live-rss", [1_000_000.0] * 7)
        set_measurement_samples(current, "viewer-large-live-rss", [1_140_000.0] * 7)
        self.assertEqual(compare(earlier, current)["status"], "failed")

    def test_large_peak_spike_fails_with_stable_median(self) -> None:
        """A single extreme live-memory sample cannot hide behind a stable median."""
        earlier = reference()
        current = copy.deepcopy(earlier)
        set_measurement_samples(earlier, "viewer-large-live-rss", [600_000.0] * 7)
        set_measurement_samples(current, "viewer-large-live-rss",
                           [600_000.0] * 6 + [2_000_000.0])
        report = compare(earlier, current)
        self.assertEqual(report["status"], "failed")
        self.assertEqual(
            report["workloads"]["viewer-large-live-rss"]["status"], "failed"
        )
        self.assertEqual(
            report["workloads"]["viewer-large-live-rss"]["memory_statistics"]
            ["median_value"]["growth_kib"], 0.0
        )

    def test_peak_growth_fails_without_median_change(self) -> None:
        """A moderate peak regression fails even when the new median is identical."""
        earlier = reference()
        current = copy.deepcopy(earlier)
        set_measurement_samples(earlier, "viewer-live-rss", [600_000.0] * 7)
        set_measurement_samples(current, "viewer-live-rss",
                           [600_000.0] * 6 + [710_000.0])
        self.assertEqual(compare(earlier, current)["status"], "failed")

    def test_memory_summary_tampering_is_inconclusive(self) -> None:
        """A claimed low maximum must be consistent with every raw sample."""
        earlier = reference()
        current = copy.deepcopy(earlier)
        current["workloads"]["viewer-large-live-rss"]["max_value"] = 1.0
        self.assertEqual(compare(earlier, current)["status"], "inconclusive")

    def test_missing_raw_memory_samples_are_inconclusive(self) -> None:
        """Host-memory comparison requires the independent measurement evidence."""
        earlier = reference()
        current = copy.deepcopy(earlier)
        del current["workloads"]["viewer-live-rss"]["samples"]
        self.assertEqual(compare(earlier, current)["status"], "inconclusive")

    def test_unstable_baseline_memory_is_inconclusive(self) -> None:
        """Noisy baseline host residency is not suitable for regression claims."""
        earlier = reference()
        current = copy.deepcopy(earlier)
        set_measurement_samples(earlier, "viewer-large-live-rss",
                           [500_000.0] * 4 + [900_000.0] * 3)
        self.assertEqual(compare(earlier, current)["status"], "inconclusive")

    def test_noisy_candidate_without_regression_is_inconclusive(self) -> None:
        """Noise cannot count as a passing memory qualification."""
        earlier = reference()
        current = copy.deepcopy(earlier)
        set_measurement_samples(earlier, "viewer-large-live-rss", [1_000_000.0] * 7)
        set_measurement_samples(current, "viewer-large-live-rss",
                           [600_000.0] * 4 + [1_000_000.0] * 3)
        self.assertEqual(compare(earlier, current)["status"], "inconclusive")

    def test_retained_peak_growth_fails(self) -> None:
        """Retained memory must obey a high-water budget, not just its median."""
        earlier = reference()
        current = copy.deepcopy(earlier)
        set_measurement_samples(earlier, "viewer-retained-rss", [1000.0] * 7)
        set_measurement_samples(current, "viewer-retained-rss",
                           [1000.0] * 6 + [68000.0])
        self.assertEqual(compare(earlier, current)["status"], "failed")

    def test_raster_and_png_results_are_required(self) -> None:
        """A successful legacy report cannot substitute for the new matched workloads."""
        earlier = reference()
        current = copy.deepcopy(earlier)
        del current["workloads"]["export-24mp"]
        self.assertEqual(compare(earlier, current)["status"], "inconclusive")
        current = copy.deepcopy(earlier)
        current["workloads"]["png-level-6"]["output_sha256"] = "f" * 64
        self.assertEqual(compare(earlier, current)["status"], "inconclusive")
        current = copy.deepcopy(earlier)
        del current["workloads"]["png-level-6"]["encoded_bytes"]
        self.assertEqual(compare(earlier, current)["status"], "inconclusive")

    def test_worker_memory_regression_is_rejected(self) -> None:
        """Independent completed-worker peaks are subject to existing active RSS limits."""
        earlier = reference()
        current = copy.deepcopy(earlier)
        set_measurement_samples(earlier, "raster-worker-peak-rss", [100000.0] * 7)
        set_measurement_samples(current, "raster-worker-peak-rss", [120000.0] * 7)
        self.assertEqual(compare(earlier, current)["status"], "failed")

    def test_collector_changes_invalidate_harness_hash(self) -> None:
        """A changed collector cannot retain a supposedly identical benchmark ID."""
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            sources = HARNESS_FILES
            for name in sources:
                path = root / name
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_text("baseline", encoding="utf-8")
            baseline = benchmark_harness_hash(root)
            (root / "tests/release/collect_performance.py").write_text("modified", encoding="utf-8")
            self.assertNotEqual(baseline, benchmark_harness_hash(root))


if __name__ == "__main__":
    unittest.main()
