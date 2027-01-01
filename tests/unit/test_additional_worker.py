"""Verify additional still-image readers without authoring or layer APIs."""

import base64
import gzip
import hashlib
import os
import subprocess
import io
import json
import struct
import sys
import tempfile
import zlib
from array import array
from pathlib import Path

from PIL import Image, ImageCms
from test_decode_worker import invoke
from raw_fixture import develop_raw

FORMATS = ('JPEG 2000', 'J2K', 'PSD', 'PSB', 'SVG', 'SVGZ', 'Camera RAW')


def check(worker, name, data, family, width, height, depth, pixels, *,
          storage=8, alpha=False, hdr=False, transfer=13, tolerance=0):
    """Require the common header and numerical pixel oracle."""
    result = invoke(worker, data, 0, raw=True)
    assert struct.unpack('<15I', result[:60]) == (
        width, height, alpha, 30 + FORMATS.index(family), depth, storage,
        hdr, 1, transfer, 0, 0, 0, 0, 0, 0), name
    assert len(result[60:]) == len(pixels), name
    assert all(abs(a - b) <= tolerance for a, b in zip(result[60:], pixels)), name
    print(f'PASS {name}')


def native_raw_pixels(pixels):
    """Convert canonical little-endian RAW reference tuples to native byte order."""
    if sys.byteorder == 'little':
        return pixels
    samples = array('H')
    samples.frombytes(pixels)
    samples.byteswap()
    return samples.tobytes()


def frozen(worker, root):
    """Preserve the original pixel references, including RAW's eight-bit oracle."""
    for case in json.loads((root / 'catalog.json').read_text())['cases']:
        family = case['format']
        if family not in FORMATS or case.get('source') != 'generated':
            continue
        info = case['expected']
        path = root / case['image']['path']
        data = path.read_bytes()
        oracle = (root / case['references'][0]['artifact']['path']).read_bytes()
        if family == 'Camera RAW':
            width, height, pixels = develop_raw(path, depth=16)
            native = native_raw_pixels(pixels)
            check(worker, case['id'], data, family, width, height, 16, native,
                  storage=16, transfer=1)
            assert bytes(v[0] >> 8 for v in struct.iter_unpack('<H', pixels)) == oracle
        else:
            check(worker, case['id'], data, family, info['width_px'],
                  info['height_px'], info['bit_depth'], oracle,
                  alpha=info['has_alpha'])


def jpeg2000(worker):
    """Use Pillow/OpenJPEG fixture generation with independent pixel expectations."""
    for codestream, family in ((False, 'JPEG 2000'), (True, 'J2K')):
        source = Image.new('RGBA', (3, 2), (19, 81, 203, 128))
        stream = io.BytesIO()
        source.save(stream, format='JPEG2000', no_jp2=codestream)
        check(worker, family + ' lossless RGBA', stream.getvalue(), family,
              3, 2, 8, source.tobytes(), alpha=True)
        source = Image.new('I;16', (3, 2))
        source.frombytes(struct.pack('<6H', 1, 123, 4097, 32768, 65534, 65535))
        stream = io.BytesIO()
        source.save(stream, format='JPEG2000', no_jp2=codestream)
        pixels = b''.join(struct.pack('=4H', v, v, v, 65535)
                          for v in (1, 123, 4097, 32768, 65534, 65535))
        check(worker, family + ' 16-bit gray', stream.getvalue(), family,
              3, 2, 16, pixels, storage=16)
        invoke(worker, stream.getvalue()[:-9], 3)
        print(f'PASS {family} truncated codestream')
    source = Image.new('RGB', (32, 32))
    source.putdata([(x * 7, y * 7, (x + y) * 3)
                    for y in range(32) for x in range(32)])
    stream = io.BytesIO()
    source.save(stream, format='JPEG2000', irreversible=True,
                quality_mode='rates', quality_layers=[8])
    actual = Image.open(io.BytesIO(stream.getvalue())).convert('RGBA').tobytes()
    check(worker, 'JP2 lossy reference', stream.getvalue(), 'JPEG 2000',
          32, 32, 8, actual, tolerance=1)

    # The JP2 colr box declares full-resolution sYCC instead of sRGB.
    source = Image.new('RGB', (3, 2), (128, 128, 128))
    stream = io.BytesIO()
    source.save(stream, format='JPEG2000')
    data = bytearray(stream.getvalue())
    color = data.index(b'colr')
    assert data[color + 4] == 1
    struct.pack_into('>I', data, color + 7, 18)
    check(worker, 'JP2 enumerated sYCC', bytes(data), 'JPEG 2000',
          3, 2, 8, bytes((128, 128, 128, 255)) * 6)

    # Rebuild the JP2 header around a real RGB ICC profile, preserving the codestream.
    data = stream.getvalue()
    color = data.index(b'colr') - 4
    header = data.index(b'jp2h') - 4
    old_length = struct.unpack_from('>I', data, color)[0]
    profile = ImageCms.ImageCmsProfile(ImageCms.createProfile('sRGB')).tobytes()
    new_box = struct.pack('>I4s3B', len(profile) + 11, b'colr', 2, 0, 0) + profile
    rebuilt = bytearray(data[:color] + new_box + data[color + old_length:])
    struct.pack_into('>I', rebuilt, header, struct.unpack_from('>I', data, header)[0]
                     + len(new_box) - old_length)
    actual = invoke(worker, bytes(rebuilt), 0, raw=True)
    assert struct.unpack('<9I', actual[:36]) == (3, 2, 0, 30, 8, 32, 0, 1, 8)
    expected = ((128 / 255 + 0.055) / 1.055) ** 2.4
    assert all(abs(v[0] - expected) < .002 for i, v in enumerate(
        struct.iter_unpack('=f', actual[60:])) if i % 4 != 3)
    print('PASS JP2 embedded ICC converted to linear RGB')


def psd(version, width, height, depth, mode, planes, compression=0,
        palette=b'', resources=b'', alpha=False, alternate_alpha=False):
    """Build only the documented header, bounded sections and stored composite."""
    channels = len(planes)
    data = struct.pack('>4sH6sHIIHH', b'8BPS', version, bytes(6), channels,
                       height, width, depth, mode)
    data += struct.pack('>I', len(palette)) + palette
    data += struct.pack('>I', len(resources)) + resources
    length_type = '>Q' if version == 2 else '>I'
    info = struct.pack(length_type, 2) + struct.pack('>h', -1) if alpha else b''
    if alternate_alpha:
        tag = b'Lr16' if depth == 16 else b'Lr32'
        info = (struct.pack(length_type, 0) + bytes(4) + b'8BIM' + tag +
                struct.pack(length_type, 2) + struct.pack('>h', -1))
    data += struct.pack(length_type, len(info)) + info
    data += struct.pack('>H', compression)
    stride = (width * depth + 7) // 8
    rows = [plane[y:y + stride] for plane in planes
            for y in range(0, len(plane), stride)]
    if compression == 0:
        return data + b''.join(rows)
    if compression == 1:
        encoded = [bytes((len(row) - 1,)) + row for row in rows]
        count_type = '>I' if version == 2 else '>H'
        return data + b''.join(struct.pack(count_type, len(row))
                               for row in encoded) + b''.join(encoded)
    if compression == 3:
        predicted = []
        for row in rows:
            if depth == 16:
                values = [v[0] for v in struct.iter_unpack('>H', row)]
                predicted.append(struct.pack('>' + 'H' * len(values), values[0],
                    *((b - a) % 65536 for a, b in zip(values, values[1:]))))
            else:
                if depth == 32:
                    row = b''.join(row[c::4] for c in range(4))
                predicted.append(bytes((row[0], *((b - a) % 256
                    for a, b in zip(row, row[1:])))))
        rows = predicted
    return data + zlib.compress(b''.join(rows))


def photoshop(worker):
    """Check composite-only decoding across PSD/PSB compression and precision."""
    for version, family in ((1, 'PSD'), (2, 'PSB')):
        for compression in range(4):
            planes = [bytes((1, 2, 4, 8)), bytes((20, 40, 60, 80)),
                      bytes((255, 128, 64, 32))]
            data = psd(version, 2, 2, 8, 3, planes, compression)
            rgba = b''.join(bytes((*values, 255)) for values in zip(*planes))
            check(worker, f'{family} compression {compression}', data, family,
                  2, 2, 8, rgba)
        values = (1, 32768, 65534, 65535)
        data = psd(version, 2, 2, 16, 1, [struct.pack('>4H', *values)], 3)
        pixels = b''.join(struct.pack('=4H', v, v, v, 65535) for v in values)
        check(worker, f'{family} 16-bit prediction', data, family,
              2, 2, 16, pixels, storage=16)
        values = (0.25, 4.0, 0.5, 2.0)
        data = psd(version, 2, 2, 32, 1, [struct.pack('>4f', *values)], 3)
        pixels = b''.join(struct.pack('=4f', v, v, v, 1) for v in values)
        check(worker, f'{family} float prediction', data, family,
              2, 2, 32, pixels, storage=32, hdr=True, transfer=8)
        # Conventional merged colors are white-matted before storage. Alpha=1/3
        # makes these integer expectations exact, including 16-bit samples.
        data = psd(version, 3, 1, 8, 3,
                   [bytes((255, 32, 255)), bytes((170, 64, 255)),
                    bytes((170, 96, 255)), bytes((85, 255, 0))], alpha=True)
        check(worker, f'{family} merged white matte', data, family, 3, 1, 8,
              bytes((255, 0, 0, 85, 32, 64, 96, 255, 0, 0, 0, 0)), alpha=True)
        data = psd(version, 1, 1, 8, 3,
                   [b'\xff', b'\x7f', b'\x7f', b'\x80'], alpha=True)
        check(worker, f'{family} audit half-alpha red', data, family, 1, 1, 8,
              bytes((255, 0, 0, 128)), alpha=True)
        data = psd(version, 2, 1, 16, 1,
                   [struct.pack('>2H', 43731, 456), struct.pack('>2H', 21845, 65535)],
                   alternate_alpha=True)
        check(worker, f'{family} alternate 16-bit merged white matte', data, family,
              2, 1, 16, struct.pack('=8H', 123, 123, 123, 21845, 456, 456, 456, 65535),
              storage=16, alpha=True)
        data = psd(version, 1, 1, 32, 3,
                   [struct.pack('>f', v) for v in (2.5, .625, .5, .5)],
                   alternate_alpha=True)
        check(worker, f'{family} float HDR merged white matte', data, family,
              1, 1, 32, struct.pack('=4f', 4, .25, 0, .5), storage=32,
              alpha=True, hdr=True, transfer=8)
        data = psd(version, 1, 1, 32, 3,
                   [struct.pack('>f', v) for v in (float('nan'), .5, .5, 0)],
                   alternate_alpha=True)
        invoke(worker, data, 3)
        print(f'PASS {family} nonfinite transparent merged sample rejection')
        # A positive or absent layer count must not turn spot channels into alpha.
        data = psd(version, 2, 1, 8, 3, [b'\x10\x20', b'\x30\x40',
                                       b'\x50\x60', b'\x80\xff'])
        check(worker, f'{family} extra channel ignored', data, family, 2, 1, 8,
              bytes((16, 48, 80, 255, 32, 64, 96, 255)))
        invoke(worker, data[:-1], 3)
        print(f'PASS {family} truncated composite')
    palette = bytes(range(256)) + bytes(reversed(range(256))) + bytes(256)
    data = psd(1, 2, 1, 8, 2, [b'\x01\x80'], palette=palette)
    check(worker, 'PSD indexed palette', data, 'PSD', 2, 1, 8,
          bytes((1, 254, 0, 255, 128, 127, 0, 255)))
    data = psd(1, 2, 1, 1, 0, [b'\x80'])
    check(worker, 'PSD bitmap polarity', data, 'PSD', 2, 1, 1,
          bytes((0, 0, 0, 255, 255, 255, 255, 255)))
    data = psd(1, 1, 1, 8, 4, [b'\xff', b'\x00', b'\x80', b'\xff'])
    check(worker, 'PSD unprofiled CMYK', data, 'PSD', 1, 1, 8,
          bytes((255, 0, 128, 255)))
    profile = ImageCms.ImageCmsProfile(ImageCms.createProfile('sRGB')).tobytes()
    resource = (b'8BIM' + struct.pack('>H', 1039) + bytes(2) +
                struct.pack('>I', len(profile)) + profile + bytes(len(profile) % 2))
    data = psd(1, 1, 1, 8, 3, [b'\x80'] * 3, resources=resource)
    result = invoke(worker, data, 0, raw=True)
    assert struct.unpack('<9I', result[:36]) == (1, 1, 0, 32, 8, 32, 0, 1, 8)
    assert all(abs(v - .21586) < .002 for v in struct.unpack('=4f', result[60:])[:3])
    print('PASS PSD embedded ICC')
    invoke(worker, psd(1, 1, 1, 32, 1, [struct.pack('>f', float('nan'))]), 3)
    print('PASS PSD nonfinite float rejection')


def photoshop_rgb8(worker):
    """Verify opaque byte planes across PSD/PSB compression and ignored spot channels."""
    for version, family in ((1, 'PSD'), (2, 'PSB')):
        for compression in range(4):
            for width, height in ((128, 2), (17, 3), (1, 1)):
                for channels in (3, 4, 5):
                    # Each channel has distinct values, including every byte at 128x2.
                    planes = [bytes((index * (1 + 2 * channel) + channel * 17) % 256
                                    for index in range(width * height))
                              for channel in range(channels)]
                    pixels = b''.join(bytes((*values, 255)) for values in zip(*planes[:3]))
                    data = psd(version, width, height, 8, 3, planes, compression)
                    check(worker, f'{family} RGB8 {width}x{height} compression={compression} '
                          f'channels={channels}', data, family, width, height, 8, pixels)
                    invoke(worker, data[:-1], 3)
                    invoke(worker, data + b'\0', 3)
    print('PASS PSD/PSB RGB8 truncated and trailing composite rejection')


def binary32(value: float) -> float:
    """Round one reference calculation to IEEE single precision."""
    return struct.unpack('=f', struct.pack('=f', value))[0]


def photoshop_integer_samples(worker):
    """Check every integer gray sample and every RGB8 sample/alpha combination."""
    samples = bytes(range(256)) * 256
    alpha = bytes(value for value in range(256) for _ in range(256))
    normalized = [binary32(value / 255) for value in range(256)]
    # Independently compute the conventional white-matte removal, including
    # single-precision rounding at the format's normalized sample boundaries.
    straight = []
    for opacity in normalized:
        row = bytearray(256)
        if opacity > 0:
            for sample, color in enumerate(normalized):
                unmatte = min(1, max(0, (color - (1 - opacity)) / opacity))
                scaled = binary32(binary32(unmatte) * 255)
                row[sample] = int(scaled + 0.5)
        straight.append(bytes(row))
    rgb = [samples, samples[::-1], bytes(value ^ 0x55 for value in samples)]
    rgba = bytes(value for r, g, b, a in zip(*rgb, alpha)
                 for value in (straight[a][r], straight[a][g], straight[a][b], a))
    gray = struct.pack('>65536H', *range(65536))
    gray_rgba = b''.join(struct.pack('=4H', value, value, value, 65535)
                         for value in range(65536))
    for version, family in ((1, 'PSD'), (2, 'PSB')):
        for compression in (0, 2, 3):
            data = psd(version, 256, 256, 8, 3, rgb + [alpha], compression, alpha=True)
            check(worker, f'{family} exhaustive RGB8 alpha compression={compression}',
                  data, family, 256, 256, 8, rgba, alpha=True)
            data = psd(version, 256, 256, 16, 1, [gray], compression)
            check(worker, f'{family} exhaustive gray16 compression={compression}',
                  data, family, 256, 256, 16, gray_rgba, storage=16)


def vectors(worker):
    """Exercise viewport inference, transparent output and isolation policy."""
    data = (b'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 2 1">'
            b'<rect width="1" height="1" fill="red" opacity="0.5"/></svg>')
    for family, encoded in (('SVG', data), ('SVGZ', gzip.compress(data))):
        check(worker, family + ' viewBox and alpha', encoded, family, 2, 1, 8,
              bytes((255, 0, 0, 128, 0, 0, 0, 0)), alpha=True)
    check(worker, 'SVG UTF-16 document', data.decode().encode('utf-16'),
          'SVG', 2, 1, 8, bytes((255, 0, 0, 128, 0, 0, 0, 0)), alpha=True)
    with tempfile.TemporaryDirectory() as directory:
        path = Path(directory) / 'external.png'
        Image.new('RGBA', (1, 1), (255, 0, 0, 255)).save(path)
        svg = (f'<svg xmlns="http://www.w3.org/2000/svg" width="1" height="1">'
               f'<image href="{path.as_uri()}" width="1" height="1"/></svg>')
        check(worker, 'SVG external file blocked without base URI', svg.encode(),
              'SVG', 1, 1, 8, bytes(4), alpha=True)
    stream = io.BytesIO()
    Image.new('RGBA', (1, 1), (12, 34, 56, 255)).save(stream, format='PNG')
    embedded = base64.b64encode(stream.getvalue()).decode()
    svg = (f'<svg xmlns="http://www.w3.org/2000/svg" width="1" height="1">'
           f'<image href="data:image/png;base64,{embedded}" '
           'width="1" height="1"/></svg>')
    check(worker, 'SVG embedded raster', svg.encode(), 'SVG', 1, 1, 8,
          bytes((12, 34, 56, 255)))
    svg = (b'<svg xmlns="http://www.w3.org/2000/svg" width="1in" height="0.5in">'
           b'<rect width="100%" height="100%" fill="red"/></svg>')
    check(worker, 'SVG physical units at 96 DPI', svg, 'SVG', 96, 48, 8,
          bytes((255, 0, 0, 255)) * 96 * 48)
    for unit in ('96px', '1in', '2.54cm', '25.4mm', '72pt', '6pc'):
        for width, height in ((unit, '100%'), ('100%', unit)):
            svg = (f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 2 1" '
                   f'width="{width}" height="{height}">'
                   '<rect width="100%" height="100%" fill="red"/></svg>').encode()
            w, h = (96, 48) if width == unit else (192, 96)
            for family, encoded in (('SVG', svg), ('SVGZ', gzip.compress(svg))):
                check(worker, f'{family} mixed units {width} x {height}', encoded,
                      family, w, h, 8, bytes((255, 0, 0, 255)) * w * h)
    # XML detection must not intercept a TGA image ID length equal to '<'.
    for length in (0, 32, 60, 255):
        tga = (struct.pack('<BBBHHBHHHHBB', length, 0, 2, 0, 0, 0,
                           0, 0, 1, 1, 24, 32) + bytes(length) + b'\x56\x34\x12')
        result = invoke(worker, tga, 0, raw=True)
        assert struct.unpack('<15I', result[:60]) == (
            1, 1, 0, 7, 8, 8, 0, 1, 13, 0, 0, 0, 0, 0, 0)
        assert result[60:] == b'\x12\x34\x56\xff'
        print(f'PASS TGA image ID length {length}')
    invoke(worker, gzip.compress(data)[:-4], 3)
    invoke(worker, gzip.compress(gzip.compress(data)), 3)
    invoke(worker, gzip.compress(b' ' * (32 * 1024 * 1024 + 1)), 4)
    invoke(worker, b'<svg xmlns="http://www.w3.org/2000/svg" '
           b'width="8193" height="1"/>', 4)
    invoke(worker, b'<svg xmlns="http://www.w3.org/2000/svg">', 3)
    print('PASS SVG/SVGZ corruption, nested gzip and resource limits')


def raw_orientation(worker, root):
    """Compare the oriented developed image against the independent LibRaw API."""
    original = root / 'images/raw-synthetic-dng.dng'
    data = bytearray(original.read_bytes())
    # Replace the optional XResolution tag with Orientation=6 in the frozen LE IFD.
    count = struct.unpack_from('<H', data, 8)[0]
    for offset in range(10, 10 + count * 12, 12):
        if struct.unpack_from('<H', data, offset)[0] == 282:
            struct.pack_into('<HHII', data, offset, 274, 3, 1, 6)
            break
    else:
        raise AssertionError('Missing replaceable DNG resolution tag')
    with tempfile.TemporaryDirectory() as directory:
        path = Path(directory) / 'oriented.dng'
        path.write_bytes(data)
        width, height, pixels = develop_raw(path, depth=16)
        native = native_raw_pixels(pixels)
        check(worker, 'RAW orientation and 16-bit development', bytes(data),
              'Camera RAW', width, height, 16, native, storage=16, transfer=1)
        _, _, unrotated = develop_raw(original, depth=16)
        assert pixels != unrotated
    invoke(worker, original.read_bytes()[:len(data) // 2], 3)
    print('PASS RAW truncated sensor rejection')


def external_raw(worker, root):
    """Qualify local checksum-pinned camera files without downloading them."""
    cases = json.loads((root / 'sources.json').read_text())['approved']
    missing = []
    accepted = 0
    limited = 0
    for case in cases:
        if case['format'] != 'Camera RAW':
            continue
        artifact = case['artifact']
        path = root / artifact['path']
        if not path.is_file():
            missing.append(case['id'])
            continue
        assert path.stat().st_size <= artifact['max_size'], case['id']
        data = path.read_bytes()
        assert hashlib.sha256(data).hexdigest() == artifact['sha256'], case['id']
        result = subprocess.run(['/usr/bin/prlimit', '--as=805306368:805306368',
                                 '--cpu=5:5', '--', str(worker)], input=data,
                                capture_output=True, timeout=20,
                                env={**os.environ, 'OMP_NUM_THREADS': '1',
                                     'RAYON_NUM_THREADS': '1'})
        if result.returncode == 4:
            assert not result.stdout
            print(f'LIMIT {case["id"]}: not qualified for viewing under current limits')
            limited += 1
            continue
        assert result.returncode == 0, (case['id'], result.returncode)
        width, height, pixels = develop_raw(path, depth=16)
        native = native_raw_pixels(pixels)
        assert struct.unpack('<9I', result.stdout[:36]) == (
            width, height, 0, 36, 16, 16, 0, 1, 1)
        assert result.stdout[60:] == native, case['id']
        print(f'PASS {case["id"]} — {case["make"]} {case["model"]}')
        accepted += 1
    print(f'External RAW: {accepted} qualified, {limited} resource-limited, '
          f'{len(missing)} missing')
    return 1 if missing or limited else 0


def main():
    """Run all mandatory locally generated Priority 9 cases."""
    worker, root = Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve()
    if '--external-raw' in sys.argv[3:]:
        return external_raw(worker, root)
    frozen(worker, root)
    jpeg2000(worker)
    photoshop(worker)
    photoshop_rgb8(worker)
    photoshop_integer_samples(worker)
    vectors(worker)
    raw_orientation(worker, root)
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
