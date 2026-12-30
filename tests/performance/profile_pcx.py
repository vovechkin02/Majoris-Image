"""Measure raw PCX scanline access against a matched baseline worker."""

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


def workload(name: str) -> tuple[bytes, bytes]:
    """Build asymmetric rows and exact independent RGBA8 oracles for each workload."""
    encoding = int(name.startswith('rle-'))
    bits = 4 if name == 'raw-indexed4' else 8
    planes = 3 if name.endswith('rgb') or encoding else 1
    stride = WIDTH * bits // 8
    header = bytearray(128)
    header[:4] = bytes((10, 5, encoding, bits))
    struct.pack_into('<4H', header, 4, 0, 0, WIDTH - 1, HEIGHT - 1)
    header[65] = planes
    struct.pack_into('<2H', header, 66, stride, 2 if name == 'raw-gray' else 1)
    palette = [(index * 17, 255 - index * 17, index * 8) for index in range(16)]
    header[16:64] = bytes(value for color in palette for value in color)
    source_rows, expected_rows = [], []
    for row in range(4):
        if planes == 3:
            if name == 'rle-rgb-repeat':
                pixel = (17 + row, 103 + row, 201 + row)
                runs, remainder = divmod(WIDTH, 63)
                encoded_planes = []
                for value in pixel:
                    plane = bytes((255, value)) * runs
                    if remainder:
                        plane += bytes((192 + remainder, value))
                    encoded_planes.append(plane)
                source_rows.append(b''.join(encoded_planes))
                expected_rows.append(bytes((*pixel, 255)) * WIDTH)
            else:
                # Literal RLE bytes must stay below 0xc0; raw rows include high bytes.
                modulus = 192 if encoding else 256
                pixels = [(17 + row * 11, (93 + x * 7) % modulus,
                           (181 + x * 11 + row * 13) % modulus) for x in range(8)]
                source_rows.append(b''.join(bytes(pixel[channel] for pixel in pixels) *
                                            (WIDTH // 8) for channel in range(3)))
                expected_rows.append(b''.join(bytes((*pixel, 255)) for pixel in pixels) *
                                     (WIDTH // 8))
        elif bits == 4:
            indices = [(x + row * 3) % 16 for x in range(16)]
            source_rows.append(bytes((indices[x] << 4) | indices[x + 1]
                                     for x in range(0, 16, 2)) * (WIDTH // 16))
            expected_rows.append(b''.join(bytes((*palette[index], 255)) for index in indices) *
                                 (WIDTH // 16))
        else:
            samples = bytes((x * 37 + row * 11) % 256 for x in range(8))
            source_rows.append(samples * (WIDTH // 8))
            expected_rows.append(b''.join(bytes((value, value, value, 255)) for value in samples) *
                                 (WIDTH // 8))
    source = bytes(header) + b''.join(source_rows) * (HEIGHT // 4)
    expected = HEADER.pack(WIDTH, HEIGHT, 0, 19, bits, 8, 0, 1, 13,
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
    for name in ('raw-rgb', 'raw-gray', 'raw-indexed4', 'rle-rgb-repeat', 'rle-rgb-literals'):
        source, expected = workload(name)
        if len(source) > 32 * 1024 * 1024:
            raise ValueError(f'{name}: workload exceeds the ordinary encoded-input limit')
        raw = {label: [] for label, _ in variants}
        for index in range(args.rounds):
            for label, worker in (variants if index % 2 == 0 else reversed(variants)):
                response, metrics = measure_worker(LIMITS + [str(worker)], source,
                                                   args.worker_meter, environment)
                if response != expected:
                    raise ValueError(f'{name} {label}: incorrect metadata or pixels')
                raw[label].append(metrics)
        report['cases'][name] = dict(
            width=WIDTH, height=HEIGHT, encoded_bytes=len(source),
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
