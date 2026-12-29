"""Measure the fixed-byte BMP conversion against a matched baseline worker."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import statistics
import struct

from profile_sequences import HEADER, LIMITS, measure_worker, sha256

WIDTH = 3072
HEIGHT = 2048


def workload(bits: int, top_down: bool, bitfields: bool) -> tuple[bytes, bytes]:
    """Generate bounded, asymmetric rows and an independent complete wire oracle."""
    source_rows = []
    expected_rows = []
    for row in range(4):
        pattern = [(17 + row * 31, 93 + x * 7, 201 - x * 11, (x * 37 + row) % 256)
                   for x in range(8)]
        source_rows.append(b''.join(bytes((b, g, r, a))[:bits // 8]
                                    for r, g, b, a in pattern) * (WIDTH // 8))
        expected_rows.append(b''.join(bytes((r, g, b, a if bitfields else 255))
                                      for r, g, b, a in pattern) * (WIDTH // 8))
    rows = source_rows if top_down else reversed(source_rows)
    pixels = b''.join(rows) * (HEIGHT // 4)
    masks = struct.pack('<4I', 0xff0000, 0xff00, 0xff, 0xff000000) if bitfields else b''
    offset = 54 + len(masks)
    source = (struct.pack('<2sIHHI', b'BM', offset + len(pixels), 0, 0, offset) +
              struct.pack('<IiiHHIIiiII', 40, WIDTH, -HEIGHT if top_down else HEIGHT,
                          1, bits, 6 if bitfields else 0, len(pixels), 0, 0, 0, 0) +
              masks + pixels)
    expected = HEADER.pack(WIDTH, HEIGHT, int(bitfields), 5, 8, 8, 0, 1, 13,
                           0, 0, 0, 0, 0, 0, 1, 0, 0, 1)[:60]
    return source, expected + b''.join(expected_rows) * (HEIGHT // 4)


def main() -> None:
    """Alternate matched runs and record verified timings and resource use."""
    parser = argparse.ArgumentParser(description=__doc__)
    for label in ('baseline', 'candidate'):
        parser.add_argument(f'--{label}-worker', type=lambda p: Path(p).resolve(),
                            required=True)
        parser.add_argument(f'--{label}-identity', required=True,
                            help='full commit ID (native) or source identity (reduced)')
    parser.add_argument('--worker-meter', type=lambda p: Path(p).resolve(),
                        required=True)
    parser.add_argument('--scope', choices=('native-release', 'reduced-worker'),
                        required=True)
    parser.add_argument('--build-description', required=True)
    parser.add_argument('--rounds', default=7, type=int)
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    variants = [('baseline', args.baseline_worker),
                ('candidate', args.candidate_worker)]
    if args.rounds < 2 or args.output.exists() or not args.build_description.strip():
        parser.error('require at least two rounds, fresh output and matched settings')
    identities = (args.baseline_identity, args.candidate_identity)
    if any(not identity.strip() for identity in identities):
        parser.error('require both source identities')
    if args.scope == 'native-release' and any(
            not re.fullmatch('[0-9a-f]{40}', identity) for identity in identities):
        parser.error('native builds require full Git commit IDs')
    if (args.baseline_identity == args.candidate_identity or
            sha256(args.baseline_worker) == sha256(args.candidate_worker)):
        parser.error('require distinct baseline and candidate identities and binaries')
    environment = {**os.environ, 'OMP_NUM_THREADS': '1', 'RAYON_NUM_THREADS': '1'}
    report = dict(scope=args.scope, build_description=args.build_description,
                  platform=list(os.uname()), limits=LIMITS, rounds=args.rounds,
                  environment={key: environment[key] for key in
                               ('OMP_NUM_THREADS', 'RAYON_NUM_THREADS')},
                  meter_sha256=sha256(args.worker_meter),
                  binaries={label: dict(identity=getattr(args, f'{label}_identity'),
                                        worker_sha256=sha256(worker))
                            for label, worker in variants}, cases={})
    for name, bits, top_down, bitfields in (
            ('bgrx-bottom-up', 32, False, False), ('bgrx-top-down', 32, True, False),
            ('bgr24-control', 24, False, False),
            ('rgba-bitfields-control', 32, False, True)):
        source, expected = workload(bits, top_down, bitfields)
        raw = {label: [] for label, _ in variants}
        for index in range(args.rounds):
            for label, worker in (variants if index % 2 == 0 else reversed(variants)):
                response, metrics = measure_worker(LIMITS + [str(worker)], source,
                                                   args.worker_meter, environment)
                if response != expected:
                    raise ValueError(f'{name} {label}: incorrect metadata or pixels')
                raw[label].append(metrics)
        report['cases'][name] = dict(
            width=WIDTH, height=HEIGHT, bits=bits, top_down=top_down,
            bitfields=bitfields, encoded_bytes=len(source),
            source_sha256=hashlib.sha256(source).hexdigest(),
            response_sha256=hashlib.sha256(expected).hexdigest(), raw=raw,
            median={label: {key: statistics.median(row[key] for row in rows)
                            for key in ('elapsed_ms', 'cpu_ms', 'peak_rss_kib')}
                    for label, rows in raw.items()})
        print(f'PASS {name}: {args.rounds} matched rounds', flush=True)
    with args.output.open('x', encoding='utf-8') as output:
        json.dump(report, output, indent=2)
        output.write('\n')


if __name__ == '__main__':
    main()
