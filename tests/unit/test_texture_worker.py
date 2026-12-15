"""Verify the primary texture and icon representation against independent pixel oracles."""

import io
import json
import struct
import subprocess
import tempfile
import sys
from pathlib import Path

from test_decode_worker import invoke

FORMATS = ('DDS', 'KTX', 'KTX2', 'ASTC', 'ICO', 'ICNS')


def verify(worker, name, source, family, width, height, depth, pixels, alpha=True,
           storage=8, hdr=False, transfer=13, primaries=1):
    """Require the exact metadata and pixel tuple for a synthetic representation."""
    result = invoke(worker, source, 0, raw=True)
    assert struct.unpack('<9I', result[:36]) == (
        width, height, alpha, 24 + FORMATS.index(family), depth, storage, hdr, primaries, transfer), name
    assert result[60:] == pixels, name
    print(f'PASS {name}')


def frozen(worker, root, subset):
    """Compare the original base-level and largest-icon references without rewriting them."""
    for case in json.loads((root / 'catalog.json').read_text())['cases']:
        family = case['format']
        if family not in FORMATS or (subset and family == 'ASTC'):
            continue
        info, reference = case['expected'], case['references'][0]
        actual = invoke(worker, (root / case['image']['path']).read_bytes(), 0, raw=True)
        hdr = info['dynamic_range'] == 'HDR'
        storage = 32 if hdr else 8
        assert struct.unpack('<9I', actual[:36]) == (
            info['width_px'], info['height_px'], info['has_alpha'], 24 + FORMATS.index(family),
            info['bit_depth'], storage, hdr, 1, 8 if hdr else 13), case['id']
        expected = (root / reference['artifact']['path']).read_bytes()
        assert len(expected) == len(actual[60:]), case['id']
        if hdr:
            errors = [abs(a[0] - b[0]) for a, b in zip(
                struct.iter_unpack('=f', actual[60:]), struct.iter_unpack('<f', expected))]
        else:
            errors = [abs(a - b) for a, b in zip(actual[60:], expected)]
        assert max(errors) <= reference['max_error'], case['id']
        assert sum(errors) / len(errors) <= reference['mean_error'], case['id']
        print(f'PASS {case["id"]}')


def dds(width, height, fourcc, payload, levels=1, dxgi=None, mode=0):
    """Build a bounded DDS block surface with optional DX10 metadata."""
    header = (b'DDS ' + struct.pack('<7I', 124, 0x81007, height, width, 0, 0, levels) +
              bytes(44) + struct.pack('<2I4s5I', 32, 4, fourcc, 0, 0, 0, 0, 0) +
              struct.pack('<5I', 0x1000, 0, 0, 0, 0))
    if dxgi is not None:
        header += struct.pack('<5I', dxgi, 3, 0, 1, mode)
    return header + payload


def blocks(worker, subset):
    """Exercise odd block edges, alpha, mip bounds and external codec entry points."""
    red = struct.pack('<HHI', 0xf800, 0x07e0, 0)
    verify(worker, 'DDS BC2 explicit alpha', dds(3, 2, b'DXT3', b'\x88' * 8 + red),
           'DDS', 3, 2, 8, bytes((255, 0, 0, 136)) * 6)
    transparent = struct.pack('<HHI', 0, 0xffff, 0xffffffff)
    verify(worker, 'DDS BC1 transparent selector', dds(4, 4, b'DXT1', transparent),
           'DDS', 4, 4, 8, bytes(64))
    verify(worker, 'DDS BC4 single channel', dds(4, 4, b'ATI1', b'\xff\0' + bytes(6)),
           'DDS', 4, 4, 8, bytes((255, 0, 0, 255)) * 16, False)
    verify(worker, 'DDS base mip selection', dds(4, 4, b'DXT1', red * 2, 2),
           'DDS', 4, 4, 8, bytes((255, 0, 0, 255)) * 16, False)
    invoke(worker, dds(4, 4, b'DXT1', red, 2), 3)
    print('PASS DDS truncated mip chain rejection')
    if not subset:
        verify(worker, 'DDS signed BC4', dds(4, 4, b'BC4S', b'\x7f\0' + bytes(6)),
               'DDS', 4, 4, 8, bytes((255, 0, 0, 255)) * 16, False)
        verify(worker, 'DDS BC6H zero endpoints', dds(4, 4, b'DX10', bytes(16), dxgi=95),
               'DDS', 4, 4, 16, struct.pack('=4f', 0, 0, 0, 1) * 16, False, 32, True, 8)
        # BC7 mode 6, two identical endpoints, zero p-bits and zero selectors.
        block = 1 << 6
        for index, value in enumerate((127, 127, 0, 0, 0, 0, 127, 127)):
            block |= value << (7 + index * 7)
        verify(worker, 'DDS BC7 mode six', dds(4, 4, b'DX10', block.to_bytes(16, 'little'),
               dxgi=99), 'DDS', 4, 4, 8, bytes((254, 0, 0, 254)) * 16)


def ktx_containers(worker, root):
    """Check explicit byte order, row padding, swizzle and supercompressed levels."""
    key = b'KTXorientation\0S=l,T=u\0'
    swizzle = b'KTXswizzle\0bgra\0'
    metadata = b''.join(struct.pack('>I', len(value)) + value +
                        bytes((-len(value)) % 4) for value in (key, swizzle))
    header = b'\xabKTX 11\xbb\r\n\x1a\n' + struct.pack(
        '>13I', 0x04030201, 0x1403, 2, 0x1908, 0x805b, 0x1908,
        2, 1, 0, 0, 1, 1, len(metadata))
    samples = (1, 123, 456, 65535, 789, 1111, 2222, 3333)
    verify(worker, 'KTX big-endian RGBA16 and orientation/swizzle',
           header + metadata + struct.pack('>I8H', 16, *samples),
           'KTX', 2, 1, 16, struct.pack('=8H', 2222, 1111, 789, 3333,
                                      456, 123, 1, 65535), storage=16, transfer=8)
    header = b'\xabKTX 11\xbb\r\n\x1a\n' + struct.pack(
        '<13I', 0x04030201, 0x1401, 1, 0x1907, 0x8051, 0x1907,
        1, 2, 0, 0, 1, 1, 0)
    verify(worker, 'KTX RGB row padding and default vertical orientation',
           header + struct.pack('<I', 8) + bytes((1, 2, 3, 0, 4, 5, 6, 0)),
           'KTX', 1, 2, 8, bytes((4, 5, 6, 255, 1, 2, 3, 255)), False, transfer=8)
    case = next(c for c in json.loads((root / 'catalog.json').read_text())['cases']
                if c['id'] == 'ktx2-rgba')
    source = (root / case['image']['path']).read_bytes()
    offset = struct.unpack_from('<Q', source, 80)[0]
    header = bytearray(source[:offset])
    # A complete Zstandard frame for the known eight-byte analytical pixel tuple.
    compressed = bytes.fromhex('28b52ffd20084100000c22384e0c22384e')
    struct.pack_into('<2I', header, 20, 2, 1)
    struct.pack_into('<I', header, 44, 2)
    struct.pack_into('<2Q', header, 88, len(compressed), 8)
    verify(worker, 'KTX2 Zstandard exact inflate', bytes(header) + compressed,
           'KTX2', 2, 1, 8, bytes((12, 34, 56, 78)) * 2)
    invoke(worker, bytes(header) + compressed[:-1], 3)
    struct.pack_into('<Q', header, 80, len(header) + 100)
    invoke(worker, bytes(header) + compressed, 3)
    print('PASS KTX2 truncated frame and invalid offset rejection')


def subresources(worker, root):
    """Select the first stored base image and validate the complete subresource extent."""
    red = bytes((255, 0, 0, 255)) * 16
    first = struct.pack('<HHI', 0xf800, 0x07e0, 0)
    other = struct.pack('<HHI', 0x07e0, 0, 0)
    array = bytearray(dds(4, 4, b'DX10', first + other + other + first, levels=2, dxgi=72, mode=3))
    struct.pack_into('<I', array, 140, 2)
    verify(worker, 'DDS first array layer and mip chain', bytes(array), 'DDS', 4, 4, 8, red, False)
    invoke(worker, bytes(array[:-1]), 3)
    cube = bytearray(dds(4, 4, b'DXT1', first + other * 5))
    struct.pack_into('<I', cube, 112, 0xfe00)
    verify(worker, 'DDS first cube face', bytes(cube), 'DDS', 4, 4, 8, red, False)
    volume = bytearray(dds(4, 4, b'DX10', first + other + other, levels=2, dxgi=72, mode=3))
    struct.pack_into('<I', volume, 24, 2)
    struct.pack_into('<I', volume, 112, 0x200000)
    struct.pack_into('<I', volume, 132, 4)
    verify(worker, 'DDS first volume slice', bytes(volume), 'DDS', 4, 4, 8, red, False)
    for layers, faces, depth in ((2, 1, 0), (0, 6, 0), (0, 1, 2), (2, 6, 0)):
        count = max(layers, 1) * faces * max(depth, 1)
        header = b'\xabKTX 11\xbb\r\n\x1a\n' + struct.pack(
            '<13I', 0x04030201, 0x1401, 1, 0x1908, 0x8058, 0x1908,
            1, 1, depth, layers, faces, 1, 0)
        data = bytes((10, 20, 30, 40)) + bytes((90, 80, 70, 60)) * (count - 1)
        separate = faces == 6 and layers == 0
        source = header + struct.pack('<I', 4 if separate else len(data)) + data
        verify(worker, f'KTX first stored image {layers}/{faces}/{depth}', source,
               'KTX', 1, 1, 8, data[:4], transfer=8)
        invoke(worker, source[:-1], 3)
    case = next(c for c in json.loads((root / 'catalog.json').read_text())['cases']
                if c['id'] == 'ktx2-rgba')
    source = (root / case['image']['path']).read_bytes()
    offset = struct.unpack_from('<Q', source, 80)[0]
    for layers, faces, depth in ((2, 1, 0), (0, 6, 0), (0, 1, 2), (2, 6, 0)):
        count = max(layers, 1) * faces * max(depth, 1)
        header = bytearray(source[:offset])
        struct.pack_into('<5I', header, 20, 1, 1, depth, layers, faces)
        pixels = bytes((10, 20, 30, 40)) + bytes((90, 80, 70, 60)) * (count - 1)
        struct.pack_into('<2Q', header, 88, len(pixels), len(pixels))
        verify(worker, f'KTX2 first stored image {layers}/{faces}/{depth}', bytes(header) + pixels,
               'KTX2', 1, 1, 8, pixels[:4])
        invoke(worker, bytes(header) + pixels[:-1], 3)
    print('PASS truncated subresource extent rejection')


def packed_textures(worker, root):
    """Verify packed color masks, byte order and ten-bit precision without quantization."""
    sample = 512 | (1023 << 10) | (256 << 20) | (2 << 30)
    expected = struct.pack('=4H', 32800, 65535, 16400, 43690)
    verify(worker, 'DDS DXGI RGB10A2', dds(1, 1, b'DX10', struct.pack('<I', sample), dxgi=24),
           'DDS', 1, 1, 10, expected, storage=16, transfer=8)
    verify(worker, 'DDS DXGI BGRX ignores reserved byte', dds(1, 1, b'DX10', bytes((3, 2, 1, 0)), dxgi=88),
           'DDS', 1, 1, 8, bytes((1, 2, 3, 255)), False, transfer=8)
    header = b'\xabKTX 11\xbb\r\n\x1a\n' + struct.pack(
        '>13I', 0x04030201, 0x8363, 2, 0x1907, 0x8d62, 0x1907,
        1, 1, 0, 0, 1, 1, 0)
    verify(worker, 'KTX big-endian RGB565', header + struct.pack('>IH', 4, 0xf800) + bytes(2),
           'KTX', 1, 1, 8, bytes((255, 0, 0, 255)), False, transfer=8)
    case = next(c for c in json.loads((root / 'catalog.json').read_text())['cases']
                if c['id'] == 'ktx2-rgba')
    source = (root / case['image']['path']).read_bytes()
    offset = struct.unpack_from('<Q', source, 80)[0]
    header = bytearray(source[:offset])
    struct.pack_into('<4I', header, 12, 64, 4, 1, 1)
    struct.pack_into('<2Q', header, 88, 4, 4)
    dfd = struct.unpack_from('<I', header, 48)[0]
    for channel, (bit_offset, bits) in enumerate(((0, 10), (10, 10), (20, 10), (30, 2))):
        struct.pack_into('<HBB4BII', header, dfd + 28 + channel * 16,
                         bit_offset, bits - 1, 15 if channel == 3 else channel,
                         0, 0, 0, 0, 0, (1 << bits) - 1)
    verify(worker, 'KTX2 RGB10A2', bytes(header) + struct.pack('<I', sample),
           'KTX2', 1, 1, 10, expected, storage=16)
    header[dfd + 13] = 4  # BT.2020 primaries.
    for dfd_transfer, cicp in ((10, 16), (8, 18)):
        header[dfd + 14] = dfd_transfer
        verify(worker, f'KTX2 RGB10A2 HDR transfer {cicp}',
               bytes(header) + struct.pack('<I', sample), 'KTX2', 1, 1, 10,
               expected, storage=16, hdr=True, transfer=cicp, primaries=9)
    struct.pack_into('<2I', header, 12, 43, 1)
    invoke(worker, bytes(header) + struct.pack('<I', sample), 3)
    print('PASS KTX2 conflicting sRGB storage and HDR transfer rejected')


def ktx2_one_level(vk, type_size, width, height, model, block, plane_bytes, samples, payload):
    """Construct a single linear KTX2 level with a matching basic data descriptor."""
    dfd_size = 28 + 16 * len(samples)
    dfd = struct.pack('<IIHH4B4B8B', dfd_size, 0, 2, dfd_size - 4,
                      model, 1, 1, 0, *block, plane_bytes, 0, 0, 0, 0, 0, 0, 0)
    for bit_offset, bits, channel, lower, upper in samples:
        dfd += struct.pack('<HBB4BII', bit_offset, bits - 1, channel, 0, 0, 0, 0,
                           lower, upper)
    alignment = max(4, plane_bytes)
    offset = (104 + len(dfd) + alignment - 1) // alignment * alignment
    header = b'\xabKTX 20\xbb\r\n\x1a\n' + struct.pack(
        '<13I2Q3Q', vk, type_size, width, height, 0, 0, 1, 1, 0, 104, len(dfd),
        0, 0, 0, 0, offset, len(payload), len(payload)) + dfd
    return header + bytes(offset - len(header)) + payload


def packed_hdr(worker):
    """Verify packed floating HDR colors in all three containers, without PQ clipping."""
    # R11G11B10: (1.5, 2, 4); RGB9E5: shared exponent 18, mantissas (96,128,256).
    float_word = 0x3e0 | (0x400 << 11) | (0x220 << 22)
    shared_word = 96 | (128 << 9) | (256 << 18) | (18 << 27)
    expected = struct.pack('=4f', 1.5, 2, 4, 1)
    for word, dxgi, vk, internal, gl_type, depth in (
            (float_word, 26, 122, 0x8c3a, 0x8c3b, 11),
            (shared_word, 67, 123, 0x8c3d, 0x8c3e, 9)):
        payload = struct.pack('<I', word)
        verify(worker, f'DDS packed float {dxgi}',
               dds(1, 1, b'DX10', payload, dxgi=dxgi),
               'DDS', 1, 1, depth, expected, False, 32, True, 8)
        header = b'\xabKTX 11\xbb\r\n\x1a\n' + struct.pack(
            '>13I', 0x04030201, gl_type, 4, 0x1907, internal, 0x1907,
            1, 1, 0, 0, 1, 1, 0)
        verify(worker, f'KTX big-endian packed float {vk}',
               header + struct.pack('>2I', 4, word), 'KTX', 1, 1, depth,
               expected, False, 32, True, 8)
        if vk == 122:
            samples = [(offset, bits, 0x80 | channel, 0, 0x3f800000)
                       for channel, (offset, bits) in enumerate(((0, 11), (11, 11), (22, 10)))]
        else:
            # Explicit mantissas and their common exponent, repeated per channel.
            samples = []
            for channel in range(3):
                samples.extend(((channel * 9, 9, channel, 0, 8448),
                                (27, 5, 0x20 | channel, 15, 31)))
        source = ktx2_one_level(vk, 4, 1, 1, 1, (0, 0, 0, 0), 4, samples, payload)
        verify(worker, f'KTX2 packed float {vk}', source,
               'KTX2', 1, 1, depth, expected, False, 32, True, 8)
        for offset, value in ((28, 1), (31, 0x40), (40, 1)):
            invalid = bytearray(source)
            invalid[104 + offset] = value
            invoke(worker, bytes(invalid), 3)
        print(f'PASS KTX2 packed float {vk} contradictory descriptors rejected')
    invoke(worker, dds(1, 1, b'DX10', struct.pack('<I', 0x7c0), dxgi=26), 3)
    print('PASS packed unsigned float nonfinite rejection')


def indexed_icons(worker):
    """Check classic indexed palettes, one-bit mask precedence and rectangular mini icons."""
    def element(kind, payload):
        """Build one length-prefixed ICNS image or mask element."""
        return kind + struct.pack('>I', len(payload) + 8) + payload

    def icon(*elements):
        """Wrap the selected elements in one ICNS container."""
        payload = b''.join(elements)
        return b'icns' + struct.pack('>I', len(payload) + 8) + payload

    mono = element(b'icm#', b'\xaa' * 24 + b'\xcc' * 24)
    expected = bytes((0, 0, 0, 255, 255, 255, 255, 255,
                      0, 0, 0, 0, 255, 255, 255, 0)) * 48
    verify(worker, 'ICNS rectangular monochrome and mask', icon(mono),
           'ICNS', 16, 12, 1, expected)
    four = element(b'icm4', b'\x3f' * 96)
    expected = bytes((221, 8, 6, 255, 0, 0, 0, 255,
                      221, 8, 6, 0, 0, 0, 0, 0)) * 48
    verify(worker, 'ICNS indexed four-bit mask and selection', icon(mono, four),
           'ICNS', 16, 12, 8, expected)
    indices = bytes((0, 1, 214, 215, 225, 235, 245, 255))
    eight = element(b'ics8', indices * 32)
    palette = bytes((255, 255, 255, 255, 255, 255, 204, 255,
                     0, 0, 51, 255, 238, 0, 0, 255, 0, 238, 0, 255,
                     0, 0, 238, 255, 238, 238, 238, 255, 0, 0, 0, 255))
    verify(worker, 'ICNS indexed eight-bit cube and ramps', icon(eight),
           'ICNS', 16, 16, 8, palette * 32, False)
    verify(worker, 'ICNS monochrome ICON without mask',
           icon(element(b'ICON', b'\xaa' * 128)), 'ICNS', 32, 32, 1,
           bytes((0, 0, 0, 255, 255, 255, 255, 255)) * 512, False)
    mask = element(b'ics#', bytes(32) + b'\x80' * 32)
    classic = element(b'is32', bytes((255, 17, 251, 17, 255, 45, 251, 45,
                                     255, 200, 251, 200)))
    expected = (bytes((17, 45, 200, 255)) + bytes((17, 45, 200, 0)) * 7) * 32
    verify(worker, 'ICNS classic RGB with one-bit fallback mask', icon(mask, classic),
           'ICNS', 16, 16, 8, expected)
    invoke(worker, icon(four, element(b'icm#', bytes(47))), 3)
    invoke(worker, icon(eight, mask, mask), 3)
    invoke(worker, icon(element(b'icl8', bytes(1023))), 3)
    print('PASS indexed ICNS malformed resource and duplicate mask rejection')


def uastc_hdr(worker, root, subset):
    """Exercise the ASTC-compatible UASTC HDR profile and reject mismatched metadata."""
    # Borrow an independently frozen FP16 void-extent block with opaque alpha.
    block = (root / 'images/astc-hdr.astc').read_bytes()[16:32]
    source = ktx2_one_level(1000066000, 1, 4, 4, 167, (3, 3, 0, 0), 16,
                            [(0, 128, 0x80, 0, 0x3f800000)], block)
    bad = bytearray(source)
    bad[104 + 16] = 5
    invoke(worker, bytes(bad), 3)
    bad = bytearray(source)
    struct.pack_into('<I', bad, 12, 157)
    invoke(worker, bytes(bad), 3)
    print('PASS UASTC HDR inconsistent storage and block geometry rejected')
    if not subset:
        expected = struct.pack('=4f', .125, .5, .25, 1) * 16
        verify(worker, 'KTX2 ASTC-compatible UASTC HDR 4x4', source,
               'KTX2', 4, 4, 16, expected, False, 32, True, 8)


def etc_blocks(worker):
    """Exercise upstream ETC2/EAC adapters using analytical constant and endpoint blocks."""
    for internal, block, depth, storage, alpha, expected in (
            (0x8d64, bytes(8), 8, 8, False, bytes((2, 2, 2, 255))),
            (0x9274, bytes(8), 8, 8, False, bytes((2, 2, 2, 255))),
            (0x9278, b'\x80' + bytes(15), 8, 8, True, bytes((2, 2, 2, 128))),
            (0x9270, b'\x00\xf0' + bytes(6), 11, 16, False,
             struct.pack('=4H', 0, 0, 0, 65535)),
            (0x9272, b'\x00\xf0' + bytes(6) + b'\xff\xf0' + b'\xff' * 6,
             11, 16, False, struct.pack('=4H', 0, 65535, 0, 65535)),
            (0x9273, b'\x7f\xf0' + b'\xff' * 6 + b'\x81\xf0' + bytes(6),
             11, 16, False, struct.pack('=4H', 65535, 0, 0, 65535))):
        header = b'\xabKTX 11\xbb\r\n\x1a\n' + struct.pack(
            '<13I', 0x04030201, 0, 1, 0, internal, 0x1907,
            3, 2, 0, 0, 1, 1, 0)
        verify(worker, f'KTX ETC/EAC {internal:x}', header + struct.pack('<I', len(block)) + block,
               'KTX', 3, 2, depth, expected * 6, alpha, storage=storage, transfer=8)


def external_codecs(worker):
    """Qualify odd-sized ASTC and Basis input through the installed upstream tools."""
    from PIL import Image
    with tempfile.TemporaryDirectory() as temporary:
        root = Path(temporary)
        source = root / 'input.png'
        Image.new('RGBA', (17, 13), (64, 128, 192, 255)).save(source)
        encoded = root / 'image.astc'
        subprocess.run(['astcenc', '-cl', str(source), str(encoded), '6x6', '-fast'],
                       check=True, capture_output=True, timeout=30)
        result = invoke(worker, encoded.read_bytes(), 0, raw=True)
        assert struct.unpack('<9I', result[:36]) == (17, 13, 1, 27, 8, 8, 0, 1, 13)
        assert all(abs(a - b) <= 4 for a, b in zip(result[60:], bytes((64, 128, 192, 255)) * 221))
        print('PASS upstream ASTC odd block dimensions')
        for encoding in ('etc1s', 'uastc'):
            source = root / 'basis.png'
            Image.new('RGBA', (8, 8), (64, 128, 192, 128)).save(source)
            encoded = root / (encoding + '.ktx2')
            subprocess.run(['toktx', '--t2', '--encode', encoding, '--assign_oetf', 'srgb',
                            str(encoded), str(source)], check=True, capture_output=True, timeout=30)
            result = invoke(worker, encoded.read_bytes(), 0, raw=True)
            assert struct.unpack('<9I', result[:36]) == (8, 8, 1, 26, 8, 8, 0, 1, 13)
            assert all(abs(a - b) <= 16 for a, b in zip(result[60:], bytes((64, 128, 192, 128)) * 64))
            print(f'PASS upstream Basis {encoding} transcoding')
            # Explicitly supplied mip colors also distinguish the selected layer offset.
            files = []
            colors = ((64, 128, 192, 128), (192, 64, 128, 160),
                      (128, 192, 64, 192), (64, 192, 128, 224))
            for index, color in enumerate(colors):
                side = 8 if index % 2 == 0 else 4
                path = root / f'layer-mip-{index}.png'
                Image.new('RGBA', (side, side), color).save(path)
                files.append(str(path))
            subprocess.run(['toktx', '--t2', '--encode', encoding, '--assign_oetf',
                            'srgb', '--layers', '2', '--mipmap', '--levels', '2',
                            str(encoded), *files], check=True, capture_output=True,
                           timeout=30)
            data = encoded.read_bytes()
            for index, source_index in enumerate((0, 2, 1, 3)):
                side = 8 if index < 2 else 4
                result = subprocess.run([str(worker), '--image-index', str(index)],
                                        input=data, check=True, capture_output=True,
                                        timeout=15).stdout
                header = struct.unpack('<19I', result[:76])
                assert header[:9] == (side, side, 1, 26, 8, 8, 0, 1, 13)
                assert header[15:] == (4, index, 0, 1)
                expected = bytes(colors[source_index]) * (side * side)
                assert len(result[76:]) == len(expected)
                assert all(abs(a - b) <= 16 for a, b in zip(result[76:], expected))
            result = subprocess.run([str(worker), '--image-index', '4'], input=data,
                                    capture_output=True, timeout=15)
            assert result.returncode == 3 and not result.stdout
            print(f'PASS upstream Basis {encoding} indexed mip/layer selection')


def icons(worker):
    """Verify DIB masks and a lossless JPEG 2000 resource inside ICNS."""
    # Bottom-up 24-bit DIB: two colors and a mask that hides the second pixel.
    dib = struct.pack('<IiiHHIIiiII', 40, 2, 2, 1, 24, 0, 8, 0, 0, 0, 0)
    dib += bytes((0, 0, 255, 0, 255, 0, 0, 0)) + b'\x40\0\0\0'
    ico = struct.pack('<3H4B2H2I', 0, 1, 1, 2, 1, 0, 0, 1, 24, len(dib), 22) + dib
    verify(worker, 'ICO DIB AND mask', ico, 'ICO', 2, 1, 8,
           bytes((255, 0, 0, 255, 0, 255, 0, 0)))
    invoke(worker, ico[:-1], 3)
    print('PASS ICO truncated resource rejection')
    from PIL import Image
    source = Image.new('RGBA', (32, 32), (17, 45, 200, 128))
    output = io.BytesIO()
    source.save(output, format='JPEG2000', irreversible=False)
    jp2 = output.getvalue()
    icns = b'icns' + struct.pack('>I', len(jp2) + 16) + b'icp5' + struct.pack(
        '>I', len(jp2) + 8) + jp2
    verify(worker, 'ICNS lossless JP2', icns, 'ICNS', 32, 32, 8, source.tobytes())
    invoke(worker, icns[:-1], 3)
    print('PASS ICNS truncated resource rejection')
    # Classic RGB uses three independent PackBits-like channels and an 8-bit mask.
    payload = bytes((255, 17, 251, 17, 255, 45, 251, 45, 255, 200, 251, 200))
    mask = bytes(range(256))
    elements = b'is32' + struct.pack('>I', len(payload) + 8) + payload
    elements += b's8mk' + struct.pack('>I', len(mask) + 8) + mask
    classic = b'icns' + struct.pack('>I', len(elements) + 8) + elements
    verify(worker, 'ICNS classic RLE RGB and alpha mask', classic, 'ICNS', 16, 16, 8,
           bytes(value for alpha in mask for value in (17, 45, 200, alpha)))
    argb = b'ARGB' + bytes((255, 128, 251, 128)) + payload
    element = b'ic04' + struct.pack('>I', len(argb) + 8) + argb
    source = b'icns' + struct.pack('>I', len(element) + 8) + element
    verify(worker, 'ICNS modern ARGB runs', source, 'ICNS', 16, 16, 8,
           bytes((17, 45, 200, 128)) * 256)
    # Keep a valid outer length while corrupting the last channel's run.
    invalid = bytearray(source)
    invalid[-2] = 255
    invoke(worker, bytes(invalid), 3)
    print('PASS ICNS ARGB channel overrun rejection')


def ordinary_packed(worker):
    """Preserve legacy luminance, independent alpha and packed RGB/RGBA samples."""
    for flags, bits, masks, payload, depth, expected, alpha in (
            (0x20000, 8, (255, 0, 0, 0), b'\x40', 8, bytes((64, 64, 64, 255)), False),
            (0x20001, 16, (255, 0, 0, 0xff00), b'\x40\x80', 8,
             bytes((64, 64, 64, 128)), True),
            (0x20000, 16, (65535, 0, 0, 0), b'\x34\x12', 16,
             struct.pack('=4H', 0x1234, 0x1234, 0x1234, 65535), False),
            (0x40, 8, (0xe0, 0x1c, 3, 0), b'\xe5', 8,
             bytes((255, 36, 85, 255)), False)):
        source = bytearray(dds(1, 1, bytes(4), payload))
        struct.pack_into('<I', source, 80, flags)
        struct.pack_into('<5I', source, 88, bits, *masks)
        verify(worker, f'DDS legacy packed {flags:x}/{bits}', bytes(source),
               'DDS', 1, 1, depth, expected, alpha, storage=16 if depth == 16 else 8)
    invalid = bytearray(source)
    struct.pack_into('<I', invalid, 96, 0xe0)
    invoke(worker, bytes(invalid), 3)
    print('PASS DDS overlapping RGB masks rejected')
    for external, internal, gl_type, type_size, payload, depth, expected, alpha in (
            (0x1909, 0x8040, 0x1401, 1, b'\x40', 8, bytes((64, 64, 64, 255)), False),
            (0x190a, 0x8045, 0x1401, 1, b'\x40\x80', 8, bytes((64, 64, 64, 128)), True),
            (0x190a, 0x8048, 0x1403, 2, struct.pack('>2H', 0x1234, 0xabcd), 16,
             struct.pack('=4H', 0x1234, 0x1234, 0x1234, 0xabcd), True),
            (0x1908, 0x8056, 0x8033, 2, b'\xf8\x21', 8, bytes((255, 136, 34, 17)), True),
            (0x1908, 0x8057, 0x8034, 2, b'\xf8\x03', 8, bytes((255, 0, 8, 255)), True)):
        header = b'\xabKTX 11\xbb\r\n\x1a\n' + struct.pack(
            '>13I', 0x04030201, gl_type, type_size, external, internal, external,
            1, 1, 0, 0, 1, 1, 0)
        verify(worker, f'KTX packed or luminance {internal:x}',
               header + struct.pack('>I', 4) + payload + bytes(4 - len(payload)),
               'KTX', 1, 1, depth, expected, alpha, storage=16 if depth == 16 else 8,
               transfer=8)


def descriptor_consistency(worker, root):
    """Reject descriptors that contradict the actual supported Vulkan layout."""
    source = (root / 'images/ktx2-rgba.ktx2').read_bytes()
    dfd = struct.unpack_from('<I', source, 48)[0]
    for name, offset, value in (
            ('model', 12, 162), ('width', 16, 3), ('height', 17, 3),
            ('depth', 18, 1), ('plane size', 20, 3), ('extra plane', 21, 1),
            ('sample offset', 28, 1), ('sample length', 30, 8),
            ('channel identity', 31, 1), ('sample position', 32, 1),
            ('signed qualifier', 31, 0x40), ('float qualifier', 31, 0x80),
            ('exponent qualifier', 31, 0x20), ('sample lower bound', 36, 1),
            ('sample upper bound', 40, 254), ('unspecified sRGB transfer', 14, 0),
            ('linear sRGB transfer', 14, 1), ('missing linear alpha', 79, 15)):
        invalid = bytearray(source)
        invalid[dfd + offset] = value
        invoke(worker, bytes(invalid), 3)
        print(f'PASS KTX2 contradictory descriptor {name} rejected')
    # A BC1 color block, with an independent valid compressed descriptor.
    block = struct.pack('<HHI', 0xf800, 0x07e0, 0)
    source = ktx2_one_level(131, 1, 4, 4, 128, (3, 3, 0, 0), 8,
                            [(0, 64, 0, 0, 0xffffffff)], block)
    verify(worker, 'KTX2 matching BC1 descriptor', source, 'KTX2', 4, 4, 8,
           bytes((255, 0, 0, 255)) * 16, False, transfer=8)
    invalid = bytearray(source)
    invalid[104 + 12] = 129
    invoke(worker, bytes(invalid), 3)
    print('PASS KTX2 mismatched BC block model rejected')


def descriptor_datatypes(worker, subset):
    """Check datatype reference bounds without interpreting pixel extrema."""
    for vk, type_size, code, bits in ((97, 2, 'e', 16), (109, 4, 'f', 32)):
        samples = [(c * bits, bits, 0xc0 | (15 if c == 3 else c),
                    0xbf800000, 0x3f800000) for c in range(4)]
        values = (0.5, 2.0, 4.0, 0.5)
        payload = struct.pack('<4' + code, *values)
        source = ktx2_one_level(vk, type_size, 1, 1, 1, (0, 0, 0, 0),
                                4 * type_size, samples, payload)
        verify(worker, f'KTX2 float {bits} reference bounds preserve HDR', source,
               'KTX2', 1, 1, bits, struct.pack('=4f', *values), storage=32,
               hdr=True, transfer=8)
        for offset, value in ((31, 0x80), (39, 0), (43, 0)):
            invalid = bytearray(source)
            invalid[104 + offset] = value
            invoke(worker, bytes(invalid), 3)
        print(f'PASS KTX2 float {bits} contradictory qualifiers and ranges rejected')
    block = struct.pack('<HHI', 0xf800, 0x07e0, 0)
    source = ktx2_one_level(131, 1, 4, 4, 128, (3, 3, 0, 0), 8,
                            [(0, 64, 0, 0, 0xffffffff)], block)
    for offset, value in ((31, 0x40), (36, 1), (40, 254)):
        invalid = bytearray(source)
        invalid[104 + offset] = value
        invoke(worker, bytes(invalid), 3)
    print('PASS KTX2 BC1 contradictory datatype and ranges rejected')
    srgb = bytearray(source)
    struct.pack_into('<I', srgb, 12, 132)
    srgb[104 + 14] = 2
    verify(worker, 'KTX2 BC1 explicit sRGB descriptor', bytes(srgb),
           'KTX2', 4, 4, 8, bytes((255, 0, 0, 255)) * 16, False)
    srgb[104 + 14] = 0
    invoke(worker, bytes(srgb), 3)
    print('PASS KTX2 compressed sRGB requires explicit transfer')
    if not subset:
        for vk, model, size, flags, lower, upper, block, depth, pixels in (
                (140, 131, 8, 0x40, 0x80000000, 0x7fffffff,
                 b'\x7f\0' + bytes(6), 8, bytes((255, 0, 0, 255))),
                (143, 133, 16, 0x80, 0, 0x3f800000,
                 bytes(16), 16, struct.pack('=4f', 0, 0, 0, 1)),
                (144, 133, 16, 0xc0, 0xbf800000, 0x3f800000,
                 bytes(16), 16, struct.pack('=4f', 0, 0, 0, 1))):
            source = ktx2_one_level(vk, 1, 4, 4, model, (3, 3, 0, 0), size,
                                    [(0, size * 8, flags, lower, upper)], block)
            verify(worker, f'KTX2 compressed datatype {vk}', source, 'KTX2', 4, 4,
                   depth, pixels * 16, False, 32 if depth == 16 else 8,
                   depth == 16, 8)


def astc_profiles(worker, root, subset):
    """Require HDR inference for KTX1 linear ASTC and reject HDR in explicit LDR storage."""
    if subset:
        return
    block = (root / 'images/astc-hdr.astc').read_bytes()[16:32]
    header = b'\xabKTX 11\xbb\r\n\x1a\n' + struct.pack(
        '<13I', 0x04030201, 0, 1, 0, 0x93b0, 0x1908,
        4, 4, 0, 0, 1, 1, 0)
    source = header + struct.pack('<I', 16) + block
    verify(worker, 'KTX1 linear ASTC infers HDR blocks', source, 'KTX', 4, 4, 16,
           struct.pack('=4f', .125, .5, .25, 1) * 16, True, 32, True, 8)
    invalid = bytearray(source)
    struct.pack_into('<I', invalid, 28, 0x93d0)
    invoke(worker, bytes(invalid), 3)
    source = ktx2_one_level(157, 1, 4, 4, 162, (3, 3, 0, 0), 16,
                            [(0, 128, 0, 0, 0xffffffff)], block)
    invoke(worker, source, 3)
    print('PASS explicit LDR ASTC rejects HDR block')
    source = ktx2_one_level(1000066000, 1, 4, 4, 162, (3, 3, 0, 0), 16,
                            [(0, 128, 0xc0, 0xbf800000, 0x3f800000)], block)
    verify(worker, 'KTX2 explicit HDR ASTC descriptor', source, 'KTX2', 4, 4, 16,
           struct.pack('=4f', .125, .5, .25, 1) * 16, True, 32, True, 8)
    ldr = (root / 'images/astc-ldr.astc').read_bytes()[16:32]
    result = invoke(worker, header + struct.pack('<I', 16) + ldr, 0, raw=True)
    assert struct.unpack('<9I', result[:36]) == (4, 4, 1, 25, 8, 8, 0, 1, 8)
    print('PASS KTX1 inferred LDR ASTC uses linear transfer')


def main():
    """Run all qualified representations; local subset skips unavailable upstream adapters."""
    worker, root = Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve()
    subset = '--native-subset' in sys.argv[3:]
    frozen(worker, root, subset)
    if '--frozen-only' in sys.argv[3:]:
        return 0
    blocks(worker, subset)
    ktx_containers(worker, root)
    subresources(worker, root)
    packed_textures(worker, root)
    ordinary_packed(worker)
    descriptor_consistency(worker, root)
    descriptor_datatypes(worker, subset)
    astc_profiles(worker, root, subset)
    packed_hdr(worker)
    uastc_hdr(worker, root, subset)
    icons(worker)
    indexed_icons(worker)
    if not subset:
        etc_blocks(worker)
        external_codecs(worker)
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
