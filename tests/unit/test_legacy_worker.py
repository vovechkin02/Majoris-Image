"""Verify legacy bitmap decoding against frozen and analytical viewing oracles."""

import json
import struct
import sys
from pathlib import Path

from test_decode_worker import invoke

FORMATS = ('PBM', 'PGM', 'PPM', 'PAM', 'PCX', 'XBM', 'XPM', 'WBMP', 'Farbfeld')


def verify(worker: Path, name: str, data: bytes, family: str, width: int, height: int,
           depth: int, pixels: bytes, alpha: bool = False, storage: int = 8) -> None:
    """Require the exact private wire metadata and complete native-endian pixels."""
    expected = struct.pack('<15I', width, height, alpha, 15 + FORMATS.index(family),
                           depth, storage, 0, 1, 13, 0, 0, 0, 0, 0, 0)
    assert len(pixels) == width * height * 4 * (storage // 8), name
    assert invoke(worker, data, 0, raw=True) == expected + pixels, name
    print(f'PASS {name}')


def frozen(worker: Path, root: Path) -> None:
    """Use all original catalog images without changing their independent references."""
    covered = set()
    for case in json.loads((root / 'catalog.json').read_text())['cases']:
        family = case['format']
        if family not in FORMATS:
            continue
        info, reference = case['expected'], case['references'][0]
        pixels = (root / reference['artifact']['path']).read_bytes()
        storage = 16 if reference['layout'] == 'RGBA16LE' else 8
        if storage == 16 and sys.byteorder == 'big':
            pixels = b''.join(pixels[i:i + 2][::-1] for i in range(0, len(pixels), 2))
        verify(worker, case['id'], (root / case['image']['path']).read_bytes(), family,
               info['width_px'], info['height_px'], info['bit_depth'], pixels,
               info['has_alpha'], storage)
        covered.add(family)
    assert covered == set(FORMATS)


def gray(*samples: int) -> bytes:
    """Expand grayscale values to opaque byte tuples."""
    return bytes(value for sample in samples for value in (sample, sample, sample, 255))


def pam(width: int, height: int, depth: int, maximum: int, tuple_type: str, data: bytes) -> bytes:
    """Construct a minimal PAM with CRLF and comments in its textual header."""
    return (f'P7\r\n# synthetic\r\nWIDTH {width}\r\nHEIGHT {height}\r\nDEPTH {depth}\r\n'
            f'MAXVAL {maximum}\r\nTUPLTYPE {tuple_type}\r\nENDHDR\r\n'.encode() + data)


def netpbm(worker: Path) -> None:
    """Exercise packed/plain bit polarity, exact binary delimiters, scaling and alpha."""
    verify(worker, 'PBM adjacent bits and comments', b'P1\n5 2\n01011 # comment\n10010\n',
           'PBM', 5, 2, 1, gray(255, 0, 255, 0, 0, 0, 255, 255, 0, 255))
    verify(worker, 'PBM odd row padding', b'P4\n9 2\n\x80\xff\x00\x7f', 'PBM', 9, 2, 1,
           gray(0, *([255] * 7), 0, *([255] * 9)))
    verify(worker, 'PGM binary whitespace and hash pixels', b'P5\r\n3 1\r\n255\r\n\x0a\x23\x20',
           'PGM', 3, 1, 8, gray(10, 35, 32))
    verify(worker, 'PGM CR delimiter with first LF sample', b'P5\r1 1\r255\r\n',
           'PGM', 1, 1, 8, gray(10))
    verify(worker, 'PGM non-power-of-two maximum', b'P2\n3 1\n10\n0 5 10\n',
           'PGM', 3, 1, 4, gray(0, 128, 255))
    verify(worker, 'PPM 10-bit normalization', b'P6\n1 1\n1023\n' + struct.pack('>3H', 1, 512, 1023),
           'PPM', 1, 1, 10, struct.pack('=4H', 64, 32800, 65535, 65535), storage=16)
    verify(worker, 'PAM 12-bit gray alpha', pam(2, 1, 2, 4095, 'GRAYSCALE_ALPHA',
           struct.pack('>4H', 2048, 0, 4095, 1024)), 'PAM', 2, 1, 12,
           struct.pack('=8H', 32776, 32776, 32776, 0, 65535, 65535, 65535, 16388), True, 16)
    verify(worker, 'PAM monochrome alpha', pam(2, 1, 2, 1, 'BLACKANDWHITE_ALPHA', b'\0\1\1\0'),
           'PAM', 2, 1, 1, bytes((0, 0, 0, 255, 255, 255, 255, 0)), True)
    verify(worker, 'PAM RGB', pam(1, 1, 3, 255, 'RGB', bytes((1, 2, 3))),
           'PAM', 1, 1, 8, bytes((1, 2, 3, 255)))
    for data in (b'P2\n1 1\n3\n4', b'P6\n1 1\n65535\n\0\1', b'P4\n9 1\n\0',
                 b'P3\n1 1\n0\n0 0 0', b'P2\n4294967296 1\n255\n0',
                 pam(1, 1, 3, 255, 'GRAYSCALE', b'\0\0\0'),
                 b'P7\nWIDTH 1\nWIDTH 2\nHEIGHT 1\nDEPTH 1\nMAXVAL 255\nENDHDR\n\0'):
        invoke(worker, data, 3)
    invoke(worker, b'P5\n8193 1\n255\n', 4)
    invoke(worker, b'P5\n1 1\n255\n\0P5\n1 1\n255\n\0', 0)
    invoke(worker, pam(1, 1, 4, 255, 'CMYK', bytes(4)), 2)
    print('PASS Netpbm invalid headers, samples, truncation, limits and deferred multi-image input')


def pcx(width: int, height: int, bits: int, planes: int, stride: int, data: bytes,
        palette: bytes = b'', version: int = 5, encoding: int = 1, gray_palette: bool = False) -> bytes:
    """Build a PCX with a nonzero origin, explicit plane stride and optional VGA palette."""
    header = bytearray(128)
    header[:4] = bytes((10, version, encoding, bits))
    struct.pack_into('<4H', header, 4, 3, 5, width + 2, height + 4)
    header[65] = planes
    struct.pack_into('<2H', header, 66, stride, 2 if gray_palette else 1)
    if len(palette) <= 48:
        header[16:16 + len(palette)] = palette
        palette = b''
    return bytes(header) + data + (b'\x0c' + palette if palette else b'')


def paintbrush(worker: Path) -> None:
    """Check packed indices, four independent bit planes, raw rows and RLE boundaries."""
    palette = bytes(value for i in range(16) for value in (i * 17, 255 - i * 17, i * 8))
    for name, bits, planes, data, indices in (
            ('PCX packed 2-bit', 2, 1, b'\x1b\x00', (0, 1, 2, 3)),
            ('PCX packed 4-bit', 4, 1, b'\x1f\x20', (1, 15, 2, 0)),
            ('PCX four 1-bit planes', 1, 4, b'\x50\0\x30\0\x10\0\x10\0', (0, 1, 2, 15))):
        oracle = bytes(value for index in indices for value in (*palette[index * 3:index * 3 + 3], 255))
        verify(worker, name, pcx(4, 1, bits, planes, 2, data, palette),
               'PCX', 4, 1, bits * planes, oracle)
    verify(worker, 'PCX historic CGA register palette',
           pcx(4, 1, 2, 1, 2, b'\x1b\0', b'\x10\0\0\x60', version=2),
           'PCX', 4, 1, 2, bytes((0, 0, 170, 255, 85, 255, 255, 255,
                                  255, 85, 255, 255, 255, 255, 255, 255)))
    verify(worker, 'PCX raw planar RGB', pcx(2, 1, 8, 3, 2, b'\xc1\x02\x03\x04\x05\x06', encoding=0),
           'PCX', 2, 1, 8, bytes((193, 3, 5, 255, 2, 4, 6, 255)))
    verify(worker, 'PCX RLE grayscale and escaped high byte',
           pcx(3, 1, 8, 1, 4, b'\xc3\xff\0', gray_palette=True), 'PCX', 3, 1, 8, gray(255, 255, 255))
    verify(worker, 'PCX monochrome default palette', pcx(3, 1, 1, 1, 2, b'\xa0\0', version=3),
           'PCX', 3, 1, 1, gray(255, 0, 255))
    # Equal explicit entries must not be mistaken for an absent palette.
    verify(worker, 'PCX identical explicit monochrome colors',
           pcx(2, 1, 1, 1, 2, b'\x40\0', bytes((255, 0, 0)) * 2),
           'PCX', 2, 1, 1, bytes((255, 0, 0, 255)) * 2)
    verify(worker, 'PCX explicit black monochrome palette',
           pcx(2, 1, 1, 1, 2, b'\x40\0', bytes(6)), 'PCX', 2, 1, 1, gray(0, 0))
    # At exactly 769 bytes from EOF the raw raster happens to contain 0x0C.
    samples = bytes(range(32)) * 25
    samples = samples[:31] + b'\x0c' + samples[32:]
    assert len(samples) == 800 and samples[-769] == 12
    verify(worker, 'PCX grayscale raster with coincidental palette marker',
           pcx(800, 1, 8, 1, 800, samples, encoding=0, gray_palette=True),
           'PCX', 800, 1, 8, gray(*samples))
    vga = bytes((255, 0, 0, 0, 255, 0)) + bytes(762)
    verify(worker, 'PCX appended palette overrides low-bit header palette',
           pcx(2, 1, 1, 1, 2, b'\x40\0', vga), 'PCX', 2, 1, 1,
           bytes((255, 0, 0, 255, 0, 255, 0, 255)))
    verify(worker, 'PCX appended palette overrides grayscale hint',
           pcx(2, 1, 8, 1, 2, b'\0\1', vga, gray_palette=True),
           'PCX', 2, 1, 8, bytes((255, 0, 0, 255, 0, 255, 0, 255)))
    for data in (pcx(2, 1, 1, 1, 2, b'\x40\0', vga)[:-1],
                 pcx(2, 1, 1, 1, 2, b'\x40\0', vga) + b'\0',
                 pcx(2, 1, 1, 1, 2, b'\x40\0') + b'\x0b' + vga,
                 pcx(2, 1, 8, 3, 2, bytes(6), vga)):
        invoke(worker, data, 3)
    print('PASS PCX truncated, oversized, invalid and RGB palette trailer rejection')
    for data in (pcx(2, 1, 8, 3, 2, b'\xc7\1'), pcx(2, 1, 8, 3, 2, b'\xc0\1'),
                 pcx(2, 1, 8, 3, 1, b'\0\0\0'), pcx(1, 1, 8, 1, 2, b'\0\0'),
                 pcx(2, 1, 8, 3, 2, b'\xc6'), pcx(2, 1, 8, 3, 2, b'\xc6\1\0')):
        invoke(worker, data, 3)
    invoke(worker, pcx(1, 1, 8, 4, 2, bytes(8)), 2)
    print('PASS PCX invalid RLE, stride, palette and unsupported plane layout')



def pcx_raw_rows(worker: Path) -> None:
    """Compare padded, multirow raw and RLE PCX with independent exact pixel oracles."""
    palette = bytes(value for i in range(16) for value in (i * 17, 255 - i * 17, i * 8))
    vga = bytes(value for i in range(256) for value in (i, 255 - i, i ^ 0x55))
    for name, bits, planes, raster, indices, colors in (
            ('mono', 1, 1, b'\xa0\xc0\x40\xff', (1, 0, 1, 0, 1, 0), palette),
            ('packed2', 2, 1, b'\x1b\xc0\xe4\xff', (0, 1, 2, 3, 2, 1), palette),
            ('packed4', 4, 1, b'\x1f\x2c\xe0\x3f', (1, 15, 2, 14, 0, 3), palette),
            ('planar1', 1, 4, b'\xa0\xc0\x60\xff\x20\xc1\x80\xc2'
                              b'\x40\xc3\xa0\xc4\x80\xc5\x20\xc6',
             (9, 2, 7, 6, 1, 10), palette),
            ('planar2', 2, 2, b'\x1b\xc0\xe4\xff\xe4\xc1\x1b\xc2',
             (12, 9, 6, 3, 6, 9), palette),
            ('indexed8', 8, 1, b'\xc0\xff\x0c\xc1\x01\xc2\x7f\xff',
             (192, 255, 12, 1, 194, 127), vga),
            ('gray8', 8, 1, b'\xc0\xff\x0c\xc1\x01\xc2\x7f\xff',
             (192, 255, 12, 1, 194, 127), b'')):
        stride = 4 if bits == 8 else 2
        oracle = (bytes(value for index in indices for value in (*colors[index * 3:index * 3 + 3], 255))
                  if colors else gray(*indices))
        for encoding in (0, 1):
            # Encode one literal at a time so high bytes and padding exercise both paths.
            data = (b''.join(bytes((0xc1, value)) if value >= 0xc0 else bytes((value,))
                             for value in raster) if encoding else raster)
            source = pcx(3, 2, bits, planes, stride, data, colors, encoding=encoding,
                         gray_palette=not colors)
            verify(worker, f'PCX {name} encoding={encoding}', source,
                   'PCX', 3, 2, bits * planes, oracle)
            if encoding == 0:
                # Cut inside each row, then check an unexpected trailing byte.
                invoke(worker, source[:128 + stride * planes - 1], 3)
                invoke(worker, source[:128 + len(raster) - 1], 3)
                invoke(worker, source + b'\xff', 3)
                if colors == vga:
                    invoke(worker, source[:-1], 3)
                    invoke(worker, source[:128 + len(raster)] + b'\x0b' + vga, 3)

    raster = bytes((192, 1, 2, 255, 3, 4, 5, 193, 6, 7, 8, 194,
                    9, 10, 11, 195, 12, 13, 14, 196, 15, 16, 17, 197))
    oracle = bytes((192, 3, 6, 255, 1, 4, 7, 255, 2, 5, 8, 255,
                    9, 12, 15, 255, 10, 13, 16, 255, 11, 14, 17, 255))
    for encoding in (0, 1):
        data = (b''.join(bytes((0xc1, value)) if value >= 0xc0 else bytes((value,))
                         for value in raster) if encoding else raster)
        source = pcx(3, 2, 8, 3, 4, data, encoding=encoding)
        verify(worker, f'PCX RGB padded rows encoding={encoding}',
               source, 'PCX', 3, 2, 8, oracle)
        if encoding == 0:
            for length in (128, 128 + 11, 128 + 12, 128 + 23):
                invoke(worker, source[:length], 3)
            invoke(worker, source + b'\0', 3)
            invoke(worker, source + b'\x0c' + vga, 3)
    print('PASS PCX raw row bounds and palette trailer rejection')


def x_images(worker: Path) -> None:
    """Check historical word padding and indexed XPM color keys without a display server."""
    verify(worker, 'X10 word bitmap odd width',
           b'#define old_width 9\n#define old_height 2\nstatic unsigned short old_bits[2]={0xff01,0x0002};',
           'XBM', 9, 2, 1, gray(255, *([0] * 7), 255, 0, 255, *([0] * 7)))
    verify(worker, 'X11 bitmap comments and octal values',
           b'/* bitmap */\n#define b_width 3\n#define b_height 1\n#define b_x_hot 0\n'
           b'static const unsigned char b_bits[] = { 005, };', 'XBM', 3, 1, 1, gray(255, 0, 255))
    verify(worker, 'XPM2 multibyte symbols, named colors and transparency',
           b'! XPM2\n! comment\n3 1 3 2\n a c Light Goldenrod Yellow\nbb g #123456 c None\n'
           b'cc m white c #010203\n abbcc\n', 'XPM', 3, 1, 8,
           bytes((250, 250, 210, 255, 0, 0, 0, 0, 1, 2, 3, 255)), True)
    verify(worker, 'XPM3 extended precision and escaped key',
           b'/* XPM */\nstatic const char *a[]={"2 1 2 1 0 0 XPMEXT",'
           b'"\\\" c #123456789abc", "x c rgb:ff/0/ff", "\\\"x", "XPMEXT note", "text", "XPMENDEXT"};',
           'XPM', 2, 1, 16, struct.pack('=8H', 0x1234, 0x5678, 0x9abc, 65535,
                                     65535, 0, 65535, 65535), storage=16)
    for source in (b'#define b_width 9\n#define b_height 1\nstatic char b_bits[]={1};',
                   b'#define b_width 1\n#define b_height 1\nstatic char b_bits[2]={1};',
                   b'! XPM2\n1 1 2 1\na c red\na c blue\na\n',
                   b'! XPM2\n1 1 1 1\na c red\nb\n', b'! XPM2\n2 1 1 1\na c red\na\n'):
        invoke(worker, source, 3)
    invoke(worker, b'! XPM2\n1 1 1 1\na c not-a-color\na\n', 2)
    print('PASS XBM array bounds, XPM duplicate/unknown keys, invalid rows and unknown color rejection')


def xpm_row_endings(worker: Path) -> None:
    """Exercise exact XPM2 raster lengths at and above the CRLF capacity boundary."""
    color = bytes((18, 52, 86, 255))
    transparent = bytes(4)
    for width, cpp in ((4094, 1), (4095, 1), (4096, 1), (8192, 1),
                       (2047, 2), (2048, 2), (4096, 2), (8192, 32)):
        first, second = b'a' * cpp, b'b' * cpp
        top = (first + second) * (width // 2) + first * (width % 2)
        bottom = (second + first) * (width // 2) + second * (width % 2)
        pixels = ((color + transparent) * (width // 2) + color * (width % 2) +
                  (transparent + color) * (width // 2) + transparent * (width % 2))
        for ending, name in ((b'\n', 'LF'), (b'\r\n', 'CRLF')):
            prefix = ending.join((b'! XPM2', f'{width} 2 2 {cpp}'.encode(),
                                  first + b' c #123456', second + b' c None',
                                  top)) + ending
            identity = f'XPM2 {width}x2 cpp={cpp} {name}'
            verify(worker, identity, prefix + bottom + ending,
                   'XPM', width, 2, 8, pixels, True)
            if ending == b'\r\n':
                verify(worker, identity + ' final row at EOF', prefix + bottom,
                       'XPM', width, 2, 8, pixels, True)
            invoke(worker, prefix + bottom[:-1] + ending, 3)
            invoke(worker, prefix + bottom + b'a' + ending, 3)
    print('PASS XPM2 short and oversized raster row rejection')

    # The quoted XPM3 raster capacity and CRLF between strings stay unchanged.
    prefix = (b'/* XPM */\r\nstatic const char *a[]={'
              b'"4096 1 1 1",\r\n"a c #123456",\r\n"')
    row = b'a' * 4096
    verify(worker, 'XPM3 wide quoted row with CRLF', prefix + row + b'"};',
           'XPM', 4096, 1, 8, color * 4096)
    invoke(worker, prefix + row + b'\r"};', 3)


def wireless_and_farbfeld(worker: Path) -> None:
    """Check multibyte dimensions, row padding and lossless big-endian RGBA16."""
    verify(worker, 'WBMP multibyte width and odd padding', b'\0\0\x81\x01\x01' + bytes(16) + b'\xff',
           'WBMP', 129, 1, 1, gray(*([0] * 128), 255))
    verify(worker, 'WBMP ambiguous TGA header', b'\0\0\x02\x10' + bytes(12) + b'\x18\x00\0\0',
           'WBMP', 2, 16, 1, gray(*([0] * 32)))
    values = (1, 32769, 65535, 0, 256, 257, 258, 65534)
    verify(worker, 'Farbfeld transparent RGB and adjacent 16-bit values',
           b'farbfeld' + struct.pack('>2I8H', 2, 1, *values), 'Farbfeld', 2, 1, 16,
           struct.pack('=8H', *values), True, 16)
    for data in (b'\0\0\x80\x01\x01\0', b'\0\0\x81', b'\0\0\x09\x01\0',
                 b'farbfeld' + struct.pack('>2I', 1, 1) + bytes(7),
                 b'farbfeld' + struct.pack('>2I', 1, 1) + bytes(9)):
        invoke(worker, data, 3)
    invoke(worker, b'farbfeld' + struct.pack('>2I', 0xffffffff, 1), 4)
    print('PASS WBMP and Farbfeld invalid lengths, overlong integers and geometry limits')


def main() -> None:
    """Run every legacy family and focused regression group."""
    worker, root = Path(sys.argv[1]).resolve(), Path(sys.argv[2])
    frozen(worker, root)
    netpbm(worker)
    paintbrush(worker)
    pcx_raw_rows(worker)
    x_images(worker)
    xpm_row_endings(worker)
    wireless_and_farbfeld(worker)


if __name__ == '__main__':
    main()
