"""Exercise bounded large-camera decoding and deterministic parser rejection."""

import io
import json
import os
import struct
import statistics
import subprocess
import sys
import tempfile
import time
import zlib
from pathlib import Path

from PIL import Image, ImageCms, ImageDraw

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'support'))
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "performance"))
from profile_sequences import LIMITS, fixtures as sequence_fixtures, run_worker as profile_sequence_worker
from raw_fixture import make_dng
from test_texture_worker import dds, ktx2_one_level


# These mirror the private production address-space and CPU limits. File output
# is used only by this native test harness; the real sandbox uses pipes.
ENVIRONMENT = {**os.environ, 'OMP_NUM_THREADS': '1', 'RAYON_NUM_THREADS': '1'}


def invoke(worker, source, status=None, index="default"):
    """Require clean bounded exit and complete output or no output at all."""
    result = subprocess.run(
        LIMITS + [str(worker), '--image-index', str(index)],
        input=source, capture_output=True, timeout=15, env=ENVIRONMENT)
    assert result.returncode in (0, 2, 3, 4), result.returncode
    if status is not None:
        assert result.returncode == status, (result.returncode, status)
    if result.returncode:
        assert not result.stdout
    else:
        header = struct.unpack('<19I', result.stdout[:76])
        assert 0 < header[0] <= 8192 and 0 < header[1] <= 8192
        assert header[5] in (8, 16, 32)
        assert 0 < header[15] <= 4096 and header[16] < header[15]
        assert len(result.stdout) == 76 + header[0] * header[1] * header[5] // 2
        assert len(result.stdout) <= 76 + 256 * 1024 * 1024
    return result.stdout


def verify_large_payload(worker: Path, source: bytes, expected: tuple,
                         pixel: bytes | tuple[bytes, bytes, bytes], tolerance: int = 0) -> None:
    """Check large responses using file-backed output, not a full Python pixel copy."""
    with tempfile.TemporaryFile() as output:
        result = subprocess.run(
            LIMITS + [str(worker), '--image-index', 'default'],
            input=source, stdout=output, stderr=subprocess.PIPE,
            timeout=20, env=ENVIRONMENT)
        assert result.returncode == 0, (result.returncode, result.stderr)
        width, height, _, _, _, storage, _ = expected[:7]
        assert output.tell() == 76 + width * height * storage // 2
        output.seek(0)
        header = struct.unpack('<19I', output.read(76))
        assert all(value is None or header[index] == value
                   for index, value in enumerate(expected))
        assert header[15:] == (1, 0, 0, 1)
        samples = (pixel, pixel, pixel) if isinstance(pixel, bytes) else pixel
        for index, expected_pixel in zip(
                (0, width * (height // 2) + width // 2, width * height - 1), samples):
            output.seek(76 + index * storage // 2)
            actual = output.read(len(expected_pixel))
            if tolerance:
                assert len(actual) == len(expected_pixel) and actual[-1] == expected_pixel[-1]
                assert all(abs(a - b) <= tolerance for a, b in zip(actual, expected_pixel))
            else:
                assert actual == expected_pixel, (actual, expected_pixel)


def equivalent_rgb_profile(profile: bytes) -> bytes:
    """Serialize the same color tags as ICC v4.3, with optional description metadata."""
    tags = []
    for index in range(struct.unpack_from('>I', profile, 128)[0]):
        tag, offset, size = struct.unpack_from('>4sII', profile, 132 + index * 12)
        if tag != b'chrm':
            tags.append((tag, profile[offset:offset + size]))
    description = next(value for tag, value in tags if tag == b'desc')
    tags.append((b'dmdd', description))
    tags.reverse()
    header = bytearray(profile[:128])
    header[8:12] = bytes((4, 0x30, 0, 0))
    header[84:100] = bytes(16)  # Rewritten profiles have no cached profile ID.
    table = bytearray(struct.pack('>I', len(tags)))
    payload = bytearray()
    offset = 132 + 12 * len(tags)
    for tag, value in tags:
        table.extend(struct.pack('>4sII', tag, offset + len(payload), len(value)))
        payload.extend(value)
        payload.extend(bytes((-len(payload)) % 4))
    struct.pack_into('>I', header, 0, offset + len(payload))
    return bytes(header + table + payload)


def profiled_bmp(width: int, height: int, profile: bytes) -> bytes:
    """Construct an indexed BMP V5 with a valid trailing embedded RGB profile."""
    stride = (width + 3) & ~3
    pixel_offset = 14 + 124 + 4
    profile_offset = pixel_offset + stride * height
    header = bytearray(pixel_offset)
    struct.pack_into('<2sIHHI', header, 0, b'BM', profile_offset + len(profile), 0, 0, pixel_offset)
    struct.pack_into('<IiiHHIIiiII', header, 14, 124, width, height, 1, 8, 0,
                     stride * height, 0, 0, 1, 0)
    struct.pack_into('<I', header, 70, 0x4d424544)
    struct.pack_into('<II', header, 126, profile_offset - 14, len(profile))
    header[138:142] = bytes((160, 96, 32, 0))
    return bytes(header) + bytes(stride * height) + profile


def profiled_jp2(encoded: bytes, profile: bytes) -> bytes:
    """Replace the ordinary JP2 color box with a method-two embedded ICC profile."""
    output = bytearray()
    offset = 0
    changed = False
    while offset < len(encoded):
        length, kind = struct.unpack_from('>I4s', encoded, offset)
        assert length >= 8 and offset + length <= len(encoded)
        box = encoded[offset:offset + length]
        if kind == b'jp2h':
            children = bytearray()
            cursor = 8
            while cursor < len(box):
                child_length, child_kind = struct.unpack_from('>I4s', box, cursor)
                assert child_length >= 8 and cursor + child_length <= len(box)
                if child_kind == b'colr':
                    assert not changed
                    children.extend(struct.pack('>I4sBBB', 11 + len(profile), b'colr', 2, 0, 0))
                    children.extend(profile)
                    changed = True
                else:
                    children.extend(box[cursor:cursor + child_length])
                cursor += child_length
            box = struct.pack('>I4s', len(children) + 8, b'jp2h') + children
        output.extend(box)
        offset += length
    assert changed
    return bytes(output)


def profiled_modern_still(encoded: bytes, profile: bytes, avif: bool,
                          hdr_transfer: int = 0) -> bytes:
    """Attach ICC and optionally conflicting NCLX to the frozen single-item fixtures."""
    # Fixed box offsets belong only to tests/fixtures/large/still.{avif,heif}.
    # Keep the existing NCLX property, item extents and encoded image unchanged.
    meta, iloc, iprp, ipco, ipma, location, mdat = (
        (32, 91, 161, 169, 244, 113, 267) if avif else
        (24, 69, 152, 160, 281, 89, 304))
    source = bytearray(encoded)
    for offset, kind in ((meta, b'meta'), (iloc, b'iloc'), (iprp, b'iprp'),
                         (ipco, b'ipco'), (ipma, b'ipma'), (mdat, b'mdat')):
        assert source[offset + 4:offset + 8] == kind
    assert struct.unpack_from('>I', source, location)[0] == mdat + 8
    assert source[ipma + 18] == 4
    color = struct.pack('>I4s4s', 12 + len(profile), b'colr', b'prof') + profile
    associations = bytes((0x85,))
    if hdr_transfer:
        assert hdr_transfer in (16, 18)
        if avif:
            # The frozen AVIF has an existing NCLX property; retain its matrix and range.
            assert source[229:237] == b'colrnclx'
            struct.pack_into('>HH', source, 237, 9, hdr_transfer)
        else:
            # The frozen uncompressed HEIF has no NCLX property.
            color += struct.pack('>I4s4sHHHB', 19, b'colr', b'nclx',
                                 9, hdr_transfer, 6, 0)
            associations += bytes((0x86,))
    delta = len(color) + len(associations)
    for offset, extra in ((meta, delta), (iprp, delta), (ipco, len(color)),
                          (ipma, len(associations))):
        struct.pack_into('>I', source, offset, struct.unpack_from('>I', source, offset)[0] + extra)
    struct.pack_into('>I', source, location, mdat + 8 + delta)
    source[ipma + 18] = 4 + len(associations)
    source[mdat:mdat] = associations
    source[ipma:ipma] = color
    return bytes(source)


def different_rgb_profile(profile: bytes) -> bytes:
    """Keep the sRGB description but alter the actual parametric transfer curve."""
    changed = bytearray(profile)
    for index in range(struct.unpack_from('>I', changed, 128)[0]):
        tag, offset, size = struct.unpack_from('>4sII', changed, 132 + index * 12)
        if tag == b'rTRC':
            assert changed[offset:offset + 4] == b'para' and size >= 16
            struct.pack_into('>I', changed, offset + 12, 2 * 65536)
            return bytes(changed)
    raise AssertionError('Missing sRGB curve')


def verify_large_raw(worker, root):
    """Check larger real LibRaw processing, retained precision and resource policy."""
    small = invoke(worker, (root / 'images/raw-synthetic-dng.dng').read_bytes(), 0)
    reference = [small[76 + (64 * 128 + x) * 8:76 + (64 * 128 + x) * 8 + 8]
                 for x in (32, 96)]
    with tempfile.TemporaryDirectory() as directory:
        path = Path(directory) / 'large.dng'
        for width, height in ((6000, 4000), (6400, 4800)):
            make_dng(path, width, height)
            assert 32 * 1024 * 1024 < path.stat().st_size <= 64 * 1024 * 1024
            with path.open('rb') as source, tempfile.TemporaryFile() as output:
                started = time.monotonic()
                result = subprocess.run(
                    LIMITS + [str(worker), '--image-index', 'default'],
                    stdin=source, stdout=output, stderr=subprocess.PIPE,
                    timeout=20, env=ENVIRONMENT)
                assert result.returncode == 0, (result.returncode, result.stderr)
                assert output.tell() == 76 + width * height * 8
                output.seek(0)
                assert struct.unpack('<19I', output.read(76)) == (
                    width, height, 0, 36, 16, 16, 0, 1, 1, 0, 0, 0, 0, 0, 0,
                    1, 0, 0, 1)
                for x, expected in zip((width // 4, width * 3 // 4), reference):
                    output.seek(76 + (height // 2 * width + x) * 8)
                    assert output.read(8) == expected
                print(f'PASS {width}x{height} RAW under AS/CPU caps '
                      f'({time.monotonic() - started:.2f}s)')
        make_dng(path, 9000, 128)
        invoke(worker, path.read_bytes(), 4)
        print('PASS RAW dimension cap')
    invoke(worker, b'P6\n8193 4000\n255\n', 4)
    invoke(worker, bytes(32 * 1024 * 1024 + 1), 4)
    invoke(worker, bytes(64 * 1024 * 1024 + 1), 4)
    print('PASS ordinary pixel/input cap and absolute input cap')


def verify_large_still_rasters(worker):
    """Verify large integer SDR/HDR stills and unchanged float/side limits."""
    width, height = 6000, 4000
    profile = ImageCms.ImageCmsProfile(ImageCms.createProfile('sRGB')).tobytes()
    image = Image.new('RGB', (width, height), (32, 96, 160))
    for family, format_id in (('JPEG', 1), ('PNG', 0), ('WEBP', 3)):
        stream = io.BytesIO()
        options = {'lossless': True} if family == 'WEBP' else {}
        image.save(stream, format=family, **options)
        source = stream.getvalue()
        verify_large_payload(worker, source, (width, height, 0, format_id, 8, 8, 0),
                             bytes((32, 96, 160, 255)), 2 if family == 'JPEG' else 0)
        stream = io.BytesIO()
        image.save(stream, format=family, icc_profile=equivalent_rgb_profile(profile),
                   **options)
        verify_large_payload(worker, stream.getvalue(), (width, height, 0, format_id, 8, 8, 0, 1, 13),
                             bytes((32, 96, 160, 255)), 2 if family == 'JPEG' else 0)
        stream = io.BytesIO()
        image.save(stream, format=family, icc_profile=different_rgb_profile(profile), **options)
        invoke(worker, stream.getvalue(), 4)
        print(f'PASS full-resolution {family}, equivalent ICC v4 and nonmatching ICC rejection')
    stream = io.BytesIO()
    Image.new('I;16', (6000, 4000), 12345).save(stream, format='PNG')
    source = stream.getvalue()
    verify_large_payload(worker, source, (6000, 4000, 0, 0, 16, 16, 0),
                         struct.pack('=4H', 12345, 12345, 12345, 65535))
    for transfer in (16, 18):
        chunk = b'cICP' + bytes((9, transfer, 0, 1))
        tagged = source[:33] + struct.pack('>I', 4) + chunk
        tagged += struct.pack('>I', zlib.crc32(chunk)) + source[33:]
        verify_large_payload(worker, tagged, (6000, 4000, 0, 0, 16, 16, 1, 9, transfer),
                             struct.pack('=4H', 12345, 12345, 12345, 65535))
    print('PASS full-resolution PNG16 and HDR PNG16')
    old_profile = bytearray(profile)
    old_profile[8:12] = bytes((2, 0x10, 0, 0))
    other_matrix = bytearray(equivalent_rgb_profile(profile))
    unknown_tag = bytearray(other_matrix)
    for index in range(struct.unpack_from('>I', other_matrix, 128)[0]):
        tag, offset, _ = struct.unpack_from('>4sII', other_matrix, 132 + index * 12)
        if tag == b'rXYZ':
            other_matrix[offset + 12] ^= 1
        elif tag == b'dmdd':
            unknown_tag[132 + index * 12:136 + index * 12] = b'cicp'
    for rejected in (old_profile, other_matrix, unknown_tag):
        stream = io.BytesIO()
        image.save(stream, format='JPEG', icc_profile=bytes(rejected))
        invoke(worker, stream.getvalue(), 4)
    print('PASS retained non-v4, changed matrix and unknown color-tag limits')
    # QOI runs encode an opaque black raster without a large encoded fixture.
    count = 6000 * 4000
    runs, remainder = divmod(count, 62)
    qoi = b'qoif' + struct.pack('>II', 6000, 4000) + bytes((3, 0))
    qoi += bytes((253,)) * runs
    if remainder:
        qoi += bytes((191 + remainder,))
    qoi += b'\0' * 7 + b'\1'
    verify_large_payload(worker, qoi, (6000, 4000, 0, 6, 8, 8, 0),
                         bytes((0, 0, 0, 255)))
    print('PASS full-resolution QOI')
    stream = io.BytesIO()
    Image.new('RGB', (8193, 8)).save(stream, format='JPEG')
    invoke(worker, stream.getvalue(), 4)
    stream = io.BytesIO()
    Image.new('I;16', (8192, 4097)).save(stream, format='PNG')
    invoke(worker, stream.getvalue(), 4)
    print('PASS large raster side and pixel ceilings')


def verify_large_additional_stills(worker, root):
    """Exercise TIFF and modern integer stills without requiring fixture encoders."""
    width, height = 6000, 4000
    for mode, value, depth in (('L', 96, 8), ('I;16', 12345, 16)):
        image = Image.new(mode, (width, height), value)
        stream = io.BytesIO()
        image.save(stream, format='TIFF', compression='tiff_deflate')
        expected = (bytes((value, value, value, 255)) if depth == 8 else
                    struct.pack('=4H', value, value, value, 65535))
        verify_large_payload(worker, stream.getvalue(),
                             (width, height, 0, 2, depth, depth, 0, 1, 13), expected)
        print(f'PASS full-resolution TIFF{depth}')
    image = Image.new('L', (width, height), 96)
    stream = io.BytesIO()
    profile = ImageCms.ImageCmsProfile(ImageCms.createProfile('sRGB')).tobytes()
    image.save(stream, format='TIFF', compression='tiff_deflate', icc_profile=profile)
    invoke(worker, stream.getvalue(), 4)
    rgb = Image.new('RGB', (width, height), (32, 96, 160))
    stream = io.BytesIO()
    rgb.save(stream, format='TIFF', compression='tiff_deflate', icc_profile=profile)
    verify_large_payload(worker, stream.getvalue(), (width, height, 0, 2, 8, 8, 0, 1, 13),
                         bytes((32, 96, 160, 255)))
    stream = io.BytesIO()
    rgb.save(stream, format='TIFF', compression='tiff_deflate',
             icc_profile=different_rgb_profile(profile))
    invoke(worker, stream.getvalue(), 4)
    del rgb
    print('PASS large exact-sRGB RGB TIFF and altered-profile rejection')
    legacy = (root / 'large' / 'srgb-v2.icc').read_bytes()
    stream = io.BytesIO()
    Image.new('RGB', (width, height), (32, 96, 160)).save(
        stream, format='JPEG', icc_profile=legacy)
    verify_large_payload(worker, stream.getvalue(), (width, height, 0, 1, 8, 8, 0, 1, 13),
                         bytes((32, 96, 160, 255)), 2)
    changed = bytearray(legacy)
    for index in range(struct.unpack_from('>I', changed, 128)[0]):
        tag, offset, size = struct.unpack_from('>4sII', changed, 132 + index * 12)
        if tag == b'rTRC':
            assert size == 8204 and changed[offset:offset + 4] == b'curv'
            changed[offset + 100] ^= 1
            break
    else:
        raise AssertionError('Missing v2 reference curve')
    stream = io.BytesIO()
    Image.new('RGB', (width, height), (32, 96, 160)).save(
        stream, format='JPEG', icc_profile=bytes(changed))
    invoke(worker, stream.getvalue(), 4)
    print('PASS large reference ICC v2 JPEG and nonmatching sampled-curve rejection')
    stream = io.BytesIO()
    image.save(stream, format='TIFF', compression='tiff_deflate', save_all=True,
               append_images=[Image.new('L', (8, 8))])
    invoke(worker, stream.getvalue(), 4)
    stream = io.BytesIO()
    Image.new('F', (4096, 4098), 0.5).save(
        stream, format='TIFF', compression='tiff_deflate')
    invoke(worker, stream.getvalue(), 4)
    print('PASS retained TIFF ICC, collection and float limits')
    for name, format_id in (('still.avif', 9), ('still.heif.zlib', 10), ('still.jxl', 11)):
        source = (root / 'large' / name).read_bytes()
        if name.endswith('.zlib'):
            source = zlib.decompress(source)
        verify_large_payload(worker, source, (4096, 4098, 0, format_id, 8, 8, 0),
                             bytes((96, 96, 96, 255)), 3)
        print(f'PASS full-resolution {name}')
        if format_id in (9, 10):
            profile = ImageCms.ImageCmsProfile(ImageCms.createProfile('sRGB')).tobytes()
            for embedded, status in ((equivalent_rgb_profile(profile), 0),
                                     (different_rgb_profile(profile), 4)):
                tagged = profiled_modern_still(source, embedded, format_id == 9)
                if status:
                    invoke(worker, tagged, status)
                else:
                    verify_large_payload(worker, tagged,
                        (4096, 4098, 0, format_id, 8, 8, 0, 1, 13),
                        bytes((96, 96, 96, 255)), 3)
            for transfer in (16, 18):
                conflicting = profiled_modern_still(
                    source, equivalent_rgb_profile(profile), format_id == 9, transfer)
                invoke(worker, conflicting, 4 if format_id == 9 else 2)
                if format_id == 10 and transfer == 16:
                    # Keep the frozen HEIF metadata valid but shorten the single
                    # encoded extent to one byte. Decoding it would fail with
                    # invalid data; the PQ conflict must be rejected first.
                    mdat = struct.unpack_from('>I', conflicting, 89)[0] - 8
                    assert conflicting[mdat + 4:mdat + 8] == b'mdat'
                    assert struct.unpack_from('>I', conflicting, 99)[0] == len(conflicting) - mdat - 8
                    broken = bytearray(conflicting[:mdat + 9])
                    struct.pack_into('>I', broken, 99, 1)
                    struct.pack_into('>I', broken, mdat, 9)
                    invoke(worker, bytes(broken), 2)
            print(f'PASS large reference ICC, nonmatching and conflicting HDR profiles for {name}')
    verify_large_payload(worker, (root / 'large' / 'still-icc.jxl').read_bytes(),
        (4096, 4098, 0, 11, 8, 8, 0, 1, 13), bytes((96, 96, 96, 255)))
    invoke(worker, (root / 'large' / 'still-other-icc.jxl').read_bytes(), 4)
    print('PASS large ICC-only JPEG XL and nonmatching profile rejection')
    verify_large_payload(worker, (root / 'large' / 'still-icc-alpha.avif').read_bytes(),
        (4096, 4098, 1, 9, 8, 8, 0, 1, 13),
        (bytes((32, 96, 160, 128)), bytes((80, 144, 40, 192)),
         bytes((176, 64, 40, 64))), 3)
    verify_large_payload(worker, (root / 'large' / 'still-icc-alpha16.jxl').read_bytes(),
        (4096, 4098, 1, 11, 16, 16, 0, 1, 13),
        tuple(struct.pack('=4H', *sample) for sample in
              ((8192, 24576, 40960, 32768), (20480, 36864, 10240, 49152),
               (45056, 16384, 10240, 16384))))
    # Independently specified 10-bit samples, normalized to the RGBA16 wire range.
    heif_samples = ((128, 384, 640, 512), (320, 576, 160, 768), (704, 256, 160, 256))
    verify_large_payload(worker, (root / 'large' / 'still-icc-alpha10.heif').read_bytes(),
        (4096, 4098, 1, 10, 10, 16, 0, 1, 13),
        tuple(struct.pack('=4H', *((value * 65535 + 511) // 1023 for value in sample))
              for sample in heif_samples))
    print('PASS large colored reference ICC AVIF, HEIF and JPEG XL alpha and precision')



def verify_full_sdr8_budget(worker: Path) -> None:
    """Exercise 48 MP photos and the exact 256 MiB RGBA8 boundary."""
    width, height = 8000, 6000
    profile = ImageCms.ImageCmsProfile(ImageCms.createProfile('sRGB')).tobytes()
    image = Image.new('RGB', (width, height), (32, 96, 160))
    draw = ImageDraw.Draw(image)
    draw.rectangle((0, height // 3, width - 1, 2 * height // 3 - 1), fill=(48, 144, 72))
    draw.rectangle((0, 2 * height // 3, width - 1, height - 1), fill=(176, 64, 40))
    del draw
    exif = Image.Exif()
    exif[274] = 6
    stream = io.BytesIO()
    image.save(stream, format='JPEG', icc_profile=profile, exif=exif)
    verify_large_payload(worker, stream.getvalue(), (height, width, 0, 1, 8, 8, 0, 1, 13),
                         (bytes((176, 64, 40, 255)), bytes((48, 144, 72, 255)),
                          bytes((32, 96, 160, 255))), 2)
    del image
    image = Image.new('RGBA', (width, height), (32, 96, 160, 128))
    draw = ImageDraw.Draw(image)
    draw.rectangle((0, height // 3, width - 1, 2 * height // 3 - 1), fill=(64, 128, 32, 192))
    draw.rectangle((0, 2 * height // 3, width - 1, height - 1), fill=(176, 64, 40, 64))
    del draw
    stream = io.BytesIO()
    image.save(stream, format='PNG', icc_profile=profile)
    verify_large_payload(worker, stream.getvalue(), (width, height, 1, 0, 8, 8, 0, 1, 13),
                         (bytes((32, 96, 160, 128)), bytes((64, 128, 32, 192)),
                          bytes((176, 64, 40, 64))))
    del image
    stream = io.BytesIO()
    Image.new('L', (width, height), 96).save(stream, format='PNG')
    chunk = b'cICP' + bytes((9, 16, 0, 1))
    encoded = stream.getvalue()
    tagged = encoded[:33] + struct.pack('>I', 4) + chunk
    tagged += struct.pack('>I', zlib.crc32(chunk)) + encoded[33:]
    invoke(worker, tagged, 4)
    print('PASS 48 MP oriented ICC JPEG and alpha ICC PNG')
    stream = io.BytesIO()
    Image.new('I;16', (8192, 4096), 12345).save(stream, format='PNG')
    verify_large_payload(worker, stream.getvalue(), (8192, 4096, 0, 0, 16, 16, 0),
                         struct.pack('=4H', 12345, 12345, 12345, 65535))
    print('PASS exact 256 MiB PNG16 response')
    stream = io.BytesIO()
    Image.new('RGB', (6000, 4000), (32, 96, 160)).save(
        stream, format='JPEG', progressive=True)
    verify_large_payload(worker, stream.getvalue(), (6000, 4000, 0, 1, 8, 8, 0),
                         bytes((32, 96, 160, 255)), 2)
    # Construct a compact independent Adam7 stream with a uniform RGBA sample.
    width, height = 6000, 4000
    compressor = zlib.compressobj()
    compressed = bytearray()
    for x, y, dx, dy in ((0, 0, 8, 8), (4, 0, 8, 8), (0, 4, 4, 8),
                         (2, 0, 4, 4), (0, 2, 2, 4), (1, 0, 2, 2), (0, 1, 1, 2)):
        row = b'\0' + bytes((32, 96, 160, 128)) * ((width - x + dx - 1) // dx)
        for _ in range(y, height, dy):
            compressed.extend(compressor.compress(row))
    compressed.extend(compressor.flush())
    header = struct.pack('>IIBBBBB', width, height, 8, 6, 0, 0, 1)
    png = b'\x89PNG\r\n\x1a\n'
    for kind, payload in ((b'IHDR', header), (b'IDAT', compressed), (b'IEND', b'')):
        png += struct.pack('>I', len(payload)) + kind + payload + struct.pack(
            '>I', zlib.crc32(kind + payload))
    verify_large_payload(worker, png, (width, height, 1, 0, 8, 8, 0, 1, 13),
                         bytes((32, 96, 160, 128)))
    print('PASS 24 MP progressive JPEG and Adam7 PNG')
    width = height = 8192
    runs, remainder = divmod(width * height, 62)
    qoi = b'qoif' + struct.pack('>II', width, height) + bytes((3, 0))
    qoi += bytes((253,)) * runs
    if remainder:
        qoi += bytes((191 + remainder,))
    qoi += b'\0' * 7 + b'\1'
    verify_large_payload(worker, qoi, (width, height, 0, 6, 8, 8, 0),
                         bytes((0, 0, 0, 255)))
    print('PASS exact 256 MiB QOI response')


def verify_remaining_integer_stills(worker: Path) -> None:
    """Exercise all newly admitted integer raster families above the old limit."""
    width, height = 4096, 4098
    image = Image.new('L', (width, height), 96)
    for family, format_id, options in (
        ('GIF', 4, {}), ('BMP', 5, {}), ('TGA', 7, {'compression': 'tga_rle'}), ('PCX', 19, {}),
        ('JPEG2000', 30, {}), ('JPEG2000', 31, {'no_jp2': True}),
    ):
        stream = io.BytesIO()
        image.save(stream, format=family, **options)
        verify_large_payload(worker, stream.getvalue(), (width, height, 0, format_id, 8, 8, 0),
                             bytes((96, 96, 96, 255)))
        print(f'PASS large {family} (format {format_id})')
    stream = io.BytesIO()
    image.save(stream, format='GIF', save_all=True,
               append_images=[Image.new('L', (width, height), 97)], duration=100)
    invoke(worker, stream.getvalue(), 4)
    stream = io.BytesIO()
    Image.new('RGB', (6000, 4000), (32, 96, 160)).save(stream, format='PCX')
    verify_large_payload(worker, stream.getvalue(), (6000, 4000, 0, 19, 8, 8, 0),
                         bytes((32, 96, 160, 255)))
    padded = bytearray(stream.getvalue()[:128])
    struct.pack_into('<H', padded, 66, 65534)
    invoke(worker, bytes(padded), 4)
    print('PASS 24 MP RGB PCX and excessive-padding rejection')
    profile = ImageCms.ImageCmsProfile(ImageCms.createProfile('sRGB')).tobytes()
    verify_large_payload(worker, profiled_bmp(width, height, equivalent_rgb_profile(profile)),
                         (width, height, 0, 5, 8, 8, 0, 1, 13), bytes((32, 96, 160, 255)))
    invoke(worker, profiled_bmp(width, height, different_rgb_profile(profile)), 4)
    stream = io.BytesIO()
    Image.new('RGB', (width, height), (32, 96, 160)).save(stream, format='JPEG2000')
    verify_large_payload(worker, profiled_jp2(stream.getvalue(), equivalent_rgb_profile(profile)),
                         (width, height, 0, 30, 8, 8, 0, 1, 13), bytes((32, 96, 160, 255)))
    invoke(worker, profiled_jp2(stream.getvalue(), different_rgb_profile(profile)), 4)
    print('PASS large profiled BMP and JP2 with nonmatching ICC rejection')
    plane = zlib.compress(bytes((96,)) * (width * height))
    for version, format_id in ((1, 32), (2, 33)):
        header = b'8BPS' + struct.pack('>H6xHIIHH', version, 1, height, width, 8, 1)
        encoded = header + bytes(12 if version == 1 else 16) + b'\0\2' + plane
        verify_large_payload(worker, encoded, (width, height, 0, format_id, 8, 8, 0),
                             bytes((96, 96, 96, 255)))
        print(f'PASS large PSD/PSB version {version}')
        profile = ImageCms.ImageCmsProfile(ImageCms.createProfile('sRGB')).tobytes()
        rgb_planes = zlib.compress(b''.join(bytes((value,)) * (width * height)
                                            for value in (32, 96, 160)))
        rgb_header = b'8BPS' + struct.pack('>H6xHIIHH', version, 3, height, width, 8, 3)
        for embedded, status in ((profile, 0), (different_rgb_profile(profile), 4)):
            resource = b'8BIM' + struct.pack('>H', 1039) + b'\0\0'
            resource += struct.pack('>I', len(embedded)) + embedded + bytes(len(embedded) % 2)
            encoded = rgb_header + bytes(4) + struct.pack('>I', len(resource)) + resource
            encoded += bytes(8 if version == 2 else 4) + b'\0\2' + rgb_planes
            if status == 0:
                verify_large_payload(worker, encoded, (width, height, 0, format_id, 8, 8, 0, 1, 13),
                                     bytes((32, 96, 160, 255)))
            else:
                invoke(worker, encoded, status)
        print(f'PASS profiled RGB PSD/PSB version {version}')
    pbm = f'P4\n{width} {height}\n'.encode() + bytes(width * height // 8)
    wbmp = b'\0\0\xa0\0\xa0\2' + b'\xff' * (width * height // 8)
    stream = io.BytesIO()
    Image.new('1', (width, height), 255).save(stream, format='XBM')
    xpm = f'! XPM2\n{width} {height} 1 1\na c #606060\n'.encode()
    xpm += (b'a' * width + b'\n') * height
    pgm = f'P5\n{width} {height}\n255\n'.encode() + bytes((96,)) * (width * height)
    pam = (f'P7\nWIDTH {width}\nHEIGHT {height}\nDEPTH 1\nMAXVAL 255\n'
           'TUPLTYPE GRAYSCALE\nENDHDR\n').encode() + bytes((96,)) * (width * height)
    for source, format_id, depth, value in (
        (pbm, 15, 1, 255), (wbmp, 22, 1, 255), (stream.getvalue(), 20, 1, 255),
        (xpm, 21, 8, 96), (pgm, 16, 8, 96), (pam, 18, 8, 96),
    ):
        verify_large_payload(worker, source, (width, height, 0, format_id, depth, 8, 0),
                             bytes((value, value, value, 255)))
        print(f'PASS large legacy raster format {format_id}')
    invoke(worker, pbm + b'P4\n1 1\n\0', 4)
    invoke(worker, b'P4\n1 1\n\0' + pbm, 4)


def verify_large_texture_surfaces(worker: Path) -> None:
    """Verify large LDR block surfaces, preserving multi-surface and HDR limits."""
    width, height = 4096, 4100
    blocks = (width // 4) * (height // 4)
    red = struct.pack('<HHI', 0xf800, 0x07e0, 0) * blocks
    ktx = b'\xabKTX 11\xbb\r\n\x1a\n' + struct.pack(
        '<13I', 0x04030201, 0, 1, 0, 0x83f0, 0x1907, width, height, 0, 0, 1, 1, 0)
    astc = b'\x13\xab\xa1\x5c\x04\x04\x01' + b''.join(
        value.to_bytes(3, 'little') for value in (width, height, 1))
    astc_block = b'\xfc\xfd' + b'\xff' * 6 + struct.pack('<4H', 65535, 0, 0, 65535)
    for source, format_id in (
        (dds(width, height, b'DXT1', red), 24),
        (ktx + struct.pack('<I', len(red)) + red, 25),
        (ktx2_one_level(131, 1, width, height, 128, (3, 3, 0, 0), 8,
                        [(0, 64, 0, 0, 0xffffffff)], red), 26),
        (astc + astc_block * blocks, 27),
    ):
        verify_large_payload(worker, source, (width, height, None, format_id, 8, 8, 0),
                             bytes((255, 0, 0, 255)))
        print(f'PASS large LDR texture format {format_id}')
    invoke(worker, dds(width, height, b'DXT1', red, levels=2), 4)
    invoke(worker, dds(width, height, b'DX10', b'', dxgi=95), 4)
    hdr_block = b'\xfc\xff' + b'\xff' * 6 + struct.pack('<4e', 1.0, 0.5, 0.25, 1.0)
    invoke(worker, astc + hdr_block * blocks, 4)


def verify_animation_cost(worker):
    """Measure independent SOURCE-frame access with a fixed, numerical workload."""
    frames = []
    for index in range(24):
        frame = Image.new('RGBA', (640, 480), (index * 7, 40, 80, 255))
        ImageDraw.Draw(frame).rectangle((index * 12, 50, index * 12 + 100, 250),
                                        fill=(255, 200, 10, 255))
        frames.append(frame)
    stream = io.BytesIO()
    frames[0].save(stream, format='PNG', save_all=True, append_images=frames[1:],
                   duration=40, loop=0, disposal=0, blend=0, optimize=False)
    source = stream.getvalue()
    for index in (0, 12, 23):
        measurements = []
        for _ in range(3):
            started = time.monotonic()
            result = invoke(worker, source, 0, index)
            measurements.append((time.monotonic() - started) * 1000)
            assert struct.unpack('<19I', result[:76])[15:] == (24, index, 40, 0)
            assert result[76:] == frames[index].tobytes()
        # Report observations rather than brittle machine-specific latency thresholds.
        print(f'PASS APNG frame {index} exact; median '
              f'{statistics.median(measurements):.1f} ms including pipe transfer')


def verify_long_sequences(worker):
    """Require exact first, middle, late and backward indexed sequence results."""
    for case in sequence_fixtures():
        for index in (0, case.count // 2, case.count - 1, 0):
            metrics = profile_sequence_worker(worker, case, index)
            print(f"PASS {case.name} index {index}/{case.count}: {metrics}")


def verify_mutations(worker, root):
    """Check fixed malformed probes across small frozen inputs without a fuzzer."""
    catalog = json.loads((root / 'catalog.json').read_text())['cases']
    covered = set()
    total = 0
    for case in catalog:
        family = case['format']
        if family in covered or case.get('source') != 'generated':
            continue
        data = (root / case['image']['path']).read_bytes()
        if len(data) < 16 or len(data) > 1024 * 1024:
            continue
        covered.add(family)
        changed = bytearray(data)
        changed[len(data) // 2] ^= 0x80
        for probe in (data[:8], data[:len(data) // 2], data[:-1], bytes(changed)):
            invoke(worker, probe)
            total += 1
    assert len(covered) >= 30
    print(f'PASS {total} deterministic malformed/mutation probes across {len(covered)} families')


def main():
    """Run bounded resource tests on the same native worker used by the widget."""
    worker, root = map(Path, sys.argv[1:])
    verify_large_raw(worker.resolve(), root)
    verify_large_still_rasters(worker.resolve())
    verify_large_additional_stills(worker.resolve(), root)
    verify_full_sdr8_budget(worker.resolve())
    verify_remaining_integer_stills(worker.resolve())
    verify_large_texture_surfaces(worker.resolve())
    verify_animation_cost(worker.resolve())
    verify_long_sequences(worker.resolve())
    verify_mutations(worker.resolve(), root)


if __name__ == '__main__':
    main()
