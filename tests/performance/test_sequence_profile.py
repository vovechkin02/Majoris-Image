"""Regression checks for the sequence measurement evidence contract."""

import json
from pathlib import Path
import subprocess
import struct
import sys
import tempfile
import unittest
from types import SimpleNamespace
from dataclasses import replace
from unittest.mock import patch

from profile_netpbm import (NetpbmCase, encoded as netpbm_encoded,
                            expected_response as netpbm_response,
                            profile as profile_netpbm, workloads as netpbm_workloads)
from profile_psd import workload as psd_workload
from profile_sequences import (HEADER, LIMITS, PLAYBACK_STEPS, Sequence, color,
                               add_playback_summaries, expected_pixels, parse_view,
                               profile, run_worker, validate_worker)


METER = None
MAPPED_BINARY = dict(worker_sha256='0' * 64, view_sha256='1' * 64)


def transcript(case, intervals=None):
    """Build an independent valid transcript spanning animation wraparound."""
    start = case.count - 8
    intervals = intervals if intervals is not None else [50000] * PLAYBACK_STEPS
    lines = []
    for index in (0, case.count // 2, case.count - 1, 0, start,
                  (start + PLAYBACK_STEPS) % case.count):
        lines.append('SEQUENCE ' + ' '.join(map(str, (
            index, case.count, case.width, case.height, case.duration, case.plays,
            sum(intervals) + 500
            if index == (start + PLAYBACK_STEPS) % case.count else 2000,
            5000, *color(index)))))
    elapsed = 0
    for step, interval in enumerate(intervals, 1):
        elapsed += interval
        lines.append(f'SEQUENCE_ADVANCE {step} {(start + step) % case.count} {elapsed}')
        lines.append(f'SEQUENCE_PAINT {step} {elapsed + 1000}')
    for step in range(0, PLAYBACK_STEPS + 1, 8):
        lines.append(f'SEQUENCE_MEMORY {step} 45000')
    lines.append('SEQUENCE_RSS 50000 kB')
    return lines


class SequenceProfileTests(unittest.TestCase):
    """Accept complete reports and reject invalid performance or pixel evidence."""

    def setUp(self):
        """Prepare a minimal analytical input and fully correct worker response."""
        self.case = Sequence('apng', b'', 128, 0, width=4, height=4)
        self.header = [4, 4, 1, 0, 8, 8, 0, 1, 13, 0, 0, 0, 0, 0, 0, 128, 0, 40, 0]
        self.pixels = expected_pixels(self.case, 0)

    def test_psd_partial_alpha_workload(self):
        """Verify the bounded partial-opacity control and its complete wire oracle."""
        source, expected = psd_workload('partial-alpha8-control')
        width, height = 3072, 2048
        repetitions = width * height // 8
        self.assertLessEqual(len(source), 32 * 1024 * 1024)
        self.assertEqual(source[:26], struct.pack('>4sH6sHIIHH', b'8BPS', 1,
                                                 bytes(6), 4, height, width, 8, 3))
        self.assertEqual(source[26:46], struct.pack('>IIIIhH', 0, 0, 6, 2, -1, 0))
        # Planes contain six fractional-alpha pixels and two endpoint pixels.
        for channel, pattern in enumerate(((255, 85, 204, 170, 0, 255, 31, 204),
                                          (170, 255, 229, 255, 85, 255, 226, 204),
                                          (212, 171, 255, 170, 255, 255, 47, 255),
                                          (85, 170, 51, 85, 170, 0, 255, 51))):
            offset = 46 + channel * width * height
            self.assertEqual(source[offset:offset + width * height],
                             bytes(pattern) * repetitions)
        self.assertEqual(len(source), 46 + 4 * width * height)
        self.assertEqual(struct.unpack('<15I', expected[:60]),
                         (width, height, 1, 32, 8, 8, 0, 1, 13, 0, 0, 0, 0, 0, 0))
        rgba = bytes((255, 0, 126, 85, 0, 255, 129, 170, 0, 125, 255, 51,
                      0, 255, 0, 85, 0, 0, 255, 170, 0, 0, 0, 0,
                      31, 226, 47, 255, 0, 0, 255, 51))
        self.assertEqual(expected[60:], rgba * repetitions)

    def test_complete_worker(self):
        """Accept exact metadata and RGBA, including explicit JXL intensity."""
        validate_worker(HEADER.pack(*self.header) + self.pixels, 0, self.case)
        case = replace(self.case, format_id=11)
        header = self.header.copy()
        header[2], header[3], header[13] = 0, 11, 2550000
        validate_worker(HEADER.pack(*header) + self.pixels, 0, case)

    def test_validated_jxl_request(self):
        """Use the count-bearing command only for explicitly validated JPEG XL bytes."""
        case = replace(self.case, format_id=11)
        header = self.header.copy()
        header[2], header[3], header[13] = 0, 11, 2550000
        response = SimpleNamespace(stdout=HEADER.pack(*header) + self.pixels)
        with patch('profile_sequences.subprocess.run', return_value=response) as run:
            run_worker(Path('/worker'), case, 0, validated_jxl=True)
            self.assertEqual(run.call_args.args[0], LIMITS + [
                '/worker', '--validated-jxl-index', '0', '128'])
        with self.assertRaises(ValueError):
            run_worker(Path('/worker'), self.case, 0, validated_jxl=True)

    def test_validated_gif_request(self):
        """Use the GIF-specific count-bearing command for validated GIF only."""
        case = replace(self.case, format_id=4)
        header = self.header.copy()
        header[2], header[3] = 0, 4
        response = SimpleNamespace(stdout=HEADER.pack(*header) + self.pixels)
        with patch('profile_sequences.subprocess.run', return_value=response) as run:
            run_worker(Path('/worker'), case, 0, validated_gif=True)
            self.assertEqual(run.call_args.args[0], LIMITS + [
                '/worker', '--validated-gif-index', '0', '128'])
        with self.assertRaises(ValueError):
            run_worker(Path('/worker'), self.case, 0, validated_gif=True)

    def test_worker_header_fields(self):
        """Reject a discrepancy in each individual private protocol field."""
        for offset in range(len(self.header)):
            with self.subTest(offset=offset):
                wrong = self.header.copy()
                wrong[offset] += 1
                with self.assertRaises(ValueError):
                    validate_worker(HEADER.pack(*wrong) + self.pixels, 0, self.case)

    def test_worker_pixels(self):
        """Reject truncated and corrupted pixel payloads."""
        for pixels in (self.pixels[:-1], self.pixels[:-1] + b'\0'):
            with self.assertRaises(ValueError):
                validate_worker(HEADER.pack(*self.header) + pixels, 0, self.case)

    def test_complete_view(self):
        """Retain all 32 advances, wraparound, paints and memory observations."""
        result = parse_view('\n'.join(transcript(self.case)), self.case)
        self.assertEqual(len(result['advances']), PLAYBACK_STEPS)
        self.assertEqual(result['advances'][7]['index'], 0)
        self.assertEqual(len(result['paints']), PLAYBACK_STEPS)
        self.assertEqual(len(result['memory']), 5)
        self.assertEqual(result['consumer_peak_rss_kib'], 50000)

    def test_playback_tail_summary(self):
        """Expose slow final frames even when the overall median stays at the hold."""
        first = parse_view('\n'.join(transcript(
            self.case, [70000] * 7 + [40000] * 25)), self.case)
        second = parse_view('\n'.join(transcript(
            self.case, [40000] * 7 + [90000] + [40000] * 24)), self.case)
        raw = dict(candidate=[dict(view=first), dict(view=second)],
                   baseline=[dict(view=second), dict(view=second)])
        evidence = dict(count=128, raw=raw, view_median={'candidate': {}})
        report = dict(rounds=2, binaries=dict(candidate=MAPPED_BINARY,
                                             baseline=MAPPED_BINARY),
                      cases={'apng': evidence})
        before = json.dumps(evidence)
        add_playback_summaries(report)
        summaries = evidence.pop('playback_summary')
        self.assertEqual(json.dumps(evidence), before)
        result = summaries['candidate']
        self.assertEqual(result['overall'], dict(
            sample_count=64, median_ms=40, p95_ms=70, max_ms=90))
        self.assertEqual(result['late_frames'], dict(
            sample_count=14, median_ms=55, p95_ms=70, max_ms=70))
        self.assertEqual(result['median_of_round_medians_ms'], 40)
        self.assertEqual(result['rounds'][0]['late_frames']['sample_count'], 7)
        self.assertEqual(result['rounds'][1]['overall']['p95_ms'], 40)
        self.assertEqual(result['rounds'][1]['overall']['max_ms'], 90)
        self.assertEqual(summaries['baseline']['late_frames']['max_ms'], 40)
        shorter = replace(self.case, count=64)
        view = parse_view('\n'.join(transcript(
            shorter, [70000] * 7 + [40000] * 25)), shorter)
        report = dict(rounds=2, binaries=dict(candidate=MAPPED_BINARY),
                      cases={'apng-patterned': dict(
            count=64, raw={'candidate': [dict(view=view)] * 2})})
        add_playback_summaries(report)
        result = report['cases']['apng-patterned']['playback_summary']['candidate']
        self.assertEqual(result['late_frames'], dict(
            sample_count=14, median_ms=70, p95_ms=70, max_ms=70))

    def test_playback_summary_without_animation(self):
        """Keep worker-only profiling and independent pages free of tail metrics."""
        for name, binary, count, view in (
                ('apng', dict(MAPPED_BINARY, view_sha256=None), 128, None),
                ('tiff', MAPPED_BINARY, 256, {'advances': []}),
                ('tiff-1024', MAPPED_BINARY, 1024, {'advances': []})):
            with self.subTest(name=name):
                report = dict(rounds=2, binaries=dict(candidate=binary), cases={
                    name: dict(count=count, raw={'candidate': [dict(view=view)] * 2})})
                add_playback_summaries(report)
                self.assertEqual(report['cases'][name]['playback_summary'], {})

    def test_incomplete_playback_summary(self):
        """Reject absent rounds, missing views and invalid publication timelines."""
        valid = parse_view('\n'.join(transcript(self.case)), self.case)
        for problem in ('round', 'view', 'missing', 'index', 'hold', 'deadline',
                        'float-step', 'float-index', 'bool-step', 'bool-index'):
            bad = json.loads(json.dumps(valid))
            rows = [dict(view=valid), dict(view=bad)]
            if problem == 'round':
                rows.pop()
            elif problem == 'view':
                rows[1]['view'] = None
            elif problem == 'missing':
                bad['advances'].pop()
            elif problem == 'index':
                bad['advances'][7]['index'] = 1
            elif problem == 'hold':
                bad['advances'][0]['elapsed_us'] = 39999
            elif problem == 'deadline':
                bad['advances'][-1]['elapsed_us'] = 180000001
            elif problem == 'float-step':
                bad['advances'][0]['step'] = 1.0
            elif problem == 'float-index':
                bad['advances'][0]['index'] = 121.0
            elif problem == 'bool-step':
                bad['advances'][0]['step'] = True
            else:
                bad['advances'][7]['index'] = False
            report = dict(rounds=2, binaries=dict(candidate=MAPPED_BINARY),
                          cases={'apng': dict(
                count=128, raw={'candidate': rows})})
            with self.subTest(problem=problem), self.assertRaises(ValueError):
                add_playback_summaries(report)

    def test_summarize_retained_report(self):
        """Reprocess raw JSON without running native binaries or replacing evidence."""
        view = parse_view('\n'.join(transcript(self.case)), self.case)
        report = dict(rounds=2, binaries=dict(candidate=MAPPED_BINARY),
                      cases={'apng': dict(
                          count=128, raw={'candidate': [dict(view=view)] * 2})})
        with tempfile.TemporaryDirectory() as directory:
            source = Path(directory) / 'raw.json'
            output = Path(directory) / 'summary.json'
            original = json.dumps(report)
            source.write_text(original, encoding='utf-8')
            command = [sys.executable, '-B', str(Path(__file__).with_name(
                'profile_sequences.py')), '--summarize-report', str(source), '--output']
            subprocess.run(command + [str(output)], check=True, timeout=20)
            expected = json.loads(original)
            add_playback_summaries(expected)
            self.assertEqual(json.loads(output.read_text(encoding='utf-8')), expected)
            for destination in (source, output):
                result = subprocess.run(command + [str(destination)],
                                        capture_output=True, timeout=20)
                self.assertNotEqual(result.returncode, 0)
            self.assertEqual(source.read_text(encoding='utf-8'), original)
            bad_output = Path(directory) / 'invalid.json'
            result = subprocess.run(command + [str(bad_output), '--rounds', '2'],
                                    capture_output=True, timeout=20)
            self.assertNotEqual(result.returncode, 0)
            self.assertFalse(bad_output.exists())
            self.assertEqual(json.loads(output.read_text(encoding='utf-8')), expected)

    def test_retained_report_metadata_consistency(self):
        """Reject missing variants and observations that contradict binary metadata."""
        view = parse_view('\n'.join(transcript(self.case)), self.case)
        original = dict(rounds=2, binaries=dict(candidate=MAPPED_BINARY,
                                                baseline=MAPPED_BINARY),
                        cases={'apng': dict(count=128, raw={
                            'candidate': [dict(view=view)] * 2,
                            'baseline': [dict(view=view)] * 2})})
        for problem in ('missing-baseline', 'missing-candidate', 'extra-variant',
                        'missing-all-views', 'unexpected-views', 'bad-cases',
                        'bad-raw', 'bad-binaries', 'bad-rows'):
            report = json.loads(json.dumps(original))
            raw = report['cases']['apng']['raw']
            if problem == 'missing-baseline':
                raw.pop('baseline')
            elif problem == 'missing-candidate':
                raw.pop('candidate')
            elif problem == 'extra-variant':
                raw['other'] = raw['candidate']
            elif problem == 'missing-all-views':
                raw['candidate'] = [dict(view=None)] * 2
            elif problem == 'unexpected-views':
                report['binaries']['candidate']['view_sha256'] = None
            elif problem == 'bad-cases':
                report['cases'] = []
            elif problem == 'bad-raw':
                report['cases']['apng']['raw'] = []
            elif problem == 'bad-binaries':
                report['binaries'] = []
            else:
                raw['candidate'] = {'first': raw['candidate'][0],
                                    'second': raw['candidate'][1]}
            with self.subTest(problem=problem), self.assertRaises(ValueError):
                add_playback_summaries(report)

    def test_malformed_retained_report_cli(self):
        """Fail cleanly without writing output for invalid report structures."""
        with tempfile.TemporaryDirectory() as directory:
            source = Path(directory) / 'raw.json'
            output = Path(directory) / 'summary.json'
            command = [sys.executable, '-B', str(Path(__file__).with_name(
                'profile_sequences.py')), '--summarize-report', str(source),
                '--output', str(output)]
            for report in ([], {'rounds': 2, 'cases': ['invalid']},
                           {'rounds': 2, 'cases': {'apng': {}}, 'binaries': []}):
                original = json.dumps(report)
                source.write_text(original, encoding='utf-8')
                result = subprocess.run(command, capture_output=True, timeout=20)
                self.assertEqual(result.returncode, 2)
                self.assertIn(b'invalid retained report', result.stderr)
                self.assertNotIn(b'Traceback', result.stderr)
                self.assertFalse(output.exists())
                self.assertEqual(source.read_text(encoding='utf-8'), original)

    def test_fresh_report_summary(self):
        """Include matching tail statistics in new profiles and offline summaries."""
        view = parse_view('\n'.join(transcript(
            self.case, [70000] * 7 + [40000] * 25)), self.case)
        metrics = dict(elapsed_ms=1, cpu_ms=1, peak_rss_kib=100)
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            binary = root / 'binary'
            binary.write_bytes(b'measurement binary')
            args = SimpleNamespace(candidate_worker=binary, candidate_view=binary,
                                   baseline_worker=binary, baseline_view=binary,
                                   worker_meter=binary, rounds=4,
                                   output=root / 'fresh.json',
                                   candidate_validated_jxl=False,
                                   candidate_validated_gif=False)
            with patch('profile_sequences.run_worker', return_value=metrics), patch(
                    'profile_sequences.run_view', return_value=view):
                profile(args, [self.case])
            fresh = json.loads(args.output.read_text(encoding='utf-8'))
            summary = fresh['cases']['apng']['playback_summary']
            self.assertEqual(set(summary), {'baseline', 'candidate'})
            for result in summary.values():
                self.assertEqual(result['overall'], dict(
                    sample_count=128, median_ms=40, p95_ms=70, max_ms=70))
                self.assertEqual(result['late_frames'], dict(
                    sample_count=28, median_ms=70, p95_ms=70, max_ms=70))
            del fresh['cases']['apng']['playback_summary']
            add_playback_summaries(fresh)
            self.assertEqual(fresh, json.loads(args.output.read_text(encoding='utf-8')))

    def test_bad_view_values(self):
        """Reject zero ready and paint timings, invalid pixels, and nonpositive RSS."""
        lines = transcript(self.case)
        for field, value in ((7, '0'), (8, '0'), (9, '-1'), (12, '256')):
            changed = lines.copy()
            fields = changed[0].split()
            fields[field] = value
            changed[0] = ' '.join(fields)
            with self.subTest(field=field), self.assertRaises(ValueError):
                parse_view('\n'.join(changed), self.case)
        for invalid in ('SEQUENCE_RSS -1 kB', 'SEQUENCE_RSS 0 kB', 'SEQUENCE_RSS 1 MB'):
            with self.subTest(invalid=invalid), self.assertRaises(ValueError):
                parse_view('\n'.join(lines[:-1] + [invalid]), self.case)

    def test_missing_and_reordered_evidence(self):
        """Reject missed publications, missing final paint and missing memory samples."""
        lines = transcript(self.case)
        for marker in ('SEQUENCE_ADVANCE 8 ', 'SEQUENCE_PAINT 32 ', 'SEQUENCE_MEMORY 16 '):
            with self.subTest(marker=marker), self.assertRaises(ValueError):
                parse_view('\n'.join(line for line in lines if not line.startswith(marker)), self.case)
        changed = [line.replace('SEQUENCE_ADVANCE 8 0 ', 'SEQUENCE_ADVANCE 8 1 ')
                   for line in lines]
        with self.assertRaises(ValueError):
            parse_view('\n'.join(changed), self.case)

    def test_minimum_frame_hold(self):
        """Reject an early transition while accepting the exact hold boundary."""
        for interval in (40000, 39999):
            lines = transcript(self.case)
            changed = []
            for line in lines:
                fields = line.split()
                if fields[0] == 'SEQUENCE_ADVANCE':
                    fields[-1] = str(int(fields[1]) * interval)
                elif fields[0] == 'SEQUENCE_PAINT':
                    fields[-1] = str(int(fields[1]) * interval + 1000)
                changed.append(' '.join(fields))
            if interval == 40000:
                self.assertEqual(len(parse_view('\n'.join(changed), self.case)['advances']),
                                 PLAYBACK_STEPS)
            else:
                with self.assertRaisesRegex(ValueError, 'minimum hold'):
                    parse_view('\n'.join(changed), self.case)

    def test_playback_deadline(self):
        """Accept the final advance at the deadline but not one microsecond later."""
        # Deliberately keep final snapshot readiness and painting after publication.
        for final_us in (179_999_999, 180_000_000, 180_000_001, 182_400_000):
            lines = transcript(self.case)
            for i, line in enumerate(lines):
                fields = line.split()
                if fields[:2] == ['SEQUENCE_ADVANCE', str(PLAYBACK_STEPS)]:
                    fields[-1] = str(final_us)
                elif fields[:2] == ['SEQUENCE_PAINT', str(PLAYBACK_STEPS)]:
                    fields[-1] = str(final_us + 1000)
                elif i == 5:
                    fields[7] = str(final_us + 2000)
                lines[i] = ' '.join(fields)
            with self.subTest(final_us=final_us):
                if final_us <= 180_000_000:
                    report = parse_view('\n'.join(lines), self.case)
                    self.assertEqual(report['advances'][-1]['elapsed_us'], final_us)
                else:
                    with self.assertRaisesRegex(ValueError, 'measurement deadline'):
                        parse_view('\n'.join(lines), self.case)

    def test_playback_completion_order(self):
        """Reject a completion observation that precedes the final publication."""
        lines = transcript(self.case)
        fields = lines[5].split()
        fields[7] = str(PLAYBACK_STEPS * 50000 - 1)
        lines[5] = ' '.join(fields)
        with self.assertRaisesRegex(ValueError, 'completion precedes'):
            parse_view('\n'.join(lines), self.case)

    def test_peak_covers_samples(self):
        """Reject peak observations below a recorded current RSS."""
        lines = transcript(self.case)
        lines[-1] = 'SEQUENCE_RSS 44999 kB'
        with self.assertRaisesRegex(ValueError, 'below an observed'):
            parse_view('\n'.join(lines), self.case)
        lines[-1] = 'SEQUENCE_RSS 45000 kB'
        self.assertEqual(parse_view('\n'.join(lines), self.case)['consumer_peak_rss_kib'], 45000)

    def test_worker_metrics(self):
        """Reject zero, negative, nonfinite and wrongly typed resource observations."""
        for key, bad in (('elapsed_ms', 0), ('cpu_ms', -1), ('peak_rss_kib', float('inf')),
                         ('elapsed_ms', True), ('peak_rss_kib', 1.5)):
            metrics = dict(elapsed_ms=1, cpu_ms=1, peak_rss_kib=1)
            metrics[key] = bad

            def measured(command, **kwargs):
                """Write the mocked native meter's separate evidence file."""
                Path(command[1]).write_text(json.dumps(metrics), encoding='utf-8')
                return SimpleNamespace(stdout=HEADER.pack(*self.header) + self.pixels)

            with self.subTest(key=key), patch('profile_sequences.subprocess.run', side_effect=measured):
                with self.assertRaises(ValueError):
                    run_worker(Path('/not-executed'), self.case, 0, Path('/not-executed-meter'))

    def test_native_meter_input_independence(self):
        """Measure a fixed-memory streaming child with small and large parent inputs."""
        if METER is None:
            self.skipTest('Pass the compiled meter to verify native resource isolation')
        peaks = []
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            for size in (0, 16 * 1024 * 1024):
                metrics = root / f'metrics-{size}.json'
                command = [str(METER), str(metrics), *LIMITS, sys.executable, '-c',
                           'import sys\nwhile sys.stdin.buffer.read(65536):\n    pass\nprint("ok")']
                result = subprocess.run(command, input=bytes(size), capture_output=True,
                                        timeout=20, check=True)
                self.assertEqual(result.stdout, b'ok\n')
                evidence = json.loads(metrics.read_text(encoding='utf-8'))
                self.assertTrue(all(value > 0 for value in evidence.values()))
                peaks.append(evidence['peak_rss_kib'])
            # Allow kernel accounting noise but reject the previous 16 MiB input-sized bias.
            self.assertLess(abs(peaks[1] - peaks[0]), 8 * 1024)
            print(f'Native meter fixed-memory child peak RSS: {peaks} KiB')
            failed = root / 'failed.json'
            result = subprocess.run([str(METER), str(failed), '/usr/bin/false'],
                                    capture_output=True, timeout=20)
            self.assertNotEqual(result.returncode, 0)
            self.assertFalse(failed.exists())


class NetpbmProfileTests(unittest.TestCase):
    """Check deterministic Netpbm evidence, exact responses and matched run order."""

    def test_workload_inventory(self):
        """Keep each raster family bounded and include single-image controls."""
        cases = list(netpbm_workloads())
        self.assertEqual(len(cases), 15)
        self.assertEqual({case.kind for case in cases}, {4, 5, 6, 7})
        self.assertEqual({case.maximum for case in cases if case.kind == 5},
                         {31, 255, 4095, 65535})
        for case in cases:
            self.assertLessEqual(len(netpbm_encoded(case)), 32 * 1024 * 1024)
            with self.subTest(case=case.name):
                self.assertEqual(case.width % 8, 0)
                self.assertIn(case.count, (1, 4, 8))

    def test_independent_pixel_contract(self):
        """Check exact PBM polarity, PGM normalization and native RGBA16 layout."""
        pbm = NetpbmCase('pbm', 4, 8, 1, 2, 1)
        self.assertEqual(netpbm_encoded(pbm), b'P4\n8 1\n\xa5P4\n8 1\n\xb4')
        pixels = bytes(value for bit in (1, 0, 1, 0, 0, 1, 0, 1)
                       for value in (255 * (1 - bit),) * 3 + (255,))
        self.assertEqual(netpbm_response(pbm, 0),
                         HEADER.pack(8, 1, 0, 15, 1, 8, 0, 1, 13,
                                     0, 0, 0, 0, 0, 0, 2, 0, 0, 1) + pixels)
        pgm = NetpbmCase('gray', 5, 8, 1, 1, 31)
        self.assertEqual(netpbm_encoded(pgm)[:13], b'P5\n8 1\n31\n\x01\x14\x07')
        self.assertEqual(netpbm_response(pgm, 0)[76:80], bytes((8, 8, 8, 255)))
        pam = NetpbmCase('alpha', 7, 8, 1, 1, 4095)
        values = (193, 1284, 2375, 3466)
        self.assertEqual(netpbm_encoded(pam).split(b'ENDHDR\n')[1][:8],
                         struct.pack('>4H', *values))
        self.assertEqual(netpbm_response(pam, 0)[76:84],
                         struct.pack('=4H', *(round(value * 65535 / 4095)
                                              for value in values)))

    def test_matched_evidence(self):
        """Retain per-round metrics and refuse incorrect responses or incomplete runs."""
        case = NetpbmCase('test', 5, 8, 1, 4, 255)
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            args = SimpleNamespace(baseline_worker=root / 'baseline',
                                   candidate_worker=root / 'candidate',
                                   worker_meter=root / 'meter', rounds=2,
                                   baseline_revision='a' * 40, candidate_revision='b' * 40,
                                   scope='reduced-worker', build_description='unit fixture',
                                   output=root / 'report.json')
            for path in (args.baseline_worker, args.candidate_worker, args.worker_meter):
                path.write_bytes(path.name.encode())
            calls = []

            def measure(command, source, meter, environment):
                """Return independently controlled metrics in the requested order."""
                self.assertEqual(source, netpbm_encoded(case))
                self.assertEqual(meter, args.worker_meter)
                self.assertEqual(command[:len(LIMITS)], LIMITS)
                self.assertEqual(environment['OMP_NUM_THREADS'], '1')
                index = int(command[-1])
                calls.append((Path(command[-3]).name, index))
                return netpbm_response(case, index), dict(
                    elapsed_ms=2, cpu_ms=1, peak_rss_kib=100)

            with patch('profile_netpbm.measure_worker', side_effect=measure):
                profile_netpbm(args, [case])
            report = json.loads(args.output.read_text())
            self.assertEqual(list(report['cases']['test']['selections']), ['0', '2', '3'])
            self.assertEqual(calls, [(label, index) for index in (0, 2, 3)
                                     for label in ('baseline', 'candidate',
                                                   'candidate', 'baseline')])
            for selection in report['cases']['test']['selections'].values():
                self.assertEqual(len(selection['raw']['baseline']), 2)
                self.assertEqual(selection['median']['candidate']['cpu_ms'], 1)
            # A malformed header or pixel mismatch must never publish partial evidence.
            for offset in (0, 76):
                args.output = root / f'bad-{offset}.json'
                bad = bytearray(netpbm_response(case, 0))
                bad[offset] ^= 1
                with patch('profile_netpbm.measure_worker', return_value=(bytes(bad), {})):
                    with self.assertRaisesRegex(ValueError, 'incorrect worker metadata or pixels'):
                        profile_netpbm(args, [case])
                self.assertFalse(args.output.exists())


if __name__ == '__main__':
    # Meson supplies its compiled test executable; source-only checks may omit it.
    if len(sys.argv) > 1 and Path(sys.argv[1]).is_file():
        METER = Path(sys.argv.pop(1)).resolve()
    unittest.main()
