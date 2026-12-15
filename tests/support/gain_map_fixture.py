"""Construct a small, analytically predictable Ultra HDR v1 test-only container."""

import io
import struct

# Android Ultra HDR v1.1: XMP directory, secondary JPEG and CIPA MPF index.
XMP_PREFIX = b"http://ns.adobe.com/xap/1.0/\0"
HDR_NAMESPACE = "http://ns.adobe.com/hdr-gain-map/1.0/"


def segment(marker: int, payload: bytes) -> bytes:
    """Wrap one JPEG application payload with its big-endian segment length."""
    return bytes((255, marker)) + struct.pack(">H", len(payload) + 2) + payload


def xmp(description: str) -> bytes:
    """Encode an RDF description inside the standard JPEG XMP application segment."""
    packet = ('<x:xmpmeta xmlns:x="adobe:ns:meta/">'
              '<rdf:RDF xmlns:rdf="http://www.w3.org/1999/02/22-rdf-syntax-ns#">'
              + description + '</rdf:RDF></x:xmpmeta>')
    return segment(225, XMP_PREFIX + packet.encode("utf-8"))


def mpf(primary_size: int, secondary_size: int, secondary_offset: int) -> bytes:
    """Index two JPEG streams with offsets relative to the embedded TIFF header."""
    tiff = b"MM\x00\x2a\x00\x00\x00\x08" + struct.pack(">H", 3)
    tiff += struct.pack(">HHI4s", 0xb000, 7, 4, b"0100")
    tiff += struct.pack(">HHII", 0xb001, 4, 1, 2)
    tiff += struct.pack(">HHII", 0xb002, 7, 32, 50)
    tiff += struct.pack(">I", 0)
    tiff += struct.pack(">IIIHH", 0x20030000, primary_size, 0, 0, 0)
    tiff += struct.pack(">IIIHH", 0, secondary_size, secondary_offset, 0, 0)
    return segment(226, b"MPF\0" + tiff)


def make_gain_map(size: int, height: int | None = None,
                  orientation: int = 1) -> tuple[bytes, bytes]:
    """Return an SDR JPEG plus gain map and a full-headroom linear HDR oracle.

    The constant 192 sRGB base and maximum gain of two stops give a known
    reconstructed luminance above reference white. Optional height and EXIF
    orientation exercise nonsquare presentation without changing the gain.
    This is a specification-based
    synthetic fixture; an independent gain-map decoder must still qualify it.
    """
    from PIL import Image

    height = size if height is None else height
    base = io.BytesIO()
    gain = io.BytesIO()
    options = {"quality": 100}
    if orientation != 1:
        exif = Image.Exif()
        exif[274] = orientation
        options["exif"] = exif
    Image.new("RGB", (size, height), (192, 192, 192)).save(base, "JPEG", **options)
    Image.new("L", (size // 4, height // 4), 255).save(gain, "JPEG", quality=100)
    metadata = xmp(
        f'<rdf:Description rdf:about="" xmlns:hdrgm="{HDR_NAMESPACE}" '
        'hdrgm:Version="1.0" hdrgm:GainMapMin="0" hdrgm:GainMapMax="2" '
        'hdrgm:Gamma="1" hdrgm:OffsetSDR="0" hdrgm:OffsetHDR="0" '
        'hdrgm:HDRCapacityMin="0" hdrgm:HDRCapacityMax="2" '
        'hdrgm:BaseRenditionIsHDR="False"/>')
    secondary = gain.getvalue()[:2] + metadata + gain.getvalue()[2:]
    directory = xmp(
        f'<rdf:Description rdf:about="" xmlns:hdrgm="{HDR_NAMESPACE}" '
        'xmlns:Container="http://ns.google.com/photos/1.0/container/" '
        'xmlns:Item="http://ns.google.com/photos/1.0/container/item/" '
        'hdrgm:Version="1.0">'
        '<Container:Directory><rdf:Seq>'
        '<rdf:li rdf:parseType="Resource"><Container:Item Item:Semantic="Primary" '
        'Item:Mime="image/jpeg"/></rdf:li>'
        '<rdf:li rdf:parseType="Resource"><Container:Item Item:Semantic="GainMap" '
        f'Item:Mime="image/jpeg" Item:Length="{len(secondary)}"/></rdf:li>'
        '</rdf:Seq></Container:Directory></rdf:Description>')
    primary_size = len(base.getvalue()) + len(directory) + len(mpf(0, 0, 0))
    tiff_offset = 2 + len(directory) + 8
    index = mpf(primary_size, len(secondary), primary_size - tiff_offset)
    primary = base.getvalue()[:2] + directory + index + base.getvalue()[2:]
    linear = ((192 / 255 + 0.055) / 1.055) ** 2.4 * 4
    return primary + secondary, struct.pack("<3f", linear, linear, linear) * size * height
