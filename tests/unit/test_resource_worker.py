"""Exercise bounded large-camera decoding and deterministic parser rejection."""

import io
import json
import os
import struct
import statistics
import subprocess
import sys
import tempfile
import time
from pathlib import Path

from PIL import Image, ImageDraw

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'support'))
from raw_fixture import make_dng


# These mirror the private production address-space and CPU limits. File output
# is used only by this native test harness; the real sandbox uses pipes.
LIMITS = ['/usr/bin/prlimit', '--as=805306368:805306368', '--cpu=5:5', '--']
ENVIRONMENT = {**os.environ, 'OMP_NUM_THREADS': '1', 'RAYON_NUM_THREADS': '1'}


def invoke(worker, source, status=None, index="default"):
    """Require clean bounded exit and complete output or no output at all."""
    result = subprocess.run(
        LIMITS + [str(worker), '--image-index', str(index)],
        input=source, capture_output=True, timeout=15, env=ENVIRONMENT)
    assert result.returncode in (0, 2, 3, 4), result.returncode
    if status is not None:
        assert result.returncode == status, (result.returncode, status)
    if result.returncode:
        assert not result.stdout
    else:
        header = struct.unpack('<19I', result.stdout[:76])
        assert 0 < header[0] <= 8192 and 0 < header[1] <= 8192
        assert header[5] in (8, 16, 32)
        assert 0 < header[15] <= 4096 and header[16] < header[15]
        assert len(result.stdout) == 76 + header[0] * header[1] * header[5] // 2
        assert len(result.stdout) <= 76 + 256 * 1024 * 1024
    return result.stdout


def verify_large_raw(worker, root):
    """Check larger real LibRaw processing, retained precision and resource policy."""
    small = invoke(worker, (root / 'images/raw-synthetic-dng.dng').read_bytes(), 0)
    reference = [small[76 + (64 * 128 + x) * 8:76 + (64 * 128 + x) * 8 + 8]
                 for x in (32, 96)]
    with tempfile.TemporaryDirectory() as directory:
        path = Path(directory) / 'large.dng'
        for width, height in ((6000, 4000), (6400, 4800)):
            make_dng(path, width, height)
            assert 32 * 1024 * 1024 < path.stat().st_size <= 64 * 1024 * 1024
            with path.open('rb') as source, tempfile.TemporaryFile() as output:
                started = time.monotonic()
                result = subprocess.run(
                    LIMITS + [str(worker), '--image-index', 'default'],
                    stdin=source, stdout=output, stderr=subprocess.PIPE,
                    timeout=20, env=ENVIRONMENT)
                assert result.returncode == 0, (result.returncode, result.stderr)
                assert output.tell() == 76 + width * height * 8
                output.seek(0)
                assert struct.unpack('<19I', output.read(76)) == (
                    width, height, 0, 36, 16, 16, 0, 1, 1, 0, 0, 0, 0, 0, 0,
                    1, 0, 0, 1)
                for x, expected in zip((width // 4, width * 3 // 4), reference):
                    output.seek(76 + (height // 2 * width + x) * 8)
                    assert output.read(8) == expected
                print(f'PASS {width}x{height} RAW under AS/CPU caps '
                      f'({time.monotonic() - started:.2f}s)')
        make_dng(path, 9000, 128)
        invoke(worker, path.read_bytes(), 4)
        print('PASS RAW dimension cap')
    invoke(worker, b'P6\n5000 4000\n255\n', 4)
    invoke(worker, bytes(32 * 1024 * 1024 + 1), 4)
    invoke(worker, bytes(64 * 1024 * 1024 + 1), 4)
    print('PASS ordinary pixel/input cap and absolute input cap')


def verify_animation_cost(worker):
    """Measure independent SOURCE-frame access with a fixed, numerical workload."""
    frames = []
    for index in range(24):
        frame = Image.new('RGBA', (640, 480), (index * 7, 40, 80, 255))
        ImageDraw.Draw(frame).rectangle((index * 12, 50, index * 12 + 100, 250),
                                        fill=(255, 200, 10, 255))
        frames.append(frame)
    stream = io.BytesIO()
    frames[0].save(stream, format='PNG', save_all=True, append_images=frames[1:],
                   duration=40, loop=0, disposal=0, blend=0, optimize=False)
    source = stream.getvalue()
    for index in (0, 12, 23):
        measurements = []
        for _ in range(3):
            started = time.monotonic()
            result = invoke(worker, source, 0, index)
            measurements.append((time.monotonic() - started) * 1000)
            assert struct.unpack('<19I', result[:76])[15:] == (24, index, 40, 0)
            assert result[76:] == frames[index].tobytes()
        # Report observations rather than brittle machine-specific latency thresholds.
        print(f'PASS APNG frame {index} exact; median '
              f'{statistics.median(measurements):.1f} ms including pipe transfer')


def verify_mutations(worker, root):
    """Check fixed malformed probes across small frozen inputs without a fuzzer."""
    catalog = json.loads((root / 'catalog.json').read_text())['cases']
    covered = set()
    total = 0
    for case in catalog:
        family = case['format']
        if family in covered or case.get('source') != 'generated':
            continue
        data = (root / case['image']['path']).read_bytes()
        if len(data) < 16 or len(data) > 1024 * 1024:
            continue
        covered.add(family)
        changed = bytearray(data)
        changed[len(data) // 2] ^= 0x80
        for probe in (data[:8], data[:len(data) // 2], data[:-1], bytes(changed)):
            invoke(worker, probe)
            total += 1
    assert len(covered) >= 30
    print(f'PASS {total} deterministic malformed/mutation probes across {len(covered)} families')


def main():
    """Run bounded resource tests on the same native worker used by the widget."""
    worker, root = map(Path, sys.argv[1:])
    verify_large_raw(worker.resolve(), root)
    verify_animation_cost(worker.resolve())
    verify_mutations(worker.resolve(), root)


if __name__ == '__main__':
    main()
