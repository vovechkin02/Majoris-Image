"""Guard project-owned native allocation families against libc regressions."""

from collections import Counter
from pathlib import Path
import re
import unittest

SOURCE_ROOT = Path(__file__).resolve().parents[2]
# Only buffers owned by a documented external allocator may use libc release.
EXTERNAL_RELEASES = Counter({
    ("native/jxl-gain-map.c", "free(compressed_icc)"): 1,
    ("native/png-gain-map.c", "free(map_bytes)"): 1,
    ("tests/unit/test-jxl-gain-map.c", "free(alternate)"): 1,
    ("tests/unit/test-jxl-gain-map.c", "free(compressed)"): 2,
    ("tests/unit/test-png-gain-map.c", "free(map)"): 1,
    ("tests/unit/test-heif-hdr-metadata.c", "free(data)"): 1,
    ("tests/unit/test-hdr-icc-transform.c", "free(map)"): 1,
})
# Match direct calls and the C++ std::free spelling, but not GLib/codec names.
RAW_CALL = re.compile(
    r"(?<![\w.])(?:std::)?(?:malloc|calloc|realloc|strdup|free)\s*\([^;\n]*?\)"
)
RAW_DELETER = re.compile(r"\bstd::free\b|(?:,|&)\s*free\s*[,)]")


class NativeOwnershipTests(unittest.TestCase):
    """Keep native ownership changes paired with callers and external releases."""

    def test_no_project_owned_libc_allocators(self) -> None:
        """Require every remaining direct call to match an external owner."""
        found = Counter()
        for directory in ("native", "src", "tests"):
            for path in sorted((SOURCE_ROOT / directory).rglob("*")):
                if path.suffix not in {".c", ".cpp"}:
                    continue
                source = path.read_text(encoding="utf-8")
                relative = path.relative_to(SOURCE_ROOT).as_posix()
                for line in source.splitlines():
                    if line.lstrip().startswith(("//", "/*", "*")):
                        continue
                    code = line.split("/*", 1)[0].split("//", 1)[0]
                    for match in RAW_CALL.finditer(code):
                        found[(relative, re.sub(r"\s+", "", match.group()))] += 1
                    self.assertIsNone(RAW_DELETER.search(code), relative)
        self.assertEqual(found, EXTERNAL_RELEASES)


if __name__ == "__main__":
    unittest.main()
