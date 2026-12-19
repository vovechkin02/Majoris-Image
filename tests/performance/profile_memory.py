"""Measure HDR stages, repeated loads and retained ImageView memory on Linux."""

import argparse
from collections import Counter
import hashlib
import json
import os
from pathlib import Path
import platform
import shutil
import signal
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
        samples.append(sample)
    if len(renderers) != 1 or not renderers[0] or not samples:
        raise ValueError("Missing or duplicate renderer or memory evidence")
    return renderers[0], samples


def verify_cycle(samples: list[dict], views: int, side: int, encoded: int) -> dict:
    """Validate load stages and known buffer sizes; count observed overlap."""
    if Counter(sample["stage"] for sample in samples) != Counter(
            {stage: views for stage in PIPELINE}):
        raise ValueError("Incomplete or duplicate HDR preparation stages")
    native = side * side * 16
    fallback = side * side * 8
    sizes = {"input-admitted": 0, "input-released": 0, "encoded-ready": encoded,
             "response-allocated": native, "preparation-released": 0,
             "response-ready": native, "native-ready": native,
             "fallback-start": native, "fallback-allocated": fallback,
             "fallback-mapped": fallback, "fallback-ready": fallback,
             "fallback-measured": 0, "ready": 0}
    rows = min(side, max(1, (1024 * 1024) // (side * 16)))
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
        if stage.endswith("-strip") and amount < side * rows * 16:
            raise ValueError(f"Incomplete {stage} buffer")
        seen[stage] += 1
        index = PIPELINE.index(stage)
        if index and seen[stage] > seen[PIPELINE[index - 1]]:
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
              encoded: int) -> dict:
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
        end = position + len(PIPELINE) * views
        overlap = verify_cycle(samples[position:end], views, side, encoded)
        position = end
        painted = take("painted")
        cleared = take("cleared") if scenario != "replace" else None
        settled = take("cycle-end")
        elapsed = painted["monotonic_us"] - start["monotonic_us"]
        if elapsed <= 0:
            raise ValueError("Missing positive cycle duration")
        observations.append({"cycle": cycle + 1, "start": start, "painted": painted,
                             "cleared": cleared, "settled": settled,
                             "elapsed_us": elapsed, **overlap})
    final = take("final-cleared")
    destroyed = take("destroyed")
    if position != len(samples):
        raise ValueError("Unexpected trailing memory measurements")
    if scenario == "concurrent" and not any(
            cycle["peak_overlapping_loads"] == 2 for cycle in observations):
        raise ValueError("Concurrent scenario did not observe overlapping load work")
    return {"renderer": renderer, "scenario": scenario, "side": side,
            "cycles": observations, "mapped": baseline, "final_cleared": final,
            "destroyed": destroyed, "peak_sampled_rss_kib": max(
                sample["rss_kib"] for sample in samples), "peak_hwm_kib": max(
                sample["hwm_kib"] for sample in samples), "samples": samples}


def run_scenario(executable: Path, worker: Path, evidence: Path, scenario: str,
                 side: int, cycles: int, profiler: str) -> dict:
    """Run one fresh consumer; retain the log even when the native test fails."""
    fixture = evidence / f"hdr-{side}.tiff"
    digest = (file_sha256(fixture) if fixture.exists()
              else generate_fixture(fixture, side))
    command = [str(executable), str(fixture), str(side), str(cycles), scenario]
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
                       fixture.stat().st_size)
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
    parser.add_argument("--cycles", type=int, default=5)
    parser.add_argument("--single-side", type=int, default=4096)
    parser.add_argument("--concurrent-side", type=int, default=2048)
    parser.add_argument("--queued-side", type=int, default=1024)
    parser.add_argument("--profiler", choices=("none", "heaptrack", "massif"),
                        default="none")
    args = parser.parse_args(argv)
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
                                  args.cycles, args.profiler)
            print(f"PASS {scenario}: {report['peak_hwm_kib']} KiB consumer peak RSS")
        return 0
    except (OSError, ValueError, subprocess.TimeoutExpired) as error:
        print(f"Memory profile incomplete: {error}; evidence: {evidence}",
              file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
