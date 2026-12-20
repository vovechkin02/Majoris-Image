"""Measure large-raster stages, repeated loads and retained ImageView memory on Linux."""

import argparse
from collections import Counter
import hashlib
import json
import os
from pathlib import Path
import platform
import shutil
import signal
import struct
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "support"))
from run_isolated import isolated_environment  # noqa: E402

PIPELINE = (
    "input-admitted", "encoded-ready", "response-allocated", "response-ready",
    "input-released", "native-ready",
    "fallback-start", "fallback-measure-strip", "fallback-measured",
    "fallback-allocated", "fallback-map-strip", "fallback-mapped",
    "fallback-ready", "preparation-released", "ready",
)
FIELDS = (
    "monotonic_us", "thread_id", "payload_bytes", "rss_kib", "hwm_kib",
    "pss_kib", "anonymous_kib", "private_clean_kib", "private_dirty_kib",
    "glibc_arena_used_bytes", "glibc_mapped_bytes",
)
SCENARIOS = ("repeat", "replace", "concurrent", "queued")
WORKLOADS = ("float", "sdr", "pq", "hlg")
HDR_PNG_SHA256 = {
    "pq": "82c9030ec644fee2d78336653fff41ec40fe6e5ce7fa25e9a622bf0c67395d5e",
    "hlg": "6fc30f3a08de453bd6612279cb4adea7f9cd8dcc1b0c70a63bbaa03589aae59e",
}


def workload_layout(workload: str, side: int) -> tuple[int, int, int]:
    """Return source dimensions and bytes per pixel for the existing large workloads."""
    if workload == "float":
        return side, side, 16
    if workload == "sdr":
        return 8192, 8192, 4
    if workload in ("pq", "hlg"):
        return 6000, 4000, 8
    raise ValueError("Unknown profile workload")


def workload_fixture(evidence: Path, workload: str, side: int) -> Path:
    """Reuse the qualified PNG assets and generate the exact maximum red QOI."""
    if workload == "float":
        path = evidence / f"hdr-{side}.tiff"
        if not path.exists():
            generate_fixture(path, side)
    elif workload == "sdr":
        path = evidence / "maximum-sdr.qoi"
        if not path.exists():
            runs, remainder = divmod(8192 * 8192 - 1, 62)
            source = b"qoif" + struct.pack(">II", 8192, 8192) + bytes((3, 0, 254, 255, 0, 0))
            source += bytes((253,)) * runs
            if remainder:
                source += bytes((191 + remainder,))
            path.write_bytes(source + bytes(7) + b"\1")
    elif workload in ("pq", "hlg"):
        path = evidence / f"{workload}16.png"
        if not path.exists():
            shutil.copyfile(Path(__file__).resolve().parents[1] / "fixtures" / "large" / path.name, path)
        if file_sha256(path) != HDR_PNG_SHA256[workload]:
            raise ValueError(f"Incorrect pinned {workload} profiling fixture")
    else:
        raise ValueError("Unknown profile workload")
    return path


def generate_fixture(path: Path, side: int) -> str:
    """Generate the existing compressed float-TIFF workload without a full RGB array."""
    import numpy as np
    import tifffile

    if side < 128 or side > 4096 or side % 128:
        raise ValueError("Fixture side must be a multiple of 128 in 128..4096")
    tile = np.empty((128, 128, 3), dtype=np.float32)
    tile[:, :, 0] = np.linspace(0.125, 4.0, 128, dtype=np.float32)
    tile[:, :, 1] = 0.5
    tile[:, :, 2] = 0.25
    tifffile.imwrite(path, data=(tile for _ in range((side // 128) ** 2)),
                     shape=(side, side, 3), dtype=np.float32, photometric="rgb",
                     tile=(128, 128), compression="deflate", metadata=None)
    if not 0 < path.stat().st_size <= 32 * 1024 * 1024:
        raise ValueError("HDR fixture exceeds the existing encoded-input budget")
    return file_sha256(path)


def file_sha256(path: Path) -> str:
    """Hash fixture or executable bytes without loading the whole file into memory."""
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def parse_measurements(output: str) -> tuple[str, list[dict]]:
    """Reject malformed or unavailable counters; do not accept partial evidence."""
    renderers = []
    samples = []
    for line in output.splitlines():
        if line.startswith("PROFILE_RENDERER\t"):
            renderers.append(line.partition("\t")[2])
        if not line.startswith("MEMORY\t"):
            continue
        parts = line.split("\t")
        if len(parts) != len(FIELDS) + 2 or not parts[1]:
            raise ValueError("Malformed memory observation")
        try:
            values = [int(value) for value in parts[2:]]
        except ValueError as error:
            raise ValueError("Invalid memory observation counters") from error
        required = (values[0], values[1], values[3], values[4], values[5])
        if any(value < 0 for value in values) or min(required) <= 0:
            raise ValueError("Missing or nonpositive required memory counters")
        sample = {"stage": parts[1], **dict(zip(FIELDS, values))}
        if samples and sample["monotonic_us"] < samples[-1]["monotonic_us"]:
            raise ValueError("Nonmonotonic memory evidence")
        # Preserve the kernel reading, which can decrease when RSS accounting
        # catches up. Stage deltas use the maximum observed through this sample.
        sample["kernel_hwm_kib"] = sample["hwm_kib"]
        if samples:
            sample["hwm_kib"] = max(sample["hwm_kib"], samples[-1]["hwm_kib"])
        samples.append(sample)
    if len(renderers) != 1 or not renderers[0] or not samples:
        raise ValueError("Missing or duplicate renderer or memory evidence")
    return renderers[0], samples


def verify_cycle(samples: list[dict], views: int, side: int, encoded: int,
                 workload: str = "float") -> dict:
    """Validate load stages and known buffer sizes; count observed overlap."""
    pipeline = PIPELINE if workload != "sdr" else tuple(
        stage for stage in PIPELINE if not stage.startswith("fallback-"))
    if Counter(sample["stage"] for sample in samples) != Counter(
            {stage: views for stage in pipeline}):
        raise ValueError("Incomplete or duplicate raster preparation stages")
    width, height, pixel_bytes = workload_layout(workload, side)
    native = width * height * pixel_bytes
    fallback = width * height * 8
    sizes = {"input-admitted": 0, "input-released": 0, "encoded-ready": encoded,
             "response-allocated": native, "preparation-released": 0,
             "response-ready": native, "native-ready": native,
             "fallback-start": native, "fallback-allocated": fallback,
             "fallback-mapped": fallback, "fallback-ready": fallback,
             "fallback-measured": 0, "ready": 0}
    rows = min(height, max(1, (1024 * 1024) // (width * 16)))
    seen: Counter = Counter()
    load_overlap = 0
    fallback_overlap = 0
    input_overlap = 0
    preparation_overlap = 0
    for sample in samples:
        stage = sample["stage"]
        amount = sample["payload_bytes"]
        if stage in sizes and amount != sizes[stage]:
            raise ValueError(f"Unexpected {stage} payload size")
        if stage.endswith("-strip") and amount != width * rows * 16:
            raise ValueError(f"Incomplete {stage} buffer")
        seen[stage] += 1
        index = pipeline.index(stage)
        if index and seen[stage] > seen[pipeline[index - 1]]:
            raise ValueError(f"Out-of-order preparation stage: {stage}")
        input_overlap = max(input_overlap,
                            seen["input-admitted"] - seen["input-released"])
        if input_overlap > 2:
            raise ValueError("More than two admitted encoded inputs")
        load_overlap = max(load_overlap, seen["encoded-ready"] - seen["ready"])
        fallback_overlap = max(fallback_overlap,
                               seen["fallback-start"] - seen["fallback-ready"])
        if fallback_overlap > 2:
            raise ValueError("More than two overlapping HDR fallbacks")
        preparation_overlap = max(preparation_overlap,
                                  seen["input-admitted"] - seen["preparation-released"])
        if preparation_overlap > 2:
            raise ValueError("More than two admitted preparations")
    return {"peak_overlapping_loads": load_overlap,
            "peak_overlapping_preparations": preparation_overlap,
            "peak_overlapping_inputs": input_overlap,
            "peak_overlapping_fallbacks": fallback_overlap}


def summarize(output: str, scenario: str, cycles: int, side: int,
              encoded: int, workload: str = "float", paint_only: bool = False) -> dict:
    """Require all cycle boundaries and report retention without leak heuristics."""
    renderer, samples = parse_measurements(output)
    views = 4 if scenario == "queued" else 2 if scenario == "concurrent" else 1
    position = 0

    def take(stage: str) -> dict:
        """Consume the next exact scenario boundary or fail the report."""
        nonlocal position
        if position >= len(samples) or samples[position]["stage"] != stage:
            raise ValueError(f"Expected memory stage {stage}")
        sample = samples[position]
        position += 1
        if sample["payload_bytes"] != 0:
            raise ValueError(f"Unexpected boundary payload for {stage}")
        return sample

    baseline = take("mapped")
    observations = []
    for cycle in range(cycles):
        start = take("cycle-start")
        stage_count = len(PIPELINE) if workload != "sdr" else sum(
            not stage.startswith("fallback-") for stage in PIPELINE)
        end = position + stage_count * views
        overlap = verify_cycle(samples[position:end], views, side, encoded, workload)
        ready = samples[end - 1]
        position = end
        painted = take("painted")
        readback = None if paint_only else take("readback")
        cleared = take("cleared") if scenario != "replace" else None
        settled = take("cycle-end")
        elapsed = painted["monotonic_us"] - start["monotonic_us"]
        if elapsed <= 0 or (readback is not None and
                            readback["monotonic_us"] <= painted["monotonic_us"]):
            raise ValueError("Missing positive cycle or readback duration")
        observations.append({"cycle": cycle + 1, "start": start, "ready": ready,
                             "painted": painted, "readback": readback,
                             "cleared": cleared, "settled": settled,
                             "elapsed_us": elapsed,
                             "ready_elapsed_us": ready["monotonic_us"] - start["monotonic_us"],
                             "paint_hwm_delta_kib": painted["hwm_kib"] - ready["hwm_kib"],
                             "readback_elapsed_us": (readback["monotonic_us"] - start["monotonic_us"]
                                                     if readback is not None else None),
                             "readback_duration_us": (readback["monotonic_us"] - painted["monotonic_us"]
                                                      if readback is not None else None),
                             "readback_hwm_delta_kib": (readback["hwm_kib"] - painted["hwm_kib"]
                                                        if readback is not None else None),
                             **overlap})
    final = take("final-cleared")
    destroyed = take("destroyed")
    if position != len(samples):
        raise ValueError("Unexpected trailing memory measurements")
    if scenario == "concurrent" and not any(
            cycle["peak_overlapping_loads"] == 2 for cycle in observations):
        raise ValueError("Concurrent scenario did not observe overlapping load work")
    width, height, pixel_bytes = workload_layout(workload, side)
    return {"renderer": renderer, "scenario": scenario, "side": side,
            "workload": workload, "paint_only": paint_only, "width": width, "height": height,
            "source_pixel_bytes": width * height * pixel_bytes,
            "cycles": observations, "mapped": baseline, "final_cleared": final,
            "destroyed": destroyed, "peak_sampled_rss_kib": max(
                sample["rss_kib"] for sample in samples), "peak_hwm_kib": max(
                sample["hwm_kib"] for sample in samples), "samples": samples}


def run_scenario(executable: Path, worker: Path, evidence: Path, scenario: str,
                 side: int, cycles: int, profiler: str, workload: str = "float",
                 paint_only: bool = False) -> dict:
    """Run one fresh consumer; retain the log even when the native test fails."""
    fixture = workload_fixture(evidence, workload, side)
    digest = file_sha256(fixture)
    command = [str(executable), str(fixture), str(side), str(cycles), scenario, workload]
    if paint_only:
        command.append("paint-only")
    if profiler == "heaptrack":
        command = ["heaptrack", "-o", str(evidence / f"{scenario}.heaptrack"), *command]
    elif profiler == "massif":
        command = ["valgrind", "--tool=massif", "--trace-children=no",
                   f"--massif-out-file={evidence / (scenario + '.massif')}", *command]
    log = evidence / f"{scenario}.log"
    with tempfile.TemporaryDirectory(prefix="majoris-memory-") as private:
        environment = isolated_environment(Path(private))
        environment["MAJORIS_IMAGE_TEST_WORKER"] = str(worker)
        with log.open("w", encoding="utf-8") as stream:
            with subprocess.Popen(command, env=environment, stdout=stream,
                                  stderr=subprocess.STDOUT,
                                  start_new_session=True) as process:
                try:
                    returncode = process.wait(timeout=900)
                except subprocess.TimeoutExpired:
                    try:
                        os.killpg(process.pid, signal.SIGKILL)
                    except ProcessLookupError:
                        pass
                    process.wait()
                    raise
    if returncode:
        raise ValueError(f"{scenario} failed ({returncode}); see {log}")
    report = summarize(log.read_text(encoding="utf-8"), scenario, cycles, side,
                       fixture.stat().st_size, workload, paint_only)
    profiler_files = []
    if profiler != "none":
        pattern = (f"{scenario}.heaptrack*" if profiler == "heaptrack"
                   else f"{scenario}.massif")
        profiler_files = sorted(path.name for path in evidence.glob(pattern)
                                if path.is_file() and path.stat().st_size > 0)
        if not profiler_files:
            raise ValueError(f"No actual {profiler} allocation trace was retained")
    report.update({"fixture_sha256": digest, "fixture_bytes": fixture.stat().st_size,
                   "command": command, "profiler": profiler,
                   "profiler_files": profiler_files})
    (evidence / f"{scenario}.json").write_text(
        json.dumps(report, indent=2) + "\n", encoding="utf-8")
    return report


def main(argv: list[str] | None = None) -> int:
    """Run opt-in profiling against a built target and retain actual evidence only."""
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build-dir", type=Path, default=Path("build"))
    parser.add_argument("--evidence-dir", type=Path, required=True)
    parser.add_argument("--scenario", choices=(*SCENARIOS, "all"), default="all")
    parser.add_argument("--workload", choices=WORKLOADS, default="float")
    parser.add_argument("--paint-only", action="store_true",
                        help="Measure ordinary mapped painting without offscreen readback")
    parser.add_argument("--cycles", type=int, default=5)
    parser.add_argument("--single-side", type=int, default=4096)
    parser.add_argument("--concurrent-side", type=int, default=2048)
    parser.add_argument("--queued-side", type=int, default=1024)
    parser.add_argument("--profiler", choices=("none", "heaptrack", "massif"),
                        default="none")
    args = parser.parse_args(argv)
    if args.workload != "float" and args.scenario not in ("repeat", "replace"):
        parser.error("Maximum SDR and large PQ/HLG workloads require repeat or replace")
    if not 1 <= args.cycles <= 20:
        parser.error("--cycles must be in 1..20")
    for side, limit in ((args.single_side, 4096), (args.concurrent_side, 2048),
                        (args.queued_side, 1024)):
        if not 128 <= side <= limit or side % 128:
            parser.error(f"Image side must be a multiple of 128 in 128..{limit}")
    build = args.build_dir.resolve()
    executable = build / "tests/performance/profile-hdr-memory"
    worker = build / "src/worker/majoris-image-decode"
    if not all(path.is_file() and os.access(path, os.X_OK)
               for path in (executable, worker)):
        parser.error("Build profile-hdr-memory and majoris-image-decode first")
    tool = {"heaptrack": "heaptrack", "massif": "valgrind"}.get(args.profiler)
    if tool and not shutil.which(tool):
        parser.error(f"Requested profiler unavailable: {tool}")
    evidence = args.evidence_dir.resolve()
    try:
        evidence.mkdir(parents=True, exist_ok=False)
        scenarios = SCENARIOS if args.scenario == "all" else (args.scenario,)
        metadata = {"platform": platform.platform(),
                    "python": platform.python_version(),
                    "executable_sha256": file_sha256(executable),
                    "worker_sha256": file_sha256(worker), "profiler": args.profiler,
                    "environment": {key: os.environ.get(key) for key in
                                    ("GSK_RENDERER", "GDK_BACKEND", "DISPLAY",
                                     "WAYLAND_DISPLAY", "GDK_SCALE")}}
        (evidence / "environment.json").write_text(
            json.dumps(metadata, indent=2) + "\n", encoding="utf-8")
        for name in ("intro-buildoptions.json", "intro-compilers.json"):
            source = build / "meson-info" / name
            if source.is_file():
                shutil.copyfile(source, evidence / name)
        for scenario in scenarios:
            side = (args.queued_side if scenario == "queued" else
                    args.concurrent_side if scenario == "concurrent"
                    else args.single_side)
            report = run_scenario(executable, worker, evidence, scenario, side,
                                  args.cycles, args.profiler, args.workload, args.paint_only)
            print(f"PASS {scenario}: {report['peak_hwm_kib']} KiB consumer peak RSS")
        return 0
    except (OSError, ValueError, subprocess.TimeoutExpired) as error:
        print(f"Memory profile incomplete: {error}; evidence: {evidence}",
              file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
