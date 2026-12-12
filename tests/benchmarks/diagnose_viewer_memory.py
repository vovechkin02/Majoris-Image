#!/usr/bin/env python3
"""Run a 20-cycle GTK memory-retention diagnosis without claiming leak status.

The benchmark runs in its own process. Per-cycle RSS, process high-water and
optional /proc/self/smaps_rollup values are diagnostic evidence, not a matched
performance release pass or proof that a retained allocation remains live.
"""

import argparse
import hashlib
import json
import os
import re
import shutil
import signal
import subprocess
from pathlib import Path


CYCLE = re.compile(
    r"Viewer-memory cycle=(\d+) live_rss_kib=(\d+) "
    r"settled_rss_kib=(\d+) peak_rss_kib=(\d+)"
)
INITIAL = re.compile(r"Viewer-memory initial_rss_kib=(\d+)")
FINAL = re.compile(r"Viewer-memory final_rss_kib=(\d+) retained_delta_kib=(-?\d+)")
TILED = re.compile(r"Viewer-tiles cycle=(\d+) ready_viewers=(\d+)")
RELEASED = re.compile(r"Viewer-lifetime cycle=(\d+) released_viewers=(\d+)")
DIAGNOSTIC = re.compile(r"Viewer-diagnostic stage=(\w+) cycle=(\d+) (.*)")
KERNEL_PEAK = re.compile(
    r"Viewer-peak stage=(initial|live|settled|final) cycle=(\d+) "
    r"vmhwm_kib=(\d+) rusage_kib=(\d+)"
)
TRIM = re.compile(
    r"Viewer-allocator-trim supported=([01]) reclaimed=([01]) "
    r"before_rss_kib=(\d+) after_rss_kib=(\d+)"
)


def parse_kernel_peaks(output: str, cycles: list[tuple[int, int, int, int]],
                       initial_rss: int, final_rss: int) -> dict:
    """Validate raw peak boundaries and compute the observed process peak.

    RUSAGE_SELF may include a pre-exec launcher high-water mark. If it never
    grows and exceeds every post-exec VmHWM sample, do not use it to inflate
    the measured peak. Neither API is assumed monotonic under batched Linux
    accounting, and the observed peak must cover RSS at each boundary.
    """
    peaks = [(stage, int(cycle), int(hwm), int(usage))
             for stage, cycle, hwm, usage in KERNEL_PEAK.findall(output)]
    boundaries = [("initial", 0)] + [
        (stage, cycle) for cycle, _, _, _ in cycles for stage in ("live", "settled")
    ] + [("final", len(cycles))]
    if [(stage, cycle) for stage, cycle, _, _ in peaks] != boundaries:
        raise RuntimeError("Missing or unordered independent viewer peaks")
    if any(min(hwm, usage) <= 0 for _, _, hwm, usage in peaks):
        raise RuntimeError("Invalid independent viewer peak")
    for index, (_, live, settled, hwm) in enumerate(cycles):
        pair = peaks[1 + index * 2:3 + index * 2]
        if min(live, settled, hwm) <= 0 or hwm != max(row[2] for row in pair):
            raise RuntimeError("Inconsistent raw Linux VmHWM/VmRSS")
    max_hwm = max(row[2] for row in peaks)
    max_usage = max(row[3] for row in peaks)
    inherited_possible = max_usage == peaks[0][3] and max_usage > max_hwm
    sampled_rss = [initial_rss] + [rss for row in cycles for rss in row[1:3]] + [final_rss]
    observed = 0
    for (_, _, hwm, usage), rss in zip(peaks, sampled_rss, strict=True):
        observed = max(observed, hwm, 0 if inherited_possible else usage)
        if rss <= 0 or observed < rss:
            raise RuntimeError("Inconsistent Linux peak below sampled RSS")
    return {
        "observed_peak_rss_kib": observed,
        "vmhwm_max_kib": max_hwm,
        "rusage_self_max_kib": max_usage,
        "possible_inherited_rusage": inherited_possible,
        "raw_peaks": [dict(zip(("stage", "cycle", "vmhwm_kib", "rusage_kib"), row))
                      for row in peaks],
    }


def parse_diagnostics(output: str, cycles: int, viewers: int,
                      tiled: bool) -> dict:
    """Extract ordered lifecycle and optional Linux memory evidence."""
    first, last = INITIAL.search(output), FINAL.search(output)
    entries = [dict(zip(("cycle", "live_kib", "settled_kib", "hwm_kib"),
                        map(int, match))) for match in CYCLE.findall(output)]
    ordered = [entry["cycle"] for entry in entries]
    released = [(int(cycle), int(count)) for cycle, count in RELEASED.findall(output)]
    tiles = [(int(cycle), int(count)) for cycle, count in TILED.findall(output)]
    expected = list(range(1, cycles + 1))
    result = {"status": "inconclusive", "cycles": entries, "viewers": viewers,
              "diagnostics": [], "high_water_consistent": False}
    if (first is None or last is None or ordered != expected or
            released != [(cycle, viewers) for cycle in expected] or
            (tiled and tiles != [(cycle, viewers) for cycle in expected])):
        result["reason"] = "Incomplete viewer, tile or finalization evidence"
        return result
    for stage, cycle, values in DIAGNOSTIC.findall(output):
        fields = {"stage": stage, "cycle": int(cycle)}
        for field in values.split():
            if "=" not in field:
                continue
            key, value = field.split("=", 1)
            try:
                fields[key] = int(value)
            except ValueError:
                fields[key] = value
        result["diagnostics"].append(fields)
    complete_stages = {
        (entry["stage"], entry["cycle"]) for entry in result["diagnostics"]
        if "smaps_rss_kib" in entry and "smaps_pss_kib" in entry
    }
    expected_stages = {
        (stage, cycle) for cycle in expected for stage in ("live", "settled")
    }
    expected_stages.update({("initial", 0), ("final", cycles)})
    result["smaps_qualification"] = (
        "measured" if expected_stages.issubset(complete_stages)
        else "not_measured"
    )
    initial = int(first.group(1))
    final, reported_delta = int(last.group(1)), int(last.group(2))
    if min(initial, final) <= 0 or final - initial != reported_delta:
        result["reason"] = "Post-release RSS delta does not match raw counters"
        return result
    peaks = [entry["hwm_kib"] for entry in entries]
    consistent = all(
        entry["hwm_kib"] >= max(entry["live_kib"], entry["settled_kib"])
        and (index == 0 or entry["hwm_kib"] >= peaks[index - 1])
        for index, entry in enumerate(entries)
    )
    if KERNEL_PEAK.search(output):
        try:
            result["kernel_peak_accounting"] = parse_kernel_peaks(
                output, [(entry["cycle"], entry["live_kib"], entry["settled_kib"],
                          entry["hwm_kib"]) for entry in entries], initial, final)
        except RuntimeError as error:
            result["reason"] = str(error)
            return result
    else:
        result["kernel_peak_accounting"] = "not_measured"
    trim = TRIM.findall(output)
    if trim:
        if len(trim) != 1:
            result["reason"] = "Duplicate allocator trim evidence"
            return result
        supported, reclaimed, before, after = map(int, trim[0])
        if before != final or after <= 0 or (not supported and reclaimed):
            result["reason"] = "Invalid allocator trim evidence"
            return result
        result["allocator_trim_probe"] = {
            "supported": bool(supported), "allocator_reported_release": bool(reclaimed),
            "before_rss_kib": before, "after_rss_kib": after,
            "rss_reduction_kib": before - after if supported else None,
        }
    if result["smaps_qualification"] == "measured":
        initial_detail = next(entry for entry in result["diagnostics"]
                              if entry["stage"] == "initial" and entry["cycle"] == 0
                              and "smaps_rss_kib" in entry)
        final_detail = next(entry for entry in result["diagnostics"]
                            if entry["stage"] == "final" and entry["cycle"] == cycles
                            and "smaps_rss_kib" in entry)
        result["retained_categories_kib"] = {
            key: final_detail[key] - initial_detail[key]
            for key in ("anon_kib", "file_kib", "smaps_rss_kib", "smaps_pss_kib",
                        "private_dirty_kib", "swap_kib")
            if type(initial_detail.get(key)) is int and type(final_detail.get(key)) is int
        }
    result.update({
        "status": "diagnostic_complete", "initial_rss_kib": initial,
        "final_rss_kib": final, "retained_delta_kib": reported_delta,
        "last_five_settled_delta_kib": (
            entries[-1]["settled_kib"] - entries[-5]["settled_kib"]
        ) if cycles >= 5 else None,
        "high_water_consistent": consistent,
        "high_water_note": (
            "Linux VmHWM disagrees with sampled RSS; the peak cannot be "
            "accepted for performance qualification"
        ) if not consistent else (
            "Counters appear consistent; GPU memory is not measured"
        ),
        "interpretation": (
            "Retained RSS may include allocator, libvips, GTK/GDK and kernel "
            "caches; this result alone does not establish a memory leak"
        ),
    })
    return result


def run_diagnosis(executable: Path, fixture: Path, log: Path, cycles: int,
                  viewers: int, mode: str, timeout_seconds: int,
                  xvfb: bool, worker: Path | None = None,
                  allocator_trim: bool = False) -> dict:
    """Run the benchmark with a deadline and preserve its diagnostic log."""
    command = [str(executable), str(fixture), str(cycles), str(viewers), mode]
    if xvfb:
        launcher = shutil.which("xvfb-run")
        if launcher is None:
            return {"status": "blocked", "reason": "xvfb-run is unavailable"}
        command = [launcher, "-a", "-s", "-screen 0 1600x900x24"] + command
    environment = dict(os.environ, IMAGEKIT_MEMORY_DIAGNOSTICS="1",
                       IMAGEKIT_ALLOCATOR_TRIM_PROBE="1" if allocator_trim else "0")
    if worker is not None:
        environment["MAJORIS_IMAGE_WORKER"] = str(worker)
    if xvfb:
        environment.update(GDK_BACKEND="x11", GSK_RENDERER="cairo", GDK_SCALE="1")
    log.parent.mkdir(parents=True, exist_ok=True)
    with log.open("wb") as stream:
        process = subprocess.Popen(
            command, stdout=stream, stderr=subprocess.STDOUT,
            env=environment, start_new_session=True,
        )
        try:
            process.wait(timeout=timeout_seconds)
        except subprocess.TimeoutExpired:
            try:
                os.killpg(process.pid, signal.SIGTERM)
                process.wait(timeout=2)
            except (ProcessLookupError, subprocess.TimeoutExpired):
                pass
            try:
                os.killpg(process.pid, signal.SIGKILL)
            except ProcessLookupError:
                pass
            process.wait()
            return {"status": "blocked", "reason": "Diagnostic execution timed out"}
        if process.returncode != 0:
            return {"status": "blocked", "reason": (
                f"Benchmark exited with status {process.returncode}")}
    result = parse_diagnostics(log.read_text(encoding="utf-8", errors="replace"),
                               cycles, viewers, mode == "tiled")
    if allocator_trim and "allocator_trim_probe" not in result:
        result.update(status="inconclusive", reason="Requested allocator probe missing")
    return result


def main() -> int:
    """Write diagnostic JSON without describing an unmeasured leak as proven."""
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("executable", type=Path)
    parser.add_argument("fixture", type=Path)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--log", type=Path)
    parser.add_argument("--cycles", type=int, default=20)
    parser.add_argument("--viewers", type=int, default=8)
    parser.add_argument("--mode", choices=("preview", "tiled"), default="tiled")
    parser.add_argument("--timeout-seconds", type=int, default=1800)
    parser.add_argument("--xvfb", action="store_true")
    parser.add_argument("--worker", type=Path, help="Use the exact compiled sandbox worker")
    parser.add_argument("--allocator-trim-probe", action="store_true",
                        help="Probe reclaimable allocator RSS after the normal final sample")
    args = parser.parse_args()
    if (not 5 <= args.cycles <= 50 or not 1 <= args.viewers <= 16
            or args.timeout_seconds < 1):
        parser.error("Cycles must be 5–50, viewers 1–16 and timeout positive")
    if not args.executable.is_file() or not args.fixture.is_file():
        parser.error("Provide an existing benchmark executable and image fixture")
    if args.worker is not None and not args.worker.is_file():
        parser.error("Provide an existing worker executable")
    if not args.xvfb and not (os.environ.get("DISPLAY") or
                             os.environ.get("WAYLAND_DISPLAY")):
        parser.error("Provide an active display or use --xvfb for host-only evidence")
    log = args.log or args.output.with_suffix(".log")
    result = run_diagnosis(args.executable.resolve(), args.fixture.resolve(), log,
                           args.cycles, args.viewers, args.mode,
                           args.timeout_seconds, args.xvfb,
                           args.worker.resolve() if args.worker else None,
                           args.allocator_trim_probe)
    result["executable_sha256"] = hashlib.sha256(args.executable.read_bytes()).hexdigest()
    result["fixture_sha256"] = hashlib.sha256(args.fixture.read_bytes()).hexdigest()
    if args.worker is not None:
        result["worker_sha256"] = hashlib.sha256(args.worker.read_bytes()).hexdigest()
    result["log"] = str(log)
    result["gpu_memory_qualification"] = "not_measured"
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(result, sort_keys=True, indent=2) + "\n",
                           encoding="utf-8")
    print(json.dumps({"status": result["status"], "report": str(args.output)}))
    return 0 if result["status"] == "diagnostic_complete" else 1


if __name__ == "__main__":
    raise SystemExit(main())
