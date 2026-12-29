"""Check color-managed source decoding and HDR metadata against compact oracles."""

import io
import json
import math
import struct
import subprocess
import sys
import tempfile
import zlib
from pathlib import Path

from test_decode_worker import invoke


def png_chunk(name: bytes, payload: bytes) -> bytes:
    """Construct a PNG chunk with a valid CRC for metadata probes."""
    return struct.pack('>I', len(payload)) + name + payload + struct.pack('>I', zlib.crc32(name + payload))


def encode(sample: float) -> int:
    """Encode a clipped linear channel for comparison with the existing SDR oracle."""
    sample = min(1, max(0, sample))
    return round(255 * (12.92 * sample if sample <= 0.0031308 else 1.055 * sample ** (1 / 2.4) - 0.055))


def embedded_profile(png: bytes) -> bytes:
    """Extract the frozen test PNG's independent embedded profile."""
    offset = 8
    while offset + 12 <= len(png):
        size, kind = struct.unpack_from('>I4s', png, offset)
        payload = png[offset + 8:offset + 8 + size]
        if kind == b'iCCP':
            compressed = payload.split(b'\0', 1)[1]
            assert compressed[0] == 0
            return zlib.decompress(compressed[1:])
        offset += size + 12
    raise ValueError('Missing ICC fixture profile')


def bmp_color(profile: bytes | None, bits: int = 24) -> bytes:
    """Construct matching BGR or BGRX V4 calibrated and V5 profiled bitmaps."""
    header_size = 124 if profile is not None else 108
    offset = 14 + header_size
    pixels = (bytes((64, 128, 192, 32, 96, 160, 0, 0)) if bits == 24 else
              bytes((64, 128, 192, 127, 32, 96, 160, 0)))
    profile = profile if profile is not None else b''
    header = bytearray(offset)
    struct.pack_into('<2sIHHI', header, 0, b'BM', offset + len(pixels) + len(profile), 0, 0, offset)
    struct.pack_into('<IiiHHII', header, 14, header_size, 2, 1, 1, bits, 0, len(pixels))
    if profile:
        struct.pack_into('<I', header, 70, 0x4d424544)
        struct.pack_into('<II', header, 126, header_size + len(pixels), len(profile))
    else:
        # sRGB linear-primary XYZ matrix; sums to the D65 white point.
        endpoints = (0.4124564, 0.2126729, 0.0193339, 0.3575761, 0.7151522,
                     0.1191920, 0.1804375, 0.0721750, 0.9503041)
        struct.pack_into('<9i', header, 74, *(round(x * 2**30) for x in endpoints))
        struct.pack_into('<3I', header, 110, 65536, 2 * 65536, 65536)
    return bytes(header) + pixels + profile


def calibrated_tiff() -> bytes:
    """Build a small RGB TIFF with channel-specific transfer-function tables."""
    # All out-of-line values are stored after the directory, before the strip.
    fields = [(256, 4, 1, 2), (257, 4, 1, 1), (258, 3, 3, (8, 8, 8)),
              (259, 3, 1, 1), (262, 3, 1, 2), (273, 4, 1, 0),
              (277, 3, 1, 3), (278, 4, 1, 1), (279, 4, 1, 6),
              (284, 3, 1, 1), (301, 3, 768, tuple(
                  round((index / 255)**exponent * 65535)
                  for exponent in (1, 2, 1) for index in range(256)))]
    result = bytearray(b'II*\0' + struct.pack('<I', 8) + struct.pack('<H', len(fields)))
    data_offset = 8 + 2 + len(fields) * 12 + 4
    extra = bytearray()
    strip_entry = 0
    for tag, kind, count, value in fields:
        result.extend(struct.pack('<HHI', tag, kind, count))
        if tag == 273:
            strip_entry = len(result)
        if count == 1:
            result.extend(struct.pack('<I', value))
        else:
            result.extend(struct.pack('<I', data_offset + len(extra)))
            extra.extend(struct.pack('<' + 'H' * count, *value))
    result.extend(b'\0' * 4)
    struct.pack_into('<I', result, strip_entry, data_offset + len(extra))
    return bytes(result + extra + bytes((192, 128, 64, 160, 96, 32)))


def tga_correction() -> bytes:
    """Construct a TGA correction table with nontrivial full-precision RGB and alpha."""
    header = bytearray(18)
    header[2] = 2
    struct.pack_into('<HHBB', header, 12, 2, 1, 32, 40)
    pixels = bytes((64, 128, 192, 128, 32, 96, 160, 255))
    extension_offset = len(header) + len(pixels)
    extension = bytearray(495)
    struct.pack_into('<H', extension, 0, 495)
    table_offset = extension_offset + len(extension)
    struct.pack_into('<I', extension, 482, table_offset)
    extension[494] = 3
    table = b''.join(struct.pack('<4H', index * 257, index * 257 + (index != 255),
                                  index * 128, index * 257) for index in range(256))
    return bytes(header) + pixels + bytes(extension) + table + (
        struct.pack('<II', extension_offset, 0) + b'TRUEVISION-XFILE.\0')


def verify_calibrated_formats(worker: Path, profile: bytes) -> None:
    """Check newly supported BMP, TIFF and TGA color against analytical pixel values."""
    for identity, encoded, format_id in (
            ('BMP calibrated RGB', bmp_color(None), 5),
            ('TIFF transfer tables', calibrated_tiff(), 2)):
        result = invoke(worker, encoded, 0, raw=True)
        assert struct.unpack('<9I', result[:36]) == (2, 1, 0, format_id, 8, 32, 0, 1, 8)
        expected = [192 / 255, (128 / 255)**2, 64 / 255, 1,
                    160 / 255, (96 / 255)**2, 32 / 255, 1]
        assert max(abs(a - b) for a, b in zip(struct.unpack('=8f', result[60:]), expected,
                                              strict=True)) < 0.001
        print(f'PASS {identity}')
    result = invoke(worker, bmp_color(profile), 0, raw=True)
    assert struct.unpack('<9I', result[:36]) == (2, 1, 0, 5, 8, 32, 0, 1, 8)
    pixels = bytes(round(value * 255) if index % 4 == 3 else encode(value)
                   for index, value in enumerate(struct.unpack('=8f', result[60:])))
    assert max(abs(a - b) for a, b in zip(pixels, (192, 128, 64, 255, 160, 96, 32, 255),
                                          strict=True)) <= 2
    print('PASS BMP embedded ICC')
    # BGRX must reach the same calibrated/ICC conversion, with fully opaque alpha.
    for source_profile in (None, profile):
        assert invoke(worker, bmp_color(source_profile, 32), 0, raw=True) == invoke(
            worker, bmp_color(source_profile), 0, raw=True)
    print('PASS BMP BGRX calibrated and embedded ICC equivalence')
    malformed = bytearray(bmp_color(profile))
    struct.pack_into('<I', malformed, 126, 1)
    invoke(worker, malformed, 3)
    linked = bytearray(bmp_color(profile))
    struct.pack_into('<I', linked, 70, 0x4c494e4b)
    invoke(worker, linked, 2)
    print('PASS BMP invalid ICC and external profile rejection')
    encoded = tga_correction()
    result = invoke(worker, encoded, 0, raw=True)
    assert struct.unpack('<9I', result[:36]) == (2, 1, 1, 7, 8, 16, 0, 1, 13)
    assert struct.unpack('=8H', result[60:]) == (
        192 * 257 + 1, 128 * 128, 64 * 257, 128 * 257,
        160 * 257 + 1, 96 * 128, 32 * 257, 65535)
    malformed = bytearray(encoded)
    struct.pack_into('<I', malformed, 26 + 482, len(encoded) - 27)
    invoke(worker, malformed, 3)
    print('PASS TGA full-precision color correction and truncated table rejection')
    source = (b'#?RADIANCE\nFORMAT=32-bit_rle_rgbe\nEXPOSURE=2\n'
              b'PRIMARIES=0.64 0.33 0.30 0.60 0.15 0.06 0.3127 0.329\n\n-Y 1 +X 1\n'
              + bytes((128, 64, 32, 130)))
    result = invoke(worker, source, 0, raw=True)
    assert max(abs(a - b) for a, b in zip(struct.unpack('=4f', result[60:]), (1, .5, .25, 1),
                                          strict=True)) < 0.001
    print('PASS Radiance calibrated primaries and exposure')


def apple_exif() -> bytes:
    """Generate a bounded TIFF MakerNote with two signed rational headroom fields."""
    maker = (b'Apple iOS\0\0\1MM' + struct.pack('>H', 2) +
             struct.pack('>HHIIHHII', 33, 10, 1, 44, 48, 10, 1, 52) +
             bytes(4) + struct.pack('>iiii', 1, 1, 0, 1))
    return (b'MM' + struct.pack('>HI', 42, 8) +
            struct.pack('>HHHIII', 1, 0x8769, 4, 1, 26, 0) +
            struct.pack('>HHHIII', 1, 0x927c, 7, len(maker), 44, 0) + maker)


def legacy_heif(generator: Path, mode: str) -> bytes:
    """Create a test-only HEIF with an AV1 monochrome auxiliary repurposed as a gain map."""
    source = subprocess.run([str(generator), mode], input=apple_exif(),
                            capture_output=True, check=True, timeout=60).stdout
    end = int.from_bytes(source[:4], 'big')
    source = source[:end].replace(b'avif', b'mif1') + source[end:]
    alpha_type = b'urn:mpeg:mpegB:cicp:systems:auxiliary:alpha'
    apple_type = b'urn:com:apple:photo:2020:aux:hdrgainmap'
    assert source.count(alpha_type) == 1
    return source.replace(alpha_type, apple_type.ljust(len(alpha_type), b'\0'))


def verify_apple_gainmap(worker: Path, generator: Path, consumer: Path | None) -> None:
    """Exercise legacy HEIF decoding with a synthetic tagged auxiliary and corrupt metadata."""
    source = legacy_heif(generator, '--apple')
    result = invoke(worker, source, 0, raw=True)
    assert struct.unpack('<9I', result[:36]) == (4, 2, 0, 10, 8, 32, 1, 1, 8)
    assert struct.unpack('<I', result[56:60])[0] == 3000
    base = ((200 / 255 + 0.055) / 1.055)**2.4
    for index, sample in enumerate(struct.unpack('=32f', result[60:])):
        encoded = (0, 64, 128, 255)[index // 4 % 4] / 255
        gain = encoded / 4.5 if encoded < 0.081 else ((encoded + 0.099) / 1.099)**(1 / 0.45)
        assert abs(sample - (1 if index % 4 == 3 else base * (1 + 7 * gain))) < 0.015
    print('PASS legacy Apple HEIF gain map with varying samples')
    if consumer is not None:
        with tempfile.TemporaryDirectory() as directory:
            fixture = Path(directory) / 'apple.heif'
            fixture.write_bytes(source)
            subprocess.run([consumer, fixture, 'apple-gain-map'], check=True)
        print('PASS legacy Apple HEIF gain map through isolated ImageView')
    oriented = invoke(worker, legacy_heif(generator, '--apple-oriented'), 0, raw=True)
    assert struct.unpack('<9I', oriented[:36]) == (2, 4, 0, 10, 8, 32, 1, 1, 8)
    original = struct.unpack('=32f', result[60:])
    expected = tuple(original[(y * 4 + x) * 4 + c] for x in (3, 2, 1, 0)
                     for y in (0, 1) for c in range(4))
    assert struct.unpack('=32f', oriented[60:]) == expected
    print('PASS legacy Apple HEIF orientation after gain reconstruction')
    invoke(worker, source.replace(b'HDRGainMapVersion', b'BadGainMapVersion'), 2)
    invoke(worker, source.replace(b'Apple iOS\0\0\1MM', b'Wrong iOS\0\0\1MM'), 3)
    print('PASS legacy Apple HEIF missing version and invalid MakerNote rejection')


def verify_icc_readers(worker: Path, p3: bytes, generator: Path) -> None:
    """Compare ordinary RGB, grayscale, CMYK and modern embedded profiles to Pillow CMS."""
    from PIL import Image, ImageCms

    profiles = Path('/usr/share/color/icc/ghostscript')
    gray = (profiles / 'default_gray.icc').read_bytes()
    cmyk = (profiles / 'default_cmyk.icc').read_bytes()
    destination = ImageCms.createProfile('sRGB')
    for name, mode, encoding, color, values, format_id in (
            ('JPEG P3', 'RGB', 'JPEG', p3, (192, 128, 64), 1),
            ('JPEG CMYK', 'CMYK', 'JPEG', cmyk, (34, 110, 160, 20), 1),
            ('PNG gray ICC', 'LA', 'PNG', gray, (96, 160), 0),
            ('TIFF RGBA P3', 'RGBA', 'TIFF', p3, (192, 128, 64, 160), 2),
            ('WebP RGBA P3', 'RGBA', 'WEBP', p3, (192, 128, 64, 160), 3)):
        source = Image.new(mode, (4, 2), values)
        buffer = io.BytesIO()
        source.save(buffer, format=encoding, icc_profile=color, lossless=True,
                    quality=100, subsampling=0)
        data = buffer.getvalue()
        decoded = Image.open(io.BytesIO(data))
        alpha = (decoded.getchannel('A') if 'A' in decoded.getbands()
                 else Image.new('L', decoded.size, 255))
        cms_input = decoded.convert(
            'L' if mode == 'LA' else 'RGB' if mode == 'RGBA' else mode)
        oracle = ImageCms.profileToProfile(
            cms_input, ImageCms.ImageCmsProfile(io.BytesIO(color)), destination,
            renderingIntent=ImageCms.Intent.RELATIVE_COLORIMETRIC, outputMode='RGB')
        oracle.putalpha(alpha)
        result = invoke(worker, data, 0, raw=True)
        assert struct.unpack('<9I', result[:36]) == (4, 2, int('A' in mode), format_id, 8, 32, 0, 1, 8)
        actual = bytes(round(value * 255) if index % 4 == 3 else encode(value)
                       for index, value in enumerate(struct.unpack('=32f', result[60:])))
        assert max(abs(a - b) for a, b in zip(actual, oracle.tobytes(), strict=True)) <= 2, name
        print(f'PASS {name} embedded color fidelity')
    data = subprocess.run([str(generator), '--icc-base'], input=p3,
                          capture_output=True, check=True, timeout=60).stdout
    oracle = ImageCms.profileToProfile(
        Image.new('RGB', (4, 2), (192, 128, 64)),
        ImageCms.ImageCmsProfile(io.BytesIO(p3)), destination,
        renderingIntent=ImageCms.Intent.RELATIVE_COLORIMETRIC,
        outputMode='RGB').convert('RGBA').tobytes()
    end = int.from_bytes(data[:4], 'big')
    for name, encoded, format_id in (('AVIF', data, 9),
            ('HEIF AV1', data[:end].replace(b'avif', b'mif1') + data[end:], 10)):
        result = invoke(worker, encoded, 0, raw=True)
        assert struct.unpack('<9I', result[:36]) == (4, 2, 0, format_id, 8, 32, 0, 1, 8)
        actual = bytes(round(value * 255) if index % 4 == 3 else encode(value)
                       for index, value in enumerate(struct.unpack('=32f', result[60:])))
        assert max(abs(a - b) for a, b in zip(actual, oracle, strict=True)) <= 2, name
        print(f'PASS {name} embedded color fidelity')


def verify_target_color(worker: Path, root: Path, case: dict) -> None:
    """Exercise custom EXR chromaticities and the JPEG XL embedded-profile fallback."""
    from make_modern_regressions import exr_attribute

    channels = b''.join(name + b'\0' + struct.pack('<iB3xii', 2, 0, 1, 1)
                        for name in (b'B', b'G', b'R')) + b'\0'
    window = struct.pack('<4i', 0, 0, 0, 0)
    chromaticities = struct.pack('<8f', .64, .33, .21, .71, .15, .06, .3127, .3290)
    attrs = (('channels', 'chlist', channels), ('compression', 'compression', b'\0'),
             ('dataWindow', 'box2i', window), ('displayWindow', 'box2i', window),
             ('lineOrder', 'lineOrder', b'\0'),
             ('pixelAspectRatio', 'float', struct.pack('<f', 1)),
             ('screenWindowCenter', 'v2f', struct.pack('<2f', 0, 0)),
             ('screenWindowWidth', 'float', struct.pack('<f', 1)),
             ('chromaticities', 'chromaticities', chromaticities))
    header = struct.pack('<II', 20000630, 2)
    header += b''.join(exr_attribute(*attribute) for attribute in attrs) + b'\0'
    image = header + struct.pack('<Qii3f', len(header) + 8, 0, 12, .5, .25, 1)
    result = invoke(worker, image, 0, raw=True)
    assert struct.unpack('<9I', result[:36]) == (1, 1, 0, 12, 32, 32, 1, 1, 8)
    # Adobe RGB (D65) to linear sRGB, independently derived RGB matrix.
    expected = (1.3983 - .3983 * .25, .25, 1.0429 * .5 - .0429 * .25, 1)
    assert all(abs(a - b) < .003 for a, b in
               zip(struct.unpack('=4f', result[60:]), expected, strict=True))
    print('PASS target OpenEXR custom chromaticities')

    with tempfile.TemporaryDirectory(prefix='jxl-icc-') as directory:
        output = Path(directory) / 'profile.jxl'
        subprocess.run(['cjxl', str(root / case['image']['path']), str(output),
                        '-d', '0', '-e', '3'], check=True, capture_output=True,
                       timeout=60)
        result = invoke(worker, output.read_bytes(), 0, raw=True)
    width = case['expected']['width_px']
    height = case['expected']['height_px']
    assert struct.unpack('<9I', result[:36]) == (width, height, 0, 11, 8, 32, 0, 1, 8)
    samples = struct.unpack(f'={width * height * 4}f', result[60:])
    actual = bytes(round(value * 255) if index % 4 == 3 else encode(value)
                   for index, value in enumerate(samples))
    oracle = (root / case['references'][0]['srgb_reference']['path']).read_bytes()
    assert max(abs(a - b) for a, b in zip(actual, oracle, strict=True)) <= 2
    print('PASS target JPEG XL embedded color fidelity')


def linear_sample(sample: int) -> float:
    """Convert an eight-bit sRGB transfer sample to its independent linear reference."""
    value = sample / 255
    return value / 12.92 if value <= .04045 else ((value + .055) / 1.055)**2.4


def multiply_rgb(matrix: tuple, rgb: tuple) -> tuple:
    """Apply an independently derived three-channel D65 RGB conversion matrix."""
    return tuple(sum(a * b for a, b in zip(row, rgb, strict=True)) for row in matrix)


def icc_tags(profile: bytes) -> dict[bytes, bytes]:
    """Read tag payloads from the known synthetic reference ICC profile."""
    count = struct.unpack_from('>I', profile, 128)[0]
    tags = {}
    for index in range(count):
        key, offset, size = struct.unpack_from('>4sII', profile, 132 + index * 12)
        tags[key] = profile[offset:offset + size]
    return tags


def rebuild_test_icc(profile: bytes, tags: dict[bytes, bytes]) -> bytes:
    """Assemble a small test ICC with updated tag offsets and cleared profile ID."""
    header = bytearray(profile[:128])
    header[84:100] = bytes(16)
    table = bytearray(struct.pack('>I', len(tags)))
    payload = bytearray()
    start = 132 + len(tags) * 12
    for key, value in tags.items():
        table += struct.pack('>4sII', key, start + len(payload), len(value))
        payload += value + bytes((-len(value)) % 4)
    struct.pack_into('>I', header, 0, start + len(payload))
    return bytes(header + table + payload)


def pq_linear(sample: int) -> float:
    """Evaluate ST 2084 relative to the shared 203-nit reference white."""
    power = (sample / 255) ** (1 / 78.84375)
    return ((max(power - .8359375, 0) / (18.8515625 - 18.6875 * power)) **
            (1 / .1593017578125) * 10000 / 203)


def verify_gain_contract(worker: Path, generator: Path, srgb: bytes, pq: bytes) -> None:
    """Require equivalent profiled/unprofiled HDR, non-unit gamma and offsets."""
    for mode, profile, expected, stops in (
            ('--high-gain', srgb, (256 * linear_sample(200),) * 4, 8000),
            ('--curve-gain', srgb, tuple((linear_sample(200) + 1 / 16) *
                                       2 ** (2 * math.sqrt(gain)) - 1 / 32
                                       for gain in (0, .25, .75, 1)), 2000),
            ('--hdr-base', pq, (pq_linear(200),) * 4, 3000)):
        values = []
        for embedded in (b'', profile):
            encoded = subprocess.run([str(generator), mode], input=embedded,
                                     capture_output=True, check=True, timeout=60).stdout
            for source, family in ((encoded, 9), (as_heif(encoded), 10)):
                result = invoke(worker, source, 0, raw=True)
                assert struct.unpack('<9I', result[:36]) == (4, 2, 0, family, 8, 32, 1, 9, 8)
                assert struct.unpack_from('<I', result, 56)[0] == stops
                samples = struct.unpack('=32f', result[60:])
                for index, sample in enumerate(samples):
                    target = 1 if index % 4 == 3 else expected[index // 4 % 4]
                    assert abs(sample - target) < .003 + abs(target) * .0001, mode
                values.append(samples)
        assert all(abs(a - b) < .003 + abs(a) * .0001
                   for other in values[1:] for a, b in zip(values[0], other, strict=True))
        print(f'PASS shared AVIF/HEIF reconstruction contract {mode}')


def verify_ordinary_hdr_icc(worker: Path, generator: Path, srgb: bytes,
                            pq: bytes) -> None:
    """Ordinary ICC images must retain HDR and reject incompatible encodings."""
    from PIL import Image

    srgb_to_2020 = ((.627404, .329283, .043313), (.069097, .919540, .011362),
                    (.016391, .088013, .895595))
    linear = tuple(pq_linear(sample) for sample in (192, 128, 64))
    pq_expected = multiply_rgb(srgb_to_2020, linear)
    # Construct an independently evaluated HLG profile with explicit CICP metadata.
    tags = icc_tags(srgb)
    curve = []
    for index in range(1025):
        value = index / 1024
        linear = value * value / 3 if value <= .5 else (
            math.exp((value - .55991073) / .17883277) + .28466892) / 12
        curve.append(min(65535, round(linear * 65535)))
    trc = b'curv' + bytes(4) + struct.pack('>I1025H', len(curve), *curve)
    for tag in (b'rTRC', b'gTRC', b'bTRC'):
        tags[tag] = trc
    tags[b'cicp'] = b'cicp' + bytes(4) + bytes((1, 18, 0, 1))
    hlg = rebuild_test_icc(srgb, tags)
    linear = tuple((v / 255) ** 2 / 3 if v / 255 <= .5 else
                   (math.exp((v / 255 - .55991073) / .17883277) + .28466892) / 12
                   for v in (192, 128, 64))
    luma = sum(a * b for a, b in zip(linear, (.2126, .7152, .0722), strict=True))
    hlg_expected = multiply_rgb(srgb_to_2020, tuple(v * luma ** .2 * 1000 / 203 for v in linear))
    for profile, expected in ((pq, pq_expected), (hlg, hlg_expected)):
        payloads = []
        for width in (85, 86):
            pixels = Image.new('RGBA', (width, 1), (192, 128, 64, 0))
            pixels.putpixel((1, 0), (192, 128, 64, 127))
            encoded = io.BytesIO()
            pixels.save(encoded, format='PNG', icc_profile=profile)
            result = invoke(worker, encoded.getvalue(), 0, raw=True)
            assert struct.unpack('<9I', result[:36]) == (width, 1, 1, 0, 8, 32, 1, 9, 8)
            payloads.append(result[60:])
            for offset, alpha in ((0, 0.0), (16, 127 / 255)):
                assert all(abs(value - oracle) < .003 for value, oracle in zip(
                    struct.unpack_from('=4f', payloads[-1], offset), (*expected, alpha), strict=True))
        assert payloads[0] == payloads[1][:len(payloads[0])]
    print('PASS exact 85/86-pixel PQ and HLG ICC transfer with transparent RGB')
    for mode, profile, expected in (('--icc-base', pq, pq_expected),
            ('--icc-base-pq', pq, pq_expected), ('--icc-base-hlg', hlg, hlg_expected)):
        encoded = subprocess.run([str(generator), mode], input=profile,
                                 capture_output=True, check=True, timeout=60).stdout
        for source, family in ((encoded, 9), (as_heif(encoded), 10)):
            result = invoke(worker, source, 0, raw=True)
            assert struct.unpack('<9I', result[:36]) == (4, 2, 0, family, 8, 32, 1, 9, 8)
            assert struct.unpack_from('<I', result, 56)[0] == 0
            assert all(abs(value - (expected + (1,))[index % 4]) < .003
                       for index, value in enumerate(struct.unpack('=32f', result[60:])))
        print(f'PASS ordinary HDR ICC AVIF and HEIF {mode}')
    for mode, profile, status in (('--icc-base-hlg', pq, 3), ('--icc-base-pq', srgb, 2)):
        encoded = subprocess.run([str(generator), mode], input=profile,
                                 capture_output=True, check=True, timeout=60).stdout
        invoke(worker, encoded, status)
        invoke(worker, as_heif(encoded), status)
    print('PASS contradictory and ambiguous ordinary HDR ICC rejected')


def verify_cicp_gainmaps(worker: Path, generator: Path, srgb: bytes) -> None:
    """Check explicitly encoded HDR and a CICP-defined RGB CLUT application space."""
    import itertools
    import numpy as np
    tags = icc_tags(srgb)
    samples = []
    for index in range(1025):
        power = (index / 1024) ** (1 / 78.84375)
        linear = (max(power - .8359375, 0) / (18.8515625 - 18.6875 * power)) ** (1 / .1593017578125)
        samples.append(round(linear * 65535))
    curve = b'curv' + bytes(4) + struct.pack('>I1025H', len(samples), *samples)
    pq_tags = dict(tags)
    for channel in (b'rTRC', b'gTRC', b'bTRC'):
        pq_tags[channel] = curve
    pq_tags[b'cicp'] = b'cicp' + bytes(4) + bytes((1, 16, 0, 1))
    pq = rebuild_test_icc(srgb, pq_tags)
    verify_ordinary_hdr_icc(worker, generator, srgb, pq)
    verify_gain_contract(worker, generator, srgb, pq)
    power = (200 / 255) ** (1 / 78.84375)
    expected_pq = 4 * (max(power - .8359375, 0) / (18.8515625 - 18.6875 * power)) ** (1 / .1593017578125) * 10000 / 203
    # A two-point XYZ CLUT with sRGB decoding tables, based on the fixture's D50 colorants.
    matrix = np.array([struct.unpack_from('>3i', tags[key], 8)
                       for key in (b'rXYZ', b'gXYZ', b'bXYZ')]).T / 65536
    lut = bytearray(b'mft2' + bytes(4) + bytes((3, 3, 2, 0)))
    lut += struct.pack('>9iHH', 65536, 0, 0, 0, 65536, 0, 0, 0, 65536, 256, 2)
    lut += struct.pack('>256H', *(round(linear_sample(i) * 65535) for i in range(256))) * 3
    for node in itertools.product((0, 1), repeat=3):
        xyz = matrix @ node
        lut += struct.pack('>3H', *(round(value * 32768) for value in xyz))
    lut += struct.pack('>2H', 0, 65535) * 3
    clut_tags = {key: value for key, value in tags.items() if key not in
                 (b'rXYZ', b'gXYZ', b'bXYZ', b'rTRC', b'gTRC', b'bTRC')}
    clut_tags[b'A2B0'] = clut_tags[b'A2B1'] = bytes(lut)
    clut_tags[b'cicp'] = b'cicp' + bytes(4) + bytes((1, 13, 0, 1))
    clut = rebuild_test_icc(srgb, clut_tags)
    for label, profile, expected in (('PQ ICC', pq, expected_pq),
                                     ('CICP CLUT', clut, 4 * linear_sample(200))):
        source = subprocess.run([str(generator), '--icc'], input=profile,
                                capture_output=True, check=True, timeout=60).stdout
        for encoded_source, family in ((source, 9), (as_heif(source), 10)):
            result = invoke(worker, encoded_source, 0, raw=True)
            assert struct.unpack('<9I', result[:36]) == (4, 2, 0, family, 8, 32, 1, 9, 8)
            assert all(abs(value - (1 if i % 4 == 3 else expected)) < .008
                       for i, value in enumerate(struct.unpack('=32f', result[60:]))), label
            print(f'PASS {label} gain map format {family}')
    # A CLUT without a declared application space must not be mistaken for sRGB.
    del clut_tags[b'cicp']
    source = subprocess.run([str(generator), '--icc'], input=rebuild_test_icc(srgb, clut_tags),
                            capture_output=True, check=True, timeout=60).stdout
    invoke(worker, source, 2)
    print('PASS CLUT without qualified RGB application axes rejected')


def verify_custom_gainmaps(worker: Path, generator: Path, adobe: bytes) -> None:
    """Use independent Adobe RGB (1998) D65 matrices and TRC for full-headroom oracles."""
    import numpy as np
    rgb_to_xyz = np.array(((.5767309, .1855540, .1881852),
                           (.2973769, .6273491, .0752741),
                           (.0270343, .0706872, .9911085)))
    rec2020_to_xyz = np.array(((.6369580, .1446169, .1688810),
                               (.2627002, .6779981, .0593017),
                               (0, .0280727, 1.0609851)))
    srgb_to_xyz = np.array(((.4123908, .3575843, .1804808),
                             (.2126390, .7151687, .0721923),
                             (.0193308, .1191948, .9505322)))
    to_2020 = np.linalg.solve(rec2020_to_xyz, rgb_to_xyz)
    to_adobe = np.linalg.solve(rgb_to_xyz, srgb_to_xyz)
    encoded = np.array((192, 128, 64)) / 255
    base = to_2020 @ (encoded ** (563 / 256) * 4)
    alternate = to_2020 @ ((to_adobe @ np.array(tuple(linear_sample(v) for v in
                                                      (192, 128, 64)))) * (4, 2, 1))
    for mode, expected in (('--icc-color', base), ('--icc-alt', alternate)):
        source = subprocess.run([str(generator), mode], input=adobe, capture_output=True,
                                check=True, timeout=60).stdout
        for encoded_source, family in ((source, 9), (as_heif(source), 10)):
            result = invoke(worker, encoded_source, 0, raw=True)
            assert struct.unpack('<9I', result[:36]) == (4, 2, 0, family, 8, 32, 1, 9, 8)
            assert np.allclose(np.array(struct.unpack('=32f', result[60:])).reshape(-1, 4),
                               (*expected, 1), atol=.003), (mode, family, expected)
            print(f'PASS custom Adobe RGB gain axes {mode} format {family}')
    source = subprocess.run([str(generator), '--icc-alpha-oriented'], input=adobe,
                            capture_output=True, check=True, timeout=60).stdout
    expected = tuple(value for x in (3, 2, 1, 0) for y in (0, 1)
                     for value in (4 * ((120 + 24 * x + 8 * y) / 255) ** (563 / 256),) * 3 +
                     ((32 + 48 * x + 16 * y) / 255,))
    for encoded_source, family in ((source, 9), (as_heif(source), 10)):
        result = invoke(worker, encoded_source, 0, raw=True)
        assert struct.unpack('<9I', result[:36]) == (2, 4, 1, family, 8, 32, 1, 9, 8)
        assert all(abs(a - b) < .003 for a, b in zip(struct.unpack('=32f', result[60:]), expected,
                                                     strict=True))
        print(f'PASS custom profiled rotated alpha format {family}')


def verify_profiled_gainmaps(worker: Path, generator: Path, srgb: bytes, p3: bytes,
                             adobe: bytes) -> None:
    """Exercise actual embedded RGB axes, per-channel gain, alpha and orientation."""
    p3_to_2020 = ((.753833, .198597, .047570), (.045744, .941777, .012479),
                  (-.001210, .017602, .983608))
    srgb_to_p3 = ((.822593, .177534, 0), (.033200, .966784, 0),
                  (.017085, .072396, .910301))
    color = tuple(linear_sample(sample) for sample in (192, 128, 64))
    alternate = multiply_rgb(srgb_to_p3, color)
    for mode, profile, expected in (
            ('--icc', srgb, (4 * linear_sample(200),) * 3),
            ('--icc-color', p3, multiply_rgb(p3_to_2020, tuple(v * 4 for v in color))),
            ('--icc-alt', p3, multiply_rgb(p3_to_2020, tuple(v * g for v, g in
                                                          zip(alternate, (4, 2, 1), strict=True))))):
        source = subprocess.run([str(generator), mode], input=profile, capture_output=True,
                                check=True, timeout=60).stdout
        result = invoke(worker, source, 0, raw=True)
        assert struct.unpack('<9I', result[:36]) == (4, 2, 0, 9, 8, 32, 1, 9, 8)
        samples = struct.unpack('=32f', result[60:])
        assert all(abs(value - (expected + (1,))[i % 4]) < .015
                   for i, value in enumerate(samples)), (mode, samples[:4], expected)
        print(f'PASS profiled AVIF gain map {mode}')
    verify_custom_gainmaps(worker, generator, adobe)
    verify_cicp_gainmaps(worker, generator, srgb)
    for mode, profile in (('--alpha-oriented', b''), ('--icc-alpha-oriented', srgb)):
        source = subprocess.run([str(generator), mode], input=profile, capture_output=True,
                                check=True, timeout=60).stdout
        result = invoke(worker, source, 0, raw=True)
        assert struct.unpack('<9I', result[:36]) == (2, 4, 1, 9, 8, 32, 1, 9, 8)
        expected = tuple(value for x in (3, 2, 1, 0) for y in (0, 1)
                         for value in (4 * linear_sample(120 + 24 * x + 8 * y),) * 3 +
                         ((32 + 48 * x + 16 * y) / 255,))
        assert all(abs(a - b) < .005 for a, b in
                   zip(struct.unpack('=32f', result[60:]), expected, strict=True))
        print(f'PASS rotated transparent AVIF gain map {mode}')


def as_heif(source: bytes) -> bytes:
    """Rebrand a generated AV1-coded fixture to exercise libheif item decoding."""
    end = int.from_bytes(source[:4], 'big')
    assert source[4:8] == b'ftyp' and b'avif' in source[:end]
    return source[:end].replace(b'avif', b'mif1') + source[end:]


def common_gain_denominator(source: bytes) -> bytes:
    """Rewrite just the known varying fixture's metadata extent to common-denominator form."""
    original = bytes(5) + b'\x40' + struct.pack(
        '>14I', 0, 1, 2, 1, 0, 1, 2, 1, 1, 1, 0, 1, 0, 1)
    assert source.count(original) == 1
    offset = source.index(original)
    extent = struct.pack('>II', offset, len(original))
    assert source.count(extent) == 1
    # Change only the declared extent length; unused bytes remain inside mdat.
    compact = bytes(5) + b'\x48' + struct.pack('>8I', 1, 0, 2, 0, 2, 1, 0, 0)
    return source.replace(extent, struct.pack('>II', offset, len(compact)), 1).replace(
        original, compact + bytes(len(original) - len(compact)), 1)


def verify_native_heif_gainmaps(worker: Path, generator: Path, srgb: bytes, p3: bytes,
                                adobe: bytes) -> None:
    """Require native ISO precision, profiles, varying gain and aligned straight alpha."""
    for mode, profile, width, height, alpha, depth in (
            ('--alpha', b'', 4, 2, 1, 8),
            ('--alpha-oriented', b'', 2, 4, 1, 8),
            ('--associated', b'', 4, 2, 1, 8),
            ('--varying', b'', 4, 2, 1, 8),
            ('--deep', b'', 4, 2, 0, 12),
            ('--deep-icc-alpha', srgb, 2, 4, 1, 12),
            ('--icc-color', p3, 4, 2, 0, 8),
            ('--icc-alt', p3, 4, 2, 0, 8)):
        source = subprocess.run([str(generator), mode], input=profile, capture_output=True,
                                check=True, timeout=60).stdout
        reference = invoke(worker, source, 0, raw=True)
        result = invoke(worker, as_heif(source), 0, raw=True)
        assert struct.unpack('<9I', result[:36]) == (width, height, alpha, 10, depth, 32, 1, 9, 8)
        values = struct.unpack('=32f', result[60:])
        expected = struct.unpack('=32f', reference[60:])
        # Independent geometry/precision assertions supplement the AVIF route comparison.
        # Native codec color rounding may differ by a quantization step for associated RGB.
        assert all(abs(a - b) < (.0001 if i % 4 == 3 else .003)
                   for i, (a, b) in enumerate(zip(values, expected, strict=True))), mode
        if mode == '--deep':
            assert all(a < b for a, b in zip(values[::4], values[4::4]))
            for i, actual in enumerate(values[::4]):
                assert abs(actual - 4 * ((2048 + i) / 4095 + .055)**2.4 / 1.055**2.4) < .0003
        elif mode == '--deep-icc-alpha':
            coords = [(x, y) for x in (3, 2, 1, 0) for y in (0, 1)]
            assert len(set(values[::4])) == 8
            fixture = Path(__file__).resolve().parents[1] / 'fixtures/color' / (
                'heif-icc12-alpha-rotated.heif')
            assert invoke(worker, fixture.read_bytes(), 0, raw=True) == result
            for i, (x, y) in enumerate(coords):
                assert abs(values[i * 4 + 3] - (500 + 257 * x + 11 * y) / 4095) < .00002
        elif mode in ('--alpha', '--alpha-oriented'):
            coords = ([(x, y) for x in (3, 2, 1, 0) for y in (0, 1)] if width == 2 else
                      [(x, y) for y in (0, 1) for x in range(4)])
            for i, (x, y) in enumerate(coords):
                assert abs(values[i * 4 + 3] - (32 + 48 * x + 16 * y) / 255) < .00002
                assert abs(values[i * 4] - 4 * linear_sample(120 + 24 * x + 8 * y)) < .003
        elif mode == '--associated':
            for i, (x, y) in enumerate((x, y) for y in (0, 1) for x in range(4)):
                opacity = 32 + 48 * x + 16 * y
                associated = (int(120 + 24 * x + 8 * y) * opacity + 127) // 255
                linear = ((associated / opacity + .055) / 1.055)**2.4
                assert abs(values[i * 4] - 4 * linear) < .003
        elif mode == '--varying':
            compact = common_gain_denominator(as_heif(source))
            assert invoke(worker, compact, 0, raw=True) == result
            # Zero a known denominator in the compact metadata without changing geometry.
            signature = bytes(5) + b'\x48' + struct.pack('>8I', 1, 0, 2, 0, 2, 1, 0, 0)
            assert compact.count(signature) == 1
            invalid = compact.replace(signature, signature[:6] + bytes(4) + signature[10:], 1)
            invoke(worker, invalid, 3)
            print('PASS ISO HEIF common denominator and malformed denominator rejection')
        print(f'PASS native ISO HEIF gain map {mode}')
    # Custom profiles are checked for both containers by verify_custom_gainmaps.


def verify_native_gain16(worker: Path, generator: Path) -> None:
    """Require distinct adjacent 16-bit gain samples and matching clean apertures."""
    with tempfile.TemporaryDirectory() as directory:
        fixture = Path(directory) / 'gain16.heif'
        for arguments, positions, width in (([], range(8), 4),
                                            (['--crop'], (1, 2, 5, 6), 2)):
            subprocess.run([str(generator), str(fixture), *arguments], check=True, timeout=60)
            result = invoke(worker, fixture.read_bytes(), 0, raw=True)
            assert struct.unpack('<9I', result[:36]) == (width, 2, 0, 10, 16, 32, 1, 9, 8)
            samples = struct.unpack(f'={width * 8}f', result[60:])
            expected = [linear_sample(200) * 2 ** (4 * (32768 + i) / 65535)
                        for i in positions]
            assert len(set(samples[::4])) == width * 2
            assert all(abs(value - expected[i // 4]) < .00001 if i % 4 != 3 else value == 1
                       for i, value in enumerate(samples))
            print(f'PASS native 16-bit HEIF gain map width {width}')
        subprocess.run([str(generator), str(fixture), '--hlg'], check=True, timeout=60)
        result = invoke(worker, fixture.read_bytes(), 0, raw=True)
        source = (math.exp((200 / 255 - .55991073) / .17883277) + .28466892) / 12
        expected = [source ** 1.2 * 1000 / 203 * 2 ** (4 * (32768 + i) / 65535)
                    for i in range(8)]
        assert all(abs(a - b) < .00002 for a, b in
                   zip(struct.unpack('=32f', result[60:])[::4], expected, strict=True))
        print('PASS HLG native 16-bit HEIF gain map')
        subprocess.run([str(generator), str(fixture), '--bad-crop'], check=True, timeout=60)
        invoke(worker, fixture.read_bytes(), 2)
        print('PASS mismatched HEIF gain apertures rejected')


def verify_iso_gainmaps(worker: Path, heif_generator: Path) -> None:
    """Require reconstruction of a real HEVC-coded gain map on the target toolchain."""
    encoded = subprocess.run([str(heif_generator)], capture_output=True,
                             check=True, timeout=60).stdout
    result = invoke(worker, encoded, 0, raw=True)
    header = struct.unpack('<9I', result[:36])
    assert header[:4] == (32, 32, 0, 10)
    assert header[5:7] == (32, 1) and header[8] == 8
    assert struct.unpack('<I', result[56:60])[0] > 0
    assert all(abs(sample - (1 if index % 4 == 3 else 2)) <= .20
               for index, sample in enumerate(struct.unpack('=4096f', result[60:])))
    print('PASS target ISO HEVC gain-map reconstruction')


def main() -> None:
    """Require ICC transforms, metadata transport and unclipped AVIF reconstruction."""
    worker = Path(sys.argv[1]).resolve()
    root = Path(sys.argv[2])
    cases = {case['id']: case for case in json.loads((root / 'catalog.json').read_text())['cases']}
    for identity in ('png-icc', 'png-display-p3', 'png-adobe-rgb', 'png-prophoto'):
        case = cases[identity]
        result = invoke(worker, (root / case['image']['path']).read_bytes(), 0, raw=True)
        width, height = case['expected']['width_px'], case['expected']['height_px']
        assert struct.unpack('<9I', result[:36]) == (width, height, 0, 0, 8, 32, 0, 1, 8)
        samples = struct.unpack(f'={width * height * 4}f', result[60:])
        assert all(math.isfinite(value) for value in samples)
        reference = case['references'][0]
        oracle = (root / reference.get('srgb_reference', reference['artifact'])['path']).read_bytes()
        pixels = bytes(round(value * 255) if index % 4 == 3 else encode(value)
                       for index, value in enumerate(samples))
        assert max(abs(a - b) for a, b in zip(pixels, oracle, strict=True)) <= 2
        if identity == 'png-prophoto':
            assert min(samples) < 0
        print(f'PASS {identity} profile transform')
    profile = embedded_profile((root / cases['png-icc']['image']['path']).read_bytes())
    verify_calibrated_formats(worker, profile)
    hdr = cases['png-pq16']
    source = (root / hdr['image']['path']).read_bytes()
    source = source[:33] + png_chunk(b'cLLi', struct.pack('>II', 10000000, 2500000)) + source[33:]
    result = invoke(worker, source, 0, raw=True)
    assert struct.unpack('<6I', result[36:60])[2:4] == (10000000, 2500000)
    print('PASS PNG content light metadata')
    result = invoke(worker, (root / 'color/avif-gainmap.avif').read_bytes(), 0, raw=True)
    assert struct.unpack('<9I', result[:36]) == (4, 2, 0, 9, 8, 32, 1, 9, 8)
    assert struct.unpack('<6I', result[36:60])[-1] == 2000
    expected = ((200 / 255 + 0.055) / 1.055) ** 2.4 * 4
    for index, sample in enumerate(struct.unpack('=32f', result[60:])):
        assert abs(sample - (1 if index % 4 == 3 else expected)) < 0.01
    print('PASS AVIF gain map preserves HDR headroom')
    if len(sys.argv) >= 4:
        generator = Path(sys.argv[3]).resolve()
        consumer = Path(sys.argv[6]).resolve() if len(sys.argv) == 7 else None
        verify_apple_gainmap(worker, generator, consumer)
        p3 = embedded_profile((root / cases['png-display-p3']['image']['path']).read_bytes())
        verify_icc_readers(worker, p3, generator)
        adobe = embedded_profile((root / cases['png-adobe-rgb']['image']['path']).read_bytes())
        verify_profiled_gainmaps(worker, generator, profile, p3, adobe)
        verify_native_heif_gainmaps(worker, generator, profile, p3, adobe)
    if len(sys.argv) >= 5:
        verify_native_gain16(worker, Path(sys.argv[4]).resolve())
    if len(sys.argv) in (6, 7):
        verify_target_color(worker, root, cases['png-adobe-rgb'])
        verify_iso_gainmaps(worker, Path(sys.argv[5]).resolve())
    elif len(sys.argv) not in (3, 4, 5):
        raise ValueError('Supply the registered gain-map generators or use local subset probes')


if __name__ == '__main__':
    main()
