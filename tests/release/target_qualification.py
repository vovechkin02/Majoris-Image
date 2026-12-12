"""Prepare and validate source-bound records of real application and display tests."""

import argparse
import hashlib
import json
import math
import os
import statistics
import subprocess
import sys
import tempfile
from pathlib import Path

from collect_performance import benchmark_harness_hash, verify_measurement_identity
from compare_performance import compare
from package_evidence import command, valid_digest, verify as verify_packages
from qualify import verify_recorded_software_logs
from source_release import source_digest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "support"))
from make_display_patches import generate  # noqa: E402

APPLICATION_CASES = {
    "photos": (
        "Open SDR, wide-gamut, HDR and camera RAW images; verify orientation and colors",
        "Zoom and pan a large image; navigate quickly; check canceled selections",
        "Crop HDR and transparent images; reopen exports and compare original-resolution pixels",
        "Convert a still and a complete animation; retain color, HDR and timing where supported",
    ),
    "files": (
        "Browse thumbnails including HDR, RAW and uncommon supported formats",
        "Rapidly change selections; check correct preview, cancellation and error recovery",
        "Replace or modify a source; verify stale thumbnails and previews are invalidated",
        "Reuse shared desktop thumbnails across process restarts and check all four standard sizes",
        "Reuse a larger cached thumbnail at a smaller size, verify no source decode on a hit, and check invalidation after source changes",
        "Close and reopen preview panels; measure ordinary preview latency and host memory",
    ),
    "paintbrush": (
        "Open a raster, initialize the mutable buffer, and verify original-pixel coordinates",
        "Draw using host-owned tools; verify changed pixels, alpha, zoom and dirty-region updates",
        "Exercise actual stylus pressure, mouse input and contact cancellation without stuck input",
        "Save an immutable snapshot through typed conversion; reopen and compare pixels and dimensions",
        "Import a 24 MP RGBA8 image, edit visible and distant pixels, export the full raster and a region without a full snapshot, and reopen to compare pixels and dimensions",
        "Fit a 24 MP raster, zoom to actual size at display scales 1 and 2, edit a region and verify original-pixel coordinates and texture sampling",
        "Open HDR pixels in floating-point storage; verify preserve-HDR and explicit SDR export",
        "Import a tagged fallback image; verify color provenance survives edits and export enforces the documented fidelity policy",
    ),
    "media": (
        "Open a real Motion Photo or Live Photo and hand its companion to Media",
        "Capture SDR and HDR decoded frames; verify timestamp, color and alpha where present",
        "Crop and export a captured HDR frame after changing the displayed source",
    ),
}
DISPLAY_CASES = (
    "Switch automatic and SDR policy repeatedly without stale textures",
    "Change output mode or move between SDR and HDR monitors; verify fallback and recovery",
    "Compare tiled and full-image presentation, animation and crop preview",
    "Verify SDR reference white and alpha blending against independent reference targets",
)
DISPLAY_FIELDS = (
    "monitor", "firmware", "display_mode", "calibration", "instrument",
    "instrument_calibration", "ambient_conditions", "patch_geometry", "target_basis",
    "gtk", "compositor", "renderer", "gpu", "driver",
)


def read_json(path: Path) -> dict:
    """Read a JSON object, rejecting other top-level types."""
    value = json.loads(path.read_text(encoding="utf-8"))
    if not isinstance(value, dict):
        raise ValueError(f"Expected a JSON object: {path}")
    return value


def sha256(path: Path) -> str:
    """Hash evidence bytes without retaining the entire artifact in memory."""
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def require(condition: bool, message: str) -> None:
    """Reject incomplete or contradictory qualification records."""
    if not condition:
        raise ValueError(message)


def text(value: object) -> bool:
    """Recognize nonempty operator-supplied descriptions."""
    return isinstance(value, str) and bool(value.strip())


def number(value: object) -> bool:
    """Recognize finite numeric measurements, excluding Boolean values."""
    return type(value) in (int, float) and math.isfinite(value)


def verify_software(root: Path, software: dict, *, candidate: bool = False) -> str:
    """Require current software qualification and the exact installed packages."""
    digest = source_digest(root)
    expected = "candidate_software_checked" if candidate else "software_qualified"
    require(software.get("status") == expected
            and software.get("source_sha256") == digest
            and type(software.get("required_tests_passed")) is int
            and software["required_tests_passed"] > 0,
            "Software qualification is missing or stale")
    verify_packages(root, dict(software, status="installed_consumers_passed"))
    return digest


def cases(descriptions: tuple[str, ...]) -> list[dict]:
    """Construct unchecked scenarios rather than prefilled successful results."""
    return [{"case": case, "result": "not_tested", "notes": "", "evidence": ""}
            for case in descriptions]


def application_record(name: str) -> dict:
    """Create an unchecked application record for a new live identity capture."""
    return {
        "revision": "",
        "binary_sha256": "",
        "runtime_evidence": "",
        "scenarios": cases(APPLICATION_CASES[name]),
        "performance": {
            "workload": "",
            "sample_ms": [],
            "median_limit_ms": None,
            "peak_rss_mib": None,
            "rss_limit_mib": None,
            "evidence": "",
        },
    }


def display_record(mode: str, patches: list[dict]) -> dict:
    """Create measurement slots for one SDR or HDR configuration."""
    return {
        "mode": mode,
        **dict.fromkeys(DISPLAY_FIELDS, ""),
        "measurements": [
            {"file": patch["file"], "policy": policy, "presentation_status": "",
             "target": None, "tolerance": None, "measured": None}
            for patch in patches for policy in ("automatic", "sdr")
        ],
        "measurement_evidence": "",
        "scenarios": cases(DISPLAY_CASES),
    }


def prepare(root: Path, software_path: Path, directory: Path, *,
            candidate: bool = False) -> None:
    """Create a fresh target worksheet and independently generated reference patches."""
    software = read_json(software_path)
    digest = verify_software(root, software, candidate=candidate)
    logs = verify_recorded_software_logs(software_path.parent, software, candidate=candidate)
    require(not directory.is_relative_to(root), "Use an evidence directory outside the source")
    directory.mkdir(parents=True, exist_ok=False)
    software_copy = directory / "software-evidence.json"
    software_copy.write_bytes(software_path.read_bytes())
    copied_logs = directory / "software-logs"
    copied_logs.mkdir()
    for path in logs:
        (copied_logs / path.name).write_bytes(path.read_bytes())
    verify_recorded_software_logs(copied_logs, read_json(software_copy), candidate=candidate)
    generate(directory / "patches")
    patches = read_json(directory / "patches/reference.json")["patches"]
    record = {
        "source_sha256": digest, "software_sha256": sha256(software_copy),
        "profile": "candidate" if candidate else "release",
        "operator": "", "session": "",
        "applications": {name: application_record(name) for name in APPLICATION_CASES},
        "displays": [display_record(mode, patches) for mode in ("sdr", "hdr")],
        "matched_performance": "",
        "matched_baseline_measurements": "",
        "matched_candidate_measurements": "",
    }
    (directory / "target-record.json").write_text(json.dumps(record, indent=2) + "\n",
                                                   encoding="utf-8")


def mapped_imagekit_libraries(name: str, maps: str) -> dict[str, str]:
    """Match live mappings against the installed Debian library paths, not search paths."""
    libraries = {}
    mapped = [line.split(maxsplit=5) for line in maps.splitlines()
              if len(line.split(maxsplit=5)) == 6]
    for package, library in (("libmajoris-image5", "libmajoris-image.so.5"),
                             ("libmajoris-image-gtk4-5", "libmajoris-image-gtk4.so.5")):
        if name == "media" and package == "libmajoris-image-gtk4-5":
            continue
        candidates = [Path(path) for path in command("dpkg-query", "-L", package).splitlines()
                      if Path(path).name == library]
        require(len(candidates) == 1, f"Expected one installed {library} path")
        path = str(candidates[0].resolve(strict=True))
        entries = [row for row in mapped if row[5] == path]
        require(bool(entries), f"Live {name} process does not map installed {library}")
        require(not any(Path(row[5]).name.startswith(library) and row[5] != path
                        for row in mapped), f"Multiple builds of {library} are mapped")
        identity = Path(path).stat()
        for row in entries:
            device = tuple(int(part, 16) for part in row[3].split(":"))
            require(device == (os.major(identity.st_dev), os.minor(identity.st_dev))
                    and int(row[4]) == identity.st_ino,
                    f"Live mapping does not match installed file identity: {library}")
        libraries[library] = path
    return libraries


def capture_application(root: Path, directory: Path, name: str, pid: int,
                        revision: str, *, candidate: bool = False) -> None:
    """Capture the actual executable and installed ImageKit libraries mapped by a live app."""
    require(name in APPLICATION_CASES and pid > 0 and text(revision),
            "Provide a supported application, positive PID and build revision")
    software_path = directory / "software-evidence.json"
    software = read_json(software_path)
    digest = verify_software(root, software, candidate=candidate)
    verify_recorded_software_logs(directory / "software-logs", software, candidate=candidate)
    record_path = directory / "target-record.json"
    record = read_json(record_path)
    require(record.get("profile") == ("candidate" if candidate else "release")
            and record.get("source_sha256") == digest
            and record.get("software_sha256") == sha256(software_path),
            "Target record belongs to different software evidence")
    process = Path("/proc") / str(pid)
    executable = (process / "exe").resolve(strict=True)
    binary_hash = sha256(process / "exe")
    libraries = mapped_imagekit_libraries(name, (process / "maps").read_text(encoding="utf-8"))
    require((process / "exe").resolve(strict=True) == executable
            and sha256(process / "exe") == binary_hash
            and mapped_imagekit_libraries(name, (process / "maps").read_text(encoding="utf-8"))
            == libraries,
            "Application changed during runtime capture")
    evidence = {"application": name, "revision": revision, "pid": pid,
                "executable": str(executable), "binary_sha256": binary_hash,
                "source_sha256": digest, "software_sha256": sha256(software_path),
                "mapped_libraries": libraries}
    filename = f"{name}-runtime.json"
    # A new capture must not inherit workflow outcomes or performance results
    # observed under an earlier application process or build.
    (directory / "target-evidence.json").unlink(missing_ok=True)
    (directory / "candidate-integration-evidence.json").unlink(missing_ok=True)
    app = application_record(name)
    app.update(revision=revision, binary_sha256=binary_hash, runtime_evidence=filename)
    record["applications"][name] = app
    with tempfile.TemporaryDirectory(dir=directory) as temporary:
        staged = Path(temporary)
        (staged / filename).write_text(
            json.dumps(evidence, indent=2) + "\n", encoding="utf-8"
        )
        (staged / record_path.name).write_text(
            json.dumps(record, indent=2) + "\n", encoding="utf-8"
        )
        # Publish the unchecked worksheet first: interrupted capture cannot
        # leave old passing observations paired with a new runtime record.
        (staged / record_path.name).replace(record_path)
        (staged / filename).replace(directory / filename)


def attachment(directory: Path, name: object, hashes: dict) -> Path:
    """Record a nonempty, local evidence file without following substituted paths."""
    require(text(name), "Missing evidence attachment")
    relative = Path(name)
    require(not relative.is_absolute() and ".." not in relative.parts,
            f"Evidence path must be relative: {name}")
    path = directory / relative
    require(path.resolve().is_relative_to(directory) and path.is_file()
            and not any(part.is_symlink() for part in (path, *path.parents)
                        if part != directory and part.is_relative_to(directory))
            and path.stat().st_size > 0, f"Invalid evidence attachment: {name}")
    require(relative.as_posix() not in ("target-record.json", "target-evidence.json", "software-evidence.json", "candidate-integration-evidence.json")
            and relative.parts[0] not in ("patches", "software-logs"),
            f"Not observational evidence: {name}")
    hashes[relative.as_posix()] = sha256(path)
    return path


def verify_cases(records: list, descriptions: tuple[str, ...], directory: Path,
                 hashes: dict) -> None:
    """Require every scenario exactly once, with a passing observation and evidence."""
    require(len(records) == len(descriptions)
            and {row["case"] for row in records} == set(descriptions),
            "Missing or duplicate scenarios")
    for row in records:
        require(row.get("result") == "passed" and text(row.get("notes")),
                f"Scenario not passed: {row['case']}")
        attachment(directory, row.get("evidence"), hashes)


def verify_application_performance(record: dict, directory: Path, hashes: dict) -> None:
    """Check actual application workload samples against recorded acceptance budgets."""
    samples = record.get("sample_ms")
    require(text(record.get("workload")) and isinstance(samples, list)
            and len(samples) >= 3 and all(number(value) and value > 0 for value in samples),
            "Missing actual application latency samples")
    for field in ("median_limit_ms", "peak_rss_mib", "rss_limit_mib"):
        require(number(record.get(field)) and record[field] > 0,
                f"Missing positive application measurement: {field}")
    require(statistics.median(samples) <= record["median_limit_ms"]
            and record["peak_rss_mib"] <= record["rss_limit_mib"],
            "Application latency or host memory exceeds recorded budget")
    attachment(directory, record.get("evidence"), hashes)


def verify_display(display: dict, patches: list[dict], directory: Path, hashes: dict) -> None:
    """Check measured values against explicitly supplied independent target tolerances."""
    require(all(text(display.get(field)) for field in DISPLAY_FIELDS),
            "Incomplete display, calibration or target description")
    require(display["renderer"].lower() != "cairo", "Cairo is not physical HDR qualification")
    expected = {(patch["file"], policy) for patch in patches for policy in ("automatic", "sdr")}
    rows = display["measurements"]
    require(len(rows) == len(expected)
            and {(row["file"], row["policy"]) for row in rows} == expected,
            "Missing or duplicate patch measurements")
    hdr_files = {patch["file"] for patch in patches if patch["source_reference_nits"] is not None}
    for row in rows:
        hdr = row["file"] in hdr_files
        status = ("HDR_SUBMITTED" if hdr and display["mode"] == "hdr" and row["policy"] == "automatic"
                  else "SDR_TONE_MAPPED" if hdr else "SDR")
        require(row.get("presentation_status") == status,
                f"Unexpected presentation status: {row['file']} {row['policy']}")
        for field in ("target", "measured", "tolerance"):
            values = row.get(field)
            require(isinstance(values, list) and len(values) == 3 and all(map(number, values)),
                    f"Missing finite luminance/x/y {field}: {row['file']}")
        for values in (row["target"], row["measured"]):
            require(values[0] > 0 and values[1] >= 0 and values[2] > 0
                    and values[1] + values[2] <= 1.000001, "Invalid luminance or chromaticity")
        require(all(value > 0 for value in row["tolerance"]), "Tolerances must be positive")
        require(all(abs(a - b) <= limit for a, b, limit in
                    zip(row["target"], row["measured"], row["tolerance"], strict=True)),
                f"Patch outside recorded tolerance: {row['file']} {row['policy']}")
    attachment(directory, display.get("measurement_evidence"), hashes)
    verify_cases(display["scenarios"], DISPLAY_CASES, directory, hashes)


def verify_applications(record: dict, digest: str, directory: Path, hashes: dict) -> None:
    """Require real application identities, every workflow and observed budgets."""
    apps = record["applications"]
    require(set(apps) == set(APPLICATION_CASES), "Missing application records")
    for name, descriptions in APPLICATION_CASES.items():
        app = apps[name]
        binary = app.get("binary_sha256")
        require(text(app.get("revision")) and isinstance(binary, str) and len(binary) == 64
                and all(char in "0123456789abcdef" for char in binary), f"Missing application identity: {name}")
        runtime = read_json(attachment(directory, app.get("runtime_evidence"), hashes))
        required_libraries = {"libmajoris-image.so.5"}
        if name != "media":
            required_libraries.add("libmajoris-image-gtk4.so.5")
        require(runtime.get("application") == name and runtime.get("revision") == app["revision"]
                and runtime.get("binary_sha256") == binary
                and runtime.get("source_sha256") == digest
                and runtime.get("software_sha256") == record["software_sha256"]
                and text(runtime.get("executable"))
                and type(runtime.get("pid")) is int and runtime["pid"] > 0
                and isinstance(runtime.get("mapped_libraries"), dict)
                and set(runtime["mapped_libraries"]) == required_libraries
                and all(text(path) and Path(path).is_absolute()
                        for path in runtime["mapped_libraries"].values()),
                f"Invalid live runtime evidence: {name}")
        verify_cases(app["scenarios"], descriptions, directory, hashes)
        verify_application_performance(app["performance"], directory, hashes)


def validate(root: Path, directory: Path, *, candidate: bool = False) -> dict:
    """Validate recorded target observations, without claiming to measure hardware."""
    software_path = directory / "software-evidence.json"
    software = read_json(software_path)
    digest = verify_software(root, software, candidate=candidate)
    verify_recorded_software_logs(directory / "software-logs", software, candidate=candidate)
    record_path = directory / "target-record.json"
    record = read_json(record_path)
    require(record.get("profile") == ("candidate" if candidate else "release")
            and record.get("source_sha256") == digest
            and record.get("software_sha256") == sha256(software_path),
            "Target record belongs to different software evidence")
    require(text(record.get("operator")) and text(record.get("session")), "Missing operator or session")
    hashes = {}
    verify_applications(record, digest, directory, hashes)
    if candidate:
        require(source_digest(root) == digest, "Source changed during integration validation")
        return {"status": "recorded_candidate_integration_checks_passed",
                "source_sha256": digest, "software_sha256": sha256(software_path),
                "record_sha256": sha256(record_path), "attachments": hashes,
                "publication_eligible": False, "operator_review_required": True}
    require(not (directory / "patches").is_symlink(), "Reference patch directory is substituted")
    with tempfile.TemporaryDirectory() as temp:
        reference = Path(temp)
        generate(reference)
        patches = read_json(reference / "reference.json")["patches"]
        for path in reference.iterdir():
            actual = directory / "patches" / path.name
            require(actual.is_file() and not actual.is_symlink() and sha256(actual) == sha256(path),
                    f"Reference patch changed: {path.name}")
    displays = record["displays"]
    require({display["mode"] for display in displays} == {"sdr", "hdr"},
            "Both SDR and HDR configurations must be measured")
    for display in displays:
        verify_display(display, patches, directory, hashes)
    matched = read_json(attachment(directory, record.get("matched_performance"), hashes))
    gpu = matched.get("physical_gpu_qualification")
    require(matched.get("candidate_release_source_sha256") == digest
            and matched.get("status") == "passed_cpu_and_gpu"
            and matched.get("cpu_performance_qualification") == "passed"
            and matched.get("gpu_candidate_build") is True
            and isinstance(gpu, dict) and gpu.get("qualification") == "measured"
            and gpu.get("exit_code") == 0 and gpu.get("failure_reason") is None
            and type(gpu.get("gpu_samples")) is int and gpu["gpu_samples"] > 0
            and number(gpu.get("gpu_memory_peak_mib")) and gpu["gpu_memory_peak_mib"] > 0,
            "Current matched CPU and candidate GPU evidence required")
    baseline = attachment(directory, record.get("matched_baseline_measurements"), hashes)
    current = attachment(directory, record.get("matched_candidate_measurements"), hashes)
    require(matched.get("measurement_sha256") == {
        "baseline": sha256(baseline), "candidate": sha256(current)},
        "Matched measurement attachments differ from the qualification run")
    earlier = read_json(baseline)
    candidate_measurements = read_json(current)
    harness = benchmark_harness_hash(root)
    reference_digest = matched.get("reference_release_source_sha256")
    require(valid_digest(reference_digest) and matched.get("harness_sha256") == harness,
            "Matched reference identity or harness is missing or stale")
    verify_measurement_identity(earlier, reference_digest, harness)
    verify_measurement_identity(candidate_measurements, digest, harness)
    require(compare(earlier, candidate_measurements)["status"] == "passed",
            "Raw matched performance comparison did not pass")
    require(source_digest(root) == digest, "Source changed during target evidence validation")
    return {"status": "recorded_target_checks_passed", "source_sha256": digest,
            "software_sha256": sha256(software_path), "record_sha256": sha256(record_path),
            "attachments": hashes, "display_configurations": len(displays),
            "measurement_count": sum(len(display["measurements"]) for display in displays),
            "operator_review_required": True}


def main() -> int:
    """Prepare or validate a target evidence directory on the provisioned system."""
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("action", choices=("prepare", "capture-app", "check"))
    parser.add_argument("directory", type=Path)
    parser.add_argument("--software", type=Path)
    parser.add_argument("--candidate", action="store_true",
                        help="Record application integration only; never qualify publication")
    parser.add_argument("--application", choices=tuple(APPLICATION_CASES))
    parser.add_argument("--pid", type=int)
    parser.add_argument("--revision")
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[2]
    directory = args.directory.resolve()
    try:
        require(not directory.is_relative_to(root), "Use an evidence directory outside the source")
        if args.action == "prepare":
            require(args.software is not None, "Provide fresh --software evidence")
            prepare(root, args.software, directory, candidate=args.candidate)
        elif args.action == "capture-app":
            require(args.pid is not None, "Provide the live application --pid")
            capture_application(root, directory, args.application, args.pid, args.revision,
                                candidate=args.candidate)
        else:
            output = directory / ("candidate-integration-evidence.json" if args.candidate
                                  else "target-evidence.json")
            output.unlink(missing_ok=True)
            result = validate(root, directory, candidate=args.candidate)
            output.write_text(json.dumps(result, indent=2) + "\n", encoding="utf-8")
    except (OSError, ValueError, KeyError, TypeError, AttributeError, OverflowError, subprocess.SubprocessError) as error:
        parser.error(str(error))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
