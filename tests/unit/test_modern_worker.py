"""Verify static modern and HDR decoding through the private native worker."""

import argparse
import base64
import json
import struct
from pathlib import Path

from test_decode_worker import compare_pixels, invoke
from fixture_catalog import read_verified  # noqa: E402

FORMATS = ("PNG", "JPEG", "TIFF", "WebP", "GIF", "BMP", "QOI", "TGA",
           "Ultra HDR JPEG", "AVIF", "HEIF", "JPEG XL", "OpenEXR", "Radiance HDR", "PFM")
BASELINES = {
    "png-hlg16", "png-pq16", "tiff-float", "ultra-hdr-gain-map", "avif-alpha",
    "avif-sdr", "avif-pq", "avif-hlg", "heif-uncompressed", "jxl-lossless",
    "jxl-hdr", "exr-float", "exr-half", "radiance-rgbe", "pfm-le", "pfm-be",
}
HEVC = {"heif-hevc", "heif-pq", "heif-hlg"}
SUPPLEMENTAL = {"jxl-alpha16", "jxl-lossy", "jxl-pq", "jxl-hlg", "heif-alpha",
                "exr-tiled-window", "ultra-hdr-oriented"}


def verify_case(worker: Path, root: Path, case: dict) -> None:
    """Compare native-endian worker samples with the frozen little-endian oracle."""
    expected = case["expected"]
    reference = case["references"][0]
    layout = reference["layout"]
    storage = 32 if "F32" in layout else 16 if "16" in layout else 8
    hdr = expected["dynamic_range"] == "HDR"
    primaries = 9 if expected["color_space"] == "BT.2020" else 1
    transfer = {"PQ": 16, "HLG": 18, "sRGB": 13, "linear": 8,
                "gain map to linear at 4x headroom": 8}[expected["transfer"]]
    result = invoke(worker, read_verified(root, case["image"]), 0)
    header = (expected["width_px"], expected["height_px"], int(expected["has_alpha"]),
              FORMATS.index(case["format"]), expected["bit_depth"], storage,
              int(hdr), primaries, transfer)
    if len(result) < 36 or struct.unpack_from("<9I", result) != header:
        raise ValueError(f"Wrong HDR/modern metadata for {case['id']}")
    code = {8: "B", 16: "H", 32: "f"}[storage]
    count = expected["width_px"] * expected["height_px"]
    if len(result) != 36 + count * storage // 2:
        raise ValueError(f"Wrong pixel payload length for {case['id']}")
    channels = 3 if layout == "RGBF32LE" else 4
    pixels = bytearray()
    for pixel in struct.iter_unpack("=4" + code, result[36:]):
        if not expected["has_alpha"] and pixel[3] != (1 if storage == 32 else (1 << storage) - 1):
            raise ValueError(f"Unexpected opacity in {case['id']}")
        pixels.extend(struct.pack("<" + str(channels) + code, *pixel[:channels]))
    oracle = read_verified(root, reference["artifact"])
    errors = compare_pixels(bytes(pixels), oracle, layout,
                            reference["max_error"], reference["mean_error"])
    print(f"PASS {case['id']}: max={errors[0]:g}, mean={errors[1]:g}")


def verify_linear_headers(worker: Path) -> None:
    """Reject malformed linear-reader geometry and explicit RGBE color metadata."""
    pfm_pixel = struct.pack("<f", 1)
    pfm = b"Pf\n +1\t1  # dimensions\n-1\n" + pfm_pixel
    assert invoke(worker, pfm, 0) == (
        struct.pack("<9I", 1, 1, 0, 14, 32, 32, 1, 1, 8)
        + struct.pack("=4f", 1, 1, 1, 1))
    rgbe_prefix = b"#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n"
    rgbe_pixel = bytes((128, 64, 32, 130))
    rgbe = rgbe_prefix + b"\n+X\t+1  -Y\t1  \n" + rgbe_pixel
    expected_header = struct.pack("<9I", 1, 1, 0, 13, 8, 32, 1, 1, 8)
    assert invoke(worker, rgbe, 0) == expected_header + struct.pack("=4f", 2, 1, .5, 1)

    # Geometry must be checked before any conversion to the unsigned width/height type.
    for dimension, status in ((b"0", 3), (b"-1", 3), (b"-4294967295", 3),
                              (b"4294967297", 3), (b"18446744073709551617", 3),
                              (b"1x", 3), (b"8193", 4), (b"4294967295", 4)):
        for width, height in ((dimension, b"1"), (b"1", dimension)):
            invoke(worker, b"Pf\n" + width + b" " + height + b"\n-1\n" + pfm_pixel, status)
            invoke(worker, rgbe_prefix + b"\n-Y " + height + b" +X " + width +
                   b"\n" + rgbe_pixel, status)
    for dimensions in (b"1+1", b"1", b"1 1 trailing"):
        invoke(worker, b"Pf\n" + dimensions + b"\n-1\n" + pfm_pixel, 3)
    for resolution in (b"-Y 1+X 1", b"-Y1 +X 1", b"-Y 1 +Y 1",
                       b"-Y 1 +X", b"-Y 1 +X 1 trailing"):
        invoke(worker, rgbe_prefix + b"\n" + resolution + b"\n" + rgbe_pixel, 3)

    valid = b"0.64 0.33 0.30 0.60 0.15 0.06 0.3127 0.329"
    suffix = b"\n-Y 1 +X 1\n" + rgbe_pixel
    invalid = (b"0.64 0.33 0.30 0.60 0.15 0.06 0 0",
               b"0.64 0.33 0.30 0.60 0.15 0.06 0 nan",
               b"0.64 0.33 0.30 0.60 0.15 0.06 0 1.1",
               b"1.1 0.33 0.30 0.60 0.15 0.06 0.3127 0.329",
               valid + b" trailing", valid.rsplit(b" ", 1)[0],
               valid.replace(b"0.3127 0.329", b"0.3127+0.329"),
               valid.replace(b"0.3127", b"inf"))
    for values in invalid:
        invoke(worker, rgbe_prefix + b"PRIMARIES=" + values + b"\n" + suffix, 3)
    # An invalid declaration must not be hidden by a later valid declaration.
    invoke(worker, rgbe_prefix + b"PRIMARIES=" + invalid[0] + b"\nPRIMARIES=" +
           valid + b"\n" + suffix, 3)
    calibrated = invoke(worker, rgbe_prefix + b"PRIMARIES=" + valid + b"  \n" + suffix, 0)
    assert calibrated[:36] == expected_header
    assert all(abs(actual - expected) < 0.002 for actual, expected in zip(
        struct.unpack("=4f", calibrated[36:]), (2, 1, .5, 1), strict=True))
    repeated = invoke(worker, rgbe_prefix + b"PRIMARIES=" + valid + b"\nPRIMARIES=" +
                      valid + b"\n" + suffix, 0)
    assert repeated == calibrated

    # A zero white x with positive y must still enter the calibrated-color path.
    zero_x = valid.replace(b"0.3127 0.329", b"0 0.1")
    converted = invoke(worker, rgbe_prefix + b"PRIMARIES=" + zero_x + b"\n" + suffix, 0)
    # Independent linear RGB-to-XYZ matrices from the declared axes and whites,
    # Bradford adaptation from (0, 0.1) to D65, then XYZ-to-linear-sRGB.
    expected = (6.700910, 0.450526, 0.357818, 1.0)
    assert converted[:36] == expected_header
    assert all(abs(actual - reference) < 0.002 for actual, reference in zip(
        struct.unpack("=4f", converted[36:]), expected, strict=True)), "RGBE zero-x conversion"
    print("PASS bounded PFM/RGBE dimensions, separators and explicit chromaticities")


def verify_linear_variants(worker: Path) -> None:
    """Check grayscale PFM scaling, signed float samples and both RGBE encodings."""
    pfm = b"Pf\n2 1\n-2\n" + struct.pack("<2f", -0.25, 1.5)
    result = invoke(worker, pfm, 0)
    expected = struct.pack("<9I", 2, 1, 0, 14, 32, 32, 1, 1, 8)
    if result != expected + struct.pack("=8f", -0.5, -0.5, -0.5, 1, 3, 3, 3, 1):
        raise ValueError("PFM scale or negative sample was lost")
    for bad in (pfm[:-1], pfm + b"x", b"Pf\n1 1\n-1\n" + struct.pack("<f", float("nan"))):
        invoke(worker, bad, 3)
    print("PASS grayscale PFM scale, negative sample and invalid data")
    prefix = b"#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n"
    # X direction is reversed, so the first encoded pixel belongs at the right.
    legacy = prefix + b"-Y 1 -X 2\n" + bytes((128, 0, 0, 129, 0, 128, 0, 129))
    output = invoke(worker, legacy, 0)
    if output != (struct.pack("<9I", 2, 1, 0, 13, 8, 32, 1, 1, 8) +
                  struct.pack("=8f", 0, 1, 0, 1, 1, 0, 0, 1)):
        raise ValueError("RGBE legacy orientation mismatch")
    modern = prefix + b"-Y 1 +X 8\n" + bytes((2, 2, 0, 8, 136, 128, 136, 64, 136, 32, 136, 130))
    output = invoke(worker, modern, 0)
    if output != (struct.pack("<9I", 8, 1, 0, 13, 8, 32, 1, 1, 8) +
                  struct.pack("=4f", 2, 1, 0.5, 1) * 8):
        raise ValueError("RGBE planar RLE mismatch")
    invoke(worker, modern[:-1], 3)
    print("PASS RGBE legacy orientation, planar RLE and truncation")
    # Independently generated with tifffile; half-float RGB and associated alpha.
    tiff = base64.b64decode(
        "SUkqAAgAAAAQAAABBAABAAAAAgAAAAEBBAABAAAAAQAAAAIBAwAEAAAAzgAAAAMBAwABAAAAAQAAAAYB"
        "AwABAAAAAgAAABEBBAABAAAAAAEAABUBAwABAAAABAAAABYBBAABAAAAAQAAABcBBAABAAAAEAAAABoB"
        "BQABAAAA1gAAABsBBQABAAAA3gAAABwBAwABAAAAAQAAACgBAwABAAAAAQAAADEBAgAMAAAA5gAAAFIB"
        "AwABAAAAAQAAAFMBAwAEAAAA8gAAAAAAAAAQABAAEAAQAAEAAAABAAAAAQAAAAEAAAB0aWZmZmlsZS5w"
        "eQADAAMAAwADAAAAAAAAAAA0ADgAQAA4AEAARAC0ADw=")
    expected = struct.pack("<9I", 2, 1, 1, 2, 16, 32, 1, 1, 8)
    if invoke(worker, tiff, 0) != expected + struct.pack("=8f", 0.5, 1, 4, 0.5, 2, 4, -0.25, 1):
        raise ValueError("TIFF half-float associated alpha or precision mismatch")
    print("PASS half-float TIFF associated alpha and signed HDR samples")


def verify_heif_renditions(worker: Path) -> None:
    """Preserve ordinary HEIF alpha and reject unknown auxiliary and ISO tone-map items."""
    # The frozen AVIF alpha fixture is also a valid generic HEIF AV1 image.
    # Rewrite only its brand and, in separate negative cases, its auxiliary type.
    root = Path(__file__).resolve().parents[1] / "fixtures"
    cases = json.loads((root / "catalog.json").read_text())["cases"]
    case = next(case for case in cases if case["id"] == "avif-alpha")
    data = read_verified(root, case["image"])
    end = int.from_bytes(data[:4], "big")
    heif = data[:end].replace(b"avif", b"mif1") + data[end:]
    marker = b"urn:mpeg:mpegB:cicp:systems:auxiliary:alpha"
    if heif.count(marker) != 1:
        raise ValueError("Expected one alpha auxiliary item")
    invoke(worker, heif.replace(marker, marker[:-5] + b"other"), 2)
    # Change the auxiliary item type (not the primary item) to the ISO tone-map type.
    item = heif.find(b"infe", heif.find(b"infe") + 4)
    offset = heif.find(b"av01", item, item + 24)
    if item < 0 or offset < 0:
        raise ValueError("Expected secondary AV1 item")
    invoke(worker, heif[:offset] + b"tmap" + heif[offset + 4:], 2)
    print("PASS HEIF auxiliary rendition and ISO tone-map rejection")


def verify_supplemental(worker: Path) -> None:
    """Require all seven narrowly scoped frozen reader-specific regressions."""
    root = Path(__file__).resolve().parents[1] / "fixtures/modern"
    cases = json.loads((root / "catalog.json").read_text())["cases"]
    if (len(cases) != len(SUPPLEMENTAL) or
            {case["id"] for case in cases} != SUPPLEMENTAL):
        raise ValueError("Missing or duplicate modern regression case")
    for case in cases:
        verify_case(worker, root, case)


def main() -> int:
    """Require every frozen modern reader and, at strict release, HEVC variants."""
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("worker", type=Path)
    parser.add_argument("catalog", type=Path)
    parser.add_argument("--require-hevc", action="store_true")
    args = parser.parse_args()
    catalog = args.catalog
    cases = {case["id"]: case for case in json.loads(catalog.read_text())["cases"]}
    required = BASELINES | (HEVC if args.require_hevc else set())
    if required - cases.keys():
        raise ValueError(f"Missing modern cases: {required - cases.keys()}")
    for identity in sorted(required | (HEVC & cases.keys())):
        verify_case(args.worker, catalog.parent, cases[identity])
    for identity in ("avif-animation", "heif-collection",
                     "heif-hevc-collection", "jxl-animation"):
        if identity in cases:
            invoke(args.worker, read_verified(catalog.parent, cases[identity]["image"]), 0)
            print(f"PASS default presentation {identity}")
    verify_linear_headers(args.worker)
    verify_linear_variants(args.worker)
    verify_heif_renditions(args.worker)
    verify_supplemental(args.worker)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
