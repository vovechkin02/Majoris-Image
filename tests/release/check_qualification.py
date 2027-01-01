"""Qualify native loading and fixture infrastructure in a private installed prefix."""

import argparse
import json
import re
import shlex
import shutil
import struct
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET
from pathlib import Path

sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "support"))
from run_isolated import isolated_environment  # noqa: E402
from fixture_catalog import CATALOG, verify_catalog, safe_path, digest  # noqa: E402
from fixture_qualification import require_coverage  # noqa: E402
from reference_images import SOURCES, load_sources  # noqa: E402
sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools"))
from prepare_gir import CORE, NAMESPACES, READ_ONLY  # noqa: E402

REQUIRED_TESTS = (
    "ImageView type registration",
    "ImageView construction and GtkBuilder",
    "Source declaration documentation",
    "Documentation checker regression",
    "Foundation qualification regression",
    "Fixture catalog integrity and oracle regression",
    "EXIF orientation pixel fidelity",
    "Bounded encoded input allocation",
    "Host encoded input allocation and ownership",
    "ImageView async result identity",
    "ImageView preparation admission notifications",
    "Standard raster decoder pixels and rejection",
    "HDR and modern decoder pixels and rejection",
    "Legacy bitmap decoder pixels and rejection",
    "Texture and icon decoder pixels and rejection",
    "Additional still-image decoder pixels and rejection",
    "Source color and gain map fidelity",
    "SDR fallback numerical fidelity",
    "ImageView isolated loading and rendering",
    "ImageView maximum raster sandbox rendering",
    "ImageView large HDR sandbox rendering",
    "ImageView large HLG sandbox rendering",
    "SVG raster resolution and limits",
    "Indexed images and animation fidelity",
    "Worker resource and performance qualification",
    "ImageView viewing interactions",
    "ImageView sandbox failure is closed",
    "ImageView validates isolated worker response",
    "ImageView selection cancellation and deadline",
    "HDR memory evidence regression",
    "Sequence performance evidence regression",
)


def run(command: list[str], environment: dict[str, str], cwd: Path,
        *, timeout: int = 900, log: Path | None = None) -> str:
    """Run a bounded command, showing diagnostics and rejecting nonzero status."""
    print(shlex.join(command), flush=True)
    result = subprocess.run(
        command, cwd=cwd, env=environment, text=True, stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT, timeout=timeout, check=False,
    )
    if log is not None:
        log.write_text(result.stdout, encoding="utf-8")
    if result.returncode:
        raise ValueError(f"Command failed ({result.returncode}):\n{result.stdout}")
    return result.stdout


def verify_results(registration: list[dict], results: list[dict]) -> None:
    """Require exactly one registered and successful result per required test."""
    registered = {}
    aliases = {}
    for entry in registration:
        name = entry.get("name")
        if not isinstance(name, str) or not name or name in registered:
            raise ValueError(f"Invalid or duplicate registration: {name}")
        registered[name] = entry
        names = {name, f"majoris-image / {name}"}
        suites = entry.get("suite", [])
        if not suites:
            suites = ["integration" if name in {"ImageView construction and GtkBuilder",
                "ImageView isolated loading and rendering",
                "ImageView maximum raster sandbox rendering",
                "ImageView large HDR sandbox rendering",
                "ImageView large HLG sandbox rendering",
                "ImageView viewing interactions",
                "ImageView sandbox failure is closed",
                "ImageView validates isolated worker response",
                "ImageView selection cancellation and deadline"}
                else "unit"]
        for suite in suites:
            qualified = suite if ":" in suite else f"majoris-image:{suite}"
            if qualified.startswith("majoris-image:"):
                names.update({f"{qualified} / {name}", f"{qualified} - {name}"})
        for alias in names:
            if alias in aliases and aliases[alias] != name:
                raise ValueError(f"Ambiguous registration alias: {alias}")
            aliases[alias] = name
    missing = set(REQUIRED_TESTS) - registered.keys()
    if missing:
        raise ValueError(f"Mandatory registrations missing: {sorted(missing)}")
    observed = set()
    for entry in results:
        name = aliases.get(entry.get("name"))
        if name is None or name in observed:
            raise ValueError(f"Unexpected or duplicate test result: {entry}")
        observed.add(name)
        if entry.get("result") != "OK" or entry.get("returncode") != 0:
            raise ValueError(f"Non-passing test: {entry}")
        if name == "ImageView maximum raster sandbox rendering":
            verify_measurements(entry.get("stdout", ""), (
                ("Maximum raster load and render", "us"),
                ("Maximum raster consumer peak RSS", "kB"),
            ))
        if name in ("ImageView large HDR sandbox rendering", "ImageView large HLG sandbox rendering"):
            transfer = "pq" if name == "ImageView large HDR sandbox rendering" else "hlg"
            verify_measurements(entry.get("stdout", ""), (
                (f"Large HDR {transfer} load and render", "us"),
                (f"Large HDR {transfer} consumer peak RSS", "kB"),
            ))
    if observed != registered.keys():
        raise ValueError(
            f"Registered results missing: {sorted(registered.keys() - observed)}")


# The existing public operations and property getters define the small installed ABI.
VIEW_OPERATIONS = {
    "load_async", "load_finish", "load_stream_async", "load_stream_finish",
    "load_bytes_async", "load_bytes_finish", "select_image_async",
    "select_image_finish", "clear", "fit_to_view", "zoom_to", "pan_by",
    "rotate", "play", "pause", "flip_horizontal", "flip_vertical",
}
CLASS_PREFIXES = {
    "ImageView": "image_view_",
    "ImageInfo": "image_info_",
}
PUBLIC_METHODS = {
    name: {"get_" + prop.replace("-", "_") for prop in properties}
    for name, properties in READ_ONLY.items()
}
PUBLIC_METHODS["ImageView"].update(VIEW_OPERATIONS)
REQUIRED_EXPORTS = {
    CLASS_PREFIXES[name] + method
    for name, methods in PUBLIC_METHODS.items() for method in methods | {"get_type"}
} | {
    "image_view_new", "image_format_get_type",
    "load_state_get_type", "image_error_quark",
}
# Vala may emit these supporting public symbols; neither is a viewing feature.
ALLOWED_EXPORTS = REQUIRED_EXPORTS | {
    "image_view_construct", "image_error_get_type",
}


def verify_gir(path: Path) -> None:
    """Check compiler-generated public identities, callable names and property flags."""
    ns = {"g": CORE, "c": NAMESPACES["c"], "glib": NAMESPACES["glib"]}
    identifier = f"{{{ns['c']}}}identifier"
    type_name = f"{{{ns['glib']}}}type-name"
    c_type = f"{{{ns['c']}}}type"
    get_type = f"{{{ns['glib']}}}get-type"
    root = ET.parse(path).getroot()
    namespace = root.find("g:namespace", ns)
    if (namespace is None or namespace.get("name") != "MajorisImage" or
            namespace.get("version") != "0.1" or
            namespace.get("shared-library") != "libmajoris-image.so.1"):
        raise ValueError("Unexpected installed GIR identity")
    if any(f"{{{ns['c']}}}{attribute}" in namespace.attrib
           for attribute in ("prefix", "identifier-prefixes", "symbol-prefixes")):
        raise ValueError("Unexpected GIR namespace C prefix")
    class_nodes = namespace.findall("g:class", ns)
    classes = {node.get("name"): node for node in class_nodes}
    if set(classes) != set(PUBLIC_METHODS) or len(class_nodes) != len(classes):
        raise ValueError("Unexpected or duplicate public GIR classes")
    for name, parent in (("ImageView", "Gtk.Widget"), ("ImageInfo", "GObject.Object")):
        cls = classes[name]
        if (cls.get("parent") != parent or cls.get(type_name) != name
                or cls.get(c_type) != name
                or cls.get(get_type) != CLASS_PREFIXES[name] + "get_type"
                or cls.get("introspectable", "1") != "1"):
            raise ValueError(f"Unexpected GIR class identity: {name}")
        nodes = cls.findall("g:method", ns)
        methods = {node.get("name"): node for node in nodes}
        if set(methods) != PUBLIC_METHODS[name] or len(nodes) != len(methods):
            raise ValueError(f"Unexpected or missing public GIR methods: {name}")
        for method, node in methods.items():
            if (node.get(identifier) != CLASS_PREFIXES[name] + method or
                    node.get("introspectable", "1") != "1"):
                raise ValueError(f"Invalid GIR callable identity: {name}.{method}")
        if cls.findall("g:function", ns):
            raise ValueError(f"Unexpected GIR static callable: {name}")
        constructors = cls.findall("g:constructor", ns)
        if name == "ImageView":
            if (len(constructors) != 1 or constructors[0].get("name") != "new" or
                    constructors[0].get(identifier) != CLASS_PREFIXES[name] + "new" or
                    constructors[0].get("introspectable", "1") != "1"):
                raise ValueError("Invalid public ImageView constructor")
        elif constructors:
            raise ValueError("ImageInfo construction is private")
        nodes = cls.findall("g:property", ns)
        items = {node.get("name"): node for node in nodes}
        if set(items) != READ_ONLY[name] or len(nodes) != len(items):
            raise ValueError(f"Unexpected or missing GIR properties: {name}")
        for prop, node in items.items():
            if (node.get("readable", "1") != "1" or node.get("writable", "0") != "0"
                    or node.get("introspectable", "1") != "1"
                    or node.get("construct", "0") != "0"
                    or node.get("construct-only", "0") != "0"):
                raise ValueError(f"Invalid read-only GIR property: {name}.{prop}")
    # Do not allow additional callables on records or elsewhere in the namespace.
    expected_callables = {
        CLASS_PREFIXES[name] + method
        for name, methods in PUBLIC_METHODS.items() for method in methods
    } | {CLASS_PREFIXES["ImageView"] + "new"}
    callables = [node.get(identifier) for tag in ("method", "function", "constructor")
                 for node in namespace.iter(f"{{{CORE}}}{tag}")]
    if set(callables) != expected_callables or len(callables) != len(expected_callables):
        raise ValueError("Unexpected or duplicate GIR callable identifiers")
    enum_nodes = namespace.findall("g:enumeration", ns)
    enums = {node.get("name") for node in enum_nodes}
    if enums != {"ImageFormat", "LoadState", "ImageError"} or len(enum_nodes) != 3:
        raise ValueError("Unexpected or missing public GIR enums or error domain")
    for node in enum_nodes:
        name = node.get("name")
        prefix = {"ImageFormat": "image_format", "LoadState": "load_state",
                  "ImageError": "image_error"}[name]
        if (node.get(c_type) != name or node.get(type_name) != name or
                node.get(get_type) != prefix + "_get_type"):
            raise ValueError(f"Unexpected GIR enum identity: {name}")
        if name == "ImageError" and node.get(f"{{{ns['glib']}}}error-domain") != "image-error-quark":
            raise ValueError("Unexpected GIR error domain")


def verify_exports(exported: set[str]) -> None:
    """Reject private native ABI leakage and require every public operation."""
    if not REQUIRED_EXPORTS <= exported:
        raise ValueError(f"Missing public C ABI symbols: {sorted(REQUIRED_EXPORTS - exported)}")
    unexpected = exported - ALLOWED_EXPORTS
    if unexpected:
        raise ValueError(f"Unexpected exported ABI symbols: {sorted(unexpected)}")



# The native enum order is deliberately different from the catalog's display order.
NATIVE_FORMATS = ("PNG", "JPEG", "TIFF", "WebP", "GIF", "BMP", "QOI", "TGA",
    "Ultra HDR JPEG", "AVIF", "HEIF", "JPEG XL", "OpenEXR", "Radiance HDR", "PFM",
    "PBM", "PGM", "PPM", "PAM", "PCX", "XBM", "XPM", "WBMP", "Farbfeld", "DDS",
    "KTX", "KTX2", "ASTC", "ICO", "ICNS", "JPEG 2000", "J2K", "PSD", "PSB",
    "SVG", "SVGZ", "Camera RAW")


def require_pinned_sources(manifest: Path) -> None:
    """An expanded corpus may add approvals but cannot remove or replace pinned assets."""
    pinned = {entry["id"]: entry for entry in load_sources(SOURCES)["approved"]}
    supplied = {entry["id"]: entry for entry in load_sources(manifest)["approved"]}
    if any(supplied.get(identity) != entry for identity, entry in pinned.items()):
        raise ValueError("Qualification manifest removed or modified a pinned source")


def require_frozen_corpus(path: Path) -> None:
    """Require every original case and its exact verified numerical contract."""
    frozen = {case["id"]: case for case in verify_catalog(CATALOG)["cases"]}
    expanded = {case["id"]: case for case in verify_catalog(path)["cases"]}
    changed = sorted(identity for identity, case in frozen.items()
                     if expanded.get(identity) != case)
    if changed:
        raise ValueError(f"Qualification corpus removed or modified frozen cases: {changed}")


def catalog_plan(path: Path) -> list[str]:
    """Translate verified canonical selections to the existing public widget contract."""
    catalog = verify_catalog(path)
    rows = []
    for case in catalog["cases"]:
        expected = case["expected"]
        source = str(safe_path(path.parent, case["image"]["path"]).resolve())
        if any(char in source for char in "\t\r\n"):
            raise ValueError("Fixture path cannot be represented in the consumer plan")
        # ImageView presents one flat sequence. Mixed nested timed collections are
        # not part of its contract; do not silently collapse their selections.
        if expected["image_count"] > 1 and expected["frame_count"] > 1:
            raise ValueError(f"Nested fixture collection is outside scope: {case['id']}")
        count = len(case["references"])
        delays = expected["frame_durations_ms"]
        plays = expected.get("loop_count", 1) if delays else 1
        if delays and case["format"] == "GIF" and plays:
            plays += 1
        for ref in case["references"]:
            index = ref["image_index"] + ref["frame_index"]
            metadata = {**expected, **ref.get("metadata", {})}
            # Alpha availability may vary by selected animation frame. The native
            # numerical suite checks its actual samples; assert single still flags.
            alpha = int(metadata["has_alpha"]) if count == 1 or "has_alpha" in ref.get(
                "metadata", {}) else -1
            depth = 16 if case["format"] == "Camera RAW" else metadata["bit_depth"]
            rows.append("\t".join(map(str, (case["id"], source, index, count,
                NATIVE_FORMATS.index(case["format"]), ref["width_px"], ref["height_px"],
                depth, alpha, int(metadata["dynamic_range"] == "HDR"),
                delays[index] if delays else 0, plays))))
    return rows


def verify_catalog_results(rows: list[str], output: str) -> None:
    """Require an actual passing presentation for every planned fixture selection."""
    expected = [f"PASS catalog {fields[0]} {fields[2]}" for row in rows
                for fields in [row.split("\t")]]
    actual = [line for line in output.splitlines() if line.startswith("PASS catalog ")]
    if not expected or actual != expected:
        raise ValueError("Installed corpus presentation inventory differs from plan")


def verify_installed_catalog(executable: Path, catalog: Path, work: Path, env: dict) -> None:
    """Render every verified selection through the installed public API and sandbox."""
    rows = catalog_plan(catalog)
    plan = work / "installed-catalog.tsv"
    plan.write_text("\n".join(rows) + "\n", encoding="utf-8")
    output = run([str(executable), str(plan), "catalog"], env, work, timeout=3600,
                 log=work / "installed-catalog.log")
    verify_catalog_results(rows, output)
    print(f"PASS: {len(rows)} installed corpus presentations")


def verify_measurements(output: str, expected: tuple[tuple[str, str], ...]) -> None:
    """Require exactly one positive observation for each requested label and unit."""
    if not isinstance(output, str):
        raise ValueError("Missing measurement output")
    for label, unit in expected:
        values = re.findall(rf"(?m)^{re.escape(label)}: (.*)$", output)
        if len(values) != 1 or not re.fullmatch(rf"[1-9][0-9]* {re.escape(unit)}", values[0]):
            raise ValueError(f"Missing or invalid measurement: {label}")


def verify_concurrent_hdr_measurements(output: str) -> None:
    """Require the actual positive elapsed time and consumer RSS observations."""
    verify_measurements(output, (("Peak concurrent HDR consumer RSS", "kB"),
                                 ("Concurrent HDR elapsed", "us")))


def verify_installed_raster_measurements(output: str, identity: str) -> None:
    """Require a rendered pixel and one positive installed raster time and peak RSS observation."""
    verify_measurements(output, (("Peak consumer RSS", "kB"),))
    elapsed = re.findall(rf"(?m)^Elapsed {re.escape(identity)} 0: (.*)$", output)
    if (len(elapsed) != 1 or not re.fullmatch(r"[0-9]+\.[0-9]+ ms", elapsed[0])
            or not re.search(r"[1-9]", elapsed[0])):
        raise ValueError(f"Missing or invalid installed elapsed time: {identity}")
    label = "Maximum HDR" if identity == "maximum-hdr" else "Maximum SDR"
    if re.findall(rf"(?m)^{label} rendered pixel: (.*)$", output) != ["PASS"]:
        raise ValueError(f"Installed pixel verification missing: {identity}")


def measure_sdr_preparation(executable: Path, work: Path, env: dict) -> None:
    """Render a complete 256 MiB integer raster using the installed public API."""
    side = 8192
    runs, remainder = divmod(side * side - 1, 62)
    source = b"qoif" + struct.pack(">II", side, side) + bytes((3, 0, 254, 255, 0, 0))
    source += bytes((253,)) * runs
    if remainder:
        source += bytes((191 + remainder,))
    source += bytes(7) + b"\1"
    path = work / "maximum-sdr.qoi"
    path.write_bytes(source)
    row = "\t".join(map(str, ("maximum-sdr", path, 0, 1, 6, side, side, 8, 0, 0, 0, 1)))
    plan = work / "maximum-sdr.tsv"
    plan.write_text(row + "\n", encoding="utf-8")
    output = run([str(executable), str(plan), "catalog"], env, work,
                 log=work / "maximum-sdr.log")
    verify_catalog_results([row], output)
    verify_installed_raster_measurements(output, "maximum-sdr")
    with (work / "maximum-sdr.log").open("a", encoding="utf-8") as report:
        report.write(f"Encoded SHA-256: {digest(source)}\n")
        report.write(f"Encoded bytes: {len(source)}\n")
    print(output)


def measure_hdr_preparation(executable: Path, work: Path, env: dict) -> None:
    """Load a maximum-size compressed float HDR still and record consumer peak RSS."""
    import numpy as np
    import tifffile

    path = work / "maximum-hdr.tiff"
    tile = np.empty((128, 128, 3), dtype=np.float32)
    tile[:, :, 0] = 4.0
    tile[:, :, 1] = 0.5
    tile[:, :, 2] = 0.25
    tifffile.imwrite(path, data=(tile for _ in range(1024)), shape=(4096, 4096, 3),
                     dtype=np.float32, photometric="rgb", tile=(128, 128),
                     compression="deflate", metadata=None)
    if path.stat().st_size > 32 * 1024 * 1024:
        raise ValueError("Maximum HDR resource fixture exceeds ordinary input budget")
    row = "\t".join(map(str, ("maximum-hdr", path, 0, 1, 2, 4096, 4096, 32,
                              0, 1, 0, 1)))
    plan = work / "maximum-hdr.tsv"
    plan.write_text(row + "\n", encoding="utf-8")
    output = run([str(executable), str(plan), "catalog"], env, work,
                 log=work / "maximum-hdr.log")
    verify_catalog_results([row], output)
    verify_installed_raster_measurements(output, "maximum-hdr")
    with (work / "maximum-hdr.log").open("a", encoding="utf-8") as report:
        report.write(f"Encoded SHA-256: {digest(path.read_bytes())}\n")
        report.write(f"Encoded bytes: {path.stat().st_size}\n")
    print(output)


def verify_binding(path: Path) -> None:
    """Reject private declarations and legacy identifiers in installed bindings."""
    content = path.read_text()
    private_markers = (
        "_for_test", "ImageLoader", "DecodedImage", "image_loader_", "decoded_image_",
        "image_info_new", "image_info_construct",
        "select_request_async", "select_request_finish", "load_source_async",
        "load_source_finish",
    )
    if any(marker in content for marker in private_markers):
        raise ValueError(f"Private implementation leaked into {path.name}")
    # Vala generates an include guard from the output filename, such as
    # __MAJORIS_IMAGE_H__. Match standalone legacy macros, not that guard.
    if (any(marker in content for marker in (
            "majoris_image_", "MajorisImageImage", "MajorisImageLoadState"))
            or re.search(r"\bMAJORIS_IMAGE_[A-Z0-9_]+\b", content)):
        raise ValueError(f"Legacy native identifier in {path.name}")


def verify_install(prefix: Path, source: Path, work: Path, env: dict[str, str],
                   strict_catalog: Path | None = None, *, libdir: str = "lib") -> None:
    """Check installed identities and run independent C, Vala and GI consumers."""
    library = prefix / libdir
    include = prefix / "include" / "majoris-image"
    vapi = prefix / "share" / "vala" / "vapi"
    gir = prefix / "share" / "gir-1.0" / "MajorisImage-0.1.gir"
    typelib = library / "girepository-1.0" / "MajorisImage-0.1.typelib"
    for path in (gir, typelib, include / "majoris-image.h", vapi / "majoris-image.vapi",
                 vapi / "majoris-image.deps",
                 library / "pkgconfig" / "majoris-image.pc",
                 library / "libmajoris-image.so", library / "libmajoris-image.so.1",
                 prefix / "libexec" / "majoris-image-decode"):
        if not path.is_file():
            raise ValueError(f"Missing installed artifact: {path}")
    if (vapi / "majoris-image.deps").read_text().split() != [
        "glib-2.0", "gobject-2.0", "gio-2.0", "gtk4"
    ]:
        raise ValueError("Installed VAPI dependencies differ from the public contract")
    verify_gir(gir)
    for binding in (include / "majoris-image.h", vapi / "majoris-image.vapi"):
        verify_binding(binding)
    env = env.copy()
    env["GI_TYPELIB_PATH"] = str(typelib.parent)
    env["PKG_CONFIG_PATH"] = str(library / "pkgconfig")
    env["PKG_CONFIG_ALLOW_SYSTEM_LIBS"] = "1"
    env["PKG_CONFIG_ALLOW_SYSTEM_CFLAGS"] = "1"
    env.pop("PKG_CONFIG_SYSROOT_DIR", None)
    env.pop("PKG_CONFIG_LIBDIR", None)
    env["LD_LIBRARY_PATH"] = str(library)
    env.pop("LD_PRELOAD", None)
    # The installed library must ignore even a deliberately invalid test override.
    env["MAJORIS_IMAGE_TEST_WORKER"] = str(work / "absent-decoder")
    package = ["pkg-config", "majoris-image"]
    if run(package + ["--variable=prefix"], env, work).strip() != str(prefix):
        raise ValueError("pkg-config resolved a different installation")
    flags = shlex.split(run(package + ["--cflags", "--libs"], env, work))
    if f"-I{include}" not in flags or f"-L{library}" not in flags:
        raise ValueError("pkg-config does not identify installed headers/library")
    dynamic = run(["readelf", "-d", str(library / "libmajoris-image.so.1")], env, work,
                  log=work / "installed-soname.log")
    if "(SONAME)" not in dynamic or "[libmajoris-image.so.1]" not in dynamic:
        raise ValueError("Unexpected library SONAME")
    symbols = run(
        ["nm", "-D", "--defined-only", str(library / "libmajoris-image.so.1")],
        env, work, log=work / "installed-exports.log"
    )
    exported = {line.split()[-1] for line in symbols.splitlines() if line.split()}
    verify_exports(exported)
    consumers = source / "tests" / "release"
    c_source = consumers / "test-installed-consumer.c"
    vala_source = consumers / "test-installed-consumer.vala"
    run(["cc", "-std=gnu11", "-Wall", "-Wextra", "-Werror", str(c_source),
         "-o", "consumer-c", *flags], env, work)
    # Generate C from the installed VAPI and link with installed pkg-config flags.
    shutil.copyfile(vala_source, work / "consumer-vala.vala")
    run(["valac", "-C", "--directory", str(work), "--vapidir", str(vapi),
         "--target-glib=2.82", "--pkg", "majoris-image", "consumer-vala.vala"], env, work)
    run(["cc", str(work / "consumer-vala.c"), "-o", "consumer-vala", *flags],
        env, work)
    # The instrumented suite is deliberately not compiled against the public VAPI.
    for executable in ("consumer-c", "consumer-vala"):
        linked = run(["ldd", str(work / executable)], env, work)
        matches = [line.split("=>", 1)[1].strip().split()[0]
                   for line in linked.splitlines() if "libmajoris-image.so.1 =>" in line]
        if len(matches) != 1 or Path(matches[0]).resolve() != \
                (library / "libmajoris-image.so.1").resolve():
            raise ValueError(f"{executable} did not resolve the installed library")
        command = [str(work / executable)]
        if executable == "consumer-vala":
            command.append(str(source / "tests/fixtures"))
        run(command, env, work, log=work / (executable + ".log"))
        print(f"PASS: {executable}")
    print(run(["/usr/bin/python3", "-B", str(consumers / "test-installed-consumer.py"),
               str(source / "tests/fixtures")], env, work, log=work / "consumer-gi.log"))
    if strict_catalog is not None:
        run([str(work / "consumer-vala"), str(strict_catalog.parent), "hevc"], env, work,
            log=work / "consumer-hevc.log")
        print("PASS: installed ImageView HEVC SDR/PQ/HLG loading")
        verify_installed_catalog(work / "consumer-vala", strict_catalog, work, env)
        measure_hdr_preparation(work / "consumer-vala", work, env)
        measure_sdr_preparation(work / "consumer-vala", work, env)


def qualify(source: Path, work: Path, env: dict[str, str], catalog: Path,
            *, foundation_only: bool = False) -> None:
    """Build, test, install and verify without changing the host installation."""
    build = work / "build"
    prefix = work / "install"
    run(["meson", "setup", str(build), str(source), "--prefix", str(prefix),
         "--libdir", "lib", "--includedir", "include", "--datadir", "share",
         "--libexecdir", "libexec"], env, work)
    print(run(["meson", "compile", "-C", str(build)], env, work))
    print(run(["meson", "test", "-C", str(build), "--print-errorlogs"], env, work))
    registration = json.loads(
        run(["meson", "introspect", "--tests", str(build)], env, work)
    )
    results = [json.loads(line) for line in
               (build / "meson-logs" / "testlog.json").read_text().splitlines() if line]
    verify_results(registration, results)
    print(run(["meson", "install", "-C", str(build), "--no-rebuild"], env, work))
    verify_install(prefix, source, work, env, None if foundation_only else catalog)
    # Strict fixture qualification executes all independent decoders, not stale reports.
    if not foundation_only:
        env["OMP_NUM_THREADS"] = "1"
        # Retain the full numerical/texture HEVC assertions in the private test build.
        private_env = env.copy()
        private_env["MAJORIS_IMAGE_TEST_WORKER"] = str(build / "src/worker/majoris-image-decode")
        print(run([str(build / "tests/test-image-loading"), str(catalog.parent), "hevc"],
                  private_env, work, log=work / "strict-hevc-render.log"))
        admission_env = private_env.copy()
        admission_env["MAJORIS_IMAGE_TEST_WORKER"] = str(build / "tests/invalid-worker")
        admission = run([str(build / "tests/test-image-loading"), str(catalog.parent),
                         "hdr-admission"], admission_env, work,
                        log=work / "concurrent-hdr.log")
        verify_concurrent_hdr_measurements(admission)
        print(admission)
        print(run([sys.executable, "-B", str(source / "tests/unit/test_additional_worker.py"),
                   str(prefix / "libexec/majoris-image-decode"), str(catalog.parent),
                   "--external-raw"], env, work, log=work / "strict-raw.log"))
        print(run([sys.executable, "-B", str(source / "tests/unit/test_modern_worker.py"),
                   str(prefix / "libexec/majoris-image-decode"), str(catalog),
                   "--require-hevc"], env, work, log=work / "strict-modern.log"))
        # These suites were previously run only against the bundled corpus,
        # leaving the generated HEVC/JXL collection and HDR/odd texture cases untested.
        worker = str(prefix / "libexec/majoris-image-decode")
        print(run([sys.executable, "-B", str(source / "tests/unit/test_sequence_worker.py"),
                   worker, str(catalog.parent), str(build / "tests/make-jxl-animation"),
                   "--frozen-only"],
                  env, work, log=work / "strict-indexed.log"))
        print(run([sys.executable, "-B", str(source / "tests/unit/test_texture_worker.py"),
                   worker, str(catalog.parent), "--frozen-only"], env, work,
                  log=work / "strict-texture.log"))
        validator = source / "tests/support/validate_encodings.py"
        print(run([sys.executable, "-B", str(validator),
                   "--catalog", str(catalog), "--require-all", "--report",
                   str(work / "fixture-validation.json")], env, work, timeout=3600,
                  log=work / "strict-independent.log"))


def main() -> int:
    """Return success only after all build, test and installed-consumer gates pass."""
    source = Path(__file__).resolve().parents[2]
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--catalog", type=Path,
                        default=source / "tests/fixtures/catalog.json")
    parser.add_argument("--foundation-only", action="store_true",
                        help="Verify native and installed tests; skip full fixture qualification")
    parser.add_argument("--installed-prefix", type=Path,
                        help="Verify an existing installation only (for example /usr)")
    parser.add_argument("--libdir", default="lib",
                        help="Library directory relative to the installed prefix")
    parser.add_argument("--evidence-dir", type=Path,
                        help="Retain test logs and numerical reports in a new directory")
    args = parser.parse_args()
    if args.evidence_dir and args.evidence_dir.exists():
        parser.error("--evidence-dir must be a new directory")
    if Path(args.libdir).is_absolute() or ".." in Path(args.libdir).parts:
        parser.error("--libdir must be relative to the prefix")
    if args.libdir != "lib" and args.installed_prefix is None:
        parser.error("--libdir requires --installed-prefix")
    work = Path(tempfile.mkdtemp(prefix="majoris-qualification-"))
    try:
        env = isolated_environment(work)
        env.pop("DESTDIR", None)
        if not args.foundation_only:
            catalog = args.catalog.resolve()
            manifest = catalog.parent / "sources.json"
            require_pinned_sources(manifest)
            require_frozen_corpus(catalog)
            require_coverage(catalog, manifest)
        if args.installed_prefix is not None:
            verify_install(args.installed_prefix.resolve(), source, work, env,
                           None if args.foundation_only else args.catalog.resolve(),
                           libdir=args.libdir)
        else:
            qualify(source, work, env, args.catalog.resolve(),
                    foundation_only=args.foundation_only)
        if args.evidence_dir:
            destination = args.evidence_dir.resolve()
            destination.mkdir(parents=True, exist_ok=False)
            reports = list(work.glob("*.log")) + [work / name for name in (
                "fixture-validation.json", "installed-catalog.tsv", "maximum-hdr.tsv", "maximum-sdr.tsv",
                "build/meson-logs/testlog.json", "build/meson-logs/testlog.txt")]
            for report in reports:
                if report.is_file():
                    shutil.copyfile(report, destination / report.name)
            (destination / "qualification.json").write_text(json.dumps({
                "catalog_sha256": digest(args.catalog.read_bytes()),
                "source_version": "0.1.40",
                "scope": "Automated tests only; no physical display or Debian binary proof",
                "mode": "installed-only" if args.installed_prefix else
                        "foundation" if args.foundation_only else "strict",
                "physical_hdr_verified": False,
                "binary_debian_packages_verified": False,
            }, indent=2) + "\n", encoding="utf-8")
    except (OSError, ValueError, ET.ParseError, subprocess.TimeoutExpired, ImportError,
            KeyError) as error:
        print(f"Native and fixture qualification failed: {error}", file=sys.stderr)
        print(f"Failure work tree and Meson logs retained at: {work}", file=sys.stderr)
        return 1
    shutil.rmtree(work)
    if args.installed_prefix is not None:
        print("Installed public API qualification passed; no build-tree qualification claimed.")
    elif args.foundation_only:
        print("Native qualification passed; full fixture qualification not requested.")
    else:
        print("Native and strict fixture qualification passed; physical HDR and Debian "
              "binary-package qualification are separate.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
