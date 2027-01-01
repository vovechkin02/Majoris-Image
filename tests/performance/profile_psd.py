"""Measure PSD/PSB RGB byte conversion and controls against a matched worker."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import statistics
import struct
import zlib

from profile_sequences import LIMITS, measure_worker, sha256

WIDTH = 3072
HEIGHT = 2048



def source(version: int, depth: int, mode: int, planes: list[bytes],
           compression: int = 0, alpha: bool = False) -> bytes:
    """Construct a bounded stored composite without layer contents."""
    length = '>I' if version == 1 else '>Q'
    info = struct.pack(length, 2) + struct.pack('>h', -1) if alpha else b''
    header = struct.pack('>4sH6sHIIHH', b'8BPS', version, bytes(6), len(planes),
                         HEIGHT, WIDTH, depth, mode)
    header += bytes(8) + struct.pack(length, len(info)) + info
    header += struct.pack('>H', compression)
    raster = b''.join(planes)
    return header + (zlib.compress(raster) if compression == 2 else raster)


def workload(name: str) -> tuple[bytes, bytes]:
    """Build bounded composites with exact independent wire pixel oracles."""
    version = 2 if name == 'rgb-zip-psb' else 1
    if name == 'gray16-control':
        pattern = (0, 1, 257, 0x1234, 32768, 65535, 44444, 1024)
        plane = b''.join(struct.pack('>H', value) for value in pattern) * (WIDTH * HEIGHT // 8)
        pixels = b''.join(struct.pack('=4H', value, value, value, 65535)
                          for value in pattern) * (WIDTH * HEIGHT // 8)
        header = struct.pack('<15I', WIDTH, HEIGHT, 0, 32, 16, 16, 0, 1, 13,
                             0, 0, 0, 0, 0, 0)
        return source(version, 16, 1, [plane]), header + pixels

    alpha = name in ('alpha8-control', 'partial-alpha8-control')
    if name == 'partial-alpha8-control':
        # Exact white-matte pairs: alpha 85, 170 and 51 admit integer colors
        # with no ambiguous output rounding. Include endpoints and clamping.
        pattern = [(255, 170, 212, 85), (85, 255, 171, 170),
                   (204, 229, 255, 51), (170, 255, 170, 85),
                   (0, 85, 255, 170), (255, 255, 255, 0),
                   (31, 226, 47, 255), (204, 204, 255, 51)]
        straight = [(255, 0, 126, 85), (0, 255, 129, 170),
                    (0, 125, 255, 51), (0, 255, 0, 85),
                    (0, 0, 255, 170), (0, 0, 0, 0),
                    (31, 226, 47, 255), (0, 0, 255, 51)]
    else:
        pattern = [(index * 31, 255 - index * 29, (index * 47) % 256,
                    0 if alpha and index == 3 else 255) for index in range(8)]
        straight = [pixel if pixel[3] else (0, 0, 0, 0) for pixel in pattern]
    planes = [bytes(pixel[channel] for pixel in pattern) * (WIDTH * HEIGHT // 8)
              for channel in range(4 if alpha else 3)]
    pixels = b''.join(bytes(pixel) for pixel in straight) * (WIDTH * HEIGHT // 8)
    header = struct.pack('<15I', WIDTH, HEIGHT, int(alpha), 31 + version, 8, 8, 0, 1, 13,
                         0, 0, 0, 0, 0, 0)
    return source(version, 8, 3, planes, 2 if version == 2 else 0, alpha), header + pixels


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
    for name in ('raw-rgb-psd', 'rgb-zip-psb', 'gray16-control', 'alpha8-control',
                 'partial-alpha8-control'):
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
