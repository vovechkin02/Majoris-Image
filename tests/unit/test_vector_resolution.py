"""Verify bounded SVG sampling density without changing the intrinsic CSS viewport."""

import gzip
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile


def decode(worker, data, args=(), status=0):
    """Execute the private worker, requiring atomic failure or a valid RGBA8 image."""
    result = subprocess.run(
        [str(worker), *args], input=data, capture_output=True, timeout=15,
        env={**os.environ, "OMP_NUM_THREADS": "1", "RAYON_NUM_THREADS": "1"},
    )
    assert result.returncode == status, (args, status, result.returncode)
    if status:
        assert result.stdout == b"", (args, "partial failure response")
        return None
    header = struct.unpack("<15I", result.stdout[:60])
    assert header[4:9] == (8, 8, 0, 1, 13), header
    assert len(result.stdout) == 60 + header[0] * header[1] * 4
    return header, result.stdout[60:]


def verify_resolution(worker):
    """Check actual rerasterization, fixed CSS layout and compressed vector parity."""
    svg = (
        b'<svg xmlns="http://www.w3.org/2000/svg" width="4" height="2" '
        b'viewBox="0 0 4 2"><rect width="4" height="2" fill="blue"/>'
        b'<rect x="1.25" width="0.25" height="2" fill="red"/></svg>'
    )
    for data, format_id in ((svg, 34), (gzip.compress(svg), 35)):
        for width, height in ((4, 2), (16, 8), (80, 40), (2, 1)):
            args = () if width == 4 else ("--vector-size", str(width), str(height))
            header, pixels = decode(worker, data, args)
            assert header[:4] == (width, height, 0, format_id)
            if width >= 16:
                # A quarter-CSS-pixel line becomes an exactly resolved stripe at 4x.
                x = int(width * 1.25 / 4)
                y = height // 2
                offset = (y * width + x) * 4
                assert pixels[offset:offset + 4] == b"\xff\0\0\xff"
                assert pixels[:4] == b"\0\0\xff\xff"
            print(f"PASS SVG format {format_id}, raster {width}x{height}")
    # Physical dimensions remain resolved at the original 96-DPI CSS viewport.
    physical = (
        b'<svg xmlns="http://www.w3.org/2000/svg" width="1in" height="100%" '
        b'viewBox="0 0 96 48"><rect width="96" height="48" fill="red"/></svg>'
    )
    header, pixels = decode(worker, physical, ("--vector-size", "192", "96"))
    assert header[:4] == (192, 96, 0, 34)
    assert pixels == b"\xff\0\0\xff" * (192 * 96)
    print("PASS physical SVG viewport preserved")
    transparent = (
        b'<svg xmlns="http://www.w3.org/2000/svg" width="2" height="1">'
        b'<rect width="1" height="1" fill="red" opacity="0.5"/></svg>'
    )
    header, pixels = decode(worker, transparent, ("--vector-size", "16", "8"))
    assert header[:4] == (16, 8, 1, 34)
    expected_row = b"\xff\0\0\x80" * 8 + bytes(4 * 8)
    assert pixels == expected_row * 8
    print("PASS scaled vector straight alpha")
    with tempfile.TemporaryDirectory() as directory:
        external = Path(directory) / "external.svg"
        external.write_bytes(physical)
        svg_with_link = (
            '<svg xmlns="http://www.w3.org/2000/svg" width="2" height="1">'
            f'<image href="{external.as_uri()}" width="2" height="1"/></svg>'
        ).encode()
        header, pixels = decode(worker, svg_with_link, ("--vector-size", "16", "8"))
        assert header[:4] == (16, 8, 1, 34) and pixels == bytes(16 * 8 * 4)
    print("PASS external resource blocked during scaled vector render")


def verify_rejection(worker):
    """Reject invalid dimensions, over-budget requests and nonvector inputs."""
    svg = (
        b'<svg xmlns="http://www.w3.org/2000/svg" width="2" height="1">'
        b'<rect width="2" height="1" fill="red"/></svg>'
    )
    for args in (
        ("--vector-size", "0", "1"), ("--vector-size", "1", "-1"),
        ("--vector-size", "8193", "1"), ("--vector-size", "1e2", "1"),
        ("--vector-size", "4294967296", "1"), ("--vector-size", "1"),
        ("--unknown", "1", "1"),
    ):
        decode(worker, svg, args, 3)
        print(f"PASS invalid vector arguments {args}")
    decode(worker, svg, ("--vector-size", "8192", "8192"), 4)
    print("PASS vector pixel budget")
    decode(worker, b"P3\n1 1\n255\n255 0 0\n", ("--vector-size", "2", "2"), 2)
    print("PASS nonvector resize rejection")
    decode(worker, b"<svg", ("--vector-size", "2", "2"), 3)
    print("PASS malformed vector resize rejection")


def main():
    """Run all resolution and worker argument regressions."""
    worker = Path(sys.argv[1]).resolve()
    verify_resolution(worker)
    verify_rejection(worker)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
