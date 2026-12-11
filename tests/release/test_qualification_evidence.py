"""Verify that the release gate rejects incomplete or ambiguous Meson evidence."""

import argparse
import json
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

from check_abi import check_public_bindings
from installed_consumers import check_canvas, check_headless
from qualify import (CORE_TESTS, GTK_TESTS, RASTER_BENCHMARKS, RASTER_SAMPLES, RELEASE_TESTS,
                     THUMBNAIL_BENCHMARK, THUMBNAIL_PHASES, THUMBNAIL_SAMPLES,
                     qualification_logs, verify_performance_results,
                     read_test_results, verify_release_inputs, verify_test_results)


class QualificationEvidenceTests(unittest.TestCase):
    """Exercise the actual qualification log reader without a native build."""

    def setUp(self) -> None:
        """Create an isolated evidence directory for each test."""
        self.directory = tempfile.TemporaryDirectory()
        self.addCleanup(self.directory.cleanup)
        self.path = Path(self.directory.name) / "testlog-qualification.json"
        debian = self.path.parent / "debian"
        debian.mkdir()
        contact = "Synthetic reviewer <release@qualification.localdomain>"
        (debian / "control").write_text(f"Maintainer: {contact}\n")
        (debian / "changelog").write_text(f" -- {contact}  Wed, 09 Dec 2026 12:00:00 +0000\n")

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

    def test_maintainer_preflight(self) -> None:
        """Reject the placeholder before inspecting fixtures or changing packages."""
        root = self.path.parent
        info = root / "build/meson-info"
        info.mkdir(parents=True)
        (info / "meson-info.json").write_text(json.dumps({"directories": {"source": str(root)}}))
        (root / "debian/control").write_text("Maintainer: Placeholder <packages@majoris.invalid>\n")
        with patch("qualify.verify_profile"), patch("qualify.verify_raw") as raw:
            with self.assertRaises(SystemExit):
                verify_release_inputs(root, info.parent, argparse.ArgumentParser())
            raw.assert_not_called()

    def test_installed_canvas_uses_both_bindings_and_scales(self) -> None:
        """Require installed Vala and C checks at both display scales."""
        with (
            patch("installed_consumers.run", return_value="-lgtk-4") as run,
            patch("builtins.print"),
        ):
            check_canvas({})
        calls = [call.args for call in run.call_args_list]
        self.assertTrue(any("valac" in call and "canvas-check" in call for call in calls))
        self.assertTrue(any("cc" in call and "input-check" in call for call in calls))
        for executable in ("./canvas-check", "./input-check"):
            scales = {call[0]["GDK_SCALE"] for call in calls if executable in call}
            self.assertEqual(scales, {"1", "2"})

    def test_installed_large_raster(self) -> None:
        """Require the installed Vala API to compile and execute the large raster regression."""
        with patch("installed_consumers.run", return_value="/usr/lib") as run:
            check_headless({})
        calls = [call.args for call in run.call_args_list]
        self.assertTrue(any("valac" in call and "large-raster-check" in call for call in calls))
        self.assertTrue(any("./large-raster-check" in call for call in calls))
        self.assertTrue(any("valac" in call and "desktop-cache-check" in call for call in calls))
        self.assertTrue(any("./desktop-cache-check" in call for call in calls))
        self.assertTrue(any("valac" in call and "conversion-check" in call for call in calls))
        self.assertTrue(any("./conversion-check" in call and "enabled" in call for call in calls))
        self.assertTrue(any("--bindings-prefix" in call for call in calls))

    def test_installed_binding_scope(self) -> None:
        """Accept the reduced ABI and reject private declarations or retired symbols."""
        prefix = self.path.parent / "prefix"
        for stem, namespace, names in (
            ("majoris-image-1", "ImageKit", ("ConversionOptions", "ImageConverter", "DecodeOptions")),
            ("majoris-image-gtk4-1", "ImageKitGtk", ("ImageView", "ImageCropView", "ImageCanvas")),
        ):
            gir = prefix / "share/gir-1.0" / f"{namespace}-4.0.gir"
            vapi = prefix / "share/vala/vapi" / f"{stem}.vapi"
            header = prefix / "include" / stem / f"{stem.removesuffix('-1')}.h"
            for path in (gir, vapi, header):
                path.parent.mkdir(parents=True, exist_ok=True)
            types = "".join(f'<class name="{name}"/>' for name in names)
            gir.write_text(
                '<repository xmlns="http://www.gtk.org/introspection/core/1.0">'
                f'<namespace name="{namespace}" version="4.0">{types}</namespace></repository>'
            )
            vapi.write_text("\n".join(f"public class {name} {{}}" for name in names))
            header.write_text("/* synthetic public header */\n")
        check_public_bindings(prefix)
        vapi = prefix / "share/vala/vapi/majoris-image-1.vapi"
        original = vapi.read_text()
        vapi.write_text(original + "\npublic class EncoderSettings {}\n")
        with self.assertRaises(ValueError):
            check_public_bindings(prefix)
        vapi.write_text(original)
        header = prefix / "include/majoris-image-gtk4-1/majoris-image-gtk4.h"
        header.write_text("void image_kit_image_view_export_still(void);\n")
        with self.assertRaises(ValueError):
            check_public_bindings(prefix)
        header.write_text("/* synthetic public header */\n")
        gir = prefix / "share/gir-1.0/ImageKit-4.0.gir"
        gir.write_text(gir.read_text().replace("</namespace>", '<class name="ExportOptions"/></namespace>'))
        with self.assertRaises(ValueError):
            check_public_bindings(prefix)

    def test_fresh_performance_results(self) -> None:
        """Require every benchmark and fresh positive phase measurements."""
        build = self.path.parent / "build"
        info = build / "meson-info"
        info.mkdir(parents=True)
        log = build / "meson-logs/performance-qualification.json"
        log.parent.mkdir()
        names = set(RASTER_BENCHMARKS) | {"Additional benchmark", THUMBNAIL_BENCHMARK}
        (info / "intro-benchmarks.json").write_text(json.dumps([
            {"name": name, "suite": ["majoris-image:performance"]} for name in sorted(names)
        ]))
        rows = [
            {"name": name, "result": "OK", "returncode": 0,
             "stdout": "\n".join(f"Raster-phase {phase} elapsed_us=1000 peak_rss_kib=2000"
                                 for phase in RASTER_BENCHMARKS.get(name, ()) * RASTER_SAMPLES)}
            for name in sorted(names)
        ]

        thumbnail = next(row for row in rows if row["name"] == THUMBNAIL_BENCHMARK)
        thumbnail["stdout"] = "\n".join(
            f"Thumbnail-phase {phase} elapsed_us=1000 worker_starts={THUMBNAIL_PHASES[phase]}"
            for phase in tuple(THUMBNAIL_PHASES) * THUMBNAIL_SAMPLES
        )

        def run_benchmarks(*_args: str, **_kwargs: object) -> None:
            """Simulate Meson output; previous logs must not survive the start of a run."""
            self.assertFalse(log.exists())
            log.write_text("\n".join(json.dumps(row) for row in rows))

        log.write_text("old evidence")
        with patch("qualify.run", side_effect=run_benchmarks):
            evidence = verify_performance_results(build)
            measured = evidence["raster_measurements"]
            self.assertEqual(set(evidence["thumbnail_measurements"]), set(THUMBNAIL_PHASES))
            self.assertTrue(all(len(samples) == THUMBNAIL_SAMPLES
                                for samples in evidence["thumbnail_measurements"].values()))
            valid_thumbnail = thumbnail["stdout"]
            thumbnail["stdout"] = valid_thumbnail.replace("worker_starts=0", "worker_starts=1")
            with self.assertRaisesRegex(ValueError, "Invalid thumbnail measurement"):
                verify_performance_results(build)
            thumbnail["stdout"] = "\n".join(valid_thumbnail.splitlines()[:-1])
            with self.assertRaisesRegex(ValueError, "thumbnail phases"):
                verify_performance_results(build)
            thumbnail["stdout"] = valid_thumbnail.replace("elapsed_us=1000", "elapsed_us=0")
            with self.assertRaisesRegex(ValueError, "Invalid thumbnail measurement"):
                verify_performance_results(build)
            thumbnail["stdout"] = valid_thumbnail + "\nThumbnail-phase invalid"
            with self.assertRaisesRegex(ValueError, "Malformed thumbnail measurement"):
                verify_performance_results(build)
            thumbnail["stdout"] = valid_thumbnail
            self.assertEqual(len(measured), 9)
            self.assertTrue(all(len(samples) == RASTER_SAMPLES for samples in measured.values()))
            extra = rows.pop(0)
            with self.assertRaisesRegex(ValueError, "omitted or failed"):
                verify_performance_results(build)
            rows.insert(0, dict(extra, result="SKIP", returncode=77))
            with self.assertRaisesRegex(ValueError, "omitted or failed"):
                verify_performance_results(build)
            rows[0] = extra
            raster = next(row for row in rows if row["name"] in RASTER_BENCHMARKS)
            raster["stdout"] = raster["stdout"].replace("elapsed_us=1000", "elapsed_us=0")
            with self.assertRaisesRegex(ValueError, "Invalid raster measurement"):
                verify_performance_results(build)

    def test_release_requires_all_selected_results(self) -> None:
        """Reject an omitted or skipped newly registered release test."""
        build = Path(self.directory.name) / "build"
        log_dir = build / "meson-logs"
        log_dir.mkdir(parents=True)
        info = build / "meson-info"
        info.mkdir()
        mandatory = CORE_TESTS | GTK_TESTS | RELEASE_TESTS
        names = mandatory | {"New regression"}
        (info / "intro-tests.json").write_text(json.dumps([
            {"name": name, "suite": ["majoris-image:integration"]}
            for name in sorted(names)
        ]))
        rows = [{"name": name, "result": "OK", "returncode": 0}
                for name in sorted(names)]
        log = log_dir / "testlog-qualification.json"

        def run_tests(*_args: str, **_kwargs: object) -> None:
            """Simulate a fresh Meson run without claiming actual test results."""
            self.assertFalse(log.exists())
            log.write_text("\n".join(json.dumps(row) for row in rows))

        parser = argparse.ArgumentParser()
        with patch("qualify.run", side_effect=run_tests):
            self.assertEqual(
                verify_test_results(build, True, True, 1, parser), len(mandatory)
            )
            new_row = next(row for row in rows if row["name"] == "New regression")
            rows.remove(new_row)
            with self.assertRaises(SystemExit):
                verify_test_results(build, True, True, 1, parser)
            rows.append(dict(new_row, result="SKIP", returncode=77))
            with self.assertRaises(SystemExit):
                verify_test_results(build, True, True, 1, parser)

    def test_recent_regressions_are_mandatory(self) -> None:
        """Prevent omission of the recent product-scope correctness regressions."""
        self.assertTrue({
            "HDR and wide-gamut presentation references", "Descriptive metadata carrier integrity",
            "Original-resolution crop and geometry fidelity", "Bounded APNG container timing",
            "Mutable pixel storage and snapshots",
            "Typed image conversion and thumbnail component",
            "Shared worker SDR tone mapping",
            "Release qualification evidence policy",
            "Actual application and physical display evidence policy",
        } <= CORE_TESTS)
        self.assertIn("Consumer HDR crop and selected-frame export", GTK_TESTS)
        self.assertIn("GTK canvas pixel presentation and lifecycle", GTK_TESTS)


if __name__ == "__main__":
    unittest.main()
