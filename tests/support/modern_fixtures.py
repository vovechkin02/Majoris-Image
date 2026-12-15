"""Generate high-precision modern images with independent codec utilities."""

import argparse
import json
import tempfile
from pathlib import Path

from fixture_catalog import verify_catalog
from make_fixtures import pq_code, run
from variant_fixtures import add_case, encoded_image, rgba_reference


def generate_modern(root: Path, catalog: dict, *, full: bool = False, target_only: bool = False) -> None:
    """Generate native HDR AVIF/JXL and, with all tools, HEVC and KTX2 variants."""
    import numpy as np
    from PIL import Image
    from make_fixtures import png16

    existing = {case["id"] for case in catalog["cases"]}
    width, height = 32, 32
    with tempfile.TemporaryDirectory(prefix="modern-fixture-") as directory:
        work = Path(directory)
        for name, transfer, code, samples in (
            ("pq", "smpte2084", 16,
             [round(pq_code((0, 10, 100, 203, 400, 1000, 2000, 4000)[x // 4]) *
                    1023 / 65535) for x in range(width)]),
            ("hlg", "arib-std-b67", 18, [round(x * 1023 / (width - 1))
                                        for x in range(width)]),
        ):
            values = np.tile(np.array(samples, dtype=np.uint16), (height, 1))
            if not target_only:
                neutral = np.full_like(values, 512)
                yuv = work / f"{name}.yuv"
                yuv.write_bytes(np.stack([values, neutral, neutral]).astype("<u2").tobytes())
                output = work / f"{name}.avif"
                color = ["-color_range", "pc", "-color_primaries", "bt2020",
                         "-color_trc", transfer, "-colorspace", "bt2020nc"]
                run(["ffmpeg", "-v", "error", "-y", "-f", "rawvideo", "-pixel_format",
                     "yuv444p10le", "-video_size", f"{width}x{height}", *color, "-i",
                     str(yuv), "-frames:v", "1", "-c:v", "libaom-av1", "-crf", "0",
                     "-b:v", "0", "-aom-params", "lossless=1", *color, "-still-picture",
                     "1", str(output)])
            # Normalize ten-bit full-range samples to the canonical 16-bit layout.
            normalized = np.rint(values.astype(np.float64) * 65535 / 1023).astype(np.uint16)
            rgba = np.stack([normalized, normalized, normalized,
                             np.full_like(normalized, 65535)], axis=2).astype("<u2")
            if not target_only:
                add_case(root, catalog, "avif-" + name, "AVIF", "avif", output.read_bytes(),
                         [(width, height, rgba.tobytes())], variant="10-bit " + name.upper(),
                         depth=10, layout="RGBA16LE", dynamic_range="HDR", color="BT.2020",
                         transfer=name.upper(), max_error=100, mean_error=35,
                         generator="FFmpeg libaom AV1", metadata={"cicp": [9, code, 9, 1]})
            if full and "heif-" + name not in existing:
                source = work / f"{name}.png"
                source.write_bytes(png16(normalized[0].tolist(),
                                         cicp=bytes((9, code, 0, 1))))
                output = work / f"{name}.heic"
                run(["heif-enc", "-L", "-b", "10", "--no-alpha", "--colour_primaries",
                     "9", "--transfer_characteristic", str(code), "--matrix_coefficients",
                     "0", "--full_range_flag", "1", str(source), "-o", str(output)])
                add_case(root, catalog, "heif-" + name, "HEIF", "heic", output.read_bytes(),
                         [(width, height, rgba.tobytes())], variant="HEVC 10-bit " + name.upper(),
                         depth=10, layout="RGBA16LE", dynamic_range="HDR", color="BT.2020",
                         transfer=name.upper(), max_error=150, mean_error=50,
                         generator="libheif HEVC", metadata={"cicp": [9, code, 0, 1], "codec": "HEVC"})
        if not target_only:
            pixels = np.ones((height, width, 3), dtype=np.float32)
            pixels[:, :, 0] = [0.125, 0.5, 1, 4] * 8
            pixels[:, :, 1] = 0.5
            pixels[:, :, 2] = 0.25
            source = work / "jxl.rgb"
            source.write_bytes(pixels.astype("<f4").tobytes())
            output = work / "hdr.jxl"
            run(["ffmpeg", "-v", "error", "-y", "-f", "rawvideo", "-pixel_format", "rgbf32le",
                 "-video_size", f"{width}x{height}", "-color_primaries", "bt709", "-color_trc",
                 "linear", "-i", str(source), "-c:v", "libjxl", "-distance", "0", "-frames:v",
                 "1", str(output)])
            add_case(root, catalog, "jxl-hdr", "JPEG XL", "jxl", output.read_bytes(),
                     [(width, height, pixels.astype("<f4").tobytes())],
                     variant="linear floating-point RGB", depth=32, layout="RGBF32LE",
                     dynamic_range="HDR", color="linear sRGB (assumed)", transfer="linear",
                     max_error=0.0001, mean_error=0.00001, generator="FFmpeg libjxl")
        if full and "heif-hevc" not in existing:
            image = Image.new("RGB", (64, 32), (192, 64, 32))
            source = work / "sdr.png"
            source.write_bytes(encoded_image(image, "PNG"))
            output = work / "sdr.heic"
            run(["heif-enc", "-L", "--no-alpha", str(source), "-o", str(output)])
            add_case(root, catalog, "heif-hevc", "HEIF", "heic", output.read_bytes(),
                     [rgba_reference(image)], variant="HEVC lossless SDR", generator="libheif",
                     metadata={"codec": "HEVC"})
        if full and "ktx2-float" not in existing:
            original = next(case for case in catalog["cases"] if case["id"] == "ktx-float")
            output = work / "hdr.ktx2"
            run(["ktx2ktx2", "-o", str(output), str(root / original["image"]["path"])])
            ref = original["references"][0]
            add_case(root, catalog, "ktx2-float", "KTX2", "ktx2", output.read_bytes(),
                     [(ref["width_px"], ref["height_px"],
                       (root / ref["artifact"]["path"]).read_bytes())],
                     variant="RGBA16F", depth=16, alpha=True, layout="RGBAF32LE",
                     dynamic_range="HDR", color="linear sRGB (assumed)", transfer="linear",
                     generator="Khronos KTX conversion")


def main() -> int:
    """Append modern fixtures, requiring every external encoder with --full."""
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path)
    parser.add_argument("--full", action="store_true")
    args = parser.parse_args()
    path = args.root / "catalog.json"
    catalog = verify_catalog(path)
    generate_modern(args.root, catalog, full=args.full)
    path.write_text(json.dumps(catalog, indent=2) + "\n", encoding="utf-8")
    verify_catalog(path)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
