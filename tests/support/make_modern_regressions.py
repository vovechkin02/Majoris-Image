"""Create a small reader-specific modern image corpus, separate from baseline assets."""

import argparse
import json
import struct
import tempfile
from pathlib import Path

from gain_map_fixture import make_gain_map
from make_fixtures import run
from variant_fixtures import add_case


def exr_attribute(name: str, kind: str, data: bytes) -> bytes:
    """Encode a test-only OpenEXR header attribute."""
    return (name.encode() + b"\0" + kind.encode() + b"\0" +
            struct.pack("<I", len(data)) + data)


def tiled_exr() -> tuple[bytes, bytes]:
    """Build one uncompressed tile with Y/associated A and an offset display window."""
    # Two pixels at (-1, 2) and (0, 2) in a 4x3 display window beginning (-2, 1).
    channels = b"".join(name + b"\0" + struct.pack("<iB3xii", 1, 0, 1, 1)
                        for name in (b"A", b"Y")) + b"\0"
    attrs = (("channels", "chlist", channels), ("compression", "compression", b"\0"),
             ("dataWindow", "box2i", struct.pack("<4i", -1, 2, 0, 2)),
             ("displayWindow", "box2i", struct.pack("<4i", -2, 1, 1, 3)),
             ("lineOrder", "lineOrder", b"\0"),
             ("pixelAspectRatio", "float", struct.pack("<f", 1)),
             ("screenWindowCenter", "v2f", struct.pack("<2f", 0, 0)),
             ("screenWindowWidth", "float", struct.pack("<f", 1)),
             ("tiles", "tiledesc", struct.pack("<IIB", 2, 1, 0)))
    header = struct.pack("<II", 20000630, 0x202)
    header += b"".join(exr_attribute(*attribute) for attribute in attrs) + b"\0"
    samples = struct.pack("<4e", 0.5, 1, 2, -0.25)
    tile = struct.pack("<5i", 0, 0, 0, 0, len(samples)) + samples
    encoded = header + struct.pack("<Q", len(header) + 8) + tile
    pixels = [(0, 0, 0, 0)] * 12
    pixels[5:7] = [(4, 4, 4, 0.5), (-0.25, -0.25, -0.25, 1)]
    return encoded, b"".join(struct.pack("<4f", *pixel) for pixel in pixels)


def generate(root: Path) -> None:
    """Generate compact JXL, HEIF, EXR and gain-map orientation test assets."""
    from PIL import Image

    catalog = {"cases": []}
    with tempfile.TemporaryDirectory(prefix="modern-regressions-") as directory:
        work = Path(directory)
        width, height = 16, 8
        rgba = [(x * 4096, y * 8192, 12000, 16384 + x * 2048)
                for y in range(height) for x in range(width)]
        data = b"".join(struct.pack("<4H", *pixel) for pixel in rgba)
        source = work / "input.raw"
        output = work / "output.jxl"
        source.write_bytes(data)
        run(["ffmpeg", "-v", "error", "-y", "-f", "rawvideo",
             "-pixel_format", "rgba64le",
             "-video_size", f"{width}x{height}", "-i", str(source), "-frames:v", "1",
             "-c:v", "libjxl", "-distance", "0", str(output)])
        add_case(root, catalog, "jxl-alpha16", "JPEG XL", "jxl", output.read_bytes(),
                 [(width, height, data)], variant="16-bit straight alpha", depth=16,
                 alpha=True, layout="RGBA16LE", generator="FFmpeg libjxl")
        rgb = bytes(v for y in range(height) for x in range(width)
                    for v in (40 + x * 9, 40 + y * 18, 100))
        source.write_bytes(rgb)
        run(["ffmpeg", "-v", "error", "-y", "-f", "rawvideo", "-pixel_format", "rgb24",
             "-video_size", f"{width}x{height}", "-i", str(source), "-frames:v", "1",
             "-c:v", "libjxl", "-distance", "0.5", str(output)])
        decoded = work / "decoded.raw"
        run(["ffmpeg", "-v", "error", "-y", "-i", str(output), "-frames:v", "1",
             "-f", "rawvideo", "-pix_fmt", "rgba", str(decoded)])
        add_case(root, catalog, "jxl-lossy", "JPEG XL", "jxl", output.read_bytes(),
                 [(width, height, decoded.read_bytes())], variant="lossy XYB SDR",
                 max_error=2, mean_error=0.5, generator="FFmpeg libjxl")
        catalog["cases"][-1]["reference_basis"] = "FFmpeg decoded pixels"
        for name, transfer, trc in (("pq", "PQ", "smpte2084"),
                                    ("hlg", "HLG", "arib-std-b67")):
            rgb16 = [(x * 4000,) * 3 for y in range(height) for x in range(width)]
            source.write_bytes(b"".join(struct.pack("<3H", *pixel) for pixel in rgb16))
            run(["ffmpeg", "-v", "error", "-y", "-f", "rawvideo",
                 "-pixel_format", "rgb48le",
                 "-video_size", f"{width}x{height}", "-color_primaries", "bt2020",
                 "-color_trc", trc, "-i", str(source), "-frames:v", "1",
                 "-c:v", "libjxl",
                 "-distance", "0", "-color_primaries", "bt2020",
                 "-color_trc", trc, str(output)])
            reference = b"".join(struct.pack("<4H", *pixel, 65535) for pixel in rgb16)
            add_case(root, catalog, "jxl-" + name, "JPEG XL", "jxl",
                     output.read_bytes(),
                     [(width, height, reference)], variant=transfer + " 16-bit integer",
                     depth=16, layout="RGBA16LE", dynamic_range="HDR", color="BT.2020",
                     transfer=transfer, max_error=2, mean_error=0.5,
                     generator="FFmpeg libjxl")
        # Native uncompressed HEIF alpha, not an auxiliary gain map.
        rgba8 = bytes(v for y in range(height) for x in range(width)
                      for v in (x * 16, y * 32, 80, 32 + x * 14))
        source = work / "alpha.png"
        Image.frombytes("RGBA", (width, height), rgba8).save(source)
        output = work / "alpha.heif"
        run(["heif-enc", "-U", str(source), "-o", str(output)])
        add_case(root, catalog, "heif-alpha", "HEIF", "heif", output.read_bytes(),
                 [(width, height, rgba8)], variant="nonsquare uncompressed alpha",
                 alpha=True,
                 generator="libheif")
    encoded, oracle = tiled_exr()
    add_case(root, catalog, "exr-tiled-window", "OpenEXR", "exr", encoded,
             [(4, 3, oracle)],
             variant="tiled half Y/A, negative offset and transparent padding",
             depth=16,
             alpha=True, layout="RGBAF32LE", dynamic_range="HDR", transfer="linear",
             generator="Specification-based test-only EXR")
    encoded, oracle = make_gain_map(64, 32, orientation=6)
    add_case(root, catalog, "ultra-hdr-oriented", "Ultra HDR JPEG", "jpg", encoded,
             [(32, 64, oracle)], variant="nonsquare EXIF orientation 6", depth=8,
             layout="RGBF32LE", dynamic_range="HDR",
             transfer="gain map to linear at 4x headroom", orientation=6,
             max_error=0.03, mean_error=0.03, generator="Test-only Ultra HDR MPF")
    (root / "catalog.json").write_text(json.dumps(catalog, indent=2) + "\n")


def main() -> int:
    """Regenerate the focused corpus without changing the baseline fixture catalog."""
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path, nargs="?",
                        default=Path(__file__).resolve().parents[1] / "fixtures/modern")
    generate(parser.parse_args().output)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
