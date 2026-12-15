"""Regenerate the small Priority 4 supplemental inputs and decoded SDR oracles."""

import json
import struct
from pathlib import Path

import numpy as np
import tifffile
from PIL import Image, ImageOps


ROOT = Path(__file__).resolve().parents[1] / "fixtures"


def make_lossy_oracles(output: Path) -> None:
    """Decode existing JPEG and lossy WebP with Pillow, including EXIF orientation."""
    cases = json.loads((ROOT / "catalog.json").read_text())["cases"]
    for case in cases:
        if case["format"] == "JPEG" or case["id"] == "webp-lossy":
            with Image.open(ROOT / case["image"]["path"]) as image:
                pixels = ImageOps.exif_transpose(image).convert("RGBA").tobytes()
            (output / f"{case['id']}.rgba").write_bytes(pixels)


def make_tiffs(output: Path) -> None:
    """Encode nonquantized palette entries, inverted gray and associated alpha TIFF."""
    colors = np.zeros((3, 256), dtype=np.uint16)
    colors[:, :4] = [[1, 2, 32768, 32769], [1000, 2000, 3000, 4000], [65535, 0, 12345, 54321]]
    tifffile.imwrite(output / "palette.tiff", np.array([[0, 1], [2, 3]], dtype=np.uint8),
                     photometric="palette", colormap=colors, metadata=None)
    tifffile.imwrite(output / "gray.tiff", np.array([[0, 17], [128, 255]], dtype=np.uint8),
                     photometric="miniswhite", metadata=None)
    pixels = np.array([[[64, 32, 16, 128], [0, 0, 0, 0]],
                       [[255, 100, 12, 255], [32, 16, 8, 64]]], dtype=np.uint8)
    tifffile.imwrite(output / "associated.tiff", pixels, photometric="rgb",
                     extrasamples=["ASSOCALPHA"], metadata=None)
    (output / "palette.rgba16").write_bytes(struct.pack(
        "<16H", 1, 1000, 65535, 65535, 2, 2000, 0, 65535,
        32768, 3000, 12345, 65535, 32769, 4000, 54321, 65535))


def make_webp_and_gif(output: Path) -> None:
    """Encode nonsquare EXIF rotation and all four interlaced GIF row passes."""
    image = Image.new("RGB", (3, 2))
    image.putdata([(255, 0, 0), (0, 255, 0), (0, 0, 255),
                   (10, 20, 30), (40, 50, 60), (70, 80, 90)])
    exif = Image.Exif()
    exif[274] = 6
    image.save(output / "orientation.webp", lossless=True, exif=exif)
    image = Image.new("P", (16, 16))
    image.putpalette([v for i in range(256) for v in (i, 255 - i, (i * 3) % 256)])
    image.putdata(list(range(256)))
    path = output / "interlaced.gif"
    image.save(path, interlace=True, optimize=False)
    data = path.read_bytes()
    descriptor = 13 + 3 * (2 ** ((data[10] & 7) + 1))
    if data[descriptor] != 44 or not data[descriptor + 9] & 64:
        raise ValueError("Pillow did not encode the requested GIF interlace")


def make_bmp_and_tga(output: Path) -> None:
    """Construct packed 10-bit BMP and TGA 2.0 premultiplied pixels directly."""
    masks = struct.pack("<3I", 0x3FF00000, 0xFFC00, 0x3FF)
    pixels = struct.pack("<2I", (1 << 20) | (512 << 10) | 1023, (2 << 20) | (513 << 10))
    dib = struct.pack("<IiiHHIIiiII", 40, 2, 1, 1, 32, 3, len(pixels), 0, 0, 0, 0)
    offset = 14 + len(dib) + len(masks)
    header = struct.pack("<2sIHHI", b"BM", offset + len(pixels), 0, 0, offset)
    (output / "precision.bmp").write_bytes(header + dib + masks + pixels)
    values = (1, 512, 1023, 1023, 2, 513, 0, 1023)
    (output / "precision.rgba16").write_bytes(struct.pack(
        "<8H", *((value * 65535 + 511) // 1023 for value in values)))
    header = struct.pack("<BBBHHBHHHHBB", 0, 0, 2, 0, 0, 0, 0, 0, 2, 2, 32, 40)
    pixels = bytes((16, 32, 64, 128, 0, 0, 0, 0, 12, 100, 255, 255, 8, 16, 32, 64))
    extension = bytearray(495)
    struct.pack_into("<H", extension, 0, 495)
    extension[494] = 4
    footer = struct.pack("<2I", len(header) + len(pixels), 0) + b"TRUEVISION-XFILE.\0"
    (output / "premultiplied.tga").write_bytes(header + pixels + extension + footer)
    (output / "premultiplied.rgba").write_bytes(bytes((
        128, 64, 32, 128, 0, 0, 0, 0, 255, 100, 12, 255, 128, 64, 32, 64)))


def main() -> None:
    """Regenerate the supplemental test data; the frozen catalog is untouched."""
    output = ROOT / "raster"
    output.mkdir(exist_ok=True)
    make_lossy_oracles(output)
    make_tiffs(output)
    make_webp_and_gif(output)
    make_bmp_and_tga(output)


if __name__ == "__main__":
    main()
