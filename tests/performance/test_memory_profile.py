"""Exercise fail-closed stage evidence and the bounded profiling fixture generator."""

import json
import tempfile
import unittest
from pathlib import Path

from profile_memory import PIPELINE, generate_fixture, run_scenario, summarize

SIDE = 128
ENCODED = 4096
NATIVE = SIDE * SIDE * 16
FALLBACK = SIDE * SIDE * 8


def evidence(scenario: str, cycles: int = 2, encoded: int = ENCODED) -> str:
    """Build independent synthetic observations with interleaved concurrent stages."""
    sizes = {"encoded-ready": encoded, "response-allocated": NATIVE,
             "response-ready": NATIVE, "native-ready": NATIVE,
             "fallback-start": NATIVE, "fallback-measure-strip": NATIVE,
             "fallback-map-strip": NATIVE, "fallback-allocated": FALLBACK,
             "fallback-mapped": FALLBACK, "fallback-ready": FALLBACK}
    stages = ["mapped"]
    views = 4 if scenario == "queued" else 2 if scenario == "concurrent" else 1
    for _ in range(cycles):
        stages += ["cycle-start"]
        # The four-view workload admits the inputs in two bounded batches.
        if scenario == "queued":
            stages += [stage for _ in range(2) for stage in PIPELINE for _ in range(2)]
        else:
            stages += [stage for stage in PIPELINE for _ in range(views)]
        stages += ["painted"]
        if scenario != "replace":
            stages += ["cleared"]
        stages += ["cycle-end"]
    stages += ["final-cleared", "destroyed"]
    return "PROFILE_RENDERER\tGskTestRenderer\n" + "\n".join(
        f"MEMORY\t{stage}\t{index + 1}\t1\t{sizes.get(stage, 0)}"
        "\t100\t200\t80\t60\t10\t40\t1024\t2048"
        for index, stage in enumerate(stages)) + "\n"


class ProfileTests(unittest.TestCase):
    """Verify valid observations and reject incomplete stage inventories."""

    def test_scenarios(self) -> None:
        """Accept the three distinct scenarios and preserve retention observations."""
        for scenario in ("repeat", "replace", "concurrent", "queued"):
            with self.subTest(scenario=scenario):
                result = summarize(evidence(scenario), scenario, 2, SIDE, ENCODED)
                self.assertEqual(len(result["cycles"]), 2)
                self.assertEqual(result["peak_hwm_kib"], 200)
                self.assertEqual(result["cycles"][0]["peak_overlapping_loads"],
                                 2 if scenario in ("concurrent", "queued") else 1)
                self.assertEqual(result["cycles"][0]["peak_overlapping_preparations"],
                                 2 if scenario in ("concurrent", "queued") else 1)
                self.assertEqual(result["cycles"][0]["peak_overlapping_inputs"],
                                 2 if scenario in ("concurrent", "queued") else 1)
                self.assertEqual(result["cycles"][0]["cleared"] is None,
                                 scenario == "replace")
                self.assertGreater(result["cycles"][0]["elapsed_us"], 0)

    def test_missing_duplicate_and_trailing(self) -> None:
        """Reject absent pipeline steps, extra steps and incomplete destruction."""
        original = evidence("repeat").splitlines()
        for modified in (original[:5] + original[6:],
                         original[:5] + [original[5]] + original[5:],
                         original[:-1], original + [original[-1]]):
            with self.subTest(length=len(modified)), self.assertRaises(ValueError):
                summarize("\n".join(modified), "repeat", 2, SIDE, ENCODED)

    def test_bad_counters(self) -> None:
        """Reject invalid proc counters, reversed timestamps and malformed fields."""
        original = evidence("repeat")
        for modified in (original.replace("\t100\t200\t", "\t-1\t200\t", 1),
                         original.replace("\t100\t200\t", "\t0\t200\t", 1),
                         original.replace("\t100\t200\t", "\tbad\t200\t", 1),
                         original.replace("\t1\t1\t0\t", "\t999\t1\t0\t", 1),
                         original.replace("\t1024\t2048", "\t1024", 1),
                         original.replace("PROFILE_RENDERER\t", "BAD_RENDERER\t"),
                         "PROFILE_RENDERER\tduplicate\n" + original):
            with self.subTest(modified=modified[:90]), self.assertRaises(ValueError):
                summarize(modified, "repeat", 2, SIDE, ENCODED)

    def test_wrong_payload_and_order(self) -> None:
        """Reject incorrect encoded/native/scratch sizes and impossible stage order."""
        original = evidence("repeat")
        for stage, size in (("encoded-ready", ENCODED), ("native-ready", NATIVE),
                            ("fallback-measure-strip", NATIVE),
                            ("fallback-allocated", FALLBACK)):
            lines = original.splitlines()
            index = next(i for i, line in enumerate(lines)
                         if line.startswith(f"MEMORY\t{stage}\t"))
            fields = lines[index].split("\t")
            self.assertEqual(int(fields[4]), size)
            fields[4] = "1"
            lines[index] = "\t".join(fields)
            with self.subTest(stage=stage), self.assertRaises(ValueError):
                summarize("\n".join(lines), "repeat", 2, SIDE, ENCODED)
        modified = original.replace("response-allocated", "SWAP", 1)
        modified = modified.replace("response-ready", "response-allocated", 1)
        modified = modified.replace("SWAP", "response-ready", 1)
        with self.assertRaises(ValueError):
            summarize(modified, "repeat", 2, SIDE, ENCODED)

    def test_runner_evidence(self) -> None:
        """Use a synthetic child to check real process and evidence orchestration."""
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            fixture = root / "hdr-128.tiff"
            digest = generate_fixture(fixture, SIDE)
            worker = root / "test-worker"
            child = root / "synthetic-consumer"
            synthetic = evidence("repeat", 1, fixture.stat().st_size)
            child.write_text("#!/usr/bin/env python3\n"
                             "import os\n"
                             "assert os.environ['MAJORIS_IMAGE_TEST_WORKER'] == "
                             f"{str(worker)!r}\n"
                             f"print({synthetic!r}, end='')\n", encoding="utf-8")
            child.chmod(0o700)
            report = run_scenario(child, worker, root, "repeat", SIDE, 1, "none")
            self.assertEqual(report["fixture_sha256"], digest)
            self.assertEqual((root / "repeat.log").read_text(), synthetic)
            self.assertEqual(json.loads((root / "repeat.json").read_text()), report)
            child.write_text("#!/usr/bin/env python3\n"
                             "print('synthetic failure')\nraise SystemExit(1)\n")
            with self.assertRaises(ValueError):
                run_scenario(child, worker, root, "replace", SIDE, 1, "none")
            self.assertIn("synthetic failure", (root / "replace.log").read_text())
            self.assertFalse((root / "replace.json").exists())

    def test_queued_input_admission(self) -> None:
        """Reject excessive input overlap even if all four loads eventually finish."""
        lines = evidence("queued", cycles=1).splitlines()
        indices = [index for index, line in enumerate(lines)
                   if line.startswith("MEMORY\tinput-admitted\t")]
        third = lines.pop(indices[2])
        lines.insert(indices[1] + 1, third)
        # Preserve monotonic timestamps so the actual admission check is exercised.
        for index, line in enumerate(lines[1:], 1):
            fields = line.split("\t")
            fields[2] = str(index)
            lines[index] = "\t".join(fields)
        with self.assertRaisesRegex(ValueError, "More than two"):
            summarize("\n".join(lines), "queued", 1, SIDE, ENCODED)

    def test_queued_preparation_overlap(self) -> None:
        """Reject a third preparation even after two inputs have been released."""
        original = evidence("queued", cycles=1).splitlines()
        indices = [index for index, line in enumerate(original)
                   if line.startswith("MEMORY\tinput-admitted\t")]
        third = original.pop(indices[2])
        release = next(index for index, line in enumerate(original)
                       if line.startswith("MEMORY\tpreparation-released\t"))
        original.insert(release, third)
        for index, line in enumerate(original[1:], 1):
            fields = line.split("\t")
            fields[2] = str(index)
            original[index] = "\t".join(fields)
        with self.assertRaisesRegex(ValueError, "More than two admitted preparations"):
            summarize("\n".join(original), "queued", 1, SIDE, ENCODED)

    def test_fixture(self) -> None:
        """Generate actual float pixels, preserving HDR and rejecting invalid size."""
        import numpy as np
        import tifffile

        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "hdr.tiff"
            digest = generate_fixture(path, SIDE)
            self.assertEqual(len(digest), 64)
            pixels = tifffile.imread(path)
            self.assertEqual(pixels.shape, (SIDE, SIDE, 3))
            self.assertEqual(pixels.dtype, np.float32)
            self.assertEqual(float(pixels[0, -1, 0]), 4.0)
            self.assertEqual(float(pixels[0, 0, 1]), 0.5)
            with self.assertRaises(ValueError):
                generate_fixture(path, 129)


if __name__ == "__main__":
    unittest.main()
