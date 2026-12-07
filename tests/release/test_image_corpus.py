"""Test the real-world corpus preflight using small synthetic manifest inputs only."""

import hashlib
import tempfile
import unittest
from pathlib import Path

from verify_image_corpus import CATEGORIES, verify_manifest


class ImageCorpusTests(unittest.TestCase):
    """Exercise provenance, coverage, category and hash validation before decoding."""

    def setUp(self) -> None:
        """Build a private test corpus with known byte hashes, not real image evidence."""
        self.directory = tempfile.TemporaryDirectory()
        self.addCleanup(self.directory.cleanup)
        self.root = Path(self.directory.name)
        self.manifest = self.root / "images.tsv"
        self.rows = []
        for category in sorted(CATEGORIES):
            name = category + ".png"
            data = category.encode()
            (self.root / name).write_bytes(data)
            self.rows.append([name, category, "image/png", "32", "16",
                              "true" if category == "phone-hdr" else "false",
                              "true" if category == "transparent" else "false",
                              "16", hashlib.sha256(data).hexdigest(), "CC0-1.0",
                              "Synthetic unit-test fixture"])

    def write(self) -> None:
        """Publish the current tab-separated manifest rows."""
        self.manifest.write_text("\n".join("\t".join(row) for row in self.rows))

    def test_valid_coverage(self) -> None:
        """Accept a complete independently described and checksum-matched manifest."""
        self.write()
        self.assertEqual(len(verify_manifest(self.manifest)), len(CATEGORIES))

    def test_missing_category(self) -> None:
        """Never qualify a partial corpus as complete."""
        self.rows.pop()
        self.write()
        with self.assertRaisesRegex(ValueError, "Missing real-world corpus categories"):
            verify_manifest(self.manifest)

    def test_modified_input(self) -> None:
        """Reject changed image bytes instead of trusting the filename."""
        self.write()
        (self.root / self.rows[0][0]).write_bytes(b"changed")
        with self.assertRaisesRegex(ValueError, "SHA-256 mismatch"):
            verify_manifest(self.manifest)

    def test_category_contract(self) -> None:
        """Require HDR for a phone-HDR image and alpha for a transparent image."""
        for row in self.rows:
            if row[1] == "phone-hdr":
                row[5] = "false"
        self.write()
        with self.assertRaisesRegex(ValueError, "category contract"):
            verify_manifest(self.manifest)

    def test_path_escape(self) -> None:
        """Reject path traversal rather than reading an arbitrary external file."""
        self.rows[0][0] = "../other.png"
        self.write()
        with self.assertRaisesRegex(ValueError, "manifest contract"):
            verify_manifest(self.manifest)

    def test_symlink(self) -> None:
        """Reject symlinks even when their target has the expected bytes."""
        path = self.root / self.rows[0][0]
        target = self.root / "target"
        path.rename(target)
        path.symlink_to(target)
        self.write()
        with self.assertRaisesRegex(ValueError, "nonregular"):
            verify_manifest(self.manifest)

    def test_missing_provenance(self) -> None:
        """A corpus fixture must identify its licensing and provenance."""
        self.rows[0][-1] = ""
        self.write()
        with self.assertRaisesRegex(ValueError, "manifest contract"):
            verify_manifest(self.manifest)


if __name__ == "__main__":
    unittest.main()
