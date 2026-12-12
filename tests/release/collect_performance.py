#!/usr/bin/env python3
"""Collect reproducible consumer, APNG, queue-cancellation, and GTK memory measurements.

Run only on built Debian/Majoris trees. Results are raw evidence, never a
release pass without comparison to a matched earlier source revision.
"""

import argparse
import hashlib
import json
import math
import os
import platform
import re
import shutil
import statistics
import subprocess
import sys
from pathlib import Path

from installed_consumers import verify_png_diagnostic
from prepare_baseline import HARNESS_FILES
from qualify import RASTER_BENCHMARKS, parse_raster_phases
from source_release import source_digest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "benchmarks"))
from diagnose_viewer_memory import parse_kernel_peaks  # noqa: E402
from run_benchmarks import worker_memory_samples  # noqa: E402


RASTER_TIMINGS = tuple(phase for phases in RASTER_BENCHMARKS.values() for phase in phases)
PNG_TIMINGS = tuple(f"png-level-{level}" for level in (0, 1, 3, 6, 9))
RASTER_MEMORY = ("raster-host-peak-rss", "raster-worker-peak-rss", "canvas-host-peak-rss")
SCHEDULER_PHASE = re.compile(r"ImageKit-profile scheduler-(queue|cancel|drain) (\d+) 1")
VIEWER_FINAL = re.compile(
    r"Viewer-memory final_rss_kib=(\d+) retained_delta_kib=(-?\d+)"
)
VIEWER_CYCLE = re.compile(
    r"Viewer-memory cycle=(\d+) live_rss_kib=(\d+) "
    r"settled_rss_kib=(\d+) peak_rss_kib=(\d+)"
)
VIEWER_TILES = re.compile(r"Viewer-tiles cycle=(\d+) ready_viewers=(\d+)")
VIEWER_RELEASED = re.compile(r"Viewer-lifetime cycle=(\d+) released_viewers=(\d+)")
VIEWER_INITIAL = re.compile(r"Viewer-memory initial_rss_kib=(\d+)")



def benchmark_harness_hash(root: Path) -> str:
    """Bind comparisons to collectors, workload sources and fixture definitions."""
    sha = hashlib.sha256()
    for filename in sorted(HARNESS_FILES):
        sha.update(filename.encode("utf-8"))
        sha.update((root / filename).read_bytes())
    return sha.hexdigest()


def fingerprint(value: str) -> str:
    """Identify a deterministic request configuration, not a host-specific path."""
    return hashlib.sha256(value.encode("utf-8")).hexdigest()


def cpu_model() -> str:
    """Record the Linux CPU model so unlike hosts cannot pass comparison."""
    try:
        for line in Path("/proc/cpuinfo").read_text().splitlines():
            if line.startswith("model name"):
                return line.partition(":")[2].strip()
    except OSError:
        pass
    return platform.processor() or "unknown"


def artifact(build: Path, name: str) -> Path:
    """Locate one Meson executable using introspection rather than guessed paths."""
    metadata = subprocess.check_output(
        ["meson", "introspect", "--targets", str(build)],
        text=True, timeout=30,
    )
    matches = [target for target in json.loads(metadata)
               if target.get("name") == name]
    if len(matches) != 1:
        raise RuntimeError(f"Missing or ambiguous Meson target {name}")
    filenames = matches[0]["filename"]
    filenames = [filenames] if isinstance(filenames, str) else filenames
    paths = [
        Path(filename).resolve() for filename in filenames
        if Path(filename).is_file()
    ]
    if len(paths) != 1:
        raise RuntimeError(f"Expected one compiled executable for {name}: {filenames}")
    return paths[0]


def execute(command: list[str], cwd: Path, logfile: Path, env: dict | None = None,
            timeout: int = 1800) -> str:
    """Capture a measurement run; reject failed or incomplete executions."""
    outcome = subprocess.run(
        command, cwd=cwd, env=env, text=True, check=False,
        stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=timeout,
    )
    logfile.write_text(outcome.stdout, encoding="utf-8")
    if outcome.returncode:
        raise RuntimeError(f"Measurement failed ({outcome.returncode}): {logfile}")
    return outcome.stdout


def summarize(values: list[float], label: str, output: str | None = None) -> dict:
    """Record independent medians, absolute median deviation and output fingerprints."""
    if len(values) < 3 or any(not math.isfinite(value) for value in values):
        raise RuntimeError(f"Insufficient finite independent measurements for {label}")
    median = statistics.median(values)
    record = {
        "count": len(values), "median_value": median,
        "mad_value": statistics.median(abs(value - median) for value in values),
        "min_value": min(values), "max_value": max(values),
        "p95_value": sorted(values)[math.ceil(len(values) * .95) - 1],
        "fixture_sha256": fingerprint(label), "samples": values,
        "output_sha256": output,
    }
    return record


def summarize_consumer(name: str, record: dict, expected_samples: int) -> dict:
    """Require one measured request and the same decoded output in every sample."""
    output = record.get("consumer_output_sha256")
    fixture = record.get("fixture_sha256")
    if not isinstance(output, str) or not re.fullmatch(r"[0-9a-f]{64}", output):
        raise RuntimeError(f"Missing consumer output fingerprint for {name}")
    if not isinstance(fixture, str) or not re.fullmatch(r"[0-9a-f]{64}", fixture):
        raise RuntimeError(f"Missing consumer fixture fingerprint for {name}")
    samples = record.get("samples")
    if not isinstance(samples, list) or len(samples) != expected_samples:
        raise RuntimeError(f"Incomplete consumer measurements for {name}")
    values = []
    for sample in samples:
        phase = sample.get("phases", {}).get("workload", {})
        elapsed = phase.get("us", 0)
        if (type(elapsed) is not int or elapsed <= 0 or phase.get("events") != 1 or
                sample.get("consumer_output_sha256") != output):
            raise RuntimeError(f"Invalid consumer measurement for {name}")
        values.append(elapsed / 1e6)
    result = summarize(values, fixture, output)
    result["fixture_sha256"] = fixture
    result["unit"] = "seconds"
    return result


def summarize_apng(name: str, record: dict, expected_samples: int) -> dict:
    """Validate all frames, actual decoder routes and per-sample backend profiling."""
    output = record.get("animation_all_sha256")
    fixture = record.get("fixture_sha256")
    samples = record.get("samples")
    if (not isinstance(output, str) or not re.fullmatch(r"[0-9a-f]{64}", output) or
            not isinstance(fixture, str) or not re.fullmatch(r"[0-9a-f]{64}", fixture) or
            not isinstance(samples, list) or len(samples) != expected_samples):
        raise RuntimeError(f"Incomplete APNG evidence for {name}")
    count = 24 if name.endswith("-composite") else int(name.rsplit("-", 1)[1])
    stage_names = (
        "glycin-source-stamp", "glycin-loader-discovery", "glycin-color-probe",
        "glycin-scheduler-admission", "glycin-frame-advance", "glycin-pixel-conversion",
        "glycin-final-source-stamp", "sandbox-launch", "sandbox-runtime",
        "worker-operation", "output-read",
    )
    routes = []
    values = []
    for sample in samples:
        backends = sample.get("animation_frame_backends")
        phases = sample.get("phases", {})
        if (not isinstance(backends, list) or len(backends) != count or
                any(backend not in ("Glycin", "apng-native") for backend in backends) or
                sample.get("animation_all_sha256") != output):
            raise RuntimeError(f"Missing or invalid APNG frame evidence for {name}")
        glycin = backends.count("Glycin")
        native = count - glycin
        required = []
        if glycin:
            required.append(("glycin-frame-advance", glycin))
        if native:
            required.extend((stage, native) for stage in
                            ("sandbox-launch", "worker-operation", "output-read"))
        for stage, minimum in required:
            phase = phases.get(stage, {})
            if (type(phase.get("events")) is not int or phase["events"] < minimum or
                    type(phase.get("us")) is not int or phase["us"] <= 0):
                raise RuntimeError(f"Missing {stage} profiles for {name}")
        routes.append(backends)
        value = sample.get("wall_seconds")
        if type(value) not in (int, float) or not math.isfinite(value) or value <= 0:
            raise RuntimeError(f"Invalid APNG wall time for {name}")
        values.append(float(value))
    if any(route != routes[0] for route in routes[1:]):
        raise RuntimeError(f"APNG decoder routing changed between samples for {name}")
    result = summarize(values, fixture, output)
    result.update(fixture_sha256=fixture, unit="seconds", frame_backends=routes[0])
    result["stages"] = {
        stage: {
            "median_us": statistics.median(sample.get("phases", {}).get(stage, {}).get("us", 0)
                                            for sample in samples),
            "median_events": statistics.median(sample.get("phases", {}).get(stage, {}).get("events", 0)
                                                for sample in samples),
        } for stage in stage_names
    }
    return result


def record_image_workloads(
    root: Path, build: Path, workdir: Path, samples: int
) -> tuple[dict, dict]:
    """Measure ordinary requests and long APNGs with the sandbox-aware runner."""
    fixtures = [build / "tests" / f"animation-{count}.apng" for count in (10, 50, 100)]
    fixtures.append(build / "tests/animation-composite.apng")
    for path in fixtures:
        if not path.is_file():
            raise RuntimeError(f"Missing generated APNG fixture: {path}")
    consumer_fixtures = {
        "open": root / "tests/fixtures/rgb16.png",
        "jpeg": build / "tests/photo-workload.jpg",
        "render": build / "tests/photo-workload.jpg",
        "thumbnail": build / "tests/photo-workload.jpg",
        "animation": build / "tests/animated.gif",
    }
    report_path = workdir / "image-benchmarks.json"
    command = [
        sys.executable, str(root / "tests/benchmarks/run_benchmarks.py"),
        "--build", str(build),
        "--worker", str(artifact(build, "majoris-image-worker")),
        "--executable", str(artifact(build, "majoris-image-benchmark")),
        "--samples", str(samples), "--output", str(report_path),
    ] + [
        f"animation-apng-{count}={path}"
        for count, path in zip((10, 50, 100), fixtures[:3], strict=True)
    ] + [f"animation-apng-composite={fixtures[3]}"] + [
        f"{name}={path}" for name, path in consumer_fixtures.items()
    ]
    execute(command, root, workdir / "image-run.log", timeout=2700)
    source = json.loads(report_path.read_text(encoding="utf-8"))
    results = {}
    for name in consumer_fixtures:
        results[name] = summarize_consumer(name, source["workloads"][name], samples)
    for name in (
        "animation-apng-10", "animation-apng-50", "animation-apng-100",
        "animation-apng-composite",
    ):
        results[name] = summarize_apng(name, source["workloads"][name], samples)
    return results, source


def record_scheduler(root: Path, build: Path, workdir: Path, samples: int) -> dict:
    """Measure queued insertion, arbitrary cancellation and drain separately."""
    executable = artifact(build, "benchmark-scheduler")
    results = {}
    for count in (120, 1200, 4800):
        measures = {"queue": [], "cancel": [], "drain": []}
        for sample in range(samples):
            stdout = execute([str(executable), str(count), "75"], root,
                             workdir / f"scheduler-{count}-{sample:02d}.log",
                             timeout=120)
            found = {
                phase: int(value) for phase, value in SCHEDULER_PHASE.findall(stdout)
            }
            if set(found) != set(measures):
                raise RuntimeError(
                    f"Incomplete scheduler phase measurements at count {count}"
                )
            if f"total={count} canceled_percent=75" not in stdout:
                raise RuntimeError(
                    f"Invalid scheduler completion accounting at count {count}"
                )
            for phase, duration in found.items():
                measures[phase].append(duration / 1e6)
        for phase, values in measures.items():
            name = f"scheduler-{count}-{phase}"
            results[name] = summarize(values, f"queue:{count}:75:stable-priority-v1")
            results[name]["unit"] = "seconds"
    return results


def parse_viewer_report(
    stdout: str, label: str, tiled: bool
) -> tuple[float, float, float]:
    """Validate six cycles and independent self-RSS high-water observations.

    Linux batched VmHWM accounting can decline. Keep raw counters, require the
    RUSAGE_SELF observations for every boundary, and use the maximum observed
    kernel peak, not a fabricated peak derived from the live RSS samples.
    """
    initial = VIEWER_INITIAL.findall(stdout)
    final = VIEWER_FINAL.findall(stdout)
    if len(initial) != 1 or len(final) != 1:
        raise RuntimeError(f"Missing or duplicate viewer RSS boundaries for {label}")
    initial_rss = int(initial[0])
    final_rss, delta = map(int, final[0])
    if min(initial_rss, final_rss) <= 0 or final_rss - initial_rss != delta:
        raise RuntimeError(f"Inconsistent viewer RSS delta for {label}")
    cycles = [tuple(map(int, entry)) for entry in VIEWER_CYCLE.findall(stdout)]
    if len(cycles) != 6 or [item[0] for item in cycles] != list(range(1, 7)):
        raise RuntimeError(f"Expected six ordered viewer-memory cycles for {label}")
    expected = [(cycle, 8) for cycle in range(1, 7)]
    if [tuple(map(int, row)) for row in VIEWER_RELEASED.findall(stdout)] != expected:
        raise RuntimeError("Not all ImageView objects were finalized after normal release")
    if tiled and [tuple(map(int, row)) for row in VIEWER_TILES.findall(stdout)] != expected:
        raise RuntimeError("Large-image workload did not render tiles in all viewers")
    accounting = parse_kernel_peaks(stdout, cycles, initial_rss, final_rss)
    return (float(max(0, delta)), float(max(row[1] for row in cycles)),
            float(accounting["observed_peak_rss_kib"]))


def record_viewers(root: Path, build: Path, workdir: Path, samples: int) -> dict:
    """Compare preview/tiled live, retained and process-high-water RSS.

    Each independent benchmark subprocess reports six lifecycle cycles. Linux
    Independent VmHWM and RUSAGE_SELF observations retain transient peaks;
    the maximum observed kernel peak forms one sample.
    """
    xvfb = shutil.which("xvfb-run")
    if not xvfb:
        raise RuntimeError("xvfb-run required for matched GTK lifecycle measurements")
    executable = artifact(build, "benchmark-viewer-lifecycle")
    fixtures = (
        ("viewer", root / "tests/fixtures/rgb16.png", False),
        ("viewer-large", build / "tests/large.tiff", True),
    )
    env = dict(
        os.environ,
        MAJORIS_IMAGE_WORKER=str(artifact(build, "majoris-image-worker")),
        GDK_BACKEND="x11", GDK_SCALE="1", GSK_RENDERER="cairo",
        G_DEBUG="fatal-criticals",
    )
    result = {}
    for label, fixture, tiled in fixtures:
        if not fixture.is_file():
            raise RuntimeError(f"Missing benchmark fixture: {fixture}")
        retained, live, peak = [], [], []
        for sample in range(samples):
            stdout = execute([
                xvfb, "-a", "-s", "-screen 0 1600x900x24", str(executable),
                str(fixture), "6", "8", "tiled" if tiled else "preview",
            ], root, workdir / f"{label}-{sample:02d}.log", env=env,
                timeout=900 if tiled else 600)
            held, visible, high_water = parse_viewer_report(stdout, label, tiled)
            retained.append(held)
            live.append(visible)
            peak.append(high_water)
        source_sha = hashlib.sha256(fixture.read_bytes()).hexdigest()
        mode = "tiled" if tiled else "preview"
        config = f"simultaneous-8-viewers:6-cycles:self-kernel-peak-v2:{mode}:{source_sha}"
        for suffix, measures in (
            ("retained-rss", retained), ("live-rss", live), ("peak-rss", peak),
        ):
            result[f"{label}-{suffix}"] = summarize(measures, config)
            result[f"{label}-{suffix}"]["unit"] = "KiB"
    return result


def record_raster_workloads(root: Path, build: Path, workdir: Path, samples: int) -> dict:
    """Measure the existing raster, canvas and PNG diagnostics in fresh processes."""
    xvfb = shutil.which("xvfb-run")
    if xvfb is None:
        raise RuntimeError("xvfb-run required for matched canvas measurements")
    isolated = [sys.executable, str(root / "tests/support/run_isolated.py")]
    raster = str(artifact(build, "test-large-mutable-pixels"))
    canvas = str(artifact(build, "test-image-canvas"))
    env = dict(os.environ, MAJORIS_IMAGE_WORKER=str(artifact(build, "majoris-image-worker")),
               MAJORIS_IMAGE_PROFILE="1", GDK_BACKEND="x11", GDK_SCALE="1",
               GSK_RENDERER="cairo", G_DEBUG="fatal-criticals")
    commands = (
        ("raster", [sys.executable, str(root / "tests/support/verify_raster_worker.py"), raster],
         RASTER_BENCHMARKS["Large mutable raster import and export performance"]),
        ("canvas", [xvfb, "-a", "-s", "-screen 0 1600x900x24", canvas],
         RASTER_BENCHMARKS["GTK large mutable canvas presentation performance"]),
    )
    result = {}
    for label, command, phases in commands:
        elapsed = {phase: [] for phase in phases}
        host_peaks = []
        worker_peaks = []
        for index in range(samples):
            output = execute(isolated + command, root,
                             workdir / f"{label}-matched-{index:02d}.log", env, 300)
            records = parse_raster_phases(output, phases, 1)
            for phase in phases:
                elapsed[phase].append(records[phase][0]["elapsed_us"] / 1e6)
            host_peaks.append(records[phases[-1]][0]["peak_rss_kib"])
            if label == "raster":
                peaks = worker_memory_samples(output)
                if not peaks:
                    raise RuntimeError("Missing completed raster worker high-water RSS")
                worker_peaks.append(max(peaks))
        for phase, values in elapsed.items():
            result[phase] = summarize(values, f"matched-raster-v1:{phase}")
            result[phase]["unit"] = "seconds"
        memory_name = f"{label}-host-peak-rss"
        result[memory_name] = summarize(host_peaks, f"matched-raster-v1:{memory_name}")
        result[memory_name]["unit"] = "KiB"
        if label == "raster":
            name = "raster-worker-peak-rss"
            result[name] = summarize(worker_peaks, f"matched-raster-v1:{name}")
            result[name]["unit"] = "KiB"
    png_elapsed = {name: [] for name in PNG_TIMINGS}
    png_sizes = {name: [] for name in PNG_TIMINGS}
    digests = set()
    for index in range(samples):
        output = execute(isolated + [raster, "--png-levels"], root,
                         workdir / f"png-matched-{index:02d}.log", env, 300)
        for level, elapsed, size, digest in verify_png_diagnostic(output):
            name = f"png-level-{level}"
            png_elapsed[name].append(elapsed / 1e6)
            png_sizes[name].append(size)
            digests.add(digest)
    if len(digests) != 1:
        raise RuntimeError("Decoded PNG pixels differ between independent observations")
    digest = digests.pop()
    for name, values in png_elapsed.items():
        result[name] = summarize(values, f"matched-png-6mp-v1:{name}", digest)
        result[name]["unit"] = "seconds"
        result[name]["encoded_bytes"] = png_sizes[name]
    return result


def verify_build_source(root: Path, build: Path) -> str:
    """Require the configured source and build paths and return the project version."""
    info = build / "meson-info"
    configured = json.loads((info / "meson-info.json").read_text(encoding="utf-8"))
    directories = configured["directories"]
    if (Path(directories["source"]).resolve() != root.resolve() or
            Path(directories["build"]).resolve() != build.resolve()):
        raise ValueError("Measurement build belongs to a different source or build directory")
    project = json.loads((info / "intro-projectinfo.json").read_text(encoding="utf-8"))
    version = project["version"]
    if not isinstance(version, str) or not version.strip():
        raise ValueError("Measurement build has no project version")
    return version


def collect(root: Path, build: Path, workdir: Path, samples: int) -> dict:
    """Combine matching hardware and build metadata with all required measurements."""
    version = verify_build_source(root, build)
    digest = source_digest(root)
    harness = benchmark_harness_hash(root)
    images, source = record_image_workloads(root, build, workdir, samples)
    if source["version"] != version:
        raise ValueError("Benchmark project version changed during measurement")
    result = {
        "schema": 3, "version": version, "source_sha256": digest,
        "harness_sha256": harness,
        "environment": {
            "system": source["environment"]["system"],
            "machine": source["environment"]["cpu"],
            "cpu_model": cpu_model(),
            "meson": subprocess.check_output(["meson", "--version"], text=True).strip(),
            "valac": subprocess.check_output(["valac", "--version"], text=True).strip(),
        },
        "build_options": source["build_options"],
        "compilers": source["compilers"], "codecs": source["codecs"],
        "workloads": images,
        "gpu_memory_qualification": "not_measured: needs physical GPU/compositor",
    }
    result["workloads"].update(record_scheduler(root, build, workdir, samples))
    result["workloads"].update(record_viewers(root, build, workdir, samples))
    result["workloads"].update(record_raster_workloads(root, build, workdir, samples))
    if (source_digest(root) != digest or benchmark_harness_hash(root) != harness or
            verify_build_source(root, build) != version):
        raise ValueError("Source, harness or configured build changed during measurement")
    return result


def verify_measurement_identity(report: dict, digest: str, harness: str) -> None:
    """Reject a raw report from a different source or measurement harness."""
    if (report.get("source_sha256") != digest or report.get("harness_sha256") != harness):
        raise ValueError("Raw measurement source or harness identity differs")


def main() -> int:
    """Write complete measurements; never infer success from available registrations."""
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", type=Path, required=True)
    parser.add_argument("--build", type=Path, required=True)
    parser.add_argument("--workdir", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--samples", type=int, default=7)
    args = parser.parse_args()
    if not 3 <= args.samples <= 30:
        parser.error("3–30 independent samples required")
    source, build, workdir = (path.resolve() for path in
                              (args.source, args.build, args.workdir))
    if source in workdir.parents or source == workdir:
        parser.error("Keep measurement outputs outside the source tree")
    if not (source / "meson.build").is_file() or not (build / "meson-info").is_dir():
        parser.error("Supply the exact source tree and completed Meson build")
    workdir.mkdir(parents=True, exist_ok=True)
    try:
        result = collect(source, build, workdir, args.samples)
    except (OSError, ValueError, KeyError, RuntimeError, subprocess.TimeoutExpired,
            subprocess.CalledProcessError) as error:
        result = {"status": "blocked", "reason": str(error)}
        args.output.parent.mkdir(parents=True, exist_ok=True)
        args.output.write_text(json.dumps(result, indent=2, sort_keys=True) + "\n")
        print(json.dumps(result, indent=2, sort_keys=True))
        return 1
    result["status"] = "measured_not_compared"
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(result, indent=2, sort_keys=True) + "\n")
    print(f"Wrote {len(result['workloads'])} unqualified measurements to {args.output}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
