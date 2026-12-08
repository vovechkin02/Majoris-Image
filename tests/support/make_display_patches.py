#!/usr/bin/env python3
"""Generate deterministic tagged PNG patches for manual display qualification."""

import argparse
import json
import math
import struct
import zlib
from pathlib import Path

SIZE = 512
PATCH = 256


def chunk(kind: bytes, payload: bytes) -> bytes:
    """Encode one complete PNG chunk, including its CRC."""
    return (struct.pack(">I", len(payload)) + kind + payload
            + struct.pack(">I", zlib.crc32(kind + payload)))


def pq_code(nits: float) -> float:
    """Return the absolute ST 2084 code for an intended luminance."""
    power = (nits / 10000) ** (2610 / 16384)
    return ((3424 / 4096 + 2413 / 128 * power)
            / (1 + 2392 / 128 * power)) ** (2523 / 32)


def hlg_code(nits: float) -> float:
    """Return a neutral HLG code for the 1,000-nit reference display."""
    scene = (nits / 1000) ** (1 / 1.2)
    if scene <= 1 / 12:
        return math.sqrt(3 * scene)
    return 0.17883277 * math.log(12 * scene - 0.28466892) + 0.55991073


def patch_png(primaries: int, transfer: int, samples: tuple[int, int, int]) -> bytes:
    """Create a 16-bit RGB patch surrounded by black without external codecs."""
    margin = (SIZE - PATCH) // 2
    black = bytes(6 * SIZE)
    patch = bytes(6 * margin) + struct.pack(">HHH", *samples) * PATCH + bytes(6 * margin)
    rows = (b"\0" + black) * margin + (b"\0" + patch) * PATCH + (b"\0" + black) * margin
    return (b"\x89PNG\r\n\x1a\n"
            + chunk(b"IHDR", struct.pack(">IIBBBBB", SIZE, SIZE, 16, 2, 0, 0, 0))
            + chunk(b"cICP", bytes((primaries, transfer, 0, 1)))
            + chunk(b"IDAT", zlib.compress(rows)) + chunk(b"IEND", b""))


def generate(root: Path) -> None:
    """Write patches and their source references, never display measurements."""
    root.mkdir(parents=True, exist_ok=True)
    entries = []
    for name, transfer, encode in (("pq", 16, pq_code), ("hlg", 18, hlg_code)):
        for nits in (203, 400, 1000):
            code = round(65535 * encode(nits))
            filename = f"{name}-{nits}-nits.png"
            (root / filename).write_bytes(patch_png(9, transfer, (code, code, code)))
            entries.append({"file": filename, "cicp": [9, transfer, 0, 1],
                            "rgb16": [code] * 3, "source_reference_nits": nits})
    for name, primaries in (("srgb", 1), ("display-p3", 12), ("bt2020", 9)):
        for color, samples in (("white", (65535, 65535, 65535)),
                               ("red", (65535, 0, 0)),
                               ("green", (0, 65535, 0)),
                               ("blue", (0, 0, 65535))):
            filename = f"{name}-{color}.png"
            (root / filename).write_bytes(patch_png(primaries, 13, samples))
            entries.append({"file": filename, "cicp": [primaries, 13, 0, 1],
                            "rgb16": list(samples), "source_reference_nits": None})
    manifest = {"status": "reference-patches-only", "image_size": SIZE,
                "patch_size": PATCH, "patches": entries}
    (root / "reference.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")


def main() -> None:
    """Accept an output directory for locally generated qualification fixtures."""
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    generate(parser.parse_args().directory)


if __name__ == "__main__":
    main()
