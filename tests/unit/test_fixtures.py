"""Exercise the fixture contract, integrity, numerical oracle and acquisition policy."""

import copy
import json
import struct
import sys
import tempfile
import unittest
from unittest.mock import patch
from pathlib import Path

sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "support"))
from fixture_catalog import (  # noqa: E402
    CATALOG, FORMATS, compare_pixels, digest, load_catalog, malformed_variants,
    read_verified, safe_path, verify_catalog, verify_observation,
)
from reference_images import SOURCES, load_sources, manage, read_pinned  # noqa: E402
from make_extended_fixtures import generate, large_png, targeted_negatives
from fixture_qualification import (  # noqa: E402
    check_required_contract, require_coverage, verify_report,
)
from import_references import import_case, integrate  # noqa: E402
from encoded_identity import (
    REQUIRED_ENCODED_PROPERTIES, verify_format, verify_required_variant,
)
from texture_references import decode_dds_half
from validate_encodings import verify_encoded_metadata


class FixtureTests(unittest.TestCase):
    """Exercise the complete frozen inventory and protect test-oracle integrity."""

    def test_fixture_inventory(self) -> None:
        """Verify each encoded image and every selection independently by identity."""
        catalog = load_catalog()
        self.assertEqual(catalog["formats"], list(FORMATS))
        for case in catalog["cases"]:
            with self.subTest(fixture=case["id"]):
                read_verified(CATALOG.parent, case["image"])
                for reference in case["references"]:
                    data = read_verified(CATALOG.parent, reference["artifact"])
                    compare_pixels(data, data, reference["layout"], 0, 0)
        if catalog["missing_baselines"] or catalog["pending_requirements"]:
            with self.assertRaisesRegex(ValueError, "Incomplete fixture coverage"):
                verify_catalog(require_all=True)
        else:
            verify_catalog(require_all=True)

    def test_catalog_rejects_invalid_contract(self) -> None:
        """Reject hidden gaps, duplicate cases, missing frames and unsafe paths."""
        original = load_catalog()
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "catalog.json"
            for mutation in ("duplicate", "gap", "path", "frame", "tolerance"):
                catalog = copy.deepcopy(original)
                if mutation == "duplicate":
                    catalog["cases"].append(catalog["cases"][0])
                elif mutation == "gap":
                    catalog["missing_baselines"]["JPEG"] = "Spurious gap"
                elif mutation == "path":
                    catalog["cases"][0]["image"]["path"] = "../outside"
                elif mutation == "frame":
                    next(case for case in catalog["cases"]
                         if case["expected"]["frame_count"] > 1)["references"].pop()
                else:
                    catalog["cases"][0]["references"][0]["max_error"] = -1
                path.write_text(json.dumps(catalog), encoding="utf-8")
                with self.subTest(mutation=mutation), self.assertRaises(ValueError):
                    load_catalog(path)

    def test_pixel_differences(self) -> None:
        """Reject mismatches, size changes, nonfinite values and lost HDR headroom."""
        reference = bytes((10, 20, 30, 255))
        self.assertEqual(compare_pixels(reference, reference, "RGBA8", 0, 0), (0, 0))
        self.assertEqual(compare_pixels(bytes((11, 20, 30, 255)), reference,
                                        "RGBA8", 1, 0.25), (1, 0.25))
        for actual, layout, expected in (
            (b"\0", "RGBA8", reference),
            (bytes((0, 20, 30, 255)), "RGBA8", reference),
            (struct.pack("<3f", 1, 0.5, 0.25), "RGBF32LE",
             struct.pack("<3f", 4, 0.5, 0.25)),
            (struct.pack("<3f", float("nan"), 0, 0), "RGBF32LE",
             struct.pack("<3f", 0, 0, 0)),
        ):
            with self.subTest(layout=layout), self.assertRaises(ValueError):
                compare_pixels(actual, expected, layout, 0, 0)

    def test_observation_contract(self) -> None:
        """Reject omitted metadata and nonexistent frame selections."""
        case = load_catalog()["cases"][0]
        pixels = read_verified(CATALOG.parent, case["references"][0]["artifact"])
        metadata = {**case["expected"], "format": case["format"]}
        verify_observation(CATALOG.parent, case, metadata, pixels, layout="RGBA8")
        with self.assertRaises(ValueError):
            verify_observation(CATALOG.parent, case, {}, pixels, layout="RGBA8")
        with self.assertRaises(ValueError):
            verify_observation(CATALOG.parent, case, metadata, pixels,
                frame_index=9, layout="RGBA8")

    def test_malformed_variants(self) -> None:
        """Create bounded corrupt candidates without changing the source."""
        data = b"abcdef0123456789"
        cases = malformed_variants(data)
        self.assertEqual(cases["empty"], b"")
        self.assertEqual(cases["truncated-middle"], data[:8])
        self.assertEqual(cases["invalid-signature"], b"\0" * 16)
        self.assertTrue(all(len(payload) <= len(data) for payload in cases.values()))

    def test_large_pattern(self) -> None:
        """Verify the incremental PNG header and reject unbounded dimensions."""
        data = large_png(64, 48)
        self.assertEqual(data[:8], b"\x89PNG\r\n\x1a\n")
        self.assertEqual(struct.unpack(">2I", data[16:24]), (64, 48))
        self.assertEqual(data, large_png(64, 48))
        with self.assertRaises(ValueError):
            large_png(100000, 48)

    def test_checksum_and_path_rejection(self) -> None:
        """Reject modified files, incorrect sizes, path traversal and symlinks."""
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            data = b"test fixture"
            (root / "sample.bin").write_bytes(data)
            artifact = {"path": "sample.bin", "size": len(data), "sha256": digest(data)}
            self.assertEqual(read_verified(root, artifact), data)
            (root / "sample.bin").write_bytes(b"x" * len(data))
            with self.assertRaises(ValueError):
                read_verified(root, artifact)
            (root / "link.bin").symlink_to(root / "sample.bin")
            for name in ("../sample.bin", "/tmp/sample.bin", "link.bin", "a//b"):
                with self.subTest(path=name), self.assertRaises(ValueError):
                    safe_path(root, name)

    def test_reference_acquisition(self) -> None:
        """Import a pinned sample and reject absent or changed assets."""
        load_sources(SOURCES)
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            local = root / "local"
            local.mkdir()
            cache = root / "cache"
            data = b"synthetic external asset for testing the transport"
            (local / "sample.bin").write_bytes(data)
            entry = {"id": "example", "format": "PNG",
                "url": "https://example.com/sample",
                     "revision": "test revision", "license": "test license",
                     "license_url": "https://example.com/license",
                         "attribution": "test creator",
                     "review_note": "Synthetic transport test only",
                     "artifact": {"path": "sample.bin", "size": len(data),
                                  "sha256": digest(data)}}
            manifest = root / "sources.json"
            manifest.write_text(json.dumps({"version": 1, "approved": [entry]}))
            self.assertEqual(manage(manifest, cache, fetch=True, local=local), 1)
            self.assertEqual(manage(manifest, cache), 1)
            (cache / "sample.bin").write_bytes(b"wrong")
            with self.assertRaises(ValueError):
                manage(manifest, cache)
            entry["license"] = ""
            manifest.write_text(json.dumps({"version": 1, "approved": [entry]}))
            with self.assertRaises(ValueError):
                load_sources(manifest)
            manifest.write_text(json.dumps({"version": 1, "approved": []}))
            with self.assertRaises(ValueError):
                manage(manifest, cache)


    def test_strict_coverage_cannot_be_relabeled(self) -> None:
        """Reject an unchanged corpus after removing textual pending descriptions."""
        import shutil

        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory) / "fixtures"
            shutil.copytree(CATALOG.parent, root)
            path = root / "catalog.json"
            catalog = load_catalog(path)
            catalog["pending_requirements"] = {}
            for case in catalog["cases"]:
                case["reference_basis"] = "claimed complete"
            path.write_text(json.dumps(catalog))
            with self.assertRaisesRegex(ValueError, "Missing cases="):
                require_coverage(path, root / "sources.json")
            # Even with updated hashes and unchanged ID, a basic PSD is not layered.
            cases = {case["id"]: case for case in catalog["cases"]}
            layered = cases["psd-layered"]
            data = read_verified(root, cases["psd-composite"]["image"])
            (root / layered["image"]["path"]).write_bytes(data)
            layered["image"].update(size=len(data), sha256=digest(data))
            path.write_text(json.dumps(catalog))
            with self.assertRaisesRegex(ValueError, "encoded variant differs"):
                require_coverage(path, root / "sources.json")

    def test_approved_external_identity(self) -> None:
        """Require approved IDs to represent verified external artifacts, not substitutes."""
        import shutil

        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory) / "fixtures"
            shutil.copytree(CATALOG.parent, root)
            path = root / "catalog.json"
            manifest = root / "sources.json"
            catalog = load_catalog(path)
            sources = load_sources(manifest)
            entry = next(item for item in sources["approved"]
                         if item["id"] == "raw-sony-dsc-f828-srf")
            original = next(case for case in catalog["cases"]
                            if case["id"] == "raw-synthetic-dng")
            case = copy.deepcopy(original)
            case["id"] = entry["id"]
            for artifact in (case["image"], case["references"][0]["artifact"]):
                source = root / artifact["path"]
                target = source.with_name("substitute-" + source.name)
                shutil.copyfile(source, target)
                artifact["path"] = target.relative_to(root).as_posix()
            catalog["cases"].append(case)
            path.write_text(json.dumps(catalog))
            verify_catalog(path)
            with self.assertRaisesRegex(ValueError, "Approved asset must be external"):
                require_coverage(path, manifest)

            case["source"] = "external"
            case.pop("generator")
            case["provenance"] = {key: entry[key] for key in (
                "url", "revision", "license", "attribution", "license_url", "review_note",
                "make", "model", "raw_format", "provenance_url", "checksum_url")}
            path.write_text(json.dumps(catalog))
            with self.assertRaisesRegex(ValueError, "Approved image differs"):
                require_coverage(path, manifest)

            # Use a test-only approval to exercise the remaining identity rules.
            # The real manifest and original frozen files are never modified.
            approved = entry["artifact"] = {**case["image"]}
            for field, value in (("path", "wrong.dng"), ("sha256", "0" * 64),
                                 ("size", approved["size"] + 1)):
                with self.subTest(field=field):
                    entry["artifact"] = {**approved, field: value}
                    manifest.write_text(json.dumps(sources))
                    with self.assertRaisesRegex(ValueError, "Approved image differs"):
                        require_coverage(path, manifest)
            entry["artifact"] = {"path": approved["path"], "sha256": approved["sha256"],
                                 "max_size": approved["size"] - 1}
            manifest.write_text(json.dumps(sources))
            with self.assertRaisesRegex(ValueError, "Approved image differs"):
                require_coverage(path, manifest)
            entry["artifact"]["max_size"] = approved["size"]
            manifest.write_text(json.dumps(sources))
            case["format"] = "TIFF"
            path.write_text(json.dumps(catalog))
            with self.assertRaisesRegex(ValueError, "matching approval"):
                require_coverage(path, manifest)
            case["format"] = "Camera RAW"
            for field in ("model", "provenance_url", "checksum_url", "license"):
                with self.subTest(field=field):
                    case["provenance"][field] = "Incorrect"
                    path.write_text(json.dumps(catalog))
                    with self.assertRaisesRegex(ValueError, "provenance"):
                        require_coverage(path, manifest)
                    case["provenance"][field] = entry[field]
            path.write_text(json.dumps(catalog))
            # A verified test-only external entry is counted; all other gaps remain.
            with self.assertRaisesRegex(ValueError, "approved assets not integrated=") as error:
                require_coverage(path, manifest)
            missing = str(error.exception).split("approved assets not integrated=")[1]
            self.assertNotIn(case["id"], missing)

    def test_validation_evidence(self) -> None:
        """Match every case and selection; reject absent, skipped or stale evidence."""
        catalog = load_catalog()
        # Synthetic records test the report matcher, not actual codec validation.
        records = []
        for case in catalog["cases"]:
            for ref in case["references"]:
                metadata = {**case["expected"], "format": case["format"],
                            **REQUIRED_ENCODED_PROPERTIES.get(case["id"], {})}
                if "srgb_reference" in ref:
                    metadata["srgb_comparison"] = {
                        "reference_sha256": ref["srgb_reference"]["sha256"]}
                records.append({"id": case["id"], "image_index": ref["image_index"],
                                "frame_index": ref["frame_index"], "status": "passed",
                                "layout": ref["layout"], "metadata": metadata,
                                "decoder": {"name": "synthetic test", "version": "1"},
                                "image_sha256": case["image"]["sha256"],
                                "reference_sha256": ref["artifact"]["sha256"],
                                "actual_sha256": ref["artifact"]["sha256"],
                                "max_error": 0, "mean_error": 0})
        report = {"version": 1, "catalog_sha256": digest(CATALOG.read_bytes()),
                  "results": records}
        verify_report(CATALOG, report)
        for mutation in ("missing", "duplicate", "skip", "changed", "tolerance", "metadata"):
            broken = copy.deepcopy(report)
            if mutation == "missing":
                broken["results"].pop()
            elif mutation == "duplicate":
                broken["results"].append(broken["results"][0])
            elif mutation == "skip":
                broken["results"][0]["status"] = "skipped"
            elif mutation == "changed":
                broken["catalog_sha256"] = "0" * 64
            elif mutation == "tolerance":
                broken["results"][0]["max_error"] = 999999
            else:
                next(item for item in broken["results"] if item["metadata"])["metadata"] = {}
            with self.subTest(mutation=mutation), self.assertRaises(ValueError):
                verify_report(CATALOG, broken)

    def test_required_encoded_variants(self) -> None:
        """Reject ordinary encodings substituted for the five required variants."""
        cases = {case["id"]: case for case in load_catalog()["cases"]}
        alternatives = {"psd-layered": "psd-composite", "psb-layered": "psb-composite",
                        "ktx2-zlib": "ktx2-rgba", "dds-bc3-alpha": "dds-bc1",
                        "png-interlaced": "png-gray-odd"}
        for identity, ordinary in alternatives.items():
            case = cases[identity]
            path = CATALOG.parent / case["image"]["path"]
            with self.subTest(identity=identity):
                self.assertEqual(verify_required_variant(path, case),
                                 REQUIRED_ENCODED_PROPERTIES[identity])
                with self.assertRaisesRegex(ValueError, "encoded variant differs"):
                    ordinary_path = CATALOG.parent / cases[ordinary]["image"]["path"]
                    verify_required_variant(ordinary_path, case)
                # Reject truncated headers, including an incomplete layer info section.
                with tempfile.TemporaryDirectory() as directory:
                    truncated = Path(directory) / "truncated"
                    truncated.write_bytes(path.read_bytes()[:28])
                    with self.assertRaises(ValueError):
                        verify_required_variant(truncated, case)

    def test_variant_evidence_is_required(self) -> None:
        """Require encoded variant observations in each actual report."""
        from unittest.mock import patch

        for case in load_catalog()["cases"]:
            properties = REQUIRED_ENCODED_PROPERTIES.get(case["id"])
            if properties is None:
                continue
            ref = case["references"][0]
            record = {"id": case["id"], "image_index": 0, "frame_index": 0,
                      "status": "passed", "layout": ref["layout"],
                      "metadata": {**case["expected"], "format": case["format"],
                                   **properties},
                      "decoder": {"name": "synthetic test", "version": "1"},
                      "image_sha256": case["image"]["sha256"],
                      "reference_sha256": ref["artifact"]["sha256"],
                      "actual_sha256": ref["artifact"]["sha256"],
                      "max_error": 0, "mean_error": 0}
            report = {"version": 1, "catalog_sha256": digest(CATALOG.read_bytes()),
                      "results": [record]}
            with self.subTest(identity=case["id"]), patch(
                    "fixture_qualification.load_catalog",
                    return_value={"cases": [case]}):
                verify_report(CATALOG, report)
                for field, value in properties.items():
                    record["metadata"].pop(field)
                    with self.assertRaisesRegex(ValueError, "variant evidence"):
                        verify_report(CATALOG, report)
                    record["metadata"][field] = "incorrect"
                    with self.assertRaisesRegex(ValueError, "variant evidence"):
                        verify_report(CATALOG, report)
                    record["metadata"][field] = value

    def test_external_raw_unknown_metadata(self) -> None:
        """Separate unknown sensor metadata from known values and developed pixels."""
        from unittest.mock import patch

        source = next(case for case in load_catalog()["cases"]
                      if case["id"] == "raw-synthetic-dng")
        entry = next(entry for entry in load_sources(SOURCES)["approved"]
                     if entry["format"] == "Camera RAW")
        payload = read_verified(CATALOG.parent, source["image"])
        pixels = read_verified(CATALOG.parent, source["references"][0]["artifact"])
        entry = copy.deepcopy(entry)
        entry["artifact"] = {"path": "external.dng", "size": len(payload),
                             "sha256": digest(payload)}
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            cache = root / "cache"
            cache.mkdir()
            (cache / "external.dng").write_bytes(payload)
            for known in (False, True):
                if known:
                    entry.update(source_bit_depth=14, source_orientation=6)
                output = root / str(known)
                output.mkdir()
                with (patch("import_references.develop_raw",
                            return_value=(128, 128, pixels)),
                      patch("import_references.libraw_version", return_value="test")):
                    case = import_case(output, cache, entry)
                expected = case["expected"]
                self.assertEqual(expected["bit_depth"], 14 if known else None)
                self.assertEqual(expected["orientation"], 6 if known else None)
                metadata = {**expected, "format": "Camera RAW", "bit_depth": 14,
                            "orientation": 6}
                verify_observation(output, case, metadata, pixels, layout="RGBA8")
                metadata["orientation"] = 1
                if known:
                    with self.assertRaisesRegex(ValueError, "orientation"):
                        verify_observation(output, case, metadata, pixels,
                                           layout="RGBA8")
                    metadata.update(orientation=6, bit_depth=12)
                    with self.assertRaisesRegex(ValueError, "bit_depth"):
                        verify_observation(output, case, metadata, pixels,
                                           layout="RGBA8")
                    metadata["bit_depth"] = 14
                else:
                    verify_observation(output, case, metadata, pixels, layout="RGBA8")
                    metadata.pop("orientation")
                    metadata.pop("bit_depth")
                    verify_observation(output, case, metadata, pixels, layout="RGBA8")
                metadata["width_px"] = 1
                with self.assertRaisesRegex(ValueError, "width_px"):
                    verify_observation(output, case, metadata, pixels, layout="RGBA8")
                catalog = load_catalog()
                catalog["cases"].append(case)
                path = output / "catalog.json"
                path.write_text(json.dumps(catalog))
                load_catalog(path)
            # A synthetic RAW fixture must retain known source metadata.
            catalog = load_catalog()
            raw = next(case for case in catalog["cases"] if case["id"] == source["id"])
            for field in ("bit_depth", "orientation"):
                original = raw["expected"][field]
                raw["expected"][field] = None
                path.write_text(json.dumps(catalog))
                with self.assertRaisesRegex(ValueError, field):
                    load_catalog(path)
                raw["expected"][field] = original

    def test_layout_and_channel_tolerance(self) -> None:
        """Require the observed pixel layout and enforce channel-specific limits."""
        case = load_catalog()["cases"][0]
        pixels = read_verified(CATALOG.parent, case["references"][0]["artifact"])
        metadata = {**case["expected"], "format": case["format"]}
        with self.assertRaisesRegex(ValueError, "layout"):
            verify_observation(CATALOG.parent, case, metadata, pixels, layout="RGBA16LE")
        with self.assertRaisesRegex(ValueError, "channel 3"):
            compare_pixels(b"\x00\x00\x00\x01", bytes(4), "RGBA8", 2, 1,
                           channel_max_errors=[2, 2, 2, 0])

    def test_pinned_bound_and_import(self) -> None:
        """Import a hash-pinned image and reviewed pixel oracle into a separate corpus."""
        case = load_catalog()["cases"][0]
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            cache = root / "cache"
            cache.mkdir()
            image = read_verified(CATALOG.parent, case["image"])
            pixels = read_verified(CATALOG.parent, case["references"][0]["artifact"])
            (cache / "external.jpg").write_bytes(image)
            (cache / "reference.bin").write_bytes(pixels)
            ref = copy.deepcopy(case["references"][0])
            ref["artifact"]["path"] = "reference.bin"
            entry = {"id": "external-test", "format": "JPEG", "url": "https://example.com/a",
                     "revision": "test", "license": "test", "attribution": "test author",
                     "license_url": "https://example.com/license", "review_note": "test only",
                     "artifact": {"path": "external.jpg", "max_size": len(image) + 1,
                                  "sha256": digest(image)}, "expected": case["expected"],
                     "references": [ref], "reference_basis": "test source pattern"}
            manifest = root / "sources.json"
            manifest.write_text(json.dumps({"version": 1, "approved": [entry]}))
            self.assertEqual(read_pinned(cache, entry["artifact"]), image)
            merged = integrate(CATALOG, manifest, cache, root / "merged")
            imported = merged["cases"][-1]
            self.assertEqual(imported["id"], "external-test")
            self.assertEqual(imported["image"]["size"], len(image))
            self.assertEqual(imported["references"][0]["artifact"]["sha256"], digest(pixels))
            with self.assertRaises(ValueError):
                read_pinned(cache, {**entry["artifact"], "max_size": 1})

    def test_bundled_reference_cache_and_merge(self) -> None:
        """Seed a cache offline and merge exact bundled references without duplication."""
        import shutil

        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            source = root / "source"
            shutil.copytree(CATALOG.parent, source)
            manifest = source / "sources.json"
            entries = load_sources(manifest)["approved"]
            bundled = [entry for entry in entries if entry.get("bundled")]
            self.assertTrue(bundled)
            manifest.write_text(json.dumps({"version": 1, "approved": bundled}))
            cache = root / "cache"
            self.assertEqual(manage(manifest, cache, fetch=True), len(bundled))
            self.assertEqual(manage(manifest, cache), len(bundled))
            merged = integrate(source / "catalog.json", manifest, cache, root / "merged")
            self.assertEqual(len(merged["cases"]), len(load_catalog()["cases"]))
            generated = load_catalog(source / "catalog.json")
            generated["cases"] = [case for case in generated["cases"]
                                  if case["source"] == "generated"]
            generated_path = source / "generated.json"
            generated_path.write_text(json.dumps(generated))
            imported = integrate(generated_path, manifest, cache, root / "imported")
            self.assertEqual(len(imported["cases"]), len(merged["cases"]))
            # Remove a numerical oracle from the cache; verification must fail.
            (cache / bundled[0]["references"][0]["artifact"]["path"]).unlink()
            with self.assertRaises(OSError):
                manage(manifest, cache)

    def test_required_variant_contracts(self) -> None:
        """Reject relabeled HDR, animation and precision contracts."""
        for case in load_catalog()["cases"]:
            check_required_contract(case)
        original = next(case for case in load_catalog()["cases"] if case["id"] == "avif-pq")
        for key, value in (("format", "JPEG"), ("transfer", "sRGB"),
                           ("bit_depth", 8), ("dynamic_range", "SDR")):
            case = copy.deepcopy(original)
            if key == "format":
                case[key] = value
            else:
                case["expected"][key] = value
            with self.subTest(key=key), self.assertRaises(ValueError):
                check_required_contract(case)

    def test_encoded_identity(self) -> None:
        """Distinguish actual container signatures even when pixel data matches."""
        cases = {case["id"]: case for case in load_catalog()["cases"]}
        for identity, wrong in (("bmp-rgb", "JPEG"), ("pgm-p5", "PPM"),
                                ("j2k-lossless", "JPEG 2000"), ("psb-composite", "PSD"),
                                ("avif-sdr", "HEIF"), ("svgz-rectangles", "SVG")):
            path = CATALOG.parent / cases[identity]["image"]["path"]
            with self.subTest(identity=identity), self.assertRaises(ValueError):
                verify_format(path, wrong)

    def test_encoded_metadata_contract(self) -> None:
        """Reject source metadata mismatches using a controlled decoder observation."""
        from types import SimpleNamespace
        from unittest.mock import MagicMock, patch

        case = next(case for case in load_catalog()["cases"]
                    if case["id"] == "jpeg-orientation-odd")
        ref = case["references"][0]
        path = CATALOG.parent / case["image"]["path"]
        image = MagicMock()
        image.__enter__.return_value = image
        image.format = "JPEG"
        image.bits = 8
        image.has_transparency_data = False
        image.getexif.return_value = {274: 6}
        # Keep offline integrity tests standard-library-only; the independent
        # decoder suite separately exercises the actual Pillow implementation.
        pillow = SimpleNamespace(Image=SimpleNamespace(open=lambda path: image))
        with patch.dict(sys.modules, {"PIL": pillow}):
            self.assertEqual(verify_encoded_metadata(path, case, ref, CATALOG.parent)[
                "orientation"], 6)
            for field, value in (("orientation", 1), ("bit_depth", 16), ("has_alpha", True)):
                changed = copy.deepcopy(case)
                changed["expected"][field] = value
                with self.subTest(field=field), self.assertRaisesRegex(ValueError, field):
                    verify_encoded_metadata(path, changed, ref, CATALOG.parent)

    def test_dds_half_reference(self) -> None:
        """Preserve extended float values and reject invalid geometry or DXGI codes."""
        case = next(case for case in load_catalog()["cases"] if case["id"] == "dds-float")
        ref = case["references"][0]
        path = CATALOG.parent / case["image"]["path"]
        actual = decode_dds_half(path, ref)
        self.assertEqual(actual, read_verified(CATALOG.parent, ref["artifact"]))
        self.assertGreater(max(value[0] for value in struct.iter_unpack("<f", actual)), 1)
        with tempfile.TemporaryDirectory() as directory:
            bad = Path(directory) / "bad.dds"
            for offset in (16, 20, 128, 140):
                data = bytearray(path.read_bytes())
                struct.pack_into("<I", data, offset, 0)
                bad.write_bytes(data)
                with self.subTest(offset=offset), self.assertRaises(ValueError):
                    decode_dds_half(bad, ref)
            bad.write_bytes(path.read_bytes()[:-1])
            with self.assertRaises(ValueError):
                decode_dds_half(bad, ref)

    def test_extended_catalog_selection(self) -> None:
        """Use the supplied catalog root rather than the frozen source tree."""
        from unittest.mock import patch

        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            catalog = root / "catalog.json"
            data = b"alternative fixture data"
            (root / "image.bin").write_bytes(data)
            case = {"id": "alternative", "image": {"path": "image.bin",
                    "size": len(data), "sha256": digest(data)}}
            output = root / "output"
            output.mkdir()
            with (patch("make_extended_fixtures.verify_catalog",
                        return_value={"cases": [case]}) as verify,
                  patch("make_extended_fixtures.performance_fixtures", return_value=[])):
                manifest = generate(output, catalog)
            verify.assert_called_once_with(catalog)
            item = next(item for item in manifest["negative_candidates"]
                        if item["source_id"] == "alternative" and
                        item["variant"] == "truncated-middle")
            self.assertEqual((output / item["path"]).read_bytes(), data[:len(data) // 2])

    def test_target_generation_skips_existing_variants(self) -> None:
        """A completed variant inventory must not invoke unrelated encoders again."""
        from modern_fixtures import generate_modern
        from viewing_fixtures import generate_viewing

        identities = ("heif-pq", "heif-hlg", "heif-hevc", "ktx2-float",
                      "heif-hevc-collection", "jxl-animation", "astc-odd")
        catalog = {"cases": [{"id": identity} for identity in identities]}
        original = copy.deepcopy(catalog)
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            with patch("modern_fixtures.run") as modern, patch("viewing_fixtures.run") as viewing:
                generate_modern(root, catalog, full=True, target_only=True)
                generate_viewing(root, catalog, full=True, target_only=True)
                modern.assert_not_called()
                viewing.assert_not_called()
            self.assertEqual(catalog, original)
            self.assertEqual(list(root.iterdir()), [])

    def test_target_generation_failure_cleanup(self) -> None:
        """A failed encoder must not overwrite the original or leave a completed corpus."""
        from make_fixtures import main

        before = CATALOG.read_bytes()
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory) / "completed"
            with patch("modern_fixtures.generate_modern", side_effect=ValueError("encoder failed")):
                with patch.object(sys, "argv", ["make_fixtures.py", str(root),
                                               "--complete-from", str(CATALOG)]):
                    with self.assertRaises(SystemExit) as result:
                        main()
            self.assertEqual(result.exception.code, 1)
            self.assertFalse(root.exists())
        self.assertEqual(CATALOG.read_bytes(), before)
        verify_catalog(CATALOG)

    def test_targeted_negatives(self) -> None:
        """Check deterministic, bounded malformed cases with explicit expectations."""
        negatives = targeted_negatives()
        self.assertEqual(negatives, targeted_negatives())
        self.assertEqual(struct.unpack(">I", negatives["png-zero-width.png"][0][16:20])[0], 0)
        self.assertTrue(all(data and expectation and len(data) < 65536
                            for data, expectation in negatives.values()))


if __name__ == "__main__":
    unittest.main()
