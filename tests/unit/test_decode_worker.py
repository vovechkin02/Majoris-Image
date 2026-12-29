"""Compare all standard SDR raster readers against frozen and focused oracles."""

import base64
import json
import struct
import subprocess
import sys
import zlib
from pathlib import Path

sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "support"))
from fixture_catalog import compare_pixels  # noqa: E402

FORMATS = ("PNG", "JPEG", "TIFF", "WebP", "GIF", "BMP", "QOI", "TGA")
PROFILED = {"png-icc", "png-display-p3", "png-adobe-rgb", "png-prophoto"}
SEQUENCES = {
    "apng-frames", "gif-frames", "gif-disposal",
    "webp-frames", "tiff-pages",
}


def invoke(worker: Path, data: bytes, status: int, raw: bool = False) -> bytes:
    """Require the expected exit status and prohibit partial output on failure."""
    result = subprocess.run([str(worker)], input=data, capture_output=True, timeout=10)
    if result.returncode != status:
        raise ValueError(f"Expected status {status}, got {result.returncode}: "
                         f"{result.stderr[:300]!r}")
    if status and result.stdout:
        raise ValueError("Rejected image emitted pixels")
    if status == 0 and len(result.stdout) < 60:
        raise ValueError("Incomplete color response")
    return result.stdout if raw or status else result.stdout[:36] + result.stdout[60:]


def linear_to_srgb(pixels: bytes) -> bytes:
    """Derive the SDR presentation oracle from independently decoded linear bytes."""
    output = bytearray(pixels)
    for index, sample in enumerate(pixels):
        if index % 4 == 3:
            continue
        linear = sample / 255
        encoded = (12.92 * linear if linear <= 0.0031308 else
                   1.055 * linear ** (1 / 2.4) - 0.055)
        output[index] = round(encoded * 255)
    return bytes(output)


def verify_pixels(worker: Path, root: Path, cases: dict) -> None:
    """Require all current static raster cases, with explicit later-stage exclusions."""
    covered = set()
    for identity, case in cases.items():
        if (case["format"] not in FORMATS or identity in SEQUENCES or identity in PROFILED or
                case["expected"]["dynamic_range"] == "HDR"):
            continue
        expected = case["expected"]
        reference = case["references"][0]
        if (expected["dynamic_range"] != "SDR" or expected["image_count"] != 1 or
                expected["frame_count"] != 1):
            raise ValueError(f"Unclassified raster case: {identity}")
        result = invoke(worker, (root / case["image"]["path"]).read_bytes(), 0)
        header = struct.pack("<9I", expected["width_px"], expected["height_px"],
                             expected["has_alpha"], FORMATS.index(case["format"]),
                             expected["bit_depth"],
                             16 if reference["layout"] == "RGBA16LE" else 8, 0, 1, 13)
        if result[:36] != header:
            raise ValueError(f"Incorrect format, geometry, depth or alpha: {identity}")
        oracle = (root / reference["artifact"]["path"]).read_bytes()
        # The independent PngSuite files declare gAMA=1.0. Their frozen oracles
        # are source samples, not color-managed presentation references.
        if expected["transfer"] == "linear":
            oracle = linear_to_srgb(oracle)
        pixels = result[36:]
        if reference["layout"] == "RGBA16LE" and sys.byteorder == "big":
            pixels = b"".join(pixels[i:i + 2][::-1] for i in range(0, len(pixels), 2))
        errors = compare_pixels(pixels, oracle, reference["layout"],
                               reference["max_error"], reference["mean_error"])
        if case["format"] == "JPEG" or identity == "webp-lossy":
            decoded_oracle = (root / "raster" / f"{identity}.rgba").read_bytes()
            # Allow tiny cross-version JPEG IDCT/conversion rounding, not encoding loss.
            limit = 2 if case["format"] == "JPEG" else 1
            decoded_errors = compare_pixels(pixels, decoded_oracle, "RGBA8", limit, 0.5)
            print(f"PASS decoded {identity}: max={decoded_errors[0]:g}, "
                  f"mean={decoded_errors[1]:g}")
        covered.add(case["format"])
        print(f"PASS {identity}: max={errors[0]:g}, mean={errors[1]:g}")
    if covered != set(FORMATS):
        raise ValueError(f"Missing raster families: {set(FORMATS) - covered}")


def verify_case(worker: Path, name: str, data: bytes, width: int, height: int,
                format_name: str, alpha: bool, depth: int, pixels: bytes,
                storage_depth: int | None = None) -> None:
    """Assert exact independent geometry, format, precision and pixel expectations."""
    storage_depth = storage_depth or (16 if depth == 16 else 8)
    expected = struct.pack("<9I", width, height, alpha,
                           FORMATS.index(format_name), depth, storage_depth, 0, 1, 13)
    if invoke(worker, data, 0) != expected + pixels:
        raise ValueError(f"Supplemental raster mismatch: {name}")
    print(f"PASS {name}")


def bmp(width: int, height: int, bits: int, compression: int,
        extra: bytes, pixels: bytes, colors: int = 0) -> bytes:
    """Construct a tiny deterministic Windows BMP without a runtime image encoder."""
    dib = struct.pack("<IiiHHIIiiII", 40, width, height, 1, bits, compression,
                      len(pixels), 0, 0, colors, 0)
    offset = 14 + len(dib) + len(extra)
    return (struct.pack("<2sIHHI", b"BM", offset + len(pixels), 0, 0, offset) +
            dib + extra + pixels)


def verify_bmp_variants(worker: Path) -> None:
    """Exercise RLE, packed masks, fixed byte layouts, orientation and raster bounds."""
    red = bytes((255, 0, 0, 255))
    green = bytes((0, 255, 0, 255))
    blue = bytes((0, 0, 255, 255))
    palette = bytes((0, 0, 0, 0, 0, 0, 255, 0, 0, 255, 0, 0))
    for bits, compression, payload in (
        (8, 1, bytes((4, 1, 0, 0, 0, 4, 1, 2, 1, 2, 0, 1))),
        (4, 2, bytes((4, 0x11, 0, 0, 0, 4, 0x12, 0x12, 0, 1))),
    ):
        data = bmp(4, 2, bits, compression, palette, payload, 3)
        verify_case(worker, f"bmp-rle{bits}", data, 4, 2, "BMP", False, 8,
                    (red + green) * 2 + red * 4)
    masks = struct.pack("<3I", 0xF800, 0x07E0, 0x001F)
    data = bmp(2, 1, 16, 3, masks, struct.pack("<2H", 0xF800, 0x07E0))
    verify_case(worker, "bmp-rgb565", data, 2, 1, "BMP", False, 8, red + green)
    data = bmp(1, -2, 24, 0, b"", b"\x00\x00\xff\x00\xff\x00\x00\x00")
    verify_case(worker, "bmp-top-down", data, 1, 2, "BMP", False, 8, red + blue)
    # BI_RGB BGRX ignores every fourth byte, even when it resembles alpha.
    top = bytes((17, 93, 201, 0, 250, 2, 7, 127, 1, 254, 128, 255))
    bottom = bytes((123, 45, 67, 255, 4, 5, 6, 0, 9, 8, 7, 33))
    expected = bytes((201, 93, 17, 255, 7, 2, 250, 255, 128, 254, 1, 255,
                      67, 45, 123, 255, 6, 5, 4, 255, 7, 8, 9, 255))
    for height, payload in ((-2, top + bottom), (2, bottom + top)):
        orientation = "top-down" if height < 0 else "bottom-up"
        data = bmp(3, height, 32, 0, b"", payload)
        verify_case(worker, f"bmp-bgrx-{orientation}", data, 3, 2,
                    "BMP", False, 8, expected)
        # Recompute the file size so rejection exercises the raster bounds.
        invoke(worker, bmp(3, height, 32, 0, b"", payload[:-1]), 3)
    # Explicitly declared alpha and nonstandard channel order still use masks.
    masks = struct.pack("<4I", 0x000000FF, 0x0000FF00, 0x00FF0000, 0xFF000000)
    data = bmp(3, 1, 32, 6, masks, top)
    verify_case(worker, "bmp-bitfields-rgba", data, 3, 1, "BMP", True, 8, top)
    masks = struct.pack("<3I", 0x000000FF, 0x0000FF00, 0x00FF0000)
    data = bmp(3, 1, 32, 3, masks, top)
    verify_case(worker, "bmp-bitfields-rgbx", data, 3, 1, "BMP", False, 8,
                bytes((17, 93, 201, 255, 250, 2, 7, 255, 1, 254, 128, 255)))
    malformed = bmp(4, 1, 8, 1, palette, bytes((5, 1, 0, 1)), 3)
    invoke(worker, malformed, 3)


def verify_other_variants(worker: Path) -> None:
    """Exercise orientation, transparency, precision and linear SDR normalization."""
    red = bytes((255, 0, 0, 255))
    blue = bytes((0, 0, 255, 255))
    # TGA bottom-right origin; packet pixels proceed right to left.
    header = struct.pack("<BBBHHBHHHHBB", 0, 0, 10, 0, 0, 0, 0, 0, 2, 1, 24, 16)
    data = header + b"\x01\xff\x00\x00\x00\x00\xff"
    verify_case(worker, "tga-right-origin-rle", data, 2, 1, "TGA", False, 8, red + blue)
    invoke(worker, header + b"\x82\x00\x00\xff", 3)
    # Pillow 12.3.0-generated two-by-two indexed GIF, transparent red entry.
    data = base64.b64decode(
        "R0lGODlhAgACAIEAAP8AAAD/AAAA/wAAACH5BAEAAAAALAAAAAACAAIAAAgHAAEEEAAgIAA7")
    expected = bytes.fromhex("ff00000000ff00ff0000ffffff000000")
    verify_case(worker, "gif-transparent", data, 2, 2, "GIF", True, 8, expected)
    # Independently encoded by tifffile: 2x2, planar separate, Deflate strips.
    data = base64.b64decode(
        "SUkqAAgAAAANAAABBAABAAAAAgAAAAEBBAABAAAAAgAAAAIBAwADAAAAqgAAAAMBAwABAAAAsoAA"
        "AAYBAwABAAAAAgAAABEBBAAGAAAAsAAAABUBAwABAAAAAwAAABYBBAABAAAAAQAAABcBAwAGAAAA"
        "yAAAABoBBQABAAAA1AAAABsBBQABAAAA3AAAABwBAwABAAAAAgAAACgBAwABAAAAAQAAAAAAAAAQ"
        "ABAAEADwAAAA/AAAAAgBAAAUAQAAIAEAACwBAAAMAAwADAAMAAwADAABAAAAAQAAAAEAAAABAAAA"
        "AAAAAAAAAAAAAAAAeJxjZGBkAgAADAAFeJxjZPn/HwADEQIEeJxjYGHkAAAAGgAOeJzbwc0oAAAD"
        "FwDVeJx7zhx4GAAFDgH/eJzjZuBhAAAASAAY")
    expected = struct.pack("=16H", 1, 1024, 999, 65535, 513, 2049, 50001, 65535,
                           1025, 3000, 11, 65535, 65535, 4097, 12, 65535)
    verify_case(worker, "tiff-planar16", data, 2, 2, "TIFF", False, 16, expected)
    data = (b"qoif" + struct.pack(">2I2B", 1, 1, 3, 1) +
            b"\xfe\x80\x40\x20" + b"\0" * 7 + b"\1")
    verify_case(worker, "qoi-linear", data, 1, 1, "QOI", False, 8,
                linear_to_srgb(bytes((128, 64, 32, 255))))


def verify_fidelity_variants(worker: Path, root: Path) -> None:
    """Check actual source/storage independence, alpha and ordinary raster variants."""
    raster = root / "raster"
    for name, filename, width, height, format_name, depth in (
        ("palette", "palette.tiff", 2, 2, "TIFF", 8),
        ("precision", "precision.bmp", 2, 1, "BMP", 10),
    ):
        pixels = (raster / f"{name}.rgba16").read_bytes()
        if sys.byteorder == "big":
            pixels = b"".join(pixels[i:i + 2][::-1] for i in range(0, len(pixels), 2))
        verify_case(worker, filename, (raster / filename).read_bytes(), width, height,
                    format_name, False, depth, pixels, 16)
    alpha = (raster / "premultiplied.rgba").read_bytes()
    verify_case(worker, "tga-premultiplied", (raster / "premultiplied.tga").read_bytes(),
                2, 2, "TGA", True, 8, alpha)
    verify_case(worker, "tiff-associated-alpha", (raster / "associated.tiff").read_bytes(),
                2, 2, "TIFF", True, 8, alpha)
    gray = bytes(v for sample in (255, 238, 127, 0) for v in (sample, sample, sample, 255))
    verify_case(worker, "tiff-miniswhite", (raster / "gray.tiff").read_bytes(),
                2, 2, "TIFF", False, 8, gray)
    oriented = bytes((10, 20, 30, 255, 255, 0, 0, 255, 40, 50, 60, 255,
                      0, 255, 0, 255, 70, 80, 90, 255, 0, 0, 255, 255))
    verify_case(worker, "webp-orientation", (raster / "orientation.webp").read_bytes(),
                2, 3, "WebP", False, 8, oriented)
    interlaced = bytes(v for i in range(256) for v in (i, 255 - i, (i * 3) % 256, 255))
    verify_case(worker, "gif-interlaced", (raster / "interlaced.gif").read_bytes(),
                16, 16, "GIF", False, 8, interlaced)
    # TGA color map starts at index 5, rather than zero.
    header = struct.pack("<BBBHHBHHHHBB", 0, 1, 1, 5, 2, 24, 0, 0, 2, 1, 8, 32)
    data = header + bytes((0, 0, 255, 255, 0, 0, 5, 6))
    verify_case(worker, "tga-indexed", data, 2, 1, "TGA", False, 8,
                bytes((255, 0, 0, 255, 0, 0, 255, 255)))
    # QOI channels are informational; RGBA and subsequent run retain alpha.
    data = (b"qoif" + struct.pack(">2I2B", 2, 1, 3, 0) +
            bytes((255, 20, 40, 60, 128, 192)) + b"\0" * 7 + b"\1")
    verify_case(worker, "qoi-rgba-in-rgb-stream", data, 2, 1, "QOI", True, 8,
                bytes((20, 40, 60, 128)) * 2)
    data = b"qoif" + struct.pack(">2I2B", 1, 1, 3, 0) + b"\0" + b"\0" * 7 + b"\1"
    verify_case(worker, "qoi-transparent-index", data, 1, 1, "QOI", True, 8, bytes(4))
    # Reject an attribute type incompatible with the pixel representation.
    malformed = bytearray((raster / "premultiplied.tga").read_bytes())
    malformed[17] = 32
    invoke(worker, malformed, 3)
    print("PASS invalid TGA alpha declaration")


def verify_gif_restore_rectangles(worker: Path) -> None:
    """Verify successive restore-to-previous rectangles of different sizes."""
    red = bytes((255, 0, 0, 255))
    green = bytes((0, 255, 0, 255))
    blue = bytes((0, 0, 255, 255))
    data = bytearray(b"GIF89a" + struct.pack("<HHBBB", 4, 3, 0x81, 0, 0))
    data.extend(bytes.fromhex("ff000000ff000000ff000000"))
    frames = [(0, 0, 4, 3, 0, 1), (1, 1, 1, 1, 1, 3),
              (0, 0, 3, 2, 2, 3), (3, 2, 1, 1, 1, 1)]
    for x, y, width, height, color, disposal in frames:
        data.extend(b"\x21\xf9\x04" + bytes((disposal << 2, 2, 0, 0, 0)))
        data.extend(b"\x2c" + struct.pack("<HHHHB", x, y, width, height, 0))
        # Clear before every literal keeps the LZW code width at three bits.
        codes = [code for _ in range(width * height) for code in (4, color)] + [5]
        packed = sum(code << (3 * index) for index, code in enumerate(codes))
        payload = packed.to_bytes((len(codes) * 3 + 7) // 8, "little")
        data.extend(bytes((2, len(payload))) + payload + b"\0")
    data.extend(b"\x3b")
    expected = [red * 12, red * 5 + green + red * 6,
                (blue * 3 + red) * 2 + red * 4, red * 11 + green]
    for index, pixels in enumerate(expected):
        result = subprocess.run([str(worker), "--image-index", str(index)],
                                input=data, capture_output=True, timeout=10)
        if (result.returncode != 0 or len(result.stdout) != 76 + len(pixels) or
                result.stdout[76:] != pixels or
                struct.unpack_from("<4I", result.stdout, 60) != (4, index, 20, 1)):
            raise ValueError(f"GIF restore rectangle mismatch: {index}")
    print("PASS GIF restore rectangles and indexed metadata")


def verify_jpeg_scanlines(worker: Path, root: Path, cases: dict) -> None:
    """Require opaque JPEG output and reject incomplete or concatenated streams."""
    for identity in ("jpeg-baseline", "jpeg-progressive", "jpeg-grayscale",
                     "jpeg-cmyk", "jpeg-orientation", "jpeg-orientation-odd"):
        data = (root / cases[identity]["image"]["path"]).read_bytes()
        pixels = invoke(worker, data, 0)[36:]
        if any(alpha != 255 for alpha in pixels[3::4]):
            raise ValueError(f"Nonopaque JPEG output: {identity}")
        invoke(worker, data[:-2], 3)
        invoke(worker, data + b"\xff\xd8", 2)
        print(f"PASS JPEG scanline contract {identity}")


def verify_rejections(worker: Path, root: Path, cases: dict) -> None:
    """Check default sequence decoding, broken containers and oversized inputs."""
    for identity in sorted(SEQUENCES):
        invoke(worker, (root / cases[identity]["image"]["path"]).read_bytes(), 0)
        print(f"PASS default presentation {identity}")
    for identity, length in (("jpeg-baseline", 2), ("png-rgb", 8), ("tiff-rgb", 8),
                             ("webp-lossless", 12), ("gif-static", 6), ("bmp-rgb", 14),
                             ("qoi-rgb", 14), ("tga-rgb", 18)):
        data = (root / cases[identity]["image"]["path"]).read_bytes()
        invoke(worker, data[:length], 3)
        print(f"PASS truncated {identity}")
    data = (root / cases["png-rgb"]["image"]["path"]).read_bytes()
    chunk = b"sRGB\x00"
    tagged = data[:33] + struct.pack(">I", 1) + chunk
    tagged += struct.pack(">I", zlib.crc32(chunk)) + data[33:]
    if invoke(worker, tagged, 0) != invoke(worker, data, 0):
        raise ValueError("sRGB tag changed known SDR samples")
    corrupt_crc = data[:-1] + bytes([data[-1] ^ 1])
    for damaged in (data[:-1], corrupt_crc, data + b"x"):
        invoke(worker, damaged, 3)
    oversized = bytearray(data)
    struct.pack_into(">I", oversized, 16, 9000)
    struct.pack_into(">I", oversized, 29, zlib.crc32(oversized[12:29]))
    invoke(worker, oversized, 4)
    invoke(worker, b"\0" * (32 * 1024 * 1024 + 1), 4)
    invoke(worker, b"not an image", 2)
    print("PASS explicit sRGB, corruption, dimensions, byte limit and unknown format")


def main() -> int:
    """Run the trusted direct worker checks; GTK tests exercise actual isolation."""
    if len(sys.argv) != 3:
        raise ValueError("Expected worker executable and fixture directory")
    worker = Path(sys.argv[1]).resolve()
    root = Path(sys.argv[2])
    catalog = json.loads((root / "catalog.json").read_text())
    cases = {case["id"]: case for case in catalog["cases"]}
    verify_pixels(worker, root, cases)
    verify_bmp_variants(worker)
    verify_other_variants(worker)
    verify_gif_restore_rectangles(worker)
    verify_fidelity_variants(worker, root)
    verify_jpeg_scanlines(worker, root, cases)
    verify_rejections(worker, root, cases)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
