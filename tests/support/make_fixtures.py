"""Generate original deterministic test patterns using independent encoders only."""

import argparse
import gzip
import json
import math
import shutil
import struct
import subprocess
import sys
import tempfile
import zlib
from pathlib import Path

from fixture_catalog import FORMATS, digest, verify_catalog
from gain_map_fixture import make_gain_map
from raw_fixture import RAW_SIZE, develop_dng, make_dng

SIZE = 32
COLORS = ((224, 32, 32), (32, 224, 32), (32, 32, 224), (224, 224, 32))


def run(command: list[str]) -> None:
    """Execute an independent encoder with bounded execution and useful diagnostics."""
    result = subprocess.run(command, capture_output=True, text=True, timeout=60,
        check=False)
    if result.returncode:
        raise ValueError(f"Encoder failed: {command}: {result.stderr}")


def artifact(root: Path, name: str, data: bytes) -> dict:
    """Write immutable fixture bytes and record the expected content identity."""
    path = root / name
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(data)
    return {"path": name, "size": len(data), "sha256": digest(data)}


def png_chunk(name: bytes, data: bytes) -> bytes:
    """Build one PNG chunk including its network-order CRC."""
    return (struct.pack(">I", len(data)) + name + data +
            struct.pack(">I", zlib.crc32(name + data)))


def png16(samples: list[int], *, cicp: bytes = b"") -> bytes:
    """Encode a 16-bit RGB grayscale ramp without an 8-bit intermediate."""
    row = b"".join(struct.pack(">3H", value, value, value) for value in samples)
    header = struct.pack(">2I5B", SIZE, SIZE, 16, 2, 0, 0, 0)
    color = png_chunk(b"cICP", cicp) if cicp else png_chunk(b"sRGB", b"\0")
    return (b"\x89PNG\r\n\x1a\n" + png_chunk(b"IHDR", header) + color +
            png_chunk(b"IDAT", zlib.compress((b"\0" + row) * SIZE)) +
            png_chunk(b"IEND", b""))


def pq_code(nits: float) -> int:
    """Quantize absolute luminance using the ST 2084 inverse EOTF."""
    m1, m2 = 2610 / 16384, 2523 / 32
    c1, c2, c3 = 3424 / 4096, 2413 / 128, 2392 / 128
    power = (nits / 10000) ** m1
    return round(65535 * ((c1 + c2 * power) / (1 + c3 * power)) ** m2)


def ktx2(rgba: bytes) -> bytes:
    """Construct a single-level RGBA8 sRGB KTX2 with its basic data descriptor."""
    descriptor = struct.pack("<IHH4B4B8B", 0, 2, 88, 1, 1, 2, 0,
                             0, 0, 0, 0, 4, 0, 0, 0, 0, 0, 0, 0)
    for index, channel in enumerate((0, 1, 2, 15 | 16)):
        descriptor += struct.pack("<HBB4BII", index * 8, 7, channel, 0, 0, 0, 0, 0, 255)
    dfd = struct.pack("<I", len(descriptor) + 4) + descriptor
    offset = 104 + len(dfd)
    header = struct.pack("<13I2Q", 43, 1, SIZE, SIZE, 0, 0, 1, 1, 0,
                         104, len(dfd), 0, 0, 0, 0)
    return (b"\xabKTX 20\xbb\r\n\x1a\n" + header +
            struct.pack("<3Q", offset, len(rgba), len(rgba)) + dfd + rgba)


def astc_blocks(*, hdr: bool = False) -> bytes:
    """Build constant-color 4x4 ASTC blocks with the reserved void-extent encoding."""
    header = b"\x13\xab\xa1\x5c\x04\x04\x01" + b"".join(
        value.to_bytes(3, "little") for value in (SIZE, SIZE, 1))
    blocks = bytearray()
    for y in range(0, SIZE, 4):
        for x in range(0, SIZE, 4):
            index = (y >= SIZE // 2) * 2 + (x >= SIZE // 2)
            if hdr:
                blocks += b"\xfc\xff" + b"\xff" * 6
                blocks += struct.pack("<4e", (0.125, 0.5, 1.0, 4.0)[index],
                                      0.5, 0.25, 1.0)
            else:
                blocks += b"\xfc\xfd" + b"\xff" * 6
                blocks += struct.pack("<4H", *(value * 257 for value in COLORS[index]),
                                      65535)
    return header + blocks


def generate(root: Path, *, full: bool = False) -> dict:
    """Generate baseline images and variants without the production library."""
    import numpy as np
    import tifffile
    from PIL import Image, ImageCms

    cases = []
    rgb = Image.new("RGB", (SIZE, SIZE))
    rgb.putdata([COLORS[(y >= SIZE // 2) * 2 + (x >= SIZE // 2)]
                 for y in range(SIZE) for x in range(SIZE)])
    rgba = rgb.convert("RGBA")
    alpha = rgba.copy()
    alpha.putalpha(Image.frombytes("L", rgb.size, bytes(x * 255 // (SIZE - 1)
                                                        for y in range(SIZE)
                                                        for x in range(SIZE))))
    gray = Image.frombytes("L", rgb.size, bytes(x * 255 // (SIZE - 1)
                                               for y in range(SIZE)
                                                   for x in range(SIZE)))
    mono = Image.frombytes("L", rgb.size, bytes(255 * ((x // 4 + y // 4) % 2)
                                               for y in range(SIZE)
                                                   for x in range(SIZE)))
    frames = [rgb, rgb.transpose(Image.Transpose.FLIP_LEFT_RIGHT),
              rgb.transpose(Image.Transpose.FLIP_TOP_BOTTOM)]

    def add(identity: str, fmt: str, ext: str, data: bytes, pixels: list[bytes],
            generator: str, *, variant: str = "baseline", depth: int = 8,
            has_alpha: bool = False, dynamic_range: str = "SDR",
                color: str = "sRGB (assumed unless tagged)",
            transfer: str = "sRGB", layout: str = "RGBA8", max_error: float = 0,
            mean_error: float = 0, pages: bool = False, timing: list[int] | None = None,
            orientation: int = 1, validation: str = "source-pattern",
            size: int = SIZE) -> None:
        """Record encoded data and independent canonical references per selection."""
        refs = []
        for index, payload in enumerate(pixels):
            ref = artifact(root, f"pixels/{identity}-{index}.bin", payload)
            refs.append({"artifact": ref, "layout": layout, "width_px": size,
                         "height_px": size, "image_index": index if pages else 0,
                         "frame_index": 0 if pages else index, "max_error": max_error,
                         "mean_error": mean_error})
        expected = {"width_px": size, "height_px": size, "bit_depth": depth,
                    "has_alpha": has_alpha, "dynamic_range": dynamic_range,
                    "color_space": color, "transfer": transfer,
                        "orientation": orientation,
                    "frame_count": len(pixels) if timing else 1,
                    "image_count": len(pixels) if pages else 1,
                    "frame_durations_ms": timing or []}
        cases.append({"id": identity, "format": fmt, "variant": variant,
                      "source": "generated", "generator": generator,
                      "reference_basis": validation, "expected": expected,
                      "image": artifact(root, f"images/{identity}.{ext}", data),
                      "references": refs})

    with tempfile.TemporaryDirectory(prefix="image-fixtures-") as directory:
        work = Path(directory)
        source = work / "input.png"
        rgb.save(source)

        def pillow(identity: str, fmt: str, ext: str, image, *,
            options: dict | None = None,
                   reference=None, **kwargs) -> None:
            """Encode with Pillow, using the original source pixels as the oracle."""
            path = work / f"{identity}.{ext}"
            image.save(path, **(options or {}))
            expected_images = reference if reference is not None else [image]
            add(identity, fmt, ext, path.read_bytes(),
                [item.convert("RGBA").tobytes() for item in expected_images],
                "Pillow", **kwargs)

        def standard_raster() -> None:
            """Generate standard raster, animation, icon and SDR/HDR PNG cases."""
            pillow("jpeg-baseline", "JPEG", "jpg", rgb, options={"quality": 98,
                "subsampling": 0},
                   max_error=6, mean_error=1.5)
            pillow("jpeg-progressive", "JPEG", "jpg", rgb,
                   options={"quality": 98, "subsampling": 0, "progressive": True},
                   variant="progressive", max_error=6, mean_error=1.5)
            pillow("jpeg-grayscale", "JPEG", "jpg", gray, options={"quality": 98},
                   variant="grayscale", max_error=3, mean_error=1)
            exif = Image.Exif()
            exif[274] = 6
            pillow("jpeg-orientation", "JPEG", "jpg", rgb,
                   options={"quality": 98, "subsampling": 0, "exif": exif},
                   reference=[rgb.transpose(Image.Transpose.ROTATE_270)],
                   variant="EXIF orientation 6 applied", orientation=6, max_error=6,
                       mean_error=1.5)
            cmyk = rgb.convert("CMYK")
            pillow("jpeg-cmyk", "JPEG", "jpg", cmyk, options={"quality": 98},
                   reference=[cmyk.convert("RGB")], variant="CMYK", max_error=6,
                       mean_error=1.5)
            pillow("png-rgb", "PNG", "png", rgb)
            pillow("png-alpha", "PNG", "png", alpha, has_alpha=True,
                variant="alpha ramp")
            pillow("png-indexed", "PNG", "png", rgb.quantize(colors=4),
                variant="indexed", depth=2)
            pillow("png-icc", "PNG", "png", rgb, variant="embedded sRGB ICC",
                   options={"icc_profile": ImageCms.ImageCmsProfile(
                       ImageCms.createProfile("sRGB")).tobytes()})
            ramp = [round(x * 65535 / (SIZE - 1)) for x in range(SIZE)]
            for identity, samples, cicp, dr, color, transfer in (
                ("png-sdr16", ramp, b"", "SDR", "sRGB", "sRGB"),
                ("png-hlg16", ramp, b"\x09\x12\x00\x01", "HDR", "BT.2020", "HLG"),
                ("png-pq16", [pq_code((0, 10, 100, 203, 400, 1000, 2000, 4000)[x // 4])
                              for x in range(SIZE)], b"\x09\x10\x00\x01", "HDR",
                                  "BT.2020", "PQ"),
            ):
                reference = b"".join(struct.pack("<4H", v, v, v, 65535)
                                     for y in range(SIZE) for v in samples)
                add(identity, "PNG", "png", png16(samples, cicp=cicp), [reference],
                    "Python PNG chunk generator", variant="16-bit " + dr, depth=16,
                    dynamic_range=dr, color=color, transfer=transfer, layout="RGBA16LE")
            for identity, fmt, ext in (("apng-frames", "PNG", "png"),
                                       ("gif-frames", "GIF", "gif"),
                                       ("webp-frames", "WebP", "webp")):
                options = {"save_all": True, "append_images": frames[1:],
                           "duration": [100, 200, 300], "loop": 0}
                if fmt == "WebP":
                    options["lossless"] = True
                pillow(identity, fmt, ext, frames[0], options=options, reference=frames,
                       timing=[100, 200, 300], variant="three composited frames")
            pillow("tiff-rgb", "TIFF", "tiff", rgb)
            pillow("tiff-pages", "TIFF", "tiff", frames[0],
                   options={"save_all": True, "append_images": frames[1:]},
                   reference=frames, pages=True, variant="three pages")
            pillow("webp-lossless", "WebP", "webp", alpha, options={"lossless": True,
                "exact": True},
                   has_alpha=True)
            pillow("webp-lossy", "WebP", "webp", rgb, options={"quality": 95},
                   variant="lossy", max_error=128, mean_error=6)
            pillow("gif-static", "GIF", "gif", rgb.quantize(colors=4),
                variant="static palette")
            pillow("bmp-rgb", "BMP", "bmp", rgb)
            pillow("bmp-indexed", "BMP", "bmp", rgb.quantize(colors=4),
                variant="indexed")
            # QOI RGBA literal opcodes avoid dependence on the installed Pillow version.
            for identity, image, channels in (("qoi-rgb", rgb, 3), ("qoi-alpha",
                alpha, 4)):
                raw = image.tobytes()
                data = b"qoif" + struct.pack(">2I2B", SIZE, SIZE, channels, 0)
                opcode = bytes([0xfe if channels == 3 else 0xff])
                data += b"".join(
                    opcode + raw[index:index + channels]
                    for index in range(0, len(raw), channels)
                ) + b"\0" * 7 + b"\1"
                add(identity, "QOI", "qoi", data, [image.convert("RGBA").tobytes()],
                    "Python QOI literal encoder", has_alpha=channels == 4)
            pillow("tga-rgb", "TGA", "tga", rgb)
            pillow("tga-rle-alpha", "TGA", "tga", alpha,
                options={"compression": "tga_rle"},
                   has_alpha=True, variant="RLE alpha")
            pillow("ico-png", "ICO", "ico", rgba, options={"sizes": [(32, 32)]},
                has_alpha=True)
            # ICNS supports multiple fixed representation sizes; use a single icp5 PNG.
            png = work / "icns.png"
            rgba.save(png)
            data = png.read_bytes()
            chunk = b"icp5" + struct.pack(">I", len(data) + 8) + data
            add("icns-png", "ICNS", "icns", b"icns" + struct.pack(">I",
                len(chunk) + 8) + chunk,
                [rgba.tobytes()], "Python ICNS container with Pillow PNG",
                    has_alpha=True)

        standard_raster()

        def modern_raster() -> None:
            """Generate AVIF, HEIF, JPEG XL and layered-document composites."""
            gain_jpeg, gain_pixels = make_gain_map(SIZE)
            add("ultra-hdr-gain-map", "Ultra HDR JPEG", "jpg", gain_jpeg, [gain_pixels],
                "Python XMP/MPF with Pillow JPEG", dynamic_range="HDR",
                color="linear sRGB (assumed)",
                    transfer="gain map to linear at 4x headroom",
                layout="RGBF32LE", max_error=0.03, mean_error=0.01,
                validation="analytic reconstruction; gain-map decoder pending")
            pillow("avif-alpha", "AVIF", "avif", alpha,
                   options={"quality": 100, "subsampling": "4:4:4"},
                   has_alpha=True, variant="alpha", max_error=10, mean_error=2)
            pillow("avif-sdr", "AVIF", "avif", rgb, options={"quality": 100,
                "subsampling": "4:4:4"},
                   max_error=10, mean_error=2)
            for identity, ext, fmt, cmd in (
                ("heif-uncompressed", "heif", "HEIF", ["heif-enc", "-U", "--no-alpha"]),
                ("jxl-lossless", "jxl", "JPEG XL", ["ffmpeg", "-v", "error", "-y", "-i",
                  str(source), "-c:v", "libjxl", "-distance", "0", "-frames:v", "1"]),
                ("psd-composite", "psd", "PSD", ["magick", str(source),
                    "-colorspace", "sRGB",
                                                 "-type", "TrueColor"]),
                ("psb-composite", "psb", "PSB", ["magick", str(source),
                    "-colorspace", "sRGB",
                                                 "-type", "TrueColor"]),
            ):
                output = work / f"{identity}.{ext}"
                command = cmd + ([str(source), "-o", str(output)] if fmt == "HEIF"
                                 else [str(output)])
                run(command)
                add(identity, fmt, ext, output.read_bytes(), [rgba.tobytes()], cmd[0],
                    max_error=0, mean_error=0)

        modern_raster()

        def precision_and_textures() -> None:
            """Generate floating-point images and 2D texture representations."""
            float_rgb = [( (0.125, 0.5, 1.0, 4.0)[(y >= SIZE//2)*2 + (x >= SIZE//2)],
                           0.5, 0.25) for y in range(SIZE) for x in range(SIZE)]
            float_ref = b"".join(struct.pack("<3f", *pixel) for pixel in float_rgb)
            float_options = dict(depth=32, dynamic_range="HDR",
                color="linear sRGB (assumed)",
                                 transfer="linear", layout="RGBF32LE")
            for endian, scale in (("<", "-1.0"), (">", "1.0")):
                flipped = [pixel for y in reversed(range(SIZE))
                           for pixel in float_rgb[y*SIZE:(y+1)*SIZE]]
                data = f"PF\n{SIZE} {SIZE}\n{scale}\n".encode()
                data += b"".join(struct.pack(endian + "3f",
                    *pixel) for pixel in flipped)
                add("pfm-le" if endian == "<" else "pfm-be", "PFM", "pfm", data,
                    [float_ref],
                    "Python PFM", variant="little endian"
                        if endian == "<" else "big endian",
                    **float_options)
            # FFmpeg EXR receives planar float RGB, not a PFM input.
            raw = work / "hdr.gbrf32le"
            raw.write_bytes(b"".join(struct.pack("<f", pixel[channel])
                                     for channel in (1, 2, 0) for pixel in float_rgb))
            output = work / "hdr.exr"
            run(["ffmpeg", "-v", "error", "-y", "-f", "rawvideo", "-pixel_format",
                "gbrpf32le",
                 "-video_size", f"{SIZE}x{SIZE}", "-i", str(raw), "-frames:v", "1",
                     "-c:v", "exr",
                 str(output)])
            add("exr-float", "OpenEXR", "exr", output.read_bytes(), [float_ref],
                "FFmpeg EXR",
                **float_options)
            # RGBE scanline RLE uses literal channel runs. All values are powers of two.
            data = (f"#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n"
                    f"-Y {SIZE} +X {SIZE}\n").encode()
            for y in range(SIZE):
                encoded = []
                for pixel in float_rgb[y*SIZE:(y+1)*SIZE]:
                    mantissa, exponent = math.frexp(max(pixel))
                    factor = mantissa * 256 / max(pixel)
                    encoded.append((*[int(value * factor) for value in pixel],
                        exponent + 128))
                data += bytes((2, 2, 0, SIZE))
                data += b"".join(bytes([SIZE]) + bytes(p[channel] for p in encoded)
                                 for channel in range(4))
            add("radiance-rgbe", "Radiance HDR", "hdr", data, [float_ref],
                "Python RGBE scanlines",
                **{**float_options, "depth": 8})
            output = work / "hdr.tiff"
            tifffile.imwrite(output, np.array(float_rgb,
                dtype=np.float32).reshape(SIZE, SIZE, 3),
                             photometric="rgb", metadata=None)
            add("tiff-float", "TIFF", "tiff", output.read_bytes(), [float_ref],
                "tifffile",
                variant="float RGB", **float_options)
            pillow("dds-rgba", "DDS", "dds", rgba, has_alpha=True)
            pillow("dds-bc1", "DDS", "dds", rgb, options={"pixel_format": "DXT1"},
                   variant="BC1", max_error=8, mean_error=3)
            data = rgba.tobytes()
            # Declare top-down row orientation in the KTX1 metadata.
            key = b"KTXorientation\0S=r,T=d\0"
            kv = struct.pack("<I", len(key)) + key + b"\0" * (-len(key) % 4)
            header = struct.pack("<13I", 0x04030201, 0x1401, 1, 0x1908, 0x8c43, 0x1908,
                                 SIZE, SIZE, 0, 0, 1, 1, len(kv))
            add("ktx-rgba", "KTX", "ktx", b"\xabKTX 11\xbb\r\n\x1a\n" + header + kv +
                struct.pack("<I", len(data)) + data, [data], "Python KTX1",
                    has_alpha=True,
                validation="source-pattern; independent KTX validator pending")
            add("ktx2-rgba", "KTX2", "ktx2", ktx2(data), [data], "Python KTX2 DFD",
                has_alpha=True,
                validation="source-pattern; independent KTX validator pending")
            add("astc-ldr", "ASTC", "astc", astc_blocks(), [data],
                "Python ASTC void extent",
                has_alpha=True,
                validation="source-pattern; independent ASTC validator pending")
            float_alpha = b"".join(struct.pack("<4f", *pixel,
                1.0) for pixel in float_rgb)
            add("astc-hdr", "ASTC", "astc", astc_blocks(hdr=True), [float_alpha],
                "Python ASTC FP16 void extent", has_alpha=True,
                    variant="HDR constant blocks",
                validation="source-pattern; independent ASTC validator pending",
                **{**float_options, "depth": 16, "layout": "RGBAF32LE"})

        precision_and_textures()

        def legacy_and_vector() -> None:
            """Generate portable bitmaps, legacy rasters and vector fixtures."""
            data = rgba.tobytes()
            mono_bits = b"".join(bytes([sum((mono.getpixel((x+bit, y)) == 0) << (7-bit)
                                            for bit in range(8))])
                                 for y in range(SIZE) for x in range(0, SIZE, 8))
            for magic in ("P1", "P4"):
                payload = ("\n".join(" ".join(str(int(mono.getpixel((x,y)) == 0))
                           for x in range(SIZE)) for y in range(SIZE)).encode() + b"\n"
                           if magic == "P1" else mono_bits)
                add("pbm-" + magic.lower(), "PBM", "pbm",
                    f"{magic}\n{SIZE} {SIZE}\n".encode() +
                    payload, [mono.convert("RGBA").tobytes()], "Python Netpbm",
                        depth=1, variant=magic)
            for fmt, image, ascii_magic, binary_magic in (("PGM", gray, "P2", "P5"),
                                                           ("PPM", rgb, "P3", "P6")):
                for magic in (ascii_magic, binary_magic):
                    payload = (" ".join(map(str, image.tobytes())).encode() + b"\n"
                               if magic == ascii_magic else image.tobytes())
                    add(fmt.lower()+"-"+magic.lower(), fmt, fmt.lower(),
                        f"{magic}\n{SIZE} {SIZE}\n255\n".encode() + payload,
                        [image.convert("RGBA").tobytes()], "Python Netpbm",
                            variant=magic)
            add("pam-alpha", "PAM", "pam", f"P7\nWIDTH {SIZE}\nHEIGHT {SIZE}\nDEPTH 4\n"
                "MAXVAL 255\nTUPLTYPE RGB_ALPHA\nENDHDR\n".encode() + alpha.tobytes(),
                [alpha.tobytes()], "Python PAM", has_alpha=True)
            pillow("pcx-rgb", "PCX", "pcx", rgb)
            pillow("pcx-indexed", "PCX", "pcx", rgb.quantize(colors=4),
                variant="indexed")
            pillow("xbm-mono", "XBM", "xbm", mono.convert("1"), depth=1)
            xpm = ["/* XPM */", "static char *fixture[] = {", f'"{SIZE} {SIZE} 4 1",']
            xpm += [f'"{chr(97+i)} c #{r:02x}{g:02x}{b:02x}",' for i, (r,g,
                b) in enumerate(COLORS)]
            xpm += ['"' + ''.join(chr(97+(y>=SIZE//2)*2+(x>=SIZE//2))
                for x in range(SIZE)) +
                    ('",' if y < SIZE-1 else '"};') for y in range(SIZE)]
            add("xpm-indexed", "XPM", "xpm", ("\n".join(xpm)+"\n").encode(), [data],
                "Python XPM")
            # WBMP type zero uses zero for black and one for white.
            add("wbmp-mono", "WBMP", "wbmp", bytes((0, 0, SIZE, SIZE)) +
                bytes(value ^ 255 for value in mono_bits),
                    [mono.convert("RGBA").tobytes()],
                "Python WBMP", depth=1)
            ff = b"".join(struct.pack(">H", value*257) for value in alpha.tobytes())
            ff_ref = b"".join(struct.pack("<H", value*257) for value in alpha.tobytes())
            add("farbfeld-alpha", "Farbfeld", "ff", b"farbfeld" + struct.pack(">2I",
                SIZE, SIZE) + ff,
                [ff_ref], "Python Farbfeld", depth=16, has_alpha=True,
                    layout="RGBA16LE")
            pillow("jp2-lossless", "JPEG 2000", "jp2", rgb)
            pillow("j2k-lossless", "J2K", "j2k", rgb, options={"no_jp2": True})
            svg = ('<svg xmlns="http://www.w3.org/2000/svg" '
                   f'width="{SIZE}" height="{SIZE}">')
            for index, (r,g,b) in enumerate(COLORS):
                svg += (f'<rect x="{index % 2 * 16}" y="{index // 2 * 16}" '
                        'width="16" height="16" '
                        f'fill="#{r:02x}{g:02x}{b:02x}"/>')
            svg = (svg + "</svg>\n").encode()
            add("svg-rectangles", "SVG", "svg", svg, [data], "Python SVG")
            add("svgz-rectangles", "SVGZ", "svgz", gzip.compress(svg, mtime=0),
                [data], "Python gzip")

        legacy_and_vector()
        raw_path = work / "synthetic.dng"
        make_dng(raw_path)
        add("raw-synthetic-dng", "Camera RAW", "dng", raw_path.read_bytes(),
            [develop_dng(raw_path)], "tifffile and independent LibRaw", depth=16,
            color="sRGB after LibRaw development", transfer="LibRaw output gamma",
            size=RAW_SIZE, variant="synthetic Bayer CFA; 12-bit white level in uint16",
            validation="independent LibRaw bilinear, no auto-brightening")
    catalog = {"version": 1, "formats": list(FORMATS), "cases": cases,
               "missing_baselines": {},
               "pending_requirements": {
                   "real-camera-raw":
                       "Acquire licensed real-camera samples and model coverage",
                   "hevc-heif":
                       "HEVC encoder unavailable; HEIF uses an uncompressed item",
                   "independent-texture-and-gain-map":
                       "KTX/ASTC and HDR gain reconstruction validators pending"
               }}
    from variant_fixtures import raster_variants, float_variants
    from modern_fixtures import generate_modern
    from color_fixtures import generate_color
    from viewing_fixtures import generate_viewing

    raster_variants(root, catalog)
    float_variants(root, catalog)
    generate_modern(root, catalog, full=full)
    generate_color(root, catalog)
    generate_viewing(root, catalog, full=full)
    for case in catalog["cases"]:
        if case["id"] in {"png-pq16", "png-hlg16"}:
            case["expected"]["cicp"] = [9, 16 if case["id"] == "png-pq16" else 18, 0, 1]
        if case["id"] == "png-icc":
            with Image.open(root / case["image"]["path"]) as image:
                case["expected"]["icc_sha256"] = digest(image.info["icc_profile"])
        if case["expected"]["frame_count"] > 1 and case["format"] in {"GIF", "PNG", "WebP"}:
            with Image.open(root / case["image"]["path"]) as image:
                case["expected"]["loop_count"] = image.info["loop"]
        if case["format"] in {"KTX", "KTX2", "ASTC", "Ultra HDR JPEG"}:
            case["reference_basis"] = (case["reference_basis"].split(";")[0] +
                                       "; independent comparison required")
    catalog["pending_requirements"] = {
        "external-reference-assets": "Acquire and integrate reviewed independent reference files",
        "independent-validation": "Run fresh independent validation before qualification",
    }
    if not full:
        catalog["pending_requirements"]["target-generated-variants"] = (
            "Run --full for HEVC, HDR KTX2, JXL animation and odd ASTC")
    (root / "catalog.json").write_text(json.dumps(catalog, indent=2) + "\n",
        encoding="utf-8")
    verify_catalog(root / "catalog.json")
    return catalog



def complete_existing(source: Path, root: Path) -> dict:
    """Copy a verified corpus and generate only missing target variants in the copy."""
    from fixture_qualification import REQUIRED_CASES, check_required_contract
    from modern_fixtures import generate_modern
    from viewing_fixtures import generate_viewing
    from encoded_identity import verify_required_variant

    catalog = verify_catalog(source)
    if root.resolve().is_relative_to(source.parent.resolve()):
        raise ValueError("Completed corpus must be outside the original corpus")
    shutil.copytree(source.parent, root, dirs_exist_ok=True)
    # Work on the copy. Existing source-pattern references must never be regenerated.
    generate_modern(root, catalog, full=True, target_only=True)
    generate_viewing(root, catalog, full=True, target_only=True)
    if REQUIRED_CASES - {case["id"] for case in catalog["cases"]}:
        raise ValueError("Required target variants remain missing")
    for case in catalog["cases"]:
        check_required_contract(case)
        verify_required_variant(root / case["image"]["path"], case)
    catalog["pending_requirements"].pop("target-generated-variants", None)
    path = root / "catalog.json"
    path.write_text(json.dumps(catalog, indent=2) + "\n", encoding="utf-8")
    return verify_catalog(path)

def main() -> int:
    """Generate into a new destination and remove partial output on failure."""
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("--full", action="store_true",
                        help="Require HEVC, KTX, JPEG XL and ASTC generation tools")
    parser.add_argument("--complete-from", type=Path,
                        help="Copy a frozen catalog and generate only missing target variants")
    args = parser.parse_args()
    try:
        args.output.mkdir(parents=True, exist_ok=False)
    except OSError as error:
        parser.exit(1, f"Cannot create new fixture directory: {error}\n")
    try:
        catalog = (complete_existing(args.complete_from.resolve(), args.output)
                   if args.complete_from else generate(args.output, full=args.full))
    except (OSError, ValueError, ImportError, subprocess.TimeoutExpired) as error:
        shutil.rmtree(args.output)
        parser.exit(1, f"Fixture generation failed: {error}\n")
    print(f"Generated {len(catalog['cases'])} cases; "
          f"gaps: {catalog['missing_baselines']}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
