"""Verify the release gate cannot accept missing, duplicate or skipped tests."""

import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET
import unittest
from unittest.mock import patch
from pathlib import Path

sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).resolve().parent / "release"))
from check_qualification import (  # noqa: E402
    ALLOWED_EXPORTS, REQUIRED_TESTS, NATIVE_FORMATS, catalog_plan, require_frozen_corpus, require_pinned_sources,
    measure_sdr_preparation, verify_installed_raster_measurements, verify_catalog_results, verify_concurrent_hdr_measurements, verify_exports, verify_gir,
    verify_binding, verify_results,
)
from prepare_gir import CORE, NAMESPACES, READ_ONLY, prepare  # noqa: E402
import run_isolated  # noqa: E402


class QualificationTests(unittest.TestCase):
    """Exercise positive and negative foundation qualification inventories."""

    def setUp(self) -> None:
        """Prepare independent registered tests and successful result records."""
        self.registration = [{"name": name} for name in REQUIRED_TESTS]
        self.results = [
            dict(name=name, result="OK", returncode=0) for name in REQUIRED_TESTS
        ]
        maximum = next(entry for entry in self.results
                       if entry["name"] == "ImageView maximum raster sandbox rendering")
        maximum["stdout"] = ("Maximum raster load and render: 120000 us\n"
                             "Maximum raster consumer peak RSS: 512 kB\n")
        for name, transfer in (("ImageView large HDR sandbox rendering", "pq"),
                               ("ImageView large HLG sandbox rendering", "hlg")):
            hdr = next(entry for entry in self.results if entry["name"] == name)
            hdr["stdout"] = (f"Large HDR {transfer} load and render: 120000 us\n"
                             f"Large HDR {transfer} consumer peak RSS: 512 kB\n")

    def test_complete(self) -> None:
        """Accept only an exact complete passing inventory."""
        verify_results(self.registration, self.results)

    def test_qualified_name(self) -> None:
        """Accept the exact Meson project and suite prefix, not arbitrary suffixes."""
        name = REQUIRED_TESTS[0]
        self.results[0]["name"] = f"majoris-image:unit / {name}"
        verify_results(self.registration, self.results)
        self.results[0]["name"] = f"another-project:unit / {name}"
        with self.assertRaises(ValueError):
            verify_results(self.registration, self.results)

    def test_missing_and_duplicate(self) -> None:
        """Reject missing registrations, missing results and duplicates."""
        for registrations, results in (
            (self.registration[1:], self.results),
            (self.registration, self.results[1:]),
            (self.registration, self.results + self.results[:1]),
            (self.registration + self.registration[:1], self.results),
        ):
            with self.subTest(registrations=len(registrations), results=len(results)):
                with self.assertRaises(ValueError):
                    verify_results(registrations, results)

    def test_additional_inventory_identity(self) -> None:
        """Reject equal-sized but mismatched inventories, including new suites."""
        self.registration.append({"name": "Additional test",
            "suite": ["majoris-image:extended"]})
        self.results.append(dict(name="Unrelated test", result="OK", returncode=0))
        with self.assertRaises(ValueError):
            verify_results(self.registration, self.results)
        self.results[-1]["name"] = "majoris-image:extended / Additional test"
        verify_results(self.registration, self.results)

    def test_maximum_raster_required(self) -> None:
        """Reject omitted maximum-raster qualification and invalid resource observations."""
        name = "ImageView maximum raster sandbox rendering"
        registrations = [entry for entry in self.registration if entry["name"] != name]
        results = [entry for entry in self.results if entry["name"] != name]
        with self.assertRaisesRegex(ValueError, "Mandatory registrations missing"):
            verify_results(registrations, results)
        maximum = next(entry for entry in self.results if entry["name"] == name)
        maximum["name"] = f"majoris-image:integration / {name}"
        verify_results(self.registration, self.results)
        output = maximum["stdout"]
        for invalid in ("", None, output.splitlines()[0],
                        output.replace("120000 us", "0 us"),
                        output.replace("512 kB", "-1 kB"), output + output):
            with self.subTest(output=invalid), self.assertRaises(ValueError):
                maximum["stdout"] = invalid
                verify_results(self.registration, self.results)

    def test_large_hdr_required(self) -> None:
        """Reject missing PQ/HLG observations and invalid HDR measurement evidence."""
        for name, transfer in (("ImageView large HDR sandbox rendering", "pq"),
                               ("ImageView large HLG sandbox rendering", "hlg")):
            hdr = next(entry for entry in self.results if entry["name"] == name)
            output = hdr["stdout"]
            for invalid in ("", output.replace("120000 us", "0 us"),
                            output.replace(f"Large HDR {transfer}", "Unexpected"),
                            output.replace("512 kB", "0 kB"), output + output):
                with self.subTest(name=name, output=invalid), self.assertRaises(ValueError):
                    hdr["stdout"] = invalid
                    verify_results(self.registration, self.results)
            hdr["stdout"] = output
            verify_results(self.registration, self.results)

    def test_nonpassing(self) -> None:
        """Reject skipped, failed, timed-out or inconsistent test records."""
        for status, code in (("SKIP", 77), ("FAIL", 1), ("TIMEOUT", -9), ("OK", 1)):
            with self.subTest(status=status, code=code):
                self.results[0].update(result=status, returncode=code)
                with self.assertRaises(ValueError):
                    verify_results(self.registration, self.results)


class CorpusQualificationTests(unittest.TestCase):
    """Exercise the complete installed-corpus plan and fail-closed evidence checks."""

    def test_catalog_plan(self) -> None:
        """Plan every canonical selection with its native format and normalized loops."""
        import json
        from fixture_catalog import CATALOG, FORMATS

        catalog = json.loads(CATALOG.read_text())
        rows = [row.split("\t") for row in catalog_plan(CATALOG)]
        self.assertEqual(len(rows), sum(len(case["references"]) for case in catalog["cases"]))
        self.assertEqual(set(NATIVE_FORMATS), set(FORMATS))
        self.assertEqual(len(NATIVE_FORMATS), len(FORMATS))
        self.assertEqual({int(row[4]) for row in rows}, set(range(37)))
        by_selection = {(row[0], row[2]): row for row in rows}
        gif = by_selection[("gif-disposal", "1")]
        self.assertEqual(gif[10:], ["160", "3"])
        self.assertEqual(gif[3], "3")
        self.assertEqual(by_selection[("png-pq16", "0")][9], "1")
        self.assertEqual(by_selection[("raw-synthetic-dng", "0")][7], "16")
        self.assertEqual(by_selection[("jpeg-baseline", "0")][4], "1")

    def test_catalog_results(self) -> None:
        """Require exact selection identity, order and multiplicity from the real consumer."""
        rows = ["first\t/path/a\t0", "second\t/path/b\t1"]
        output = "PASS catalog first 0\nElapsed first 0: 12 ms\nPASS catalog second 1\n"
        verify_catalog_results(rows, output)
        for bad in ("PASS catalog first 0\n", output + "PASS catalog second 1\n",
                    output.replace("second 1", "second 0"),
                    "PASS catalog second 1\nPASS catalog first 0\n"):
            with self.assertRaises(ValueError):
                verify_catalog_results(rows, bad)

    def test_concurrent_hdr_measurements(self) -> None:
        """Reject absent, nonpositive, duplicate or incorrectly labeled measurements."""
        output = "Concurrent HDR elapsed: 120000 us\nPeak concurrent HDR consumer RSS: 512 kB\n"
        verify_concurrent_hdr_measurements(output)
        for invalid in (output.splitlines()[0], output.splitlines()[1],
                        output.replace("120000 us", "0 us"),
                        output.replace("120000 us", "120000 ms"),
                        output.replace("512 kB", "-1 kB"), output + output):
            with self.subTest(output=invalid), self.assertRaises(ValueError):
                verify_concurrent_hdr_measurements(invalid)

    def test_installed_maximum_sdr_measurement(self) -> None:
        """Require an installed maximum raster presentation and valid timing and RSS evidence."""
        output = ("Maximum SDR rendered pixel: PASS\nPASS catalog maximum-sdr 0\n"
                  "Elapsed maximum-sdr 0: 120.1 ms\nPeak consumer RSS: 512 kB\n")
        with tempfile.TemporaryDirectory() as directory:
            work = Path(directory)
            for invalid in ('', output.replace("120.1 ms", "0.0 ms"),
                            output.replace("Maximum SDR rendered pixel: PASS\n", ""),
                            output.replace("Maximum SDR rendered pixel: PASS", "Maximum SDR rendered pixel: FAIL"),
                            output.replace("512 kB", "0 kB"), output + output):
                with self.subTest(output=invalid), patch("check_qualification.run", return_value=invalid):
                    with self.assertRaises(ValueError):
                        measure_sdr_preparation(work / "consumer-vala", work, {})
            with patch("check_qualification.run", return_value=output) as consumer:
                measure_sdr_preparation(work / "consumer-vala", work, {})
                consumer.assert_called_once()
            plan = (work / "maximum-sdr.tsv").read_text().strip().split("\t")
            self.assertEqual(plan[2:], ["0", "1", "6", "8192", "8192", "8", "0", "0", "0", "1"])
            encoded = (work / "maximum-sdr.qoi").read_bytes()
            self.assertEqual(encoded[:14], b"qoif" + bytes((0, 0, 32, 0, 0, 0, 32, 0, 3, 0)))
            self.assertLess(len(encoded), 32 * 1024 * 1024)

    def test_installed_maximum_hdr_measurement(self) -> None:
        """Reject missing rendered pixels and invalid installed HDR observations."""
        output = ("Maximum HDR rendered pixel: PASS\n"
                  "Elapsed maximum-hdr 0: 120.1 ms\nPeak consumer RSS: 512 kB\n")
        verify_installed_raster_measurements(output, "maximum-hdr")
        for invalid in ("", output.replace("120.1 ms", "0.0 ms"),
                        output.replace("120.1 ms", "120.1 us"),
                        output.replace("maximum-hdr", "maximum-sdr"),
                        output.replace("512 kB", "0 kB"), output + output,
                        output + "Elapsed maximum-hdr 0: invalid ms\n",
                        output.replace("Maximum HDR rendered pixel: PASS\n", ""),
                        output.replace("Maximum HDR rendered pixel: PASS", "Maximum HDR rendered pixel: FAIL"),
                        output + "Maximum HDR rendered pixel: PASS\n"):
            with self.subTest(output=invalid), self.assertRaises(ValueError):
                verify_installed_raster_measurements(invalid, "maximum-hdr")

    def test_frozen_corpus_contract(self) -> None:
        """Require all frozen cases and preserve their original reference tolerances."""
        import json
        import shutil
        from fixture_catalog import CATALOG

        require_frozen_corpus(CATALOG)
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory) / "fixtures"
            shutil.copytree(CATALOG.parent, root)
            path = root / "catalog.json"
            original = json.loads(path.read_text())
            changed = json.loads(path.read_text())
            # Remove a case without removing the family from the inventory.
            changed["cases"] = [case for case in changed["cases"]
                                if case["id"] != "jpeg-baseline"]
            path.write_text(json.dumps(changed))
            with self.assertRaisesRegex(ValueError, "frozen cases"):
                require_frozen_corpus(path)
            original["cases"][0]["references"][0]["max_error"] += 1
            path.write_text(json.dumps(original))
            with self.assertRaisesRegex(ValueError, "frozen cases"):
                require_frozen_corpus(path)

    def test_pinned_manifest(self) -> None:
        """An external manifest cannot delete or replace a reviewed camera source."""
        import json
        from reference_images import SOURCES

        require_pinned_sources(SOURCES)
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "sources.json"
            manifest = json.loads(SOURCES.read_text())
            manifest["approved"].pop(0)
            path.write_text(json.dumps(manifest))
            with self.assertRaisesRegex(ValueError, "pinned source"):
                require_pinned_sources(path)
            manifest = json.loads(SOURCES.read_text())
            manifest["approved"][0]["artifact"]["sha256"] = "0" * 64
            path.write_text(json.dumps(manifest))
            with self.assertRaisesRegex(ValueError, "pinned source"):
                require_pinned_sources(path)


class IsolatedRunnerTests(unittest.TestCase):
    """Verify the runner leaves deadline ownership to its caller."""

    def test_caller_owns_timeout(self) -> None:
        """No hidden wrapper deadline overrides the registered Meson timeout."""
        command = [sys.executable, "-c", "pass"]
        with patch.object(sys, "argv", ["run_isolated.py", *command]):
            with patch.object(run_isolated.subprocess, "run") as child:
                child.return_value = subprocess.CompletedProcess(command, 0)
                self.assertEqual(run_isolated.main(), 0)
                args, kwargs = child.call_args
                self.assertEqual(args, (command,))
                self.assertNotIn("timeout", kwargs)
                self.assertFalse(Path(kwargs["env"]["HOME"]).exists())

    def test_child_status_and_private_home(self) -> None:
        """Preserve exit codes and remove a real child's temporary home."""
        for status in (0, 1, 77):
            with self.subTest(status=status):
                command = [sys.executable, "-c", (
                    "import os, pathlib; "
                    "home = pathlib.Path(os.environ['HOME']); "
                    "assert home.is_dir(); "
                    "print(home); "
                    f"raise SystemExit({status})"
                )]
                wrapper = Path(run_isolated.__file__).resolve()
                result = subprocess.run([sys.executable, str(wrapper), *command],
                                        capture_output=True, text=True, timeout=10,
                                        check=False)
                self.assertEqual(result.returncode, status, result.stderr)
                home = Path(result.stdout.strip())
                self.assertTrue(home.name == "home")
                self.assertFalse(home.exists())


class InstalledContractTests(unittest.TestCase):
    """Reject broken installed metadata and ABI rather than accepting fake coverage."""

    def setUp(self) -> None:
        """Construct a minimal synthetic GIR for testing the gate, not the library."""
        self.temporary = tempfile.TemporaryDirectory()
        self.addCleanup(self.temporary.cleanup)
        self.source = Path(self.temporary.name) / "raw.gir"
        self.destination = Path(self.temporary.name) / "public.gir"
        root = ET.Element(f"{{{CORE}}}repository", version="1.2")
        self.namespace = ET.SubElement(root, f"{{{CORE}}}namespace", {
            "name": "MajorisImage", "version": "0.1", "shared-library": "libmajoris-image.so.1",
            f"{{{NAMESPACES['c']}}}prefix": "Majoris",
            f"{{{NAMESPACES['c']}}}identifier-prefixes": "Majoris",
            f"{{{NAMESPACES['c']}}}symbol-prefixes": "majoris"})
        for name, properties in READ_ONLY.items():
            cls = ET.SubElement(self.namespace, f"{{{CORE}}}class", {
                "name": name,
                "parent": "Gtk.Widget" if name == "ImageView" else "GObject.Object",
                f"{{{NAMESPACES['glib']}}}type-name": name,
                f"{{{NAMESPACES['c']}}}type": name,
                f"{{{NAMESPACES['glib']}}}get-type":
                    ("image_view_get_type" if name == "ImageView" else "image_info_get_type"),
            })
            prefix = ("image_view_" if name == "ImageView"
                      else "image_info_")
            for prop in properties:
                ET.SubElement(cls, f"{{{CORE}}}property", name=prop, writable="1")
                getter = "get_" + prop.replace("-", "_")
                ET.SubElement(cls, f"{{{CORE}}}method", {
                    "name": getter, f"{{{NAMESPACES['c']}}}identifier": prefix + getter,
                })
        self.view = self.namespace.find(f"{{{CORE}}}class[@name='ImageView']")
        ET.SubElement(self.view, f"{{{CORE}}}constructor", {
            "name": "new", f"{{{NAMESPACES['c']}}}identifier": "image_view_new",
        })
        for name in ("load_async", "load_finish", "load_stream_async", "load_stream_finish",
                     "load_bytes_async", "load_bytes_finish", "select_image_async",
                     "select_image_finish", "clear", "fit_to_view", "zoom_to", "pan_by",
                     "rotate", "play", "pause", "flip_horizontal", "flip_vertical"):
            ET.SubElement(self.view, f"{{{CORE}}}method", {"name": name,
                f"{{{NAMESPACES['c']}}}identifier": "image_view_" + name})
        for name, prefix in (("ImageFormat", "image_format"), ("LoadState", "load_state"),
                             ("ImageError", "image_error")):
            node = ET.SubElement(self.namespace, f"{{{CORE}}}enumeration", {
                "name": name, f"{{{NAMESPACES['c']}}}type": name,
                f"{{{NAMESPACES['glib']}}}type-name": name,
                f"{{{NAMESPACES['glib']}}}get-type": prefix + "_get_type",
            })
            if name == "ImageError":
                node.set(f"{{{NAMESPACES['glib']}}}error-domain", "image-error-quark")
        self.tree = ET.ElementTree(root)

    def test_gir_read_only_normalization(self) -> None:
        """Correct private setters while retaining compiler-generated method identities."""
        self.tree.write(self.source)
        with self.assertRaises(ValueError):
            verify_gir(self.source)
        prepare(self.source, self.destination)
        verify_gir(self.destination)
        result = ET.parse(self.destination)
        self.assertEqual([node.attrib for node in result.iter(f"{{{CORE}}}method")],
                         [node.attrib for node in self.tree.iter(f"{{{CORE}}}method")])
        ET.SubElement(self.view, f"{{{CORE}}}property", name="unexpected", writable="1")
        self.tree.write(self.source)
        with self.assertRaises(ValueError):
            prepare(self.source, self.destination)

    def test_gir_missing_or_private_method(self) -> None:
        """Require async finish methods and reject leaked test instrumentation."""
        finish = self.view.find(f"{{{CORE}}}method[@name='load_finish']")
        self.view.remove(finish)
        self.tree.write(self.source)
        prepare(self.source, self.destination)
        with self.assertRaises(ValueError):
            verify_gir(self.destination)
        self.view.append(finish)
        ET.SubElement(self.view, f"{{{CORE}}}method", name="slot_for_test")
        self.tree.write(self.source)
        prepare(self.source, self.destination)
        with self.assertRaises(ValueError):
            verify_gir(self.destination)

    def test_gir_callable_identity_and_inventory(self) -> None:
        """Reject wrong C identifiers, missing getters and added or duplicate callables."""
        self.tree.write(self.source)
        prepare(self.source, self.destination)
        verify_gir(self.destination)
        valid = self.destination.read_bytes()
        for case in ("identifier", "extra", "duplicate", "getter", "constructor",
                     "info-constructor", "static", "non-introspectable", "record",
                     "legacy-type", "legacy-symbol", "legacy-soname", "legacy-enum",
                     "legacy-domain", "legacy-prefix"):
            with self.subTest(case=case):
                root = ET.fromstring(valid)
                namespace = root.find(f"{{{CORE}}}namespace")
                view = namespace.find(f"{{{CORE}}}class[@name='ImageView']")
                info = namespace.find(f"{{{CORE}}}class[@name='ImageInfo']")
                method = view.find(f"{{{CORE}}}method[@name='load_async']")
                constructor = view.find(f"{{{CORE}}}constructor")
                identifier = f"{{{NAMESPACES['c']}}}identifier"
                if case == "legacy-type":
                    view.set(f"{{{NAMESPACES['glib']}}}type-name", "MajorisImageImageView")
                elif case == "legacy-symbol":
                    method.set(identifier, "majoris_image_image_view_load_async")
                elif case == "legacy-soname":
                    namespace.set("shared-library", "libmajoris-image.so.0")
                elif case == "legacy-prefix":
                    namespace.set(f"{{{NAMESPACES['c']}}}prefix", "Majoris")
                elif case == "legacy-enum":
                    node = namespace.find(f"{{{CORE}}}enumeration[@name='LoadState']")
                    node.set(f"{{{NAMESPACES['c']}}}type", "MajorisImageLoadState")
                elif case == "legacy-domain":
                    node = namespace.find(f"{{{CORE}}}enumeration[@name='ImageError']")
                    node.set(f"{{{NAMESPACES['glib']}}}error-domain", "majoris-image-image-error-quark")
                elif case == "identifier":
                    method.set(identifier, "image_view_load_finish")
                elif case == "extra":
                    ET.SubElement(view, f"{{{CORE}}}method", {
                        "name": "unexpected", identifier: "image_view_unexpected",
                    })
                elif case == "duplicate":
                    view.append(ET.fromstring(ET.tostring(method)))
                elif case == "getter":
                    info.remove(info.find(f"{{{CORE}}}method[@name='get_width']"))
                elif case == "constructor":
                    constructor.set(identifier, "image_view_construct")
                elif case == "info-constructor":
                    info.append(ET.fromstring(ET.tostring(constructor)))
                elif case == "static":
                    ET.SubElement(view, f"{{{CORE}}}function", {
                        "name": "hidden", identifier: "image_view_construct",
                    })
                elif case == "record":
                    record = ET.SubElement(namespace, f"{{{CORE}}}record", name="Extra")
                    record.append(ET.fromstring(ET.tostring(method)))
                else:
                    method.set("introspectable", "0")
                ET.ElementTree(root).write(self.destination)
                with self.assertRaises(ValueError):
                    verify_gir(self.destination)

    def test_gir_readable_property_contract(self) -> None:
        """Reject unreadable, writable, hidden, construct or duplicate properties."""
        self.tree.write(self.source)
        prepare(self.source, self.destination)
        valid = self.destination.read_bytes()
        for attribute, value in (("readable", "0"), ("writable", "1"),
                                 ("introspectable", "0"), ("construct", "1"),
                                 ("construct-only", "1"), ("duplicate", "1")):
            with self.subTest(attribute=attribute):
                root = ET.fromstring(valid)
                view = root.find(f"{{{CORE}}}namespace/{{{CORE}}}class[@name='ImageView']")
                prop = view.find(f"{{{CORE}}}property[@name='info']")
                if attribute == "duplicate":
                    view.append(ET.fromstring(ET.tostring(prop)))
                else:
                    prop.set(attribute, value)
                ET.ElementTree(root).write(self.destination)
                with self.assertRaises(ValueError):
                    verify_gir(self.destination)

    def test_linker_enforces_public_export_boundary(self) -> None:
        """Link a synthetic ELF library with the real map and require exact exports."""
        root = Path(__file__).resolve().parents[1]
        export_map = root / "src/gtk/exports.map"
        probe = Path(self.temporary.name) / "probe.c"
        library = probe.with_suffix(".so")
        private = {
            "image_view_active_preparations_for_test",
            "image_info_get_unexpected",
            "image_loader_decode_async",
            "image_tone_map_apply",
            "majoris_image_image_view_new",
            "image_view_select_request_async",
            "image_view_load_source_finish",
        }
        probe.write_text("\n".join(f"void {name}(void) {{}}"
                                   for name in sorted(ALLOWED_EXPORTS | private)) + "\n")
        subprocess.run(["cc", "-shared", "-fPIC", "-Wall", "-Wextra", "-Werror",
                        str(probe), f"-Wl,--version-script={export_map}", "-o", str(library)],
                       check=True, timeout=30, capture_output=True)
        result = subprocess.check_output(["nm", "-D", "--defined-only", str(library)],
                                         text=True, timeout=10)
        exported = {line.split()[-1] for line in result.splitlines() if line.split()}
        self.assertEqual(exported, ALLOWED_EXPORTS)
        verify_exports(exported)

    def test_debian_test_and_gir_dependencies(self) -> None:
        """Keep the DNG generator build-only and include standard GIR metadata."""
        root = Path(__file__).resolve().parents[1]
        source, runtime, typelib, development = (root / "debian/control").read_text().split("\n\n")
        self.assertIn("Package: libmajoris-image-1", runtime)
        self.assertIn("Conflicts: libmajoris-image-0", runtime)
        self.assertIn("Replaces: libmajoris-image-0", runtime)
        self.assertIn("libmajoris-image-1 (= ${binary:Version})", typelib)
        self.assertIn("libmajoris-image-1 (= ${binary:Version})", development)
        self.assertIn("usr/lib/*/libmajoris-image.so.1",
                      (root / "debian/libmajoris-image-1.install").read_text())
        self.assertFalse((root / "debian/libmajoris-image-0.install").exists())
        self.assertIn("python3-tifffile", source)
        for stanza in (runtime, typelib, development):
            self.assertNotIn("python3-tifffile", stanza)
        self.assertIn("python3-tifffile", (root / "README.md").read_text())
        self.assertIn("Provides: ${gir:Provides}", development)
        self.assertIn("Depends: ${misc:Depends}, ${gir:Depends}", development)

    def test_header_filters_private_types(self) -> None:
        """Keep concise public C names and remove private Vala forward declarations."""
        root = Path(__file__).resolve().parents[1]
        source = self.source.with_suffix(".h")
        dest = self.destination.with_suffix(".h")
        public = "typedef struct _ImageView ImageView;\n#define TYPE_IMAGE_VIEW (image_view_get_type())\n"
        source.write_text(public + "typedef struct _DecodedImage DecodedImage;\n"
                          "typedef struct _ImageLoader ImageLoader;\n"
                          "#define TYPE_IMAGE_LOADER (image_loader_get_type())\n"
                          "GType decoded_image_get_type(void);\n")
        subprocess.run([sys.executable, str(root / "tools/prepare_header.py"),
                        str(source), str(dest)], check=True, timeout=10)
        self.assertEqual(dest.read_text(), public)

    def test_binding_accepts_generated_header_guard(self) -> None:
        """Accept filename-derived Vala guards and the retained Vala namespace."""
        header = self.source.with_suffix(".h")
        for guard in ("__MAJORIS_IMAGE_H__", "__BUILD_SRC_MAJORIS_IMAGE_H__"):
            with self.subTest(guard=guard):
                header.write_text(f"#ifndef {guard}\n#define {guard}\n"
                                  "typedef struct _ImageView ImageView;\n"
                                  "#define TYPE_IMAGE_VIEW (image_view_get_type())\n"
                                  "void image_view_select_image_async(void);\n"
                                  f"#endif /* {guard} */\n")
                verify_binding(header)
        vapi = self.source.with_suffix(".vapi")
        vapi.write_text('namespace Majoris.Image { public class ImageView {} }\n')
        verify_binding(vapi)

    def test_binding_rejects_legacy_and_private_names(self) -> None:
        """Reject old macros, native type names and private C/Vala bridge entries."""
        header = self.source.with_suffix(".h")
        guard = "#ifndef __MAJORIS_IMAGE_H__\n#define __MAJORIS_IMAGE_H__\n"
        for identifier in (
                "MAJORIS_IMAGE_TYPE_IMAGE_VIEW", "MAJORIS_IMAGE_IMAGE_VIEW",
                "MAJORIS_IMAGE_LOAD_STATE_READY", "MAJORIS_IMAGE_IMAGE_FORMAT_PNG",
                "MAJORIS_IMAGE_IMAGE_ERROR_INVALID_DATA", "majoris_image_image_view_new",
                "_MajorisImageImageView", "MajorisImageLoadState"):
            with self.subTest(identifier=identifier):
                header.write_text(guard + f"/* {identifier} */\n#endif\n")
                with self.assertRaisesRegex(ValueError, "Legacy native identifier"):
                    verify_binding(header)
        for identifier in (
                "ImageLoader", "DecodedImage", "image_loader_decode", "decoded_image_get_info",
                "image_info_new", "image_info_construct", "image_view_active_for_test",
                "image_view_select_request_async", "image_view_select_request_finish",
                "image_view_load_source_async", "image_view_load_source_finish"):
            with self.subTest(identifier=identifier):
                header.write_text(guard + f"void {identifier}(void);\n#endif\n")
                with self.assertRaisesRegex(ValueError, "Private implementation"):
                    verify_binding(header)
        vapi = self.source.with_suffix(".vapi")
        for method in ("select_request_async", "select_request_finish",
                       "load_source_async", "load_source_finish"):
            with self.subTest(method=method):
                vapi.write_text(f"namespace Majoris.Image {{ public void {method} (); }}\n")
                with self.assertRaisesRegex(ValueError, "Private implementation"):
                    verify_binding(vapi)

    def test_public_export_boundary(self) -> None:
        """Accept the intended C ABI and fail on missing or extra implementation symbols."""
        prefix = "image_view_"
        exports = {prefix + name for name in (
            "get_type", "new", "load_async", "load_finish", "load_stream_async",
            "load_stream_finish", "load_bytes_async", "load_bytes_finish",
            "select_image_async", "select_image_finish", "clear", "fit_to_view", "zoom_to",
            "pan_by", "rotate", "play", "pause", "flip_horizontal", "flip_vertical", "get_load_state", "get_info", "get_fit_mode",
            "get_zoom", "get_rotation", "get_playing", "get_flipped_horizontal",
            "get_flipped_vertical", "construct")}
        exports.update("image_info_get_" + name for name in (
            "type", "format", "width", "height", "bit_depth", "has_alpha", "is_hdr",
            "image_count", "image_index", "frame_duration_ms", "play_count", "is_animated"))
        exports.update({"image_format_get_type", "load_state_get_type",
                        "image_error_quark"})
        verify_exports(exports)
        for bad in (exports - {prefix + "load_finish"},
                    exports | {"image_tone_map_apply"},
                    exports | {prefix + "active_preparations_for_test"}):
            with self.assertRaises(ValueError):
                verify_exports(bad)


if __name__ == "__main__":
    unittest.main()
