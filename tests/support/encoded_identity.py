"""Verify trusted fixture container identity before decoding, without using extensions."""

import gzip
import struct
import xml.etree.ElementTree as ET
import zlib
from pathlib import Path

# These signatures distinguish the representations sharing a decoder.
SIGNATURES = {
    "PNG": (b"\x89PNG\r\n\x1a\n",), "TIFF": (b"II*\0", b"MM\0*", b"II+\0", b"MM\0+"),
    "QOI": (b"qoif",), "ICO": (b"\0\0\x01\0",), "ICNS": (b"icns",),
    "JPEG XL": (b"\xff\x0a", b"\0\0\0\x0cJXL \r\n\x87\n"),
    "OpenEXR": (b"\x76\x2f\x31\x01",), "Radiance HDR": (b"#?RADIANCE\n", b"#?RGBE\n"),
    "PFM": (b"PF\n", b"Pf\n"), "DDS": (b"DDS ",),
    "KTX": (b"\xabKTX 11\xbb\r\n\x1a\n",), "KTX2": (b"\xabKTX 20\xbb\r\n\x1a\n",),
    "ASTC": (b"\x13\xab\xa1\x5c",), "PBM": (b"P1", b"P4"),
    "PGM": (b"P2", b"P5"), "PPM": (b"P3", b"P6"), "PAM": (b"P7\n",),
    "Farbfeld": (b"farbfeld",), "JPEG 2000": (b"\0\0\0\x0cjP  \r\n\x87\n",),
    "J2K": (b"\xff\x4f\xff\x51",), "PSD": (b"8BPS\0\x01",), "PSB": (b"8BPS\0\x02",),
}
PILLOW_FORMATS = {"JPEG": "JPEG", "PNG": "PNG", "WebP": "WEBP",
                  "GIF": "GIF", "BMP": "BMP", "QOI": "QOI", "TGA": "TGA",
                  "ICO": "ICO", "ICNS": "ICNS", "AVIF": "AVIF", "PCX": "PCX",
                  "XBM": "XBM", "XPM": "XPM"}

# These are fixture-only requirements, not properties that ImageView must expose.
REQUIRED_ENCODED_PROPERTIES = {
    "psd-layered": {"layer_count": 2},
    "psb-layered": {"layer_count": 2},
    "ktx2-zlib": {"supercompression_scheme": 3},
    "dds-bc3-alpha": {"compression": "BC3"},
    "png-interlaced": {"interlace_method": 1},
}


def is_wbmp(path: Path, header: bytes) -> bool:
    """Validate type-zero WBMP geometry and exact monochrome payload length."""
    if not header.startswith(b"\0\0"):
        return False
    offset = 2
    dimensions = []
    for _ in range(2):
        value = 0
        for _ in range(5):
            if offset >= len(header):
                return False
            byte = header[offset]
            offset += 1
            value = (value << 7) | (byte & 127)
            if not byte & 128:
                break
        else:
            return False
        dimensions.append(value)
    width, height = dimensions
    return width > 0 and height > 0 and path.stat().st_size == offset + (width + 7) // 8 * height


def verify_format(path: Path, family: str) -> str:
    """Require content evidence for the declared format; decoder success is also required."""
    with path.open("rb") as stream:
        header = stream.read(4096)
    matches = False
    if family in {"AVIF", "HEIF"}:
        size = struct.unpack_from(">I", header)[0] if len(header) >= 16 else 0
        if 16 <= size <= len(header) and size % 4 == 0 and header[4:8] == b"ftyp":
            brands = {header[8:12]} | {header[i:i + 4] for i in range(16, size, 4)}
            avif = bool(brands & {b"avif", b"avis"})
            matches = avif if family == "AVIF" else (
                not avif and bool(brands & {b"mif1", b"mif2", b"heic", b"heix", b"msf1"}))
    elif family in {"JPEG", "Ultra HDR JPEG"}:
        # The approved gain-map fixture uses MPF and XMP; ordinary JPEG must not be it.
        gain_map = b"MPF\0" in header and b'Item:Semantic="GainMap"' in header
        matches = header.startswith(b"\xff\xd8\xff") and (
            gain_map == (family == "Ultra HDR JPEG"))
    elif family in {"SVG", "SVGZ"}:
        compressed = header.startswith(b"\x1f\x8b")
        if compressed == (family == "SVGZ"):
            opener = gzip.open if compressed else open
            with opener(path, "rb") as stream:
                data = stream.read(4 * 1024 * 1024 + 1)
            if len(data) <= 4 * 1024 * 1024:
                try:
                    matches = ET.fromstring(data).tag in {"svg", "{http://www.w3.org/2000/svg}svg"}
                except ET.ParseError as error:
                    raise ValueError("Invalid SVG fixture") from error
    elif family in SIGNATURES:
        matches = header.startswith(SIGNATURES[family])
        if family in {"PBM", "PGM", "PPM"}:
            matches = matches and header[2:3] in (b" ", b"\n", b"\r", b"\t")
    elif family == "WBMP":
        matches = is_wbmp(path, header)
    elif family == "Camera RAW":
        # LibRaw's raw unpack and development is the identity evidence for these
        # heterogeneous containers. A TIFF signature alone cannot identify RAW.
        return family
    elif family in PILLOW_FORMATS:
        matches = True  # Confirmed by Pillow below, not the filename.
    if matches and family in PILLOW_FORMATS:
        from PIL import Image

        with Image.open(path) as image:
            matches = image.format == PILLOW_FORMATS[family]
    if not matches:
        raise ValueError(f"Encoded format differs from declared {family}: {path.name}")
    return family


def stored_layer_count(data: bytes, family: str) -> int:
    """Read the signed layer count from the baseline 8-bit PSD/PSB layer info."""
    version = 1 if family == "PSD" else 2
    if len(data) < 26 or data[:6] != b"8BPS" + struct.pack(">H", version):
        raise ValueError("Invalid layered document header")
    # Color-mode data and image resources have 32-bit lengths in both formats.
    position = 26
    for _ in range(2):
        if position + 4 > len(data):
            raise ValueError("Truncated layered document section")
        position += 4 + struct.unpack_from(">I", data, position)[0]
    length_code = ">I" if version == 1 else ">Q"
    length_size = struct.calcsize(length_code)
    if position + length_size > len(data):
        raise ValueError("Missing layer and mask section")
    section_size = struct.unpack_from(length_code, data, position)[0]
    position += length_size
    end = position + section_size
    if end > len(data):
        raise ValueError("Truncated layer and mask section")
    if section_size == 0:
        return 0
    if position + length_size > end:
        raise ValueError("Missing layer information length")
    info_size = struct.unpack_from(length_code, data, position)[0]
    position += length_size
    if position + info_size > end or info_size == 1:
        raise ValueError("Invalid layer information length")
    if info_size == 0:
        return 0
    # A negative count indicates merged transparency, not a negative layer count.
    return abs(struct.unpack_from(">h", data, position)[0])


def verify_required_variant(path: Path, case: dict) -> dict:
    """Observe and require the specific encoded representation of a mandatory case."""
    required = REQUIRED_ENCODED_PROPERTIES.get(case["id"])
    if required is None:
        return {}
    family = case["format"]
    data = path.read_bytes()
    if "layer_count" in required and family in {"PSD", "PSB"}:
        observed = {"layer_count": stored_layer_count(data, family)}
    elif "supercompression_scheme" in required and family == "KTX2":
        if len(data) < 80 or not data.startswith(SIGNATURES["KTX2"]):
            raise ValueError("Invalid KTX2 header")
        observed = {"supercompression_scheme": struct.unpack_from("<I", data, 44)[0]}
    elif "compression" in required and family == "DDS":
        if (len(data) < 128 or not data.startswith(b"DDS ") or
                struct.unpack_from("<I", data, 4)[0] != 124 or
                struct.unpack_from("<I", data, 76)[0] != 32):
            raise ValueError("Invalid DDS header")
        fourcc = data[84:88]
        bc3 = bool(struct.unpack_from("<I", data, 80)[0] & 4) and (
            fourcc == b"DXT5" or (fourcc == b"DX10" and len(data) >= 148 and
                                 struct.unpack_from("<I", data, 128)[0] in (77, 78)))
        observed = {"compression": "BC3" if bc3 else "other"}
    elif "interlace_method" in required and family == "PNG":
        if (len(data) < 33 or not data.startswith(SIGNATURES["PNG"]) or
                data[8:16] != b"\0\0\0\x0dIHDR" or
                zlib.crc32(data[12:29]) != struct.unpack_from(">I", data, 29)[0]):
            raise ValueError("Invalid PNG IHDR")
        observed = {"interlace_method": data[28]}
    else:
        raise ValueError(
            f"Mandatory encoded variant has incorrect family: {case['id']}")
    if observed != required:
        raise ValueError(f"Mandatory encoded variant differs: {case['id']}: "
                         f"{observed} != {required}")
    return observed
