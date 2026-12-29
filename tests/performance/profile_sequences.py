"""Measure indexed viewing with generated, independently checked sequences."""

import argparse
from dataclasses import dataclass
import hashlib
import io
import json
import math
import os
from pathlib import Path
import statistics
import struct
import subprocess
import sys
import tempfile
import time
import zlib

from PIL import Image, ImageDraw, __version__ as pillow_version

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'support'))
from run_isolated import isolated_environment

WIDTH, HEIGHT = 320, 240
HOLD = 40
HEADER = struct.Struct('<19I')
LIMITS = ['/usr/bin/prlimit', '--as=805306368:805306368', '--cpu=5:5', '--']
PLAYBACK_STEPS = 32
PLAYBACK_LIMIT_US = 180_000_000


@dataclass(frozen=True)
class Sequence:
    """One deterministic encoded workload and its analytical pixel contract."""

    name: str
    source: bytes
    count: int
    format_id: int
    duration: int = HOLD
    plays: int = 0
    width: int = WIDTH
    height: int = HEIGHT
    dependent: bool = False
    patterned: bool = False


def color(index):
    """Return a distinct opaque eight-bit sample for each presentation."""
    return index % 256, (index * 3 + 19 + index // 256) % 256, (index * 7 + 31) % 256, 255


def chunk(kind, data):
    """Serialize a checked PNG chunk."""
    return (struct.pack('>I', len(data)) + kind + data +
            struct.pack('>I', zlib.crc32(kind + data)))


def update_rect(index, width, height):
    """Return overlapping update rectangles that all cover the center sample."""
    x = width // 8 if index % 2 else 3 * width // 8
    y = height // 8 if (index // 2) % 2 else 3 * height // 8
    return x, y, width // 2, height // 2


def frame_image(index, width, height, patterned=False):
    """Create a varying image with a stable center sample and textured borders."""
    frame = Image.new('RGBA', (width, height), color(index))
    if patterned:
        draw = ImageDraw.Draw(frame)
        for y in range(0, height, 8):
            for x in range(0, width, 16):
                if x < width // 4 or x >= 3 * width // 4:
                    draw.rectangle((x, y, x + 15, y + 7),
                                   fill=color(index + x * 13 + y * 17))
    return frame


def make_apng(count, dependent, width=WIDTH, height=HEIGHT, patterned=False):
    """Generate full SOURCE frames or a chain of persistent partial updates."""
    parts = [b'\x89PNG\r\n\x1a\n',
             chunk(b'IHDR', struct.pack('>2I5B', width, height, 8, 6, 0, 0, 0)),
             chunk(b'acTL', struct.pack('>2I', count, 0))]
    sequence = 0
    for index in range(count):
        partial = dependent and index > 0
        x, y, w, h = update_rect(index, width, height) if partial else (0, 0, width, height)
        parts.append(chunk(b'fcTL', struct.pack('>5I2H2B', sequence,
                                               w, h, x, y, HOLD, 1000, 0, 0)))
        sequence += 1
        frame = frame_image(index, w, h, patterned).tobytes()
        compressed = zlib.compress(b''.join(b'\0' + frame[row:row + w * 4]
                                            for row in range(0, len(frame), w * 4)))
        if index == 0:
            parts.append(chunk(b'IDAT', compressed))
        else:
            parts.append(chunk(b'fdAT', struct.pack('>I', sequence) + compressed))
            sequence += 1
    return b''.join(parts) + chunk(b'IEND', b'')


def expected_pixels(case, index):
    """Build the full canvas oracle separately from the encoded representation."""
    if not case.dependent or index == 0:
        return frame_image(index, case.width, case.height, case.patterned).tobytes()
    canvas = frame_image(0, case.width, case.height)
    for frame in range(1, index + 1):
        x, y, w, h = update_rect(frame, case.width, case.height)
        canvas.paste(color(frame), (x, y, x + w, y + h))
    return canvas.tobytes()


def pillow_sequence(name, count, width, height):
    """Encode a tested opaque lossless sequence without storing fixture files."""
    frames = [Image.new('RGB', (width, height), color(i)[:3]) for i in range(count)]
    output = io.BytesIO()
    if name == 'gif':
        options = dict(duration=HOLD, loop=0, disposal=1, optimize=False)
    elif name == 'webp':
        options = dict(duration=HOLD, loop=0, lossless=True)
    else:
        options = dict(compression='tiff_deflate')
    frames[0].save(output, format=name.upper(), save_all=True,
                   append_images=frames[1:], **options)
    return output.getvalue()


def fixtures(extended=False, avif_generator=None, jxl_generator=None):
    """Yield the small mandatory cases and optional target profiling workloads."""
    for name, dependent in (('apng-independent', False), ('apng-dependent', True)):
        yield Sequence(name, make_apng(128, dependent), 128, 0, dependent=dependent)
    for name, count, format_id, duration, plays in (
            ('gif', 128, 4, HOLD, 0), ('webp', 128, 3, HOLD, 0),
            ('tiff', 256, 2, 0, 1)):
        yield Sequence(name, pillow_sequence(name, count, WIDTH, HEIGHT),
                       count, format_id, duration, plays)
    if extended:
        yield Sequence('apng-patterned', make_apng(64, False, 960, 720, True),
                       64, 0, width=960, height=720, patterned=True)
        yield Sequence('tiff-1024', pillow_sequence('tiff', 1024, 96, 64),
                       1024, 2, 0, 1, 96, 64)
    for name, generator, format_id in (('avif', avif_generator, 9), ('jxl', jxl_generator, 11)):
        if generator:
            command = [str(generator)] + (['--long'] if name == 'jxl' else [])
            encoded = subprocess.run(command, capture_output=True, check=True, timeout=180).stdout
            yield Sequence(name, encoded, 128, format_id)


def validate_worker(data, index, case):
    """Reject incorrect response dimensions, color state, timing and every pixel."""
    if len(data) != HEADER.size + case.width * case.height * 4:
        raise ValueError('Unexpected worker response length')
    header = HEADER.unpack_from(data)
    # All these generated inputs are opaque sRGB. PNG explicitly carries alpha;
    # JXL explicitly declares a 255-nit intensity target.
    expected = (case.width, case.height, int(case.format_id == 0), case.format_id,
                8, 8, 0, 1, 13, 0, 0, 0, 0,
                2550000 if case.format_id == 11 else 0, 0,
                case.count, index, case.duration, case.plays)
    if header != expected:
        raise ValueError(f'Unexpected worker metadata: {header}; expected {expected}')
    if data[HEADER.size:] != expected_pixels(case, index):
        raise ValueError(f'Incorrect worker pixels at index {index}')


def run_worker(worker, case, index, meter=None, validated_jxl=False,
               validated_gif=False):
    """Verify a direct worker or profile it through the lightweight native meter."""
    command = LIMITS + [str(worker), '--image-index', str(index)]
    if validated_jxl:
        if case.format_id != 11:
            raise ValueError('Validated selection is private to JPEG XL')
        command = LIMITS + [str(worker), '--validated-jxl-index', str(index), str(case.count)]
    if validated_gif:
        if validated_jxl or case.format_id != 4:
            raise ValueError('Validated GIF selection requires GIF input only')
        command = LIMITS + [str(worker), '--validated-gif-index',
                            str(index), str(case.count)]
    environment = {**os.environ, 'OMP_NUM_THREADS': '1', 'RAYON_NUM_THREADS': '1'}
    if meter is None:
        # Ordinary correctness tests need no separate measurement process.
        started = time.perf_counter_ns()
        result = subprocess.run(command, input=case.source, capture_output=True,
                                timeout=20, check=True, env=environment)
        elapsed = (time.perf_counter_ns() - started) / 1_000_000
        validate_worker(result.stdout, index, case)
        return dict(elapsed_ms=elapsed)

    response, metrics = measure_worker(command, case.source, meter, environment)
    validate_worker(response, index, case)
    return metrics


def measure_worker(command, source, meter, environment):
    """Measure a bounded worker and return its response and valid resource metrics."""
    with tempfile.TemporaryDirectory(prefix='majoris-sequence-meter-') as directory:
        metrics_path = Path(directory) / 'metrics.json'
        result = subprocess.run([str(meter), str(metrics_path), *command],
                                input=source, capture_output=True,
                                timeout=20, check=True, env=environment)
        metrics = json.loads(metrics_path.read_text(encoding='utf-8'))
    if (not isinstance(metrics, dict) or
            set(metrics) != {'elapsed_ms', 'cpu_ms', 'peak_rss_kib'} or
            any(type(metrics[key]) not in (int, float) or not math.isfinite(metrics[key]) or
                metrics[key] <= 0 for key in metrics) or
            type(metrics['peak_rss_kib']) is not int):
        raise ValueError(f'Invalid worker metrics: {metrics}')
    return result.stdout, metrics


def playback_intervals(advances, count, duration):
    """Validate ordered publications and return their intervals in microseconds."""
    start = count - 8
    if (not isinstance(advances, list) or
            any(type(row['step']) is not int or type(row['index']) is not int
                for row in advances)):
        raise ValueError('Invalid automatic playback publication identifiers')
    if [(row['step'], row['index']) for row in advances] != [
            (i, (start + i) % count) for i in range(1, PLAYBACK_STEPS + 1)]:
        raise ValueError('Incomplete or reordered automatic playback')
    elapsed = [0] + [row['elapsed_us'] for row in advances]
    if any(type(value) is not int for value in elapsed):
        raise ValueError('Invalid automatic playback timing')
    intervals = [b - a for a, b in zip(elapsed, elapsed[1:])]
    if any(interval < max(20, duration) * 1000 for interval in intervals):
        raise ValueError('Automatic playback advanced before its minimum hold')
    if elapsed[-1] > PLAYBACK_LIMIT_US:
        raise ValueError('Automatic playback exceeded the measurement deadline')
    return intervals


def parse_view(output, case):
    """Validate the complete mapped-view transcript and retain raw timing samples."""
    records, advances, paints, memory = [], [], [], []
    peak = None
    for line in output.splitlines():
        fields = line.split()
        if not fields:
            continue
        if fields[0] == 'SEQUENCE':
            index, total, width, height, hold, loops, ready, paint, r, g, b, a = map(int, fields[1:])
            if (total, width, height, hold, loops) != (
                    case.count, case.width, case.height, case.duration, case.plays):
                raise ValueError(f'Unexpected GTK metadata: {line}')
            if (a != 255 or any(not 0 <= actual <= 255 or abs(actual - expected) > 1
                                for actual, expected in zip((r, g, b), color(index)[:3]))):
                raise ValueError(f'Incorrect mapped-view sample: {line}')
            if ready <= 0 or paint <= 0:
                raise ValueError(f'Invalid GTK timings: {line}')
            records.append(dict(index=index, ready_ms=ready / 1000, paint_ms=paint / 1000,
                                rgba=[r, g, b, a]))
        elif fields[0] == 'SEQUENCE_ADVANCE':
            step, index, elapsed = map(int, fields[1:])
            advances.append(dict(step=step, index=index, elapsed_us=elapsed))
        elif fields[0] == 'SEQUENCE_PAINT':
            step, elapsed = map(int, fields[1:])
            paints.append(dict(step=step, elapsed_us=elapsed))
        elif fields[0] == 'SEQUENCE_MEMORY':
            step, rss = map(int, fields[1:])
            memory.append(dict(step=step, rss_kib=rss))
        elif fields[0] == 'SEQUENCE_RSS':
            if peak is not None or len(fields) != 3 or fields[2] != 'kB':
                raise ValueError(f'Invalid peak RSS evidence: {line}')
            peak = int(fields[1])
    expected_indices = [0, case.count // 2, case.count - 1, 0]
    if case.duration:
        start = case.count - 8
        expected_indices += [start, (start + PLAYBACK_STEPS) % case.count]
        playback_intervals(advances, case.count, case.duration)
        elapsed = [0] + [row['elapsed_us'] for row in advances]
        steps = [row['step'] for row in paints]
        if (not steps or steps[-1] != PLAYBACK_STEPS or steps != sorted(set(steps)) or
                any(not 1 <= row['step'] <= PLAYBACK_STEPS or
                    row['elapsed_us'] < elapsed[row['step']] or
                    (row['step'] < PLAYBACK_STEPS and row['elapsed_us'] >= elapsed[row['step'] + 1])
                    for row in paints)):
            raise ValueError('Invalid mapped playback painting evidence')
        if ([row['step'] for row in memory] != list(range(0, PLAYBACK_STEPS + 1, 8)) or
                any(row['rss_kib'] <= 0 for row in memory)):
            raise ValueError('Invalid playback memory evidence')
    elif advances or paints or memory:
        raise ValueError('Unexpected playback for independent pages')
    if [row['index'] for row in records] != expected_indices or peak is None or peak <= 0:
        raise ValueError(f'Incomplete GTK evidence: {output}')
    if case.duration:
        if records[-1]['ready_ms'] < advances[-1]['elapsed_us'] / 1000:
            raise ValueError('Playback completion precedes the final publication')
        if peak < max(row['rss_kib'] for row in memory):
            raise ValueError('Consumer peak RSS is below an observed RSS sample')
    return dict(samples=records, advances=advances, paints=paints, memory=memory,
                consumer_peak_rss_kib=peak)


def interval_summary(intervals):
    """Summarize publication intervals in milliseconds using nearest-rank p95."""
    ordered = sorted(intervals)
    return dict(sample_count=len(ordered),
                median_ms=statistics.median(ordered) / 1000,
                p95_ms=ordered[math.ceil(0.95 * len(ordered)) - 1] / 1000,
                max_ms=ordered[-1] / 1000)


def add_playback_summaries(report):
    """Derive additive tail metrics from the existing mapped publication evidence."""
    if (not isinstance(report, dict) or not isinstance(report['cases'], dict) or
            not report['cases'] or type(report['rounds']) is not int or
            report['rounds'] < 2):
        raise ValueError('Missing or invalid cases or rounds')
    binaries = report['binaries']
    if (not isinstance(binaries, dict) or
            set(binaries) not in ({'candidate'}, {'baseline', 'candidate'})):
        raise ValueError('Invalid binary variants')
    for name, evidence in report['cases'].items():
        count = evidence['count']
        summaries = {}
        raw = evidence['raw']
        if not isinstance(raw, dict) or set(raw) != set(binaries):
            raise ValueError(f'Raw variants do not match declared binaries: {name}')
        for label, rows in raw.items():
            if not isinstance(rows, list) or len(rows) != report['rounds']:
                raise ValueError(f'Incomplete rounds: {name}/{label}')
            views = [row['view'] for row in rows]
            has_view = binaries[label]['view_sha256'] is not None
            if any((view is not None) != has_view for view in views):
                raise ValueError(
                    f'Mapped views do not match declared binary: {name}/{label}')
            if not has_view:
                continue
            # Independent TIFF pages never play automatically.
            if name in ('tiff', 'tiff-1024'):
                if any(view['advances'] != [] for view in views):
                    raise ValueError(f'Unexpected page playback: {name}/{label}')
                continue
            if type(count) is not int or count < PLAYBACK_STEPS + 8:
                raise ValueError(f'Invalid sequence count: {name}/{label}')
            intervals, late, rounds = [], [], []
            for view in views:
                advances = view['advances']
                # All generated animated workloads use the same HOLD.
                current = playback_intervals(advances, count, HOLD)
                current_late = [interval for row, interval in zip(advances, current)
                                if row['index'] >= count - 7]
                intervals.extend(current)
                late.extend(current_late)
                rounds.append(dict(overall=interval_summary(current),
                                   late_frames=interval_summary(current_late)))
            summaries[label] = dict(
                overall=interval_summary(intervals), late_frames=interval_summary(late),
                median_of_round_medians_ms=statistics.median(
                    row['overall']['median_ms'] for row in rounds),
                rounds=rounds)
        evidence['playback_summary'] = summaries


def run_view(view, worker, path, case):
    """Measure the actual mapped GTK control in a fresh isolated consumer."""
    with tempfile.TemporaryDirectory(prefix='majoris-sequence-view-') as directory:
        environment = isolated_environment(Path(directory))
        environment['MAJORIS_IMAGE_TEST_WORKER'] = str(worker)
        result = subprocess.run(
            [str(view), str(path), 'sequence-profile'], capture_output=True,
            text=True, timeout=240, check=True, env=environment)
    return parse_view(result.stdout, case)


def sha256(path):
    """Identify the exact file used for a measurement."""
    return hashlib.sha256(path.read_bytes()).hexdigest()


def verify_fixtures(cases):
    """Cross-check every Pillow-readable generated presentation against its oracle."""
    for case in cases:
        if case.format_id == 11:
            print('JPEG XL analytical oracle requires the native worker')
            continue
        with Image.open(io.BytesIO(case.source)) as image:
            if image.n_frames != case.count:
                raise ValueError(f'{case.name}: incorrect frame count')
            for index in range(case.count):
                image.seek(index)
                if image.convert('RGBA').tobytes() != expected_pixels(case, index):
                    raise ValueError(f'{case.name}: incorrect fixture pixels at {index}')
                if case.duration and image.info.get('duration') != case.duration:
                    raise ValueError(f'{case.name}: incorrect duration at {index}')
            if case.duration and image.info.get('loop') != case.plays:
                raise ValueError(f'{case.name}: incorrect loop count')
        print(f'PASS {case.name}: {case.count} exact presentations')


def profile(args, cases):
    """Alternate matched runs and retain measurements with reproducibility metadata."""
    variants = [('candidate', args.candidate_worker, args.candidate_view)]
    if args.baseline_worker:
        variants.insert(0, ('baseline', args.baseline_worker, args.baseline_view))
    report = dict(rounds=args.rounds, platform=list(os.uname()), pillow_version=pillow_version,
                  meter_sha256=sha256(args.worker_meter),
                  environment={key: os.environ.get(key) for key in
                               ('GDK_BACKEND', 'GSK_RENDERER', 'WAYLAND_DISPLAY', 'DISPLAY')},
                  binaries={label: dict(worker_sha256=sha256(worker),
                                        view_sha256=sha256(view) if view else None)
                            for label, worker, view in variants}, cases={})
    with tempfile.TemporaryDirectory(prefix='majoris-sequences-') as directory:
        for case in cases:
            indices = [0, case.count // 2, case.count - 1, 0]
            path = Path(directory) / case.name
            path.write_bytes(case.source)
            evidence = dict(source_sha256=sha256(path), encoded_bytes=len(case.source),
                            count=case.count, width=case.width, height=case.height,
                            indices=indices, raw={label: [] for label, _, _ in variants})
            evidence['worker_request'] = {
                label: ['full'] + [
                    'validated-jxl' if label == 'candidate' and case.format_id == 11 and
                    args.candidate_validated_jxl else
                    'validated-gif' if label == 'candidate' and case.format_id == 4 and
                    args.candidate_validated_gif else 'full' for _ in indices[1:]]
                for label, _, _ in variants}
            for iteration in range(args.rounds):
                ordered = variants if iteration % 2 == 0 else list(reversed(variants))
                for label, worker, view in ordered:
                    # First request verifies every frame before using the exact same bytes
                    # for the candidate's private indexed path.
                    samples = [run_worker(worker, case, index, args.worker_meter,
                                          mode == 'validated-jxl',
                                          mode == 'validated-gif')
                               for index, mode in zip(indices, evidence['worker_request'][label])]
                    evidence['raw'][label].append(dict(
                        worker=samples, view=run_view(view, worker, path, case) if view else None))
            evidence['worker_median'] = {
                label: {key: [statistics.median(row['worker'][i][key] for row in rows)
                              for i in range(len(indices))]
                        for key in ('elapsed_ms', 'cpu_ms', 'peak_rss_kib')}
                for label, rows in evidence['raw'].items()}
            evidence['view_median'] = {
                label: dict(
                    ready_ms=[statistics.median(row['view']['samples'][i]['ready_ms']
                                                for row in rows)
                              for i in range(len(rows[0]['view']['samples']))],
                    paint_ms=[statistics.median(row['view']['samples'][i]['paint_ms']
                                                for row in rows)
                              for i in range(len(rows[0]['view']['samples']))],
                    peak_rss_kib=statistics.median(row['view']['consumer_peak_rss_kib']
                                                  for row in rows))
                for label, rows in evidence['raw'].items() if rows[0]['view']}
            report['cases'][case.name] = evidence
            print(f'PASS {case.name}: {evidence["worker_median"]}', flush=True)
    add_playback_summaries(report)
    args.output.write_text(json.dumps(report, indent=2) + '\n', encoding='utf-8')


def main():
    """Verify fixtures, profile sequences or summarize a retained raw report."""
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument('--verify-fixtures', action='store_true')
    mode.add_argument('--summarize-report', type=Path,
                      help='add playback summaries to a retained raw JSON report')
    parser.add_argument('--extended', action='store_true')
    parser.add_argument('--worker-meter', type=lambda p: Path(p).resolve())
    parser.add_argument('--avif-generator', type=lambda p: Path(p).resolve())
    parser.add_argument('--jxl-generator', type=lambda p: Path(p).resolve())
    for variant in ('baseline', 'candidate'):
        parser.add_argument(f'--{variant}-worker', type=lambda p: Path(p).resolve())
        parser.add_argument(f'--{variant}-view', type=lambda p: Path(p).resolve())
    parser.add_argument('--candidate-validated-jxl', action='store_true',
                        help='measure validated candidate JPEG XL selections after full load')
    parser.add_argument('--candidate-validated-gif', action='store_true',
                        help='measure candidate GIF selections after full validation')
    parser.add_argument('--rounds', type=int, help='profile rounds (default: 4)')
    parser.add_argument('--output', type=Path)
    args = parser.parse_args()
    if args.summarize_report:
        if not args.output or args.output.exists():
            parser.error('summarizing requires a fresh output path')
        if (args.extended or args.worker_meter or args.avif_generator or
                args.jxl_generator or args.baseline_worker or args.baseline_view or
                args.candidate_worker or args.candidate_view or
                args.candidate_validated_jxl or args.candidate_validated_gif or
                args.rounds is not None):
            parser.error('summarizing does not accept native profiling arguments')
        try:
            report = json.loads(args.summarize_report.read_text(encoding='utf-8'))
            add_playback_summaries(report)
        except (OSError, KeyError, TypeError, ValueError) as error:
            parser.error(f'invalid retained report: {error}')
        args.output.write_text(json.dumps(report, indent=2) + '\n', encoding='utf-8')
        return
    if args.rounds is None:
        args.rounds = 4
    cases = fixtures(args.extended, args.avif_generator, args.jxl_generator)
    if args.verify_fixtures:
        verify_fixtures(cases)
        return
    if not args.candidate_worker or not args.worker_meter or not args.output or args.rounds < 2:
        parser.error('candidate worker, worker meter, output path and at least two rounds are required')
    if args.baseline_view and not args.baseline_worker:
        parser.error('baseline view requires baseline worker')
    if args.baseline_worker and bool(args.baseline_view) != bool(args.candidate_view):
        parser.error('matched comparisons require both views or neither')
    if args.candidate_validated_jxl and (not args.extended or not args.jxl_generator):
        parser.error('validated JPEG XL profiling requires extended fixtures and generator')
    if args.output.exists():
        parser.error('output already exists; use a fresh report path')
    profile(args, cases)


if __name__ == '__main__':
    main()
