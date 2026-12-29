"""Verify indexed presentations, animation timing and bounded selection."""

import json
import math
import struct
import subprocess
import sys
import zlib
from pathlib import Path

from test_color_worker import embedded_profile, encode, linear_sample
from test_decode_worker import compare_pixels
from test_texture_worker import dds, ktx2_one_level


CASES = {
    'apng-frames', 'gif-frames', 'gif-disposal', 'webp-frames', 'tiff-pages',
    'avif-animation', 'heif-collection', 'ico-multiple', 'icns-multiple',
    'ktx-mipmaps', 'heif-hevc-collection', 'jxl-animation',
}


def decode(worker, source, index, status=0):
    """Check the exact indexed response size, including its selected index."""
    result = subprocess.run([str(worker), '--image-index', str(index)],
                            input=source, capture_output=True, timeout=15)
    assert result.returncode == status, (index, result.returncode, result.stderr)
    if status:
        assert not result.stdout
        return None, None
    header = struct.unpack('<19I', result.stdout[:76])
    pixels = result.stdout[76:]
    assert len(pixels) == header[0] * header[1] * 4 * (header[5] // 8)
    if index != 'default':
        assert header[16] == index
    return header, pixels


def validated_selection(worker, source, index, count, status=0, codec='jxl'):
    """Exercise the private selection path only after a complete initial decode."""
    command = [str(worker), f'--validated-{codec}-index', str(index), str(count)]
    result = subprocess.run(command, input=source, capture_output=True, timeout=15)
    assert result.returncode == status, (index, count, result.returncode, result.stderr)
    if status:
        assert not result.stdout
        return None, None
    return struct.unpack('<19I', result.stdout[:76]), result.stdout[76:]


def avif_ranges(worker, root, generator):
    """Check exact adjacent AVIF outputs, admission, and private command bounds."""
    source = subprocess.check_output([str(generator)], timeout=60)
    for index, count in ((0, 8), (64, 8), (121, 7), (126, 2)):
        expected = bytearray()
        for selected in range(index, index + count):
            header, pixels = decode(worker, source, selected)
            assert header[:9] == (320, 240, 0, 9, 8, 8, 0, 1, 13)
            assert header[15:] == (128, selected, 40, 0)
            rgba = bytes((selected, (selected * 3 + 19) % 256,
                          (selected * 7 + 31) % 256, 255))
            assert pixels == rgba * (320 * 240)
            expected.extend(struct.pack('<19I', *header) + pixels)
        result = subprocess.run([str(worker), '--avif-range-index', str(index),
                                 str(count)], input=source, capture_output=True,
                                timeout=15, check=True)
        assert result.stdout == expected
    keyed = subprocess.check_output([str(generator), '--keyframes'], timeout=60)
    expected = b''.join(struct.pack('<19I', *header) + pixels
                        for header, pixels in (decode(worker, keyed, i)
                                               for i in range(112, 120)))
    result = subprocess.run([str(worker), '--avif-range-index', '112', '8'],
                            input=keyed, capture_output=True, timeout=15, check=True)
    assert result.stdout == expected
    large = subprocess.check_output([str(generator), '--large'], timeout=60)
    assert decode(worker, large, 0)[0][:2] == (640, 480)
    result = subprocess.run([str(worker), '--avif-range-index', '0', '4'],
                            input=large, capture_output=True, timeout=15)
    assert result.returncode == 2 and not result.stdout
    for index, count in (('default', 2), (-1, 2), (0, 0), (0, 1), (0, 9),
                         (4095, 2), (4096, 2), (0, '999999999999999')):
        result = subprocess.run([str(worker), '--avif-range-index', str(index),
                                 str(count)], input=source, capture_output=True,
                                timeout=15)
        assert result.returncode == 3 and not result.stdout
    for data, index, count, status in (
            (source, 127, 2, 2), (source[:-1], 121, 7, None),
            ((root / 'images' / 'png-icc.png').read_bytes(), 0, 2, 3),
            ((root / 'images' / 'avif-sdr.avif').read_bytes(), 0, 2, 2)):
        result = subprocess.run([str(worker), '--avif-range-index', str(index),
                                 str(count)], input=data, capture_output=True,
                                timeout=15)
        assert result.returncode in ((2, 3) if status is None else (status,))
        assert not result.stdout
    print('PASS bounded dependent AVIF range fidelity and rejection')


def jxl_selections(worker, root, generator):
    """Validate independent and dependent indexed output, metadata and request bounds."""
    for mode in (None, '--dependent', '--hdr-alpha', '--lossy', '--lossy-dependent',
                 '--reference', '--icc', '--icc-alpha', '--long'):
        source = subprocess.check_output([str(generator)] + ([mode] if mode else []),
                                         timeout=60)
        initial, _ = decode(worker, source, 'default')
        count = 128 if mode == '--long' else 2 if mode == '--reference' else 3
        assert initial[15] == count
        for index in (0, count // 2, count - 1, 0):
            expected = decode(worker, source, index)
            assert validated_selection(worker, source, index, count) == expected
            assert expected[0][15:] == (
                count, index, 40 if mode == '--long' else
                100 * (index + (2 if mode == '--reference' else 1)),
                0 if mode == '--long' else 2)
            if mode in ('--dependent', '--reference'):
                red, green, blue = (bytes((255, 0, 0, 255)), bytes((0, 255, 0, 255)),
                                    bytes((0, 0, 255, 255)))
                pixels = (red * 6, green + red * 5, green + blue + red * 4)
                assert expected[1] == pixels[index + (1 if mode == '--reference' else 0)]
            if mode == '--hdr-alpha':
                assert expected[0][:9] == (3, 2, 1, 11, 16, 16, 1, 9, 16)
                assert expected[0][13] == 10000000
                rgba = struct.unpack('=24H', expected[1])
                assert rgba[:4] == (12000 + index * 8000, 23456, 34567,
                                    10000 + index * 15000)
            if mode in ('--icc', '--icc-alpha'):
                # The deliberately nonstandard profile must use float linear RGB,
                # not the ordinary encoded-RGB path. Compare alpha independently.
                assert expected[0][:9] == (
                    3, 2, int(mode == '--icc-alpha'), 11,
                    16 if mode == '--icc-alpha' else 8, 32, 0, 1, 8)
                rgba = struct.unpack('=24f', expected[1])
                alpha = (10000 + index * 15000) / 65535 if mode == '--icc-alpha' else 1
                assert all(math.isclose(value, alpha, abs_tol=1e-6)
                           for value in rgba[3::4])
        # Even a first-frame request for a new source must reject a malformed tail.
        decode(worker, source[:-1], 'default', 3)
        decode(worker, source[:-1], 0, 3)
        print(f'PASS JPEG XL validated selection fidelity {mode or "tiny"}')
    for index, count in (('default', 3), (-1, 3), (0, 1), (3, 3), (0, 4097),
                         (0, '999999999999999999'), (0, '')):
        validated_selection(worker, source, index, count, 3)
    for name in ('jxl-lossless.jxl', 'png-icc.png'):
        validated_selection(worker, (root / 'images' / name).read_bytes(), 0, 3, 3)
    # A trusted count cannot fabricate a missing selected output.
    source = subprocess.check_output([str(generator)], timeout=15)
    validated_selection(worker, source, 3, 4, 3)
    print('PASS private JPEG XL index/count/type bounds')


def frozen(worker, root):
    """Compare all frozen independent selection references without replacing them."""
    for case in json.loads((root / 'catalog.json').read_text())['cases']:
        if case['id'] not in CASES:
            continue
        data = (root / case['image']['path']).read_bytes()
        expected = case['expected']
        refs = case['references']
        delays = expected['frame_durations_ms']
        count = len(refs)
        plays = expected.get('loop_count', 1) if delays else 1
        if case['format'] == 'GIF' and plays:
            plays += 1
        for index, ref in enumerate(refs):
            header, pixels = decode(worker, data, index)
            assert header[15:] == (count, index, delays[index] if delays else 0,
                                   plays), (case['id'], header[15:])
            oracle = (root / ref['artifact']['path']).read_bytes()
            compare_pixels(pixels, oracle, ref['layout'], ref['max_error'],
                           ref['mean_error'])
            if case['id'] == 'jxl-animation' or case['format'] == 'GIF':
                codec = 'gif' if case['format'] == 'GIF' else 'jxl'
                assert validated_selection(worker, data, index, count,
                                           codec=codec) == (header, pixels)
            print(f'PASS {case["id"]} selection {index}')
        header, pixels = decode(worker, data, 'default')
        assert header[15] == count
        ref = refs[header[16]]
        compare_pixels(pixels, (root / ref['artifact']['path']).read_bytes(),
                       ref['layout'], ref['max_error'], ref['mean_error'])
        decode(worker, data, count, 3)
        print(f'PASS {case["id"]} default and index bounds')


def gif_selections(worker, root):
    """Check GIF restart, disposal, transparency, loop metadata and frame limits."""
    # Four-entry global palette, two columns and four rows. Clear codes keep the
    # independently encoded LZW stream at a fixed three-bit code width.
    prefix = b'GIF89a' + struct.pack('<HHBBB', 2, 4, 0x81, 0, 0)
    prefix += bytes((0, 0, 0, 255, 0, 0, 0, 255, 0, 0, 0, 255))
    source = prefix

    def frame(x, width, disposal, transparent, pixels, interlaced=False):
        """Encode a frame with a fixed-width LZW stream."""
        codes = [code for pixel in pixels for code in (4, pixel)] + [5]
        packed = sum(code << (3 * i) for i, code in enumerate(codes))
        data = packed.to_bytes((3 * len(codes) + 7) // 8, 'little')
        return (b'\x21\xf9\x04' + bytes((disposal * 4 + int(transparent), 4, 0, 0, 0)) +
                b'\x2c' +
                struct.pack('<HHHHB', x, 0, width, 4, 0x40 if interlaced else 0) +
                bytes((2, len(data))) + data + b'\0')

    source += frame(0, 2, 1, True, [0, 1] * 4)
    source += frame(0, 2, 3, False, [2] * 8)
    source += frame(1, 1, 1, False, [3] * 4)
    source += frame(0, 2, 2, False, [1] * 8)
    source += frame(1, 1, 1, True, [0, 1, 2, 3])
    source += frame(0, 2, 1, False, [1, 2, 3, 1, 2, 3, 1, 2], True)
    source += frame(0, 2, 1, True, [0, 3] * 4)
    # The loop extension deliberately follows the final frame.
    source += b'\x21\xff\x0bNETSCAPE2.0\x03\x01\x02\x00\x00\x3b'
    initial, _ = decode(worker, source, 'default')
    assert initial[15:] == (7, 0, 40, 3)
    for index in (0, 1, 2, 3, 4, 5, 6, 0):
        expected = decode(worker, source, index)
        assert expected[0][15:] == (7, index, 40, 3)
        assert validated_selection(worker, source, index, 7, codec='gif') == expected
    for index, count in (('default', 7), (-1, 7), (0, 1), (7, 7),
                         (0, 4097), (0, 8), (0, 6), (0, '999999999999999')):
        validated_selection(worker, source, index, count, 3, codec='gif')
    decode(worker, source[:-1], 'default', 3)
    decode(worker, source[:-1], 0, 3)
    # A structurally present but invalid compressed tail must also fail a full load.
    malformed = source[:-1] + b'\x2c' + struct.pack('<HHHHB', 0, 0, 2, 4, 0)
    malformed += b'\x02\x01\x3c\x00\x3b'
    decode(worker, malformed, 'default', 3)
    decode(worker, malformed, 0, 3)
    validated_selection(worker, source[:-1], 0, 7, 3, codec='gif')
    validated_selection(worker, (root / 'images' / 'png-icc.png').read_bytes(),
                        0, 7, 3, codec='gif')
    print('PASS GIF validated restart, dependency, interlace, late loops and bounds')

    # No later frame replaces the whole canvas: selection must replay history.
    frames = [frame(0, 2, 1, False, [1] * 8)]
    rgba = (bytes(4), bytes((255, 0, 0, 255)), bytes((0, 255, 0, 255)),
            bytes((0, 0, 255, 255)))
    columns = [1, 1]
    oracle = [rgba[1] * 8]
    for index in range(1, 128):
        column, color = index % 2, index % 3 + 1
        frames.append(frame(column, 1, 1, False, [color] * 4))
        columns[column] = color
        oracle.append((rgba[columns[0]] + rgba[columns[1]]) * 4)
    source = prefix + b''.join(frames) + b'\x3b'
    initial, pixels = decode(worker, source, 'default')
    assert initial[15:] == (128, 0, 40, 1) and pixels == oracle[0]
    for index in (0, 64, 127, 0):
        expected = decode(worker, source, index)
        assert expected[0][15:] == (128, index, 40, 1)
        assert expected[1] == oracle[index]
        assert validated_selection(worker, source, index, 128,
                                   codec='gif') == expected
    print('PASS GIF long dependent replay and analytical pixels')

    # Exercise the exact frame limit without a large decoded canvas.
    repeated = frame(0, 2, 1, True, [0, 1] * 4)
    source = prefix + repeated * 4096 + b'\x3b'
    initial, pixels = decode(worker, source, 'default')
    expected_pixels = (rgba[0] + rgba[1]) * 4
    assert initial[15:] == (4096, 0, 40, 1) and pixels == expected_pixels
    for index in (0, 2048, 4095, 0):
        expected = decode(worker, source, index)
        assert expected[0][15:] == (4096, index, 40, 1)
        assert expected[1] == expected_pixels
        assert validated_selection(worker, source, index, 4096,
                                   codec='gif') == expected
    excess = prefix + repeated * 4097 + b'\x3b'
    decode(worker, excess, 'default', 4)
    decode(worker, excess, 0, 4)
    validated_selection(worker, excess, 0, 4096, 4, codec='gif')
    # A still GIF cannot use the private animation path.
    validated_selection(worker, prefix + repeated + b'\x3b', 0, 2, 3, codec='gif')
    print('PASS GIF exact frame limit, excess count and still rejection')


def chunk(kind, data):
    """Encode a PNG chunk with an independently calculated checksum."""
    return (struct.pack('>I', len(data)) + kind + data +
            struct.pack('>I', zlib.crc32(kind + data)))


def apng(worker):
    """Exercise partial frames, alpha blending, restore and background disposal."""
    red = bytes((255, 0, 0, 255))
    green = bytes((0, 255, 0, 128))
    blue = bytes((0, 0, 255, 255))
    start = b'\x89PNG\r\n\x1a\n' + chunk(
        b'IHDR', struct.pack('>2I5B', 2, 1, 8, 6, 0, 0, 0))
    start += chunk(b'acTL', struct.pack('>2I', 4, 2))
    data = start
    sequence = 0
    for i, (width, x, dispose, blend, pixels) in enumerate((
        (2, 0, 0, 0, red * 2), (1, 0, 2, 1, green),
        (1, 1, 1, 0, blue), (1, 0, 0, 0, bytes(4)),
    )):
        data += chunk(b'fcTL', struct.pack('>5I2H2B', sequence, width, 1, x, 0,
                                          1, 10, dispose, blend))
        sequence += 1
        compressed = zlib.compress(b'\0' + pixels)
        if i == 0:
            data += chunk(b'IDAT', compressed)
        else:
            data += chunk(b'fdAT', struct.pack('>I', sequence) + compressed)
            sequence += 1
    data += chunk(b'IEND', b'')
    for index, expected in enumerate((red * 2, bytes((encode(127 / 255), encode(128 / 255), 0, 255)) + red,
                                      red + blue, bytes(8))):
        header, pixels = decode(worker, data, index)
        assert header[15:] == (4, index, 100, 2) and pixels == expected, index
        print(f'PASS APNG blend/disposal frame {index}')
    decode(worker, data[:-1], 0, 3)
    bad = bytearray(data)
    bad[44] ^= 1
    decode(worker, bad, 0, 3)
    print('PASS APNG truncated container and CRC rejection')
    # Default image is a fallback, not a member of the animation.
    data = start[:33] + chunk(b'acTL', struct.pack('>2I', 2, 1))
    data += chunk(b'IDAT', zlib.compress(b'\0' + red * 2))
    for index, pixel in enumerate((blue, green)):
        data += chunk(b'fcTL', struct.pack('>5I2H2B', index * 2, 2, 1, 0, 0,
                                          1, 10, 0, 0))
        data += chunk(b'fdAT', struct.pack('>I', index * 2 + 1) +
                      zlib.compress(b'\0' + pixel * 2))
    data += chunk(b'IEND', b'')
    assert decode(worker, data, 'default')[1] == blue * 2
    assert decode(worker, data, 1)[1] == green * 2
    print('PASS APNG separate default image excluded')



def apng_restart(worker):
    """Full SOURCE restarts must not skip canvas dependencies or restore-previous."""
    red = bytes((255, 0, 0, 255))
    green = bytes((0, 255, 0, 255))
    blue = bytes((0, 0, 255, 255))
    white = bytes((255, 255, 255, 255))
    data = b'\x89PNG\r\n\x1a\n' + chunk(
        b'IHDR', struct.pack('>2I5B', 2, 1, 8, 6, 0, 0, 0))
    data += chunk(b'acTL', struct.pack('>2I', 5, 1))
    sequence = 0
    for index, (width, x, dispose, pixels) in enumerate((
        (2, 0, 0, red * 2), (2, 0, 2, green * 2), (1, 1, 0, blue),
        (2, 0, 0, white * 2), (1, 0, 0, red),
    )):
        data += chunk(b'fcTL', struct.pack('>5I2H2B', sequence, width, 1, x, 0,
                                          1, 10, dispose, 0))
        sequence += 1
        raster = zlib.compress(b'\0' + pixels)
        if index == 0:
            data += chunk(b'IDAT', raster)
        else:
            data += chunk(b'fdAT', struct.pack('>I', sequence) + raster)
            sequence += 1
    data += chunk(b'IEND', b'')
    for index, expected in enumerate((red * 2, green * 2, red + blue,
                                      white * 2, red + white)):
        assert decode(worker, data, index)[1] == expected
        print(f'PASS APNG independent restart and restore frame {index}')
    corrupt = bytearray(data)
    corrupt[corrupt.index(b'IDAT') + 4] ^= 1
    decode(worker, corrupt, 4, 3)
    print('PASS APNG skipped-frame CRC rejection')


def two_frame_apng(depth, metadata, background, foreground):
    """Construct a two-frame, one-pixel APNG with independently encoded samples."""
    start = b'\x89PNG\r\n\x1a\n' + chunk(
        b'IHDR', struct.pack('>2I5B', 1, 1, depth, 6, 0, 0, 0))
    data = start + metadata + chunk(b'acTL', struct.pack('>2I', 2, 1))
    layout = '>4H' if depth == 16 else '>4B'
    for i, pixel in enumerate((background, foreground)):
        data += chunk(b'fcTL', struct.pack('>5I2H2B', i, 1, 1, 0, 0,
                                          1, 10, 0, i))
        raster = zlib.compress(b'\0' + struct.pack(layout, *pixel))
        data += (chunk(b'IDAT', raster) if i == 0 else
                 chunk(b'fdAT', struct.pack('>I', 2) + raster))
    return data + chunk(b'IEND', b'')


def apng_color(worker, root):
    """Check linear HDR and profiled OVER without altering frozen SDR references."""
    for transfer in (16, 18):
        background = (24000, 24000, 24000, 32768)
        foreground = (52000, 52000, 52000, 16384)
        metadata = chunk(b'cICP', bytes((9, transfer, 0, 1)))
        metadata += chunk(b'cLLi', struct.pack('>2I', 10000000, 2500000))
        data = two_frame_apng(16, metadata, background, foreground)
        values = []
        for pixel in (background, foreground):
            value = pixel[0] / 65535
            if transfer == 16:
                power = value ** (1 / 78.84375)
                linear = (max(power - .8359375, 0) /
                          (18.8515625 - 18.6875 * power)) ** (1 / .1593017578125)
                linear *= 10000 / 203
            else:
                scene = (value * value / 3 if value <= .5 else
                         (math.exp((value - .55991073) / .17883277) + .28466892) / 12)
                linear = scene ** 1.2 * 1000 / 203
            values.append(linear)
        a = foreground[3] / 65535
        b = background[3] / 65535 * (1 - a)
        expected = (values[0] * b + values[1] * a) / (a + b)
        for index, rgb, alpha in ((0, values[0], background[3] / 65535),
                                  (1, expected, a + b)):
            header, pixels = decode(worker, data, index)
            assert header[:9] == (1, 1, 1, 0, 16, 32, 1, 9, 8)
            assert header[11:13] == (10000000, 2500000)
            actual = struct.unpack('=4f', pixels)
            assert max(abs(x - y) for x, y in zip(actual, (rgb,) * 3 + (alpha,))) < .0001
            assert header[15:] == (2, index, 100, 1)
        print(f'PASS APNG linear HDR transfer {transfer} and alpha')
    profile = embedded_profile((root / 'images/png-icc.png').read_bytes())
    metadata = chunk(b'iCCP', b'sRGB\0\0' + zlib.compress(profile))
    data = two_frame_apng(8, metadata, (32, 96, 192, 255), (224, 128, 64, 128))
    header, pixels = decode(worker, data, 1)
    assert header[:9] == (1, 1, 1, 0, 8, 32, 0, 1, 8)
    expected = tuple((linear_sample(x) * 127 + linear_sample(y) * 128) / 255
                     for x, y in zip((32, 96, 192), (224, 128, 64))) + (1,)
    assert max(abs(x - y) for x, y in zip(struct.unpack('=4f', pixels), expected)) < .001
    print('PASS APNG embedded ICC linear OVER')
    data = two_frame_apng(8, chunk(b'gAMA', struct.pack('>I', 50000)),
                          (0, 0, 0, 255), (255, 255, 255, 128))
    header, pixels = decode(worker, data, 1)
    # The source gamma precision is retained before the final SDR normalization.
    expected = encode((round(math.sqrt(128 / 255) * 255) / 255) ** 2)
    assert pixels == bytes((expected, expected, expected, 255))
    print('PASS APNG explicit gamma OVER')
    for transfer in (1, 8, 13):
        data = two_frame_apng(8, chunk(b'cICP', bytes((1, transfer, 0, 1))),
                              (0, 0, 0, 255), (255, 255, 255, 128))
        header, pixels = decode(worker, data, 1)
        expected = (round((1.099 * (128 / 255) ** .45 - .099) * 255)
                    if transfer == 1 else 128 if transfer == 8 else encode(128 / 255))
        assert header[5:9] == (8, 0, 1, transfer)
        assert pixels == bytes((expected, expected, expected, 255))
        print(f'PASS APNG named SDR transfer {transfer}')
    data = two_frame_apng(8, b'', (0, 0, 0, 255), (255, 255, 255, 128))
    for metadata in (chunk(b'cICP', bytes((9, 16, 0, 1))),
                     chunk(b'gAMA', struct.pack('>I', 50000))):
        decode(worker, data[:-12] + metadata + data[-12:], 0, 3)
    print('PASS APNG late image-wide color metadata rejected')

def textures(worker):
    """Validate nondefault array, mip, cube and depth selections."""
    first = struct.pack('<HHI', 0xf800, 0x07e0, 0)
    other = struct.pack('<HHI', 0x07e0, 0, 0)
    source = bytearray(dds(4, 4, b'DX10', first + other * 2 + first,
                           levels=2, dxgi=72, mode=3))
    struct.pack_into('<I', source, 140, 2)
    for index, (width, color) in enumerate(((4, 0), (2, 1), (4, 1), (2, 0))):
        header, pixels = decode(worker, source, index)
        rgb = bytes((255, 0, 0, 255)) if color == 0 else bytes((0, 255, 0, 255))
        assert header[:2] == (width, width) and header[15] == 4
        assert pixels == rgb * width * width
    print('PASS DDS array/mip offsets')
    for layers, faces, depth in ((2, 1, 0), (0, 6, 0), (0, 1, 2), (2, 6, 0)):
        count = max(layers, 1) * faces * max(depth, 1)
        data = b''.join(bytes((i, 20, 30, 255)) for i in range(count))
        header = b'\xabKTX 11\xbb\r\n\x1a\n' + struct.pack(
            '<13I', 0x04030201, 0x1401, 1, 0x1908, 0x8058, 0x1908,
            1, 1, depth, layers, faces, 1, 0)
        size = 4 if faces == 6 and not layers else len(data)
        source = header + struct.pack('<I', size) + data
        for i in range(count):
            h, p = decode(worker, source, i)
            assert h[15] == count and p == data[i * 4:i * 4 + 4]
        samples = [(i * 8, 8, i if i < 3 else 15, 0, 255) for i in range(4)]
        source = bytearray(ktx2_one_level(37, 1, 1, 1, 1, (0, 0, 0, 0), 4,
                                          samples, data))
        struct.pack_into('<3I', source, 28, depth, layers, faces)
        for i in range(count):
            h, p = decode(worker, source, i)
            assert h[15] == count and p == data[i * 4:i * 4 + 4]
        print(f'PASS KTX/KTX2 indexed layers/faces/depth {layers}/{faces}/{depth}')

    # KTX2 stores smallest mip first; the logical selection order starts at base.
    samples = [(i * 8, 8, i if i < 3 else 15, 0, 255) for i in range(4)]
    source = ktx2_one_level(37, 1, 2, 2, 1, (0, 0, 0, 0), 4,
                            samples, bytes(16))
    dfd_size = struct.unpack_from('<I', source, 52)[0]
    dfd = source[104:104 + dfd_size]
    base = bytes((10, 20, 30, 255)) * 4
    small = bytes((40, 50, 60, 255))
    for scheme in (0, 3):
        header = bytearray(source[:80])
        struct.pack_into('<3I', header, 40, 2, scheme, 128)
        payload = [zlib.compress(p) if scheme else p for p in (base, small)]
        offset = 128 + len(dfd)
        small_offset = (offset + 3) & ~3
        base_offset = (small_offset + len(payload[1]) + 3) & ~3
        result = (header + struct.pack('<6Q', base_offset, len(payload[0]), 16,
                                      small_offset, len(payload[1]), 4) + dfd)
        result += bytes(small_offset - len(result)) + payload[1]
        result += bytes(base_offset - len(result)) + payload[0]
        for index, expected in enumerate((base, small)):
            h, p = decode(worker, result, index)
            assert h[15] == 2 and p == expected
        print(f'PASS KTX2 reversed mip offsets, supercompression {scheme}')


def netpbm_delimiters(worker):
    """Preserve binary LF samples at CR-only and CRLF collection boundaries."""
    tail = b'P5\n1 1\n255\n\x7f'
    tail_pixels = bytes((127, 127, 127, 255))
    cases = (
        (b'P4\r9 1', b'\x0a\x23', (9, 1, 0, 15, 1, 8),
         bytes(value for v in (255, 255, 255, 255, 0, 255, 0, 255, 255)
               for value in (v, v, v, 255))),
        (b'P5\r3 1\r255', b'\x0a\x23\x20', (3, 1, 0, 16, 8, 8),
         bytes(value for v in (10, 35, 32) for value in (v, v, v, 255))),
        (b'P5\r1 1\r65535# comment', b'\x0a\x23', (1, 1, 0, 16, 16, 16),
         struct.pack('=4H', 0x0a23, 0x0a23, 0x0a23, 65535)),
        (b'P6\r1 1\r255', b'\x0a\x23\x20', (1, 1, 0, 17, 8, 8), bytes((10, 35, 32, 255))),
        (b'P6\r1 1\r65535', b'\x0a\x23\x20\x50\x00\x23', (1, 1, 0, 17, 16, 16),
         struct.pack('=4H', 0x0a23, 0x2050, 0x0023, 65535)),
        # A true CRLF raster can end with P; the following magic must still align.
        (b'P5\r2 1\r255', b'\x0aP', (2, 1, 0, 16, 8, 8),
         bytes((10, 10, 10, 255, 80, 80, 80, 255))),
    )
    for prefix, raster, metadata, expected in cases:
        for delimiter in (b'\r', b'\r\n', b'\n'):
            frame = prefix + delimiter + raster
            header, pixels = decode(worker, frame, 0)
            assert header[:6] == metadata and header[15:] == (1, 0, 0, 1) and pixels == expected
            for frames, target in (((frame, tail), 0), ((tail, frame, tail), 1), ((tail, frame), 1)):
                collection = b''.join(frames)
                for index in range(len(frames)):
                    selected, pixels = decode(worker, collection, index)
                    assert selected[15:] == (len(frames), index, 0, 1)
                    if index == target:
                        assert selected[:15] == header[:15] and pixels == expected
                    else:
                        assert selected[:6] == (1, 1, 0, 16, 8, 8) and pixels == tail_pixels
                assert decode(worker, collection, 'default') == decode(worker, collection, 0)
        cr = prefix + b'\r' + raster
        for bad in (b'P5\n1 1\n255\n', b'P9\n1 1\n', b'P5x', b'P5\n1 1\n3\n\x04'):
            decode(worker, cr + bad, 0, 3)
            decode(worker, tail + cr + bad, 1, 3)
        decode(worker, cr + b'P5\n8193 1\n255\n', 0, 4)

    # Lookahead recognizes the ordinary plain and PAM magics as well.
    head = b'P5\r1 1\r255\r\x0a'
    pam = (b'P7\r\nWIDTH 1\r\nHEIGHT 1\r\nDEPTH 2\r\nMAXVAL 255\r\n'
           b'TUPLTYPE GRAYSCALE_ALPHA\r\nENDHDR\r\n\x23\x80')
    for next_frame, next_pixels in ((b'P1\t1 1\n0\n', bytes((255, 255, 255, 255))),
                                     (pam, bytes((35, 35, 35, 128)))):
        assert decode(worker, head + next_frame, 0)[1] == bytes((10, 10, 10, 255))
        assert decode(worker, head + next_frame, 1)[1] == next_pixels

    # Both interpretations can consume a valid raster when a gap follows LF.
    # Retain CRLF in this genuinely ambiguous case; do not backtrack.
    ambiguous = b'P5\r1 1\r255\r\n\x20' + tail
    header, pixels = decode(worker, ambiguous, 0)
    assert header[15:] == (2, 0, 0, 1) and pixels == bytes((32, 32, 32, 255))
    assert decode(worker, ambiguous, 1)[1] == tail_pixels
    # A hash-valued sample remains data, not a comment at the raster start.
    hash_frame = b'P5\r1 1\r255\r\n#' + tail
    assert decode(worker, hash_frame, 0)[1] == bytes((35, 35, 35, 255))
    assert decode(worker, hash_frame, 1)[1] == tail_pixels
    print('PASS Netpbm CR, CRLF and LF binary collection delimiters and malformed tails')


def netpbm(worker):
    """Check mixed Netpbm images and bounds without a collection cache."""
    data = b'P5\n1 1\n255\n\x11P6\n1 1\n255\n\x01\x02\x03'
    for index, expected in enumerate((bytes((17, 17, 17, 255)), bytes((1, 2, 3, 255)))):
        header, pixels = decode(worker, data, index)
        assert header[15:] == (2, index, 0, 1) and pixels == expected
    decode(worker, data, 2, 3)
    decode(worker, data[:-1], 0, 3)
    print('PASS Netpbm mixed collection and malformed tail')

    # Exercise every raster encoding, full and restricted sample ranges, and alpha.
    # The same frame is selected on its own and inside the mixed collection.
    full_pam = (b'P7\nWIDTH 1\nHEIGHT 1\nDEPTH 4\nMAXVAL 65535\n'
                b'TUPLTYPE RGB_ALPHA\nENDHDR\n')
    gray_pam = (b'P7\nWIDTH 1\nHEIGHT 1\nDEPTH 2\nMAXVAL 4095\n'
                b'TUPLTYPE GRAYSCALE_ALPHA\nENDHDR\n')
    cases = (
        (b'P1\n2 1\n01\n', (2, 1, 0, 15, 1, 8), bytes((255, 255, 255, 255, 0, 0, 0, 255))),
        (b'P2\n1 1\n10\n5 # comment\n', (1, 1, 0, 16, 4, 8), bytes((128, 128, 128, 255))),
        (b'P3\n1 1\n3\n1 2 3\n', (1, 1, 0, 17, 2, 8), bytes((85, 170, 255, 255))),
        (b'P4\n9 1\n\x80\xff', (9, 1, 0, 15, 1, 8),
         bytes((0, 0, 0, 255)) + bytes((255, 255, 255, 255)) * 7 + bytes((0, 0, 0, 255))),
        (b'P5\n1 1\n255\n\x23', (1, 1, 0, 16, 8, 8), bytes((35, 35, 35, 255))),
        (b'P5\n1 1\n65535\n\x0a\x23', (1, 1, 0, 16, 16, 16),
         struct.pack('=4H', 0x0a23, 0x0a23, 0x0a23, 65535)),
        (b'P5\n1 1\n1023\n\x02\x00', (1, 1, 0, 16, 10, 16),
         struct.pack('=4H', 32800, 32800, 32800, 65535)),
        (b'P6\n1 1\n255\n\x0a\x23\x20', (1, 1, 0, 17, 8, 8), bytes((10, 35, 32, 255))),
        (b'P6\n1 1\n3\n\x01\x02\x03', (1, 1, 0, 17, 2, 8), bytes((85, 170, 255, 255))),
        (full_pam + struct.pack('>4H', 1, 256, 65535, 1234), (1, 1, 1, 18, 16, 16),
         struct.pack('=4H', 1, 256, 65535, 1234)),
        (gray_pam + struct.pack('>2H', 2048, 1024), (1, 1, 1, 18, 12, 16),
         struct.pack('=4H', 32776, 32776, 32776, 16388)),
    )
    collection = b''.join(case[0] for case in cases)
    for index, (source, metadata, expected) in enumerate(cases):
        header, pixels = decode(worker, source, 0)
        assert header[:15] == metadata + (0, 1, 13, 0, 0, 0, 0, 0, 0)
        assert header[15:] == (1, 0, 0, 1) and pixels == expected
        selected, pixels = decode(worker, collection, index)
        assert selected[:15] == header[:15] and pixels == expected
        assert selected[15:] == (len(cases), index, 0, 1)
    assert decode(worker, collection, 'default') == decode(worker, collection, 0)
    decode(worker, collection, len(cases), 3)
    print('PASS every Netpbm raster encoding, selected pixels and collection metadata')

    single = b'P5\n1 1\n255\n\x11'
    # Unselected rasters still reject invalid tokens, range violations and truncation.
    for malformed in (b'P1\n1 1\n2\n', b'P2\n1 1\n3\n4\n', b'P3\n1 1\n3\n1 2 4\n',
                      b'P4\n9 1\n\x80', b'P5\n1 1\n3\n\x04', b'P5\n1 1\n1023\n\x04\x00',
                      b'P5\n1 1\n65535\n\x01', b'P6\n1 1\n255\n\x01\x02',
                      b'P6\n1 1\n3\n\x01\x02\x04', full_pam + bytes(7),
                      gray_pam + struct.pack('>2H', 2048, 4096)):
        decode(worker, single + malformed, 0, 3)
        decode(worker, malformed + single, 1, 3)
    unsupported = full_pam.replace(b'RGB_ALPHA', b'CMYK') + bytes(8)
    for source, index in ((single + unsupported, 0), (unsupported + single, 1)):
        decode(worker, source, index, 2)
    for malformed, status in ((b'P4\n0 1\n', 3), (b'P5\n8193 1\n255\n', 4)):
        decode(worker, single + malformed, 0, status)
        decode(worker, malformed + single, 1, status)
    # Both selected and discarded first images must retain the same collection limit.
    large = b'P4\n8192 2049\n' + bytes(8192 * 2049 // 8)
    for source in (large + single, single + large):
        for index in (0, 1):
            decode(worker, source, index, 4)
    print('PASS unselected Netpbm raster validation and collection geometry limits')
    decode(worker, single * 4097, 0, 4)
    for index in ('-1', '1x', '4096', '99999999999999999999'):
        decode(worker, single, index, 3)
    print('PASS bounded collection and malformed selector rejection')
    netpbm_delimiters(worker)


def main():
    """Run indexed frozen, independent animation and malformed-input checks."""
    worker, root, generator = map(Path, sys.argv[1:4])
    frozen(worker, root)
    if '--frozen-only' in sys.argv[4:]:
        return
    if len(sys.argv) < 5:
        raise SystemExit('The AVIF animation generator is required for indexed tests')
    avif_ranges(worker, root, Path(sys.argv[4]))
    gif_selections(worker, root)
    apng(worker)
    apng_restart(worker)
    apng_color(worker, root)
    textures(worker)
    netpbm(worker)
    source = subprocess.check_output([str(generator)], timeout=15)
    for index in range(3):
        header, pixels = decode(worker, source, index)
        assert header[15:] == (3, index, 100 * (index + 1), 2)
        rgb = bytes(255 if i == index or i == 3 else 0 for i in range(4))
        assert pixels == rgb * 6
        print(f'PASS lossless JPEG XL animation frame {index}')
    decode(worker, source, 3, 3)
    print('PASS JPEG XL index bounds')
    jxl_selections(worker, root, generator)


if __name__ == '__main__':
    main()
