#!/usr/bin/env python3
"""Prepare an earlier source ZIP with the exact current performance harness.

Benchmark and measurement support files are synchronized. Runtime algorithms
remain from the earlier archive; an explicit, hash-checked historical build
repair is optional. The destination is a NEW directory, never an in-place overwrite.
"""

import argparse
import hashlib
import json
import stat
import subprocess
import sys
import zipfile
from pathlib import Path


# The reference archive predates this qualification suite; it does not
# contain these release-only helpers. They must be installed alongside the
# matched Meson test registration, without modifying its production source.
NEW_SUPPORT_FILES = (
    "tests/benchmarks/benchmark-presentation.c",
    "tests/release/test_platform_qualification.py",
    "tests/release/qualify_matched.py",
    "tests/release/verify_raw_fixtures.py",
    "tests/release/test_memory_diagnostics.py",
    "tests/release/test_gpu_profiler.py",
    "tests/benchmarks/diagnose_viewer_memory.py",
    "tests/benchmarks/measure_gpu_memory.py",
    "tests/benchmarks/viewer-memory.c",
    "tests/benchmarks/viewer-memory.h",
    "tests/release/compare_performance.py",
    "tests/release/installed_consumers.py",
    "tests/release/package_evidence.py",
    "tests/release/prepare_baseline.py",
    "tests/release/qualify.py",
    "tests/release/qualify_performance.py",
    "tests/release/source_release.py",
    "tests/release/test_compare_performance.py",
    "tests/release/verify_image_corpus.py",
)

HARNESS_FILES = (
    "tests/benchmarks/benchmark-viewer-lifecycle.vala",
    "tests/benchmarks/benchmark-scheduler.vala",
    "tests/benchmarks/benchmark.vala",
    "tests/benchmarks/run_benchmarks.py",
    "tests/benchmarks/meson.build",
    "tests/meson.build",
    "tests/support/make_apng_benchmarks.py",
    "tests/support/make-fixtures.c",
    "tests/release/collect_performance.py",
    "tests/integration/test-large-mutable-pixels.vala",
    "tests/integration/test-image-canvas.vala",
    "tests/support/raster-measurement.vala",
    "tests/support/run_isolated.py",
    "tests/support/verify_raster_worker.py",
) + NEW_SUPPORT_FILES


# Only these audited RenderOptions source snapshots are eligible for the repair.
ROTATION_SOURCE = "src/core/render-options.vala"
ROTATION_PREIMAGES = frozenset({
    "01ded62eeb0e76242114eb1dae11157e68268462a75993076f2d088c134d9e71",
    "34846b105654b9a6e421520120db278366c5fd0a2ef354c8f4cf58ff90738a13",
})
ROTATION_GUARD = b"#if WORKER_PROCESS || HAVE_GLYCIN || RENDER_OPTIONS_TEST\n"
FIXED_ROTATION_GUARD = (
    b"#if WORKER_PROCESS || CORE_WORKER_CLIENT || HAVE_GLYCIN || RENDER_OPTIONS_TEST\n"
)


def repair_rotation_guard(root: Path) -> dict:
    """Expose the existing helper in Core; refuse unknown historical source bytes."""
    path = root / ROTATION_SOURCE
    before = path.read_bytes()
    original = hashlib.sha256(before).hexdigest()
    if original not in ROTATION_PREIMAGES or before.count(ROTATION_GUARD) != 1:
        raise ValueError("Unrecognized baseline rotation-helper source; no repair applied")
    after = before.replace(ROTATION_GUARD, FIXED_ROTATION_GUARD, 1)
    path.write_bytes(after)
    return {"path": ROTATION_SOURCE, "before_sha256": original,
            "after_sha256": hashlib.sha256(after).hexdigest(),
            "reason": "Expose existing rotation helper in Glycin-disabled Core"}


def prepare(archive: Path, candidate: Path, destination: Path,
            repair_disabled_glycin: bool = False) -> dict:
    """Extract safely, synchronize the harness, and record any authorized build repair."""
    if destination.exists():
        raise ValueError("Destination must not exist; use a fresh baseline directory")
    if destination == candidate or candidate in destination.parents:
        raise ValueError("Never prepare the baseline inside the candidate source")
    for name in HARNESS_FILES:
        if not (candidate / name).is_file():
            raise ValueError(f"Candidate benchmark harness is missing {name}")
    destination.mkdir(parents=True)
    original_hashes = {}
    with zipfile.ZipFile(archive) as source:
        if source.testzip() is not None:
            raise ValueError("Earlier archive is corrupt")
        files = set(source.namelist())
        for name in HARNESS_FILES:
            if name not in files and name not in NEW_SUPPORT_FILES:
                raise ValueError(f"Earlier archive lacks required benchmark {name}")
        if len(files) != len(source.infolist()):
            raise ValueError("Duplicate entries in baseline archive")
        for member in source.infolist():
            path = destination / member.filename
            if not path.resolve().is_relative_to(destination.resolve()):
                raise ValueError(f"Unsafe archive path: {member.filename}")
            mode = member.external_attr >> 16
            if stat.S_ISLNK(mode):
                raise ValueError(
                    f"Baseline archive contains a symbolic link: {member.filename}"
                )
            if member.is_dir():
                path.mkdir(parents=True, exist_ok=True)
                continue
            data = source.read(member)
            original_hashes[member.filename] = hashlib.sha256(data).hexdigest()
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(data)
            path.chmod(mode & 0o777 or 0o644)
    for name in HARNESS_FILES:
        destination.joinpath(name).parent.mkdir(parents=True, exist_ok=True)
        target = destination / name
        origin = candidate / name
        target.write_bytes(origin.read_bytes())
        target.chmod(stat.S_IMODE(origin.stat().st_mode))
    repairs = []
    if repair_disabled_glycin:
        repairs.append(repair_rotation_guard(destination))
    # Verify every non-harness file, allowing only the explicitly recorded repair.
    for path in destination.rglob("*"):
        if not path.is_file():
            continue
        name = path.relative_to(destination).as_posix()
        if name not in HARNESS_FILES:
            expected = (repairs[0]["after_sha256"] if repairs and name == ROTATION_SOURCE
                        else original_hashes[name])
            if hashlib.sha256(path.read_bytes()).hexdigest() != expected:
                raise RuntimeError(f"Unexpected baseline source change: {name}")
    # Check the actual baseline-side imports, not just the candidate interpreter.
    subprocess.run([sys.executable, "-B", "-c",
                    "import collect_performance, compare_performance, qualify_matched"],
                   cwd=destination / "tests/release", check=True, timeout=30)
    return {
        "status": "baseline_tree_prepared_not_qualified",
        "production_build_repairs": repairs,
        "harness_sha256": {
            name: hashlib.sha256((destination / name).read_bytes()).hexdigest()
            for name in HARNESS_FILES
        },
        "source_archive": archive.name,
        "source_archive_sha256": hashlib.sha256(archive.read_bytes()).hexdigest(),
        "harness_files": list(HARNESS_FILES),
        "destination": str(destination),
    }


def main() -> int:
    """Create an isolated earlier source tree without editing production algorithms."""
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--archive", type=Path, required=True)
    parser.add_argument("--candidate", type=Path, required=True)
    parser.add_argument("--destination", type=Path, required=True)
    parser.add_argument("--report", type=Path, required=True)
    parser.add_argument("--repair-disabled-glycin", action="store_true",
                        help="Apply the audited rotation-helper guard fix to known sources")
    args = parser.parse_args()
    try:
        result = prepare(args.archive.resolve(), args.candidate.resolve(),
                         args.destination.resolve(), args.repair_disabled_glycin)
    except (OSError, RuntimeError, ValueError, zipfile.BadZipFile,
            subprocess.SubprocessError) as error:
        parser.error(str(error))
    args.report.parent.mkdir(parents=True, exist_ok=True)
    args.report.write_text(json.dumps(result, indent=2, sort_keys=True) + "\n")
    print(json.dumps(result, indent=2, sort_keys=True))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
