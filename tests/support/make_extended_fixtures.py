"""Generate test-local malformed candidates and a bounded large PNG fixture."""

import argparse
import gzip
import io
import json
import shutil
import struct
import zlib
from pathlib import Path

from fixture_catalog import (
    CATALOG, digest, malformed_variants, read_verified, verify_catalog,
)
from make_fixtures import png_chunk

from variant_fixtures import encoded_image


def large_png(width: int, height: int) -> bytes:
    """Generate a four-quadrant RGB image incrementally with no full pixel buffer."""
    if not 2 <= width <= 8192 or not 2 <= height <= 8192:
        raise ValueError("Extended fixture dimensions must be between 2 and 8192")
    colors = ((224, 32, 32), (32, 224, 32), (32, 32, 224), (224, 224, 32))
    rows = [b"\0" + bytes(colors[index]) * (width // 2) +
            bytes(colors[index + 1]) * (width - width // 2) for index in (0, 2)]
    compressor = zlib.compressobj()
    payload = bytearray()
    for y in range(height):
        payload.extend(compressor.compress(rows[int(y >= height // 2)]))
    payload.extend(compressor.flush())
    header = struct.pack(">2I5B", width, height, 8, 2, 0, 0, 0)
    return (b"\x89PNG\r\n\x1a\n" + png_chunk(b"IHDR", header) +
            png_chunk(b"sRGB", b"\0") + png_chunk(b"IDAT", payload) +
            png_chunk(b"IEND", b""))


def targeted_negatives() -> dict[str, tuple[bytes, str]]:
    """Generate bounded cases for structural, metadata and resource handling."""
    signature = b"\x89PNG\r\n\x1a\n"
    header = struct.pack(">2I5B", 1, 1, 8, 2, 0, 0, 0)
    end = png_chunk(b"IEND", b"")
    valid_idat = png_chunk(b"IDAT", zlib.compress(b"\0\x10\x20\x30"))
    def png_with_dimensions(width: int, height: int) -> bytes:
        """Declare intentionally impossible dimensions with only one scanline."""
        payload = struct.pack(">2I5B", width, height, 8, 2, 0, 0, 0)
        return signature + png_chunk(b"IHDR", payload) + valid_idat + end

    result = {
        "png-zero-width.png": (png_with_dimensions(0, 1), "reject invalid dimensions"),
        "png-overflow-size.png": (png_with_dimensions(0x7fffffff, 0x7fffffff),
                                  "reject before allocation or decompression"),
        "png-invalid-deflate.png": (signature + png_chunk(b"IHDR", header) +
                                    png_chunk(b"IDAT", b"bad stream") + end,
                                    "reject invalid compression"),
        "png-invalid-icc.png": (signature + png_chunk(b"IHDR", header) +
                                png_chunk(b"iCCP", b"invalid\0\0" +
                                          zlib.compress(b"not an ICC profile")) + valid_idat + end,
                                "reject or ignore malformed ICC without crash"),
        "png-invalid-cicp.png": (signature + png_chunk(b"IHDR", header) +
                                 png_chunk(b"cICP", b"\xff\xff\xff\xff") + valid_idat + end,
                                 "reject or ignore invalid color metadata"),
        "png-inflated-row.png": (signature + png_chunk(b"IHDR", header) +
                                 png_chunk(b"IDAT", zlib.compress(bytes(1024 * 1024))) + end,
                                 "bound decompression to declared geometry"),
        "ico-invalid-offset.ico": (b"\0\0\1\0\1\0" +
                                   struct.pack("<4B2H2I", 16, 16, 0, 0, 1, 32, 64, 0xfffffff0),
                                   "reject image offset outside file"),
        "tiff-invalid-ifd.tiff": (b"II*\0" + struct.pack("<I", 0xfffffff0),
                                 "reject IFD outside file"),
        "astc-invalid-block.astc": (b"\x13\xab\xa1\x5c\x01\x01\x01" +
                                    b"\x04\0\0\x04\0\0\x01\0\0" + bytes(16),
                                    "reject invalid block dimensions"),
        "svg-external.svg": (b'<svg xmlns="http://www.w3.org/2000/svg" width="1" height="1">'
                             b'<image href="file:///nonexistent-fixture-resource" '
                             b'width="1" height="1"/></svg>',
                             "deny unauthorized external resource access"),
        "svg-deep.svg": (b'<svg xmlns="http://www.w3.org/2000/svg" width="1" height="1">' +
                         b'<g>' * 2048 + b'</g>' * 2048 + b'</svg>',
                         "apply a bounded parse depth policy"),
        "svgz-expansion.svgz": (gzip.compress(b'<svg xmlns="http://www.w3.org/2000/svg">' +
                                              b' ' * (1024 * 1024) + b'</svg>', mtime=0),
                                "bound decompressed SVG size"),
    }
    # APNG with a declared animation frame outside the canvas.
    control = struct.pack(">5I2H2B", 0, 2, 2, 0, 0, 1, 10, 0, 0)
    result["apng-outside-frame.png"] = (signature + png_chunk(b"IHDR", header) +
                                       png_chunk(b"acTL", struct.pack(">2I", 1, 0)) +
                                       png_chunk(b"fcTL", control) + valid_idat + end,
                                       "reject invalid animation frame rectangle")
    return result


def performance_fixtures(output: Path) -> list[dict]:
    """Create bounded large stills, textures, vectors, animation and document cases."""
    from PIL import Image, ImageDraw
    import numpy as np
    import tifffile

    cases = []
    def record(name: str, fmt: str, width: int, height: int, data: bytes, **extra) -> None:
        """Record generated bytes and geometry for later resource benchmarks."""
        (output / name).write_bytes(data)
        cases.append({"path": name, "format": fmt, "width_px": width, "height_px": height,
                      "size": len(data), "sha256": digest(data), **extra})

    record("large-rgb.png", "PNG", 4096, 3072, large_png(4096, 3072))
    image = Image.new("RGB", (4096, 3072), (40, 60, 80))
    draw = ImageDraw.Draw(image)
    for index in range(0, 4096, 64):
        draw.rectangle((index, 0, index + 31, 3071), fill=(180, 100, 60))
    record("large-rgb.jpg", "JPEG", *image.size, encoded_image(image, "JPEG", quality=92))
    hdr = np.empty((1536, 2048, 3), dtype=np.float32)
    hdr[:, :, 0] = np.linspace(0.125, 4, 2048, dtype=np.float32)
    hdr[:, :, 1] = 0.5
    hdr[:, :, 2] = 0.25
    with io.BytesIO() as stream:
        tifffile.imwrite(stream, hdr, photometric="rgb", tile=(128, 128),
                         compression="deflate", metadata=None)
        record("large-tiled-hdr.tiff", "TIFF", 2048, 1536, stream.getvalue(),
               bit_depth=32, dynamic_range="HDR")
    texture = Image.new("RGB", (1024, 1024), (192, 64, 32))
    record("large-bc1.dds", "DDS", *texture.size,
           encoded_image(texture, "DDS", pixel_format="DXT1"))
    svg = ['<svg xmlns="http://www.w3.org/2000/svg" width="4096" height="3072">']
    for y in range(48):
        for x in range(64):
            svg.append(f'<rect x="{x * 64}" y="{y * 64}" width="64" height="64" '
                       f'fill="#{x * 4:02x}{y * 5:02x}80"/>')
    record("large-vector.svg", "SVG", 4096, 3072, ("".join(svg) + "</svg>").encode())
    frames = []
    for index in range(96):
        frame = Image.new("RGB", (128, 96), (32, 32, 32))
        ImageDraw.Draw(frame).rectangle((index, 8, index + 15, 23), fill=(224, 32, 32))
        frames.append(frame)
    record("long-animation.gif", "GIF", 128, 96,
           encoded_image(frames[0], "GIF", save_all=True, append_images=frames[1:],
                         duration=100, loop=0), frame_count=len(frames))
    pages = [Image.new("RGB", (512, 384), (index * 16, 32, 64)) for index in range(12)]
    record("multipage.tiff", "TIFF", 512, 384,
           encoded_image(pages[0], "TIFF", save_all=True, append_images=pages[1:],
                         compression="tiff_deflate"), image_count=len(pages))
    return cases


def generate(output: Path, catalog_path: Path = CATALOG) -> dict:
    """Record each negative candidate and a large valid image in a local manifest."""
    catalog = verify_catalog(catalog_path)
    entries = []
    negative = output / "negative"
    negative.mkdir()
    for case in catalog["cases"]:
        original = read_verified(catalog_path.parent, case["image"])
        suffix = Path(case["image"]["path"]).suffix
        for variant, data in malformed_variants(original).items():
            path = f"negative/{case['id']}-{variant}{suffix}"
            (output / path).write_bytes(data)
            expectation = ("reject empty input" if variant == "empty" else
                           "safe bounded handling; format-specific result")
            entries.append({"source_id": case["id"], "variant": variant, "path": path,
                            "size": len(data), "sha256": digest(data),
                            "expectation": expectation})
    for name, (data, expectation) in targeted_negatives().items():
        path = f"negative/{name}"
        (output / path).write_bytes(data)
        entries.append({"source_id": "targeted", "variant": name, "path": path,
                        "size": len(data), "sha256": digest(data), "expectation": expectation})
    performance = performance_fixtures(output)
    manifest = {"version": 1, "negative_candidates": entries,
                "performance_images": performance}
    (output / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n")
    return manifest


def main() -> int:
    """Create a fresh extended fixture directory without modifying the source tree."""
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("--catalog", type=Path, default=CATALOG)
    args = parser.parse_args()
    try:
        args.output.mkdir(parents=True, exist_ok=False)
    except OSError as error:
        parser.exit(1, f"Cannot create output: {error}\n")
    try:
        manifest = generate(args.output, args.catalog)
    except (OSError, ValueError, KeyError) as error:
        shutil.rmtree(args.output)
        parser.exit(1, f"Extended fixture generation failed: {error}\n")
    print(f"Generated {len(manifest['negative_candidates'])} negative candidates "
          f"and {len(manifest['performance_images'])} performance images")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
