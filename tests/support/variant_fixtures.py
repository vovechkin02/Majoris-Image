"""Extend the baseline with independent, non-square and high-precision oracles."""

import argparse
import io
import json
import struct
import tempfile
import zlib
from pathlib import Path

from fixture_catalog import verify_catalog
from make_fixtures import artifact, png_chunk, run


def add_case(root: Path, catalog: dict, identity: str, fmt: str, extension: str,
             encoded: bytes, references: list[tuple[int, int, bytes]], *,
             variant: str, depth: int = 8, alpha: bool = False, layout: str = "RGBA8",
             dynamic_range: str = "SDR", color: str = "sRGB (assumed unless tagged)",
             transfer: str = "sRGB", orientation: int = 1, max_error: float = 0,
             mean_error: float = 0, timing: list[int] | None = None,
             loop_count: int | None = None, generator: str = "Independent test encoder",
             metadata: dict | None = None) -> None:
    """Write each variant and its selection-specific canonical source oracle."""
    if any(case["id"] == identity for case in catalog["cases"]):
        raise ValueError(f"Duplicate generated fixture: {identity}")
    refs = []
    for index, (width, height, pixels) in enumerate(references):
        refs.append({"artifact": artifact(root, f"pixels/{identity}-{index}.bin", pixels),
                     "layout": layout, "width_px": width, "height_px": height,
                     "image_index": 0 if timing else index,
                     "frame_index": index if timing else 0,
                     "max_error": max_error, "mean_error": mean_error})
    expected = {"width_px": references[0][0], "height_px": references[0][1],
                "bit_depth": depth, "has_alpha": alpha, "dynamic_range": dynamic_range,
                "color_space": color, "transfer": transfer, "orientation": orientation,
                "frame_count": len(refs) if timing else 1,
                "image_count": 1 if timing else len(refs), "frame_durations_ms": timing or []}
    if loop_count is not None:
        expected["loop_count"] = loop_count
    if metadata:
        expected.update(metadata)
    catalog["cases"].append({"id": identity, "format": fmt, "variant": variant,
                             "source": "generated", "generator": generator,
                             "reference_basis": "original source pattern",
                             "expected": expected, "references": refs,
                             "image": artifact(root, f"images/{identity}.{extension}", encoded)})


def encoded_image(image, fmt: str, **options) -> bytes:
    """Serialize a trusted source image through Pillow, not the production library."""
    stream = io.BytesIO()
    image.save(stream, fmt, **options)
    return stream.getvalue()


def rgba_reference(image) -> tuple[int, int, bytes]:
    """Return explicit geometry and top-down straight RGBA pixels."""
    return *image.size, image.convert("RGBA").tobytes()


def raster_variants(root: Path, catalog: dict) -> None:
    """Generate odd geometry, row padding, precision and animation fixtures."""
    from PIL import Image, ImageDraw
    import numpy as np
    import tifffile

    width, height = 17, 13
    rgb = Image.new("RGB", (width, height))
    rgb.putdata([(32 + x * 10, 32 + y * 14, 32 + (x + y) * 6)
                 for y in range(height) for x in range(width)])
    rgba = rgb.convert("RGBA")
    rgba.putalpha(Image.frombytes("L", rgb.size,
                                 bytes((x * 17) % 256 for y in range(height)
                                       for x in range(width))))
    gray = rgb.convert("L")
    mono = gray.point(lambda value: 255 if value >= 128 else 0).convert("1")
    exif = Image.Exif()
    exif[274] = 6
    add_case(root, catalog, "jpeg-orientation-odd", "JPEG", "jpg",
             encoded_image(rgb, "JPEG", quality=100, subsampling=0, exif=exif),
             [rgba_reference(rgb.transpose(Image.Transpose.ROTATE_270))],
             variant="17x13 EXIF orientation 6", orientation=6,
             max_error=4, mean_error=1.5, generator="Pillow JPEG")
    for identity, fmt, ext, image, options, has_alpha in (
        ("png-gray-odd", "PNG", "png", gray, {}, False),
        ("png-single-pixel", "PNG", "png", Image.new("RGB", (1, 1), (11, 22, 33)),
         {}, False),
        ("webp-alpha-odd", "WEBP", "webp", rgba, {"lossless": True, "exact": True}, True),
        ("bmp-rgb-odd", "BMP", "bmp", rgb, {}, False),
        ("tga-gray", "TGA", "tga", gray, {}, False),
        ("pcx-odd", "PCX", "pcx", rgb, {}, False),
        ("xbm-odd", "XBM", "xbm", mono, {}, False),
        ("pbm-odd", "PPM", "pbm", mono, {}, False),
    ):
        family = {"WEBP": "WebP", "PPM": "PBM"}.get(fmt, fmt)
        add_case(root, catalog, identity, family, ext, encoded_image(image, fmt, **options),
                 [rgba_reference(image)], variant="odd geometry / row padding",
                 depth=1 if image.mode == "1" else 8, alpha=has_alpha, generator="Pillow")
    for family, channels in (("PGM", 1), ("PPM", 3)):
        values = np.arange(width * height * channels, dtype=np.uint16).reshape(
            height, width, channels) * 97
        rgb16 = np.repeat(values, 3, axis=2) if channels == 1 else values
        canonical = np.concatenate((rgb16, np.full((height, width, 1), 65535,
                                                   dtype=np.uint16)), axis=2)
        magic = "P5" if channels == 1 else "P6"
        encoded = (f"{magic}\n{width} {height}\n65535\n".encode() +
                   values.astype(">u2").tobytes())
        add_case(root, catalog, family.lower() + "-16", family, family.lower(), encoded,
                 [(width, height, canonical.astype("<u2").tobytes())],
                 variant="16-bit samples, odd dimensions", layout="RGBA16LE", depth=16,
                 generator="Python Netpbm")
    samples = np.arange(width * height * 4, dtype=np.uint16).reshape(height, width, 4) * 71
    header = struct.pack(">2I5B", width, height, 16, 6, 0, 0, 0)
    rows = b"".join(b"\0" + row.astype(">u2").tobytes() for row in samples)
    data = (b"\x89PNG\r\n\x1a\n" + png_chunk(b"IHDR", header) +
            png_chunk(b"sRGB", b"\0") + png_chunk(b"IDAT", zlib.compress(rows)) +
            png_chunk(b"IEND", b""))
    add_case(root, catalog, "png-alpha16", "PNG", "png", data,
             [(width, height, samples.astype("<u2").tobytes())],
             variant="16-bit RGBA", depth=16, alpha=True, layout="RGBA16LE",
             generator="Python PNG")
    with io.BytesIO() as stream:
        tifffile.imwrite(stream, samples, photometric="rgb", tile=(16, 16),
                         compression="deflate", extrasamples="unassalpha", metadata=None)
        add_case(root, catalog, "tiff-tiled16", "TIFF", "tiff", stream.getvalue(),
                 [(width, height, samples.astype("<u2").tobytes())],
                 variant="tiled deflate RGBA16", depth=16, alpha=True, layout="RGBA16LE",
                 generator="tifffile")
    # Distinct opaque frames, with changes confined to a small rectangle.
    frames = [Image.new("RGB", (32, 24), (16, 32, 48)) for _ in range(3)]
    for index, frame in enumerate(frames):
        ImageDraw.Draw(frame).rectangle((4 + index * 4, 4, 11 + index * 4, 11),
                                        fill=(224, 32, 32))
    add_case(root, catalog, "gif-disposal", "GIF", "gif",
             encoded_image(frames[0], "GIF", save_all=True, append_images=frames[1:],
                           duration=[80, 160, 240], loop=2, disposal=[1, 2, 3],
                           optimize=True),
             [rgba_reference(frame) for frame in frames],
             variant="partial frames, finite loops, disposal 1/2/3", timing=[80, 160, 240],
             loop_count=2, generator="Pillow GIF")
    icon16 = Image.new("RGBA", (16, 16), (192, 64, 32, 255))
    icon32 = Image.new("RGBA", (32, 32), (32, 64, 192, 255))
    pngs = [encoded_image(icon, "PNG") for icon in (icon32, icon16)]
    index = b"\0\0\1\0\2\0"
    offset = 38
    for side, png in zip((32, 16), pngs, strict=True):
        index += struct.pack("<4B2H2I", side, side, 0, 0, 1, 32, len(png), offset)
        offset += len(png)
    add_case(root, catalog, "ico-multiple", "ICO", "ico", index + b"".join(pngs),
             [rgba_reference(icon32), rgba_reference(icon16)], alpha=True,
             variant="32px and 16px embedded PNG", generator="Python ICO / Pillow PNG")
    chunks = b"".join(kind + struct.pack(">I", len(png) + 8) + png
                      for kind, png in zip((b"icp5", b"icp4"), pngs, strict=True))
    add_case(root, catalog, "icns-multiple", "ICNS", "icns",
             b"icns" + struct.pack(">I", len(chunks) + 8) + chunks,
             [rgba_reference(icon32), rgba_reference(icon16)], alpha=True,
             variant="32px and 16px representations", generator="Python ICNS / Pillow PNG")


def float_variants(root: Path, catalog: dict) -> None:
    """Generate linear half-float EXR and uncompressed HDR texture references."""
    import numpy as np

    width, height = 16, 8
    values = np.empty((height, width, 4), dtype=np.float32)
    values[:, :, 0] = [0.25, 0.5, 1, 4] * 4
    values[:, :, 1] = 0.5
    values[:, :, 2] = 0.25
    values[:, :, 3] = 1
    rgba = values.astype("<f4").tobytes()
    rgba16 = values.astype("<f2").tobytes()
    hdr = dict(depth=16, alpha=True, layout="RGBAF32LE", dynamic_range="HDR",
               color="linear sRGB (assumed)", transfer="linear")
    with tempfile.TemporaryDirectory(prefix="half-exr-") as directory:
        work = Path(directory)
        raw = work / "source.raw"
        raw.write_bytes(values[:, :, [1, 2, 0]].transpose(2, 0, 1).astype("<f4").tobytes())
        exr = work / "half.exr"
        run(["ffmpeg", "-v", "error", "-y", "-f", "rawvideo", "-pixel_format", "gbrpf32le",
             "-video_size", f"{width}x{height}", "-i", str(raw), "-frames:v", "1", "-c:v",
             "exr", "-format", "half", str(exr)])
        add_case(root, catalog, "exr-half", "OpenEXR", "exr", exr.read_bytes(),
                 [(width, height, values[:, :, :3].astype("<f4").tobytes())],
                 variant="half float RGB", generator="FFmpeg EXR",
                 **{**hdr, "alpha": False, "layout": "RGBF32LE"})
    key = b"KTXorientation\0S=r,T=d\0"
    kv = struct.pack("<I", len(key)) + key + b"\0" * (-len(key) % 4)
    header = struct.pack("<13I", 0x04030201, 0x140B, 2, 0x1908, 0x881A, 0x1908,
                         width, height, 0, 0, 1, 1, len(kv))
    add_case(root, catalog, "ktx-float", "KTX", "ktx", b"\xabKTX 11\xbb\r\n\x1a\n" +
             header + kv + struct.pack("<I", len(rgba16)) + rgba16,
             [(width, height, rgba)], variant="RGBA16F", generator="Python KTX1", **hdr)
    # DDS DX10 header, DXGI_FORMAT_R16G16B16A16_FLOAT, 2D texture, one array element.
    header = struct.pack("<7I", 124, 0x100F, height, width, width * 8, 0, 1)
    header += bytes(44) + struct.pack("<2I4s5I", 32, 4, b"DX10", 0, 0, 0, 0, 0)
    header += struct.pack("<5I", 0x1000, 0, 0, 0, 0)
    dx10 = struct.pack("<5I", 10, 3, 0, 1, 1)
    add_case(root, catalog, "dds-float", "DDS", "dds", b"DDS " + header + dx10 + rgba16,
             [(width, height, rgba)], variant="DX10 RGBA16F", generator="Python DDS", **hdr)


def generate_variants(root: Path) -> dict:
    """Append reproducible, locally encodable variants to a verified catalog."""
    path = root / "catalog.json"
    catalog = verify_catalog(path)
    raster_variants(root, catalog)
    float_variants(root, catalog)
    path.write_text(json.dumps(catalog, indent=2) + "\n", encoding="utf-8")
    return verify_catalog(path)


def main() -> int:
    """Extend a development copy of the baseline corpus, never the installed library."""
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path)
    args = parser.parse_args()
    catalog = generate_variants(args.root)
    print(f"Expanded catalog: {len(catalog['cases'])} fixtures")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
