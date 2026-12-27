"""Regression checks for the sequence measurement evidence contract."""

import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from types import SimpleNamespace
from dataclasses import replace
from unittest.mock import patch

from profile_sequences import (HEADER, LIMITS, PLAYBACK_STEPS, Sequence, color,
                               expected_pixels, parse_view, run_worker, validate_worker)


METER = None


def transcript(case):
    """Build an independent valid transcript spanning animation wraparound."""
    start = case.count - 8
    lines = []
    for index in (0, case.count // 2, case.count - 1, 0, start,
                  (start + PLAYBACK_STEPS) % case.count):
        lines.append('SEQUENCE ' + ' '.join(map(str, (
            index, case.count, case.width, case.height, case.duration, case.plays,
            PLAYBACK_STEPS * 50000 + 500 if index == (start + PLAYBACK_STEPS) % case.count else 2000,
            5000, *color(index)))))
    for step in range(1, PLAYBACK_STEPS + 1):
        lines.append(f'SEQUENCE_ADVANCE {step} {(start + step) % case.count} {step * 50000}')
        lines.append(f'SEQUENCE_PAINT {step} {step * 50000 + 1000}')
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


if __name__ == '__main__':
    # Meson supplies its compiled test executable; source-only checks may omit it.
    if len(sys.argv) > 1 and Path(sys.argv[1]).is_file():
        METER = Path(sys.argv.pop(1)).resolve()
    unittest.main()
