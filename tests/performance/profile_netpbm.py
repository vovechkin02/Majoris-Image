"""Compare Netpbm collection selection against the original native worker."""

import argparse
from collections.abc import Iterable, Iterator
from dataclasses import dataclass
import hashlib
import json
import os
from pathlib import Path
import re
import statistics
import struct

from profile_sequences import HEADER, LIMITS, measure_worker, sha256


@dataclass(frozen=True)
class NetpbmCase:
    """One deterministic binary raster family and collection size."""

    name: str
    kind: int
    width: int
    height: int
    count: int
    maximum: int

    @property
    def channels(self) -> int:
        """Return the number of encoded samples in each pixel."""
        return {4: 1, 5: 1, 6: 3, 7: 4}[self.kind]

    @property
    def storage(self) -> int:
        """Return the worker's component storage precision."""
        return 16 if self.maximum > 255 else 8


def workloads() -> Iterator[NetpbmCase]:
    """Yield single-image controls and bounded collections of each raster family."""
    for name, kind, side, maximum in (
            ('pbm', 4, 2048, 1),
            ('pgm8-full', 5, 1024, 255),
            ('pgm8-restricted', 5, 1024, 31),
            ('pgm16-full', 5, 1024, 65535),
            ('pgm16-restricted', 5, 1024, 4095),
            ('ppm8', 6, 1024, 255),
            ('pam16-alpha', 7, 512, 4095)):
        for count in ((1, 4, 8) if kind == 4 else (1, 8)):
            yield NetpbmCase(f'{name}-{count}', kind, side, side, count, maximum)


def samples(case: NetpbmCase, index: int) -> list[tuple[int, ...]]:
    """Define an eight-pixel repeating pattern distinct for each page."""
    if case.kind == 4:
        mask = 0xa5 ^ (index * 17)
        return [(int(bool(mask & (128 >> x))),) for x in range(8)]
    return [tuple(((index + 1) * 193 + x * 307 + channel * 1091) %
                  (case.maximum + 1) for channel in range(case.channels))
            for x in range(8)]


def encoded(case: NetpbmCase) -> bytes:
    """Serialize directly adjacent raw images without retaining fixture files."""
    if case.kind == 7:
        header = (f'P7\nWIDTH {case.width}\nHEIGHT {case.height}\nDEPTH 4\n'
                  f'MAXVAL {case.maximum}\nTUPLTYPE RGB_ALPHA\nENDHDR\n').encode('ascii')
    else:
        header = f'P{case.kind}\n{case.width} {case.height}\n'.encode('ascii')
        if case.kind != 4:
            header += f'{case.maximum}\n'.encode('ascii')
    frames = []
    for index in range(case.count):
        pattern = samples(case, index)
        if case.kind == 4:
            raster = bytes([sum(value[0] << (7 - x) for x, value in enumerate(pattern))])
        else:
            raster = b''.join(value.to_bytes(case.storage // 8, 'big')
                              for pixel in pattern for value in pixel)
        frames.append(header + raster * (case.width // 8 * case.height))
    return b''.join(frames)


def expected_response(case: NetpbmCase, index: int) -> bytes:
    """Calculate the complete indexed wire response from the analytical samples."""
    target = (1 << case.storage) - 1
    pixels = []
    for values in samples(case, index):
        if case.kind == 4:
            gray = target * (1 - values[0])
            rgba = (gray, gray, gray, target)
        else:
            scaled = tuple((value * target + case.maximum // 2) // case.maximum
                           for value in values)
            if case.kind == 5:
                rgba = scaled * 3 + (target,)
            elif case.kind == 6:
                rgba = scaled + (target,)
            else:
                rgba = scaled
        pixels.extend(rgba)
    pattern = struct.pack('=' + ('H' if case.storage == 16 else 'B') * len(pixels),
                          *pixels)
    header = HEADER.pack(case.width, case.height, int(case.kind == 7),
                         case.kind + 11, case.maximum.bit_length(), case.storage,
                         0, 1, 13, 0, 0, 0, 0, 0, 0, case.count, index, 0, 1)
    return header + pattern * (case.width // 8 * case.height)


def profile(args: argparse.Namespace, cases: Iterable[NetpbmCase]) -> None:
    """Alternate matched requests, checking every measured response before recording it."""
    variants = [('baseline', args.baseline_worker), ('candidate', args.candidate_worker)]
    environment = {**os.environ, 'OMP_NUM_THREADS': '1', 'RAYON_NUM_THREADS': '1'}
    report = dict(scope=args.scope, build_description=args.build_description,
                  rounds=args.rounds, platform=list(os.uname()), limits=LIMITS,
                  environment={key: environment[key] for key in
                               ('OMP_NUM_THREADS', 'RAYON_NUM_THREADS')},
                  meter_sha256=sha256(args.worker_meter),
                  binaries={label: dict(revision=getattr(args, f'{label}_revision'),
                                        worker_sha256=sha256(worker))
                            for label, worker in variants}, cases={})
    for case in cases:
        source = encoded(case)
        indices = [0] if case.count == 1 else [0, case.count // 2, case.count - 1]
        evidence = dict(kind=case.kind, maximum=case.maximum, width=case.width,
                        height=case.height, count=case.count, encoded_bytes=len(source),
                        source_sha256=hashlib.sha256(source).hexdigest(), selections={})
        for index in indices:
            expected = expected_response(case, index)
            raw = {label: [] for label, _ in variants}
            for iteration in range(args.rounds):
                ordered = variants if iteration % 2 == 0 else list(reversed(variants))
                for label, worker in ordered:
                    command = LIMITS + [str(worker), '--image-index', str(index)]
                    response, metrics = measure_worker(command, source, args.worker_meter,
                                                       environment)
                    if response != expected:
                        raise ValueError(f'{case.name} {label} index {index}: '
                                         'incorrect worker metadata or pixels')
                    raw[label].append(metrics)
            evidence['selections'][str(index)] = dict(
                response_sha256=hashlib.sha256(expected).hexdigest(), raw=raw,
                median={label: {key: statistics.median(row[key] for row in rows)
                               for key in ('elapsed_ms', 'cpu_ms', 'peak_rss_kib')}
                        for label, rows in raw.items()})
        report['cases'][case.name] = evidence
        print(f'PASS {case.name}: {len(indices)} matched selections', flush=True)
    with args.output.open('x', encoding='utf-8') as output:
        json.dump(report, output, indent=2)
        output.write('\n')


def main() -> None:
    """Require explicit baseline identity, measurement scope and a new report."""
    parser = argparse.ArgumentParser(description=__doc__)
    for variant in ('baseline', 'candidate'):
        parser.add_argument(f'--{variant}-worker', type=lambda p: Path(p).resolve(),
                            required=True)
        parser.add_argument(f'--{variant}-revision', required=True)
    parser.add_argument('--worker-meter', type=lambda p: Path(p).resolve(), required=True)
    parser.add_argument('--scope', choices=('native-release', 'reduced-worker'), required=True)
    parser.add_argument('--build-description', required=True)
    cases = list(workloads())
    parser.add_argument('--case', action='append', choices=[case.name for case in cases],
                        help='repeat to measure selected workloads only (default: all)')
    parser.add_argument('--rounds', type=int, default=9)
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    if args.rounds < 2 or args.output.exists():
        parser.error('at least two matched rounds and a fresh output path are required')
    if any(not re.fullmatch('[0-9a-f]{40}', revision) for revision in
           (args.baseline_revision, args.candidate_revision)):
        parser.error('provide full baseline and candidate Git commit IDs')
    if not args.build_description.strip():
        parser.error('provide the matched build settings')
    if args.baseline_revision == args.candidate_revision:
        parser.error('baseline and candidate revisions must differ')
    if (args.baseline_worker == args.candidate_worker or
            sha256(args.baseline_worker) == sha256(args.candidate_worker)):
        parser.error('baseline and candidate worker binaries must differ')
    profile(args, [case for case in cases if not args.case or case.name in args.case])


if __name__ == '__main__':
    main()
