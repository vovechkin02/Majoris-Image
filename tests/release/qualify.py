"""Run a fail-closed ABI 5 qualification for a configured Meson build."""

import argparse
import hashlib
import json
import re
import subprocess
import sys
from pathlib import Path
from typing import Any

from package_evidence import maintainer, verify_cycle_logs
from package_evidence import verify as verify_packages
from source_release import source_digest
from verify_image_corpus import verify_manifest
from verify_raw_fixtures import verify as verify_raw

RASTER_SAMPLES = 3
RASTER_BENCHMARKS = {
    "Large mutable raster import and export performance": (
        "export-24mp", "import-24mp", "region-export", "region-export-4mp", "import-24mp-rotated",
    ),
    "GTK large mutable canvas presentation performance": (
        "canvas-24mp-visible", "canvas-24mp-dirty", "canvas-24mp-fit", "canvas-24mp-fit-dirty",
    ),
}

CORE_TESTS = {
    "Source declaration documentation",
    "Native allocator ownership policy",
    "Glycin loader discovery and precedence",
    "Actual application and physical display evidence policy",
    "Final publication evidence policy",
    "Performance baseline acceptance policy",
    "Extended viewer-memory diagnostic policy",
    "GPU profiling subprocess safety policy",
    "RAW fixture and physical GPU preflight policy",
    "Private decoder routing compatibility",
    "Typed worker operation compatibility",
    "Glycin source precision reconciliation",
    "HDR display and ISO gain-map references",
    "HDR and wide-gamut presentation references",
    "Shared worker SDR tone mapping",
    "Typed image conversion and thumbnail component",
    "Descriptive metadata carrier integrity",
    "Bounded APNG container timing",
    "Shared binary fields and IAS1 staging",
    "Original-resolution crop and geometry fidelity",
    "Mutable pixel storage and snapshots",
    "Large mutable raster import and export",
    "Release qualification evidence policy",
    "Clean source and package qualification policy",
    "Real-world corpus preflight policy",
    "PNG ISO gain-map carrier round trips",
    "Custom ICC gain-map SDR PQ and HLG endpoints",
    "Bounded ICC curve and calculator validation",
    "ICC.2 material channel composition",
    "ICC.2 material visualization execution",
    "HDR ICC matrix colorants and malformed profiles",
    "Registered ICC HDR metadata and independent TIFF pages",
    "ICC decoder allocation budget",
    "HDR ICC.1 colorimetric LUT contracts",
    "Conventional CICP primaries retain HDR ICC LUT processing",
    "Reversible ICC.1 LUT gain-map authoring",
    "HDR ICC.2 execution contracts",
    "HDR ICC.2 curve execution",
    "HDR ICC.2 calculator execution",
    "HDR ICC.2 calculator environment execution",
    "HDR ICC.2 spectral execution",
    "HDR ICC.2 rectangular nonlinear execution",
    "JPEG XL gain-box framing and expansion budget",
    "PQ and HLG sequence static metadata round trip",
    "JPEG XL gain-map raster round trip",
    "HEIF HDR metadata conversion and attachment",
    "HEIF independent sequence HDR sample descriptions",
    "Render recipe copying and compatibility",
    "Source sniffing stream closure and error precedence",
    "Lossless JPEG public export",
    "Editable metadata retention through public conversion",
    "Specialist JPEG and Basis public round trips",
    "JPEG 2000 components, icon collections and HDR gray profiles",
    "Specialist JPEG, Basis and OpenEXR layouts",
    "Advanced float and BPTC texture profiles",
    "HDR ASTC KTX2 texture profiles",
    "BMP RLE packet round trips",
    "KTX2 block format and layer boundaries",
    "BC4 and BC5 still and array round trips",
    "Texture mip chains, cubemaps and signed data blocks",
    "Existing texture mip chain decoding",
    "BMP and PAM sample layouts",
    "Texture layout collection assembly",
    "Classic indexed ICNS palette and mask round trips",
    "JPEG 2000 precision and TIFF sample layouts",
    "TIFF compression selection and lossless samples",
    "TIFF explicit collection layouts",
    "Still-image variant round trips and malformed framing",
    "OpenEXR region decoding",
    "Native image processing references",
    "Thumbnail PNG decoding and validation",
    "Bounded worker output validation",
    "Job scheduling and priorities",
    "Headless Core API",
    "Installed encoder catalog and option validation",
    "Full-resolution cross-format export",
    "Consumer codec conversion matrix",
    "Encoded export transfer validation and publication",
    "Decoder selection and composited APNG frames",
    "Desktop thumbnail registration and output",
    "Worker timeout, cancellation, crash and response validation",
    "Native parser fuzz smoke",
    "Worker protocol round trips and validation",
}
GTK_TESTS = {
    "HDR presentation policy",
    "GDK floating-point texture color state",
    "GTK input and accessibility at scale 1",
    "GTK input and accessibility at scale 2",
    "Viewport tile coverage and cancellation",
    "Files public preview workflow",
    "Photos public full-quality workflow",
    "GtkBuilder view loading",
    "GTK view lifecycle and navigation",
    "GTK canvas pixel presentation and lifecycle",
    "GTK viewer readiness and load errors",
    "Consumer HDR crop and selected-frame export",
}
RELEASE_TESTS = {
    "Ultra HDR public gain-map round trip",
    "Glycin frame layouts and resampling",
    "Complete 8K tile coverage",
    "GTK lifecycle stress",
    "Real-camera RAW decoding",
    "Real-world still-image fidelity",
}


def load_json(path: Path) -> list[dict[str, Any]]:
    """Reads a JSON result file and rejects invalid or missing expected content."""
    if not path.is_file():
        raise SystemExit(f"Missing Meson qualification input: {path}")
    return json.loads(path.read_text())


def run(*args: str, timeout: int = 1800) -> None:
    """Executes a release-qualification subprocess and reports failures."""
    if status := subprocess.run(args, check=False, timeout=timeout).returncode:
        raise SystemExit(status)


def verify_profile(
    info: Path, variant: str, installed: bool, parser: argparse.ArgumentParser
) -> dict[str, Any]:
    """Checks the requested build feature profile against its qualification rules."""
    options = {
        option["name"]: option["value"]
        for option in load_json(info / "intro-buildoptions.json")
    }
    expected = {"gtk": variant != "headless", "tests": True}
    if variant == "native":
        expected.update(glycin="disabled", sequence="disabled")
    elif variant in ("candidate", "release"):
        if not installed:
            parser.error(
                f"{variant} qualification requires --installed and installed ABI 5 packages"
            )
        expected.update(
            extended_tests=True,
            avif_sequence_static_hdr=True,
            glycin="enabled",
            sequence="enabled",
            ultrahdr="enabled",
            introspection="enabled",
        )
        if variant == "release" and not options.get("raw_fixtures"):
            parser.error(
                "release qualification requires -Draw_fixtures with the full manifest"
            )
        if variant == "release" and not options.get("image_corpus"):
            parser.error("release qualification requires -Dimage_corpus with a licensed manifest")
        targets = load_json(info / "intro-targets.json")
        parameters = {
            item
            for target in targets
            if target["name"] == "majoris-image-codecs"
            for group in target["target_sources"]
            for item in group.get("parameters", [])
        }
        for feature in (
            "JXL_SEQUENCE",
            "AVIF_SEQUENCE",
            "AVIF_SEQUENCE_STATIC_HDR",
            "HEIF_SEQUENCE",
            "UHDR_AVAILABLE",
            "UHDR_CONTAINERS",
        ):
            if f"-DIMAGE_CODEC_{feature}=1" not in parameters:
                parser.error(
                    f"{variant} qualification requires compatible codec support for {feature}"
                )
    for option, value in expected.items():
        if options.get(option) != value:
            parser.error(
                f"{variant} qualification requires -D{option}={str(value).lower()}"
            )

    return options


def verify_candidate_inputs(root: Path, build: Path, parser: argparse.ArgumentParser) -> None:
    """Require the complete software stack without asserting external release prerequisites."""
    info = build / "meson-info"
    configured = json.loads((info / "meson-info.json").read_text(encoding="utf-8"))
    if Path(configured["directories"]["source"]).resolve() != root:
        parser.error("Meson build is configured for a different source tree")
    verify_profile(info, "candidate", True, parser)
    source_digest(root)
    print("Candidate profile verified; licensed corpus and release identity not qualified")


def verify_release_inputs(root: Path, build: Path, parser: argparse.ArgumentParser) -> None:
    """Validate release configuration and licensed fixtures before package installation."""
    info = build / "meson-info"
    configured = json.loads((info / "meson-info.json").read_text(encoding="utf-8"))
    if Path(configured["directories"]["source"]).resolve() != root:
        parser.error("Meson build is configured for a different source tree")
    # The installed phase is planned, not asserted to have already passed.
    options = verify_profile(info, "release", True, parser)
    try:
        maintainer(root)
    except (OSError, ValueError) as error:
        parser.error(f"Release maintainer preflight failed: {error}")
    raw_root = Path(options["raw_fixtures"])
    corpus = Path(options["image_corpus"])
    if not raw_root.is_absolute() or not corpus.is_absolute():
        parser.error("Release fixture paths must be absolute")
    result = verify_raw(raw_root, root / "tests/fixtures/raw-qualification.tsv")
    if result["status"] != "verified":
        parser.error(f"RAW preflight failed: {result['reason']}")
    try:
        rows = verify_manifest(corpus)
        source_digest(root)
    except (OSError, ValueError) as error:
        parser.error(f"Release input preflight failed: {error}")
    print(
        f"Release inputs verified: {result['verified']} RAW and {len(rows)} corpus fixtures"
    )


def qualification_logs(build: Path) -> tuple[Path, Path]:
    """Return supported Meson qualification log paths without reading historical logs."""
    directory = build / "meson-logs"
    return directory / "qualification.json", directory / "testlog-qualification.json"


def read_test_results(path: Path) -> dict[str, str]:
    """Read unique, well-formed test results and reject ambiguous or truncated evidence."""
    results: dict[str, str] = {}
    for line in path.read_text(encoding="utf-8").splitlines():
        record = json.loads(line)
        if not isinstance(record, dict):
            raise ValueError("Test record is not an object")
        name = record.get("name")
        result = record.get("result")
        if not isinstance(name, str) or not name or not isinstance(result, str) or not result:
            raise ValueError("Test record is missing a name or result")
        name = name.split(" / ")[-1]
        if not name or name in results:
            raise ValueError(f"Duplicate or empty test result: {name}")
        if result == "OK" and (
            type(record.get("returncode")) is not int or record["returncode"] != 0
        ):
            raise ValueError(f"Successful test has invalid return code: {name}")
        results[name] = result
    if not results:
        raise ValueError("Qualification log is empty")
    return results


def verify_test_results(
    build: Path, gtk: bool, release: bool, jobs: int, parser: argparse.ArgumentParser,
    *, candidate: bool = False,
) -> int:
    """Rejects unexpected test failures or omissions from the Meson test record."""
    tests = {
        test["name"]: test for test in load_json(build / "meson-info/intro-tests.json")
    }
    mandatory = set(CORE_TESTS)
    suites = ["unit", "integration", "security"]
    if gtk:
        mandatory |= GTK_TESTS
    if release:
        mandatory |= RELEASE_TESTS
        suites += ["extended", "interoperability"]
    elif candidate:
        mandatory |= RELEASE_TESTS - {"Real-camera RAW decoding", "Real-world still-image fidelity"}
        suites.append("extended")
    if missing := mandatory - tests.keys():
        parser.error(
            "Required tests were not registered: " + ", ".join(sorted(missing))
        )

    # An unsuccessful or interrupted run must never reuse a previous successful log.
    candidates = qualification_logs(build)
    for path in candidates:
        path.unlink(missing_ok=True)
    run(
        "meson",
        "test",
        "-C",
        str(build),
        "--print-errorlogs",
        "--logbase",
        "qualification",
        "--num-processes",
        str(jobs),
        *(arg for suite in suites for arg in ("--suite", suite)),
    )
    logs = [path for path in candidates if path.is_file()]
    if len(logs) != 1:
        parser.error(f"Expected one fresh qualification log, found {len(logs)}")
    try:
        results = read_test_results(logs[0])
    except (OSError, ValueError) as error:
        parser.error(f"Invalid qualification evidence: {error}")
    if release or candidate:
        # Every registered test in the selected suites must execute.
        selected = {
            name
            for name, test in tests.items()
            if any(suite.rsplit(":", 1)[-1] in suites for suite in test["suite"])
        }
        if missing := selected - results.keys():
            parser.error("Release tests not executed: " + ", ".join(sorted(missing)))
        if failed := {name: result for name, result in results.items() if result != "OK"}:
            parser.error(f"Unsuccessful release test results: {failed}")
    failed = {
        name: results.get(name, "NOT EXECUTED")
        for name in mandatory
        if results.get(name) != "OK"
    }
    if failed:
        parser.error(f"Required test results: {failed}")

    return len(mandatory)


def performance_logs(build: Path) -> tuple[Path, ...]:
    """Locate only logs belonging to the dedicated fresh performance run."""
    directory = build / "meson-logs"
    return tuple(directory / name for name in (
        "performance-qualification.json", "benchmarklog-performance-qualification.json",
        "testlog-performance-qualification.json",
    ))


def parse_raster_phases(output: str, phases: tuple[str, ...], samples: int) -> dict:
    """Require ordered complete fresh-process timings and monotonic peak RSS."""
    rows = []
    for line in output.splitlines():
        if not line.startswith("Raster-phase"):
            continue
        match = re.fullmatch(
            r"Raster-phase ([a-z0-9-]+) elapsed_us=(\d+) peak_rss_kib=(\d+)", line
        )
        if match is None:
            raise ValueError("Malformed raster measurement")
        rows.append(match.groups())
    if tuple(row[0] for row in rows) != phases * samples:
        raise ValueError("Missing, duplicate or unordered raster phases")
    measurements = {phase: [] for phase in phases}
    peak = 0
    for index, (phase, elapsed, rss) in enumerate(rows):
        if index % len(phases) == 0:
            peak = 0  # Each isolated execution starts a fresh process.
        elapsed, rss = int(elapsed), int(rss)
        if elapsed <= 0 or rss <= 0 or rss < peak:
            raise ValueError(f"Invalid raster measurement: {phase}")
        measurements[phase].append({"elapsed_us": elapsed, "peak_rss_kib": rss})
        peak = rss
    return measurements


def read_raster_measurements(log: Path) -> dict:
    """Validate complete positive per-phase timings and Linux RSS high-water marks."""
    measurements = {}
    for line in log.read_text(encoding="utf-8").splitlines():
        record = json.loads(line)
        name = record["name"].split(" / ")[-1]
        if name not in RASTER_BENCHMARKS:
            continue
        output = record.get("stdout")
        if not isinstance(output, str):
            raise ValueError(f"Missing raster benchmark output: {name}")
        phases = RASTER_BENCHMARKS[name]
        if any(phase in measurements for phase in phases):
            raise ValueError(f"Duplicate raster benchmark: {name}")
        measurements.update(parse_raster_phases(output, phases, RASTER_SAMPLES))
    expected = {phase for phases in RASTER_BENCHMARKS.values() for phase in phases}
    if measurements.keys() != expected:
        raise ValueError("Incomplete raster measurements")
    return measurements


def verify_performance_results(build: Path) -> dict:
    """Execute every registered performance benchmark and bind the fresh log."""
    selected = {
        item["name"] for item in load_json(build / "meson-info/intro-benchmarks.json")
        if any(suite.rsplit(":", 1)[-1] == "performance" for suite in item["suite"])
    }
    if not RASTER_BENCHMARKS.keys() <= selected:
        raise ValueError("Required raster benchmarks are not registered")
    candidates = performance_logs(build)
    for path in candidates:
        path.unlink(missing_ok=True)
    run("meson", "test", "-C", str(build), "--benchmark", "--suite", "performance",
        "--logbase", "performance-qualification", "--print-errorlogs", timeout=14400)
    logs = [path for path in candidates if path.is_file()]
    if len(logs) != 1:
        raise ValueError("Expected one fresh performance qualification log")
    results = read_test_results(logs[0])
    if set(results) != selected or any(result != "OK" for result in results.values()):
        raise ValueError("Performance qualification omitted or failed benchmarks")
    return {
        "log": logs[0].name,
        "sha256": hashlib.sha256(logs[0].read_bytes()).hexdigest(),
        "benchmarks": sorted(selected),
        "raster_measurements": read_raster_measurements(logs[0]),
    }


def verify_log(log: Path, software: dict, *, candidate: bool = False) -> None:
    """Revalidate the exact software test log against the selected mandatory profile."""
    if (not log.is_file() or log.is_symlink() or
            hashlib.sha256(log.read_bytes()).hexdigest() !=
            software.get("qualification_log_sha256")):
        raise ValueError("Software qualification log changed or is not recorded")
    mandatory = CORE_TESTS | GTK_TESTS | RELEASE_TESTS
    if candidate:
        mandatory -= {"Real-camera RAW decoding", "Real-world still-image fidelity"}
    results = read_test_results(log)
    if (software.get("required_tests_passed") != len(mandatory) or
            not all(results.get(name) == "OK" for name in mandatory)):
        raise ValueError("Mandatory software qualification is incomplete")
    if any(result != "OK" for result in results.values()):
        raise ValueError("Unexpected unsuccessful software test result")


def verify_performance_log(logs: Path, software: dict) -> str:
    """Revalidate recorded benchmark execution and reconstruct the raw phase evidence."""
    evidence = software.get("performance_evidence")
    if (not isinstance(evidence, dict) or
            software.get("performance_workloads") != "executed_not_compared"):
        raise ValueError("Missing performance qualification evidence")
    candidates = [logs / path.name for path in performance_logs(logs.parent)
                  if (logs / path.name).is_file()]
    if (len(candidates) != 1 or candidates[0].is_symlink() or
            candidates[0].name != evidence.get("log")):
        raise ValueError("Expected one fresh performance log")
    path = candidates[0]
    digest = hashlib.sha256(path.read_bytes()).hexdigest()
    if digest != evidence.get("sha256"):
        raise ValueError("Performance log changed")
    results = read_test_results(path)
    if (evidence.get("benchmarks") != sorted(results) or
            not RASTER_BENCHMARKS.keys() <= results.keys() or
            any(result != "OK" for result in results.values())):
        raise ValueError("Incomplete performance qualification")
    if evidence.get("raster_measurements") != read_raster_measurements(path):
        raise ValueError("Raster measurements changed")
    return digest


def verify_recorded_software_logs(logs: Path, software: dict, *,
                                  candidate: bool = False) -> tuple[Path, ...]:
    """Require the current software, benchmark and two installation-cycle logs."""
    if not logs.is_dir() or logs.is_symlink():
        raise ValueError("Missing or substituted software qualification log directory")
    candidates = [logs / path.name for path in qualification_logs(logs.parent)
                  if (logs / path.name).is_file()]
    if len(candidates) != 1:
        raise ValueError("Expected one fresh software qualification log")
    verify_log(candidates[0], software, candidate=candidate)
    verify_performance_log(logs, software)
    verify_cycle_logs(logs, software)
    return (candidates[0], logs / software["performance_evidence"]["log"],
            logs / "installed-cycle-1.log", logs / "installed-cycle-2.log")


def verify_abi(build: Path, gtk: bool, without_glycin: bool) -> None:
    """Checks versioned exported-symbol baselines for the selected release mode."""
    scripts = Path(__file__).resolve().parent
    libraries = [build / "src/core/libmajoris-image.so.5"]
    if gtk:
        libraries.append(build / "src/gtk/libmajoris-image-gtk4.so.5")
    abi_options = ["--without-glycin"] if without_glycin else []
    run(
        sys.executable,
        str(scripts / "check_abi.py"),
        *abi_options,
        *(str(path) for path in libraries),
    )


def main(argv: list[str] | None = None) -> int:
    """Evaluates the release candidate against build, test, and ABI qualification
    gates.
    """
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build", type=Path)
    parser.add_argument(
        "--variant",
        choices=("full", "headless", "native", "candidate", "release"),
        default="release",
    )
    parser.add_argument("--jobs", type=int, default=4)
    parser.add_argument(
        "--preflight",
        action="store_true",
        help="Check candidate or full release inputs without installing packages",
    )
    parser.add_argument(
        "--installed",
        action="store_true",
        help="Run installed consumer checks against packages in this environment",
    )
    parser.add_argument("--package-evidence", type=Path, help="Fresh evidence from qualify-debian.sh")
    args = parser.parse_args(argv)
    if args.jobs < 1:
        parser.error("--jobs must be positive")
    build = args.build.resolve()
    info = build / "meson-info"
    if not info.is_dir():
        parser.error(f"Configure the Meson build before qualifying it: {build}")
    root = Path(__file__).resolve().parents[2]
    candidate = args.variant == "candidate"
    packaged = args.variant in ("candidate", "release")
    report = build / "meson-logs" / (
        "candidate-evidence.json" if candidate else "release-evidence.json"
    )
    if args.preflight:
        if not packaged or args.installed or args.package_evidence is not None:
            parser.error("Use --preflight only with candidate or release profiles")
        try:
            if candidate:
                verify_candidate_inputs(root, build, parser)
            else:
                verify_release_inputs(root, build, parser)
        except (OSError, ValueError, KeyError, TypeError) as error:
            parser.error(f"Invalid release inputs: {error}")
        return 0
    if packaged:
        # Both profiles replace the same qualification and performance logs.
        for name in ("candidate-evidence.json", "release-evidence.json"):
            (report.parent / name).unlink(missing_ok=True)
        if args.package_evidence is None:
            parser.error("Run qualify-debian.sh to qualify both Debian installation cycles")
        try:
            evidence = json.loads(args.package_evidence.read_text(encoding="utf-8"))
            verify_packages(root, evidence)
            verify_cycle_logs(build / "meson-logs", evidence)
            configured = json.loads((info / "meson-info.json").read_text(encoding="utf-8"))
            if Path(configured["directories"]["source"]).resolve() != root:
                raise ValueError("Meson build is configured for a different source tree")
            if not candidate:
                maintainer(root)
            digest = source_digest(root)
        except (OSError, ValueError, KeyError, subprocess.SubprocessError) as error:
            parser.error(f"Invalid package qualification evidence: {error}")
    run("meson", "setup", "--reconfigure", str(build))
    options = verify_profile(info, args.variant, args.installed, parser)
    gtk = args.variant != "headless"
    if args.variant == "release":
        run(
            sys.executable,
            str(Path(__file__).with_name("verify_raw_fixtures.py")),
            "--root", options["raw_fixtures"],
            "--output", str(build / "meson-logs/raw-preflight.json"),
        )
    count = verify_test_results(
        build, gtk, args.variant == "release", args.jobs, parser, candidate=candidate
    )
    verify_abi(build, gtk, options.get("glycin") == "disabled")
    if args.installed:
        run(
            sys.executable,
            str(Path(__file__).with_name("installed_consumers.py")),
            str(build / "tests/large.tiff"),
        )
    if packaged:
        run(sys.executable, str(Path(__file__).with_name("installed_consumers.py")), "--gainmap")
        try:
            performance = verify_performance_results(build)
            verify_packages(root, evidence)
            verify_cycle_logs(build / "meson-logs", evidence)
            if source_digest(root) != digest:
                raise ValueError("Source changed during release qualification")
        except (OSError, ValueError, subprocess.SubprocessError) as error:
            parser.error(str(error))
        report.write_text(json.dumps({
            "status": "candidate_software_checked" if candidate else "software_qualified",
            "source_sha256": digest,
            "required_tests_passed": count, "packages": evidence["packages"],
            "qualification_log_sha256": hashlib.sha256(
                next(path for path in qualification_logs(build) if path.is_file()).read_bytes()
            ).hexdigest(),
            "installation_cycles": 2, "cycle_log_sha256": evidence["cycle_log_sha256"],
            "performance_workloads": "executed_not_compared",
            "performance_evidence": performance,
            "physical_display": "not_measured", "physical_gpu": "not_measured",
            "application_repositories": "not_tested",
            "licensed_corpus": "not_qualified" if candidate else "verified",
            "release_identity": "not_qualified" if candidate else "verified",
        }, indent=2) + "\n", encoding="utf-8")
    print(f"{args.variant} qualification passed {count} required tests")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
