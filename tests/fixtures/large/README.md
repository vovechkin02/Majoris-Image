# Large still resource fixtures

Three synthetic, constant neutral-gray images of 4096 x 4098 pixels exercise
the first rows above the ordinary 16 Mi-pixel ceiling without storing decoded
golden images. They are project-generated test assets (no third-party artwork).
The numerical oracle is opaque RGB approximately (96, 96, 96), with a maximum
three-code tolerance for codec RGB conversion. The same value must appear at
the first, middle, and final pixels. The HEIF file is zlib-wrapped **only in the
test corpus** to avoid committing 24 MiB of repeated uncompressed samples;
the worker receives the original HEIF container, not compressed test storage.

| Artifact | SHA-256 | Generation |
| --- | --- | --- |
| still.avif | e9b57ee9c6027797ae550bc08d6204d2ca51337fe281b173fbc0fbe15716d948 | Pillow AVIF quality 100, speed 10, one thread |
| still.jxl | 02e20a9cc45529aec5168a8b5c8f2d89ee2aa977f7e38013ef5a61fc98f64ef3 | FFmpeg libjxl lossless, effort 2, one thread |
| still.heif.zlib | 9939fe8dae760bcd8d4c11b1892de6e2f4cef49dec4a1b1109ca62e6131f259e | libheif 1.23.7 uncompressed YCbCr 4:2:0, zlib level 9 |

AVIF and JPEG XL use a Pillow-created RGB (96,96,96) source at the stated
geometry. JPEG XL encoder command: `ffmpeg -threads 1 -i source.png -threads 1
-c:v libjxl -distance 0 -effort 2 -frames:v 1 still.jxl`.
HEIF uses libheif's uncompressed encoder with a planar 8-bit YCbCr image,
Y=98, Cb=Cr=128, default encoding options, and no ICC or gain map.
Its unwrapped size is 25,178,424 bytes.
No production dependency or fixture-download step is added.

## Additional compact viewing regressions

| Artifact | SHA-256 | Generation |
| --- | --- | --- |
| srgb-v2.icc | c05d464c0c9095abb269c5676f7f97f2d12ec18540b1421354592dc000223aac | Little CMS sRGB reference, set version 2.1 and serialize |
| still-icc.jxl | c7e3d05c32028b4fc13ad33fc44ad80e06c0032344be27afe5ea6ce0f94c8167 | FFmpeg libjxl lossless, reference ICC |
| still-other-icc.jxl | 964d1d077d256e5e22de27ecc425ce9da5d297742ce37dbfbbde26fd0dfefebb | Same JXL encoding with modified ICC transfer curve |
| pq16.png | 82c9030ec644fee2d78336653fff41ec40fe6e5ce7fa25e9a622bf0c67395d5e | Synthetic PNG16, BT.2020 PQ cICP |
| hlg16.png | 6fc30f3a08de453bd6612279cb4adea7f9cd8dcc1b0c70a63bbaa03589aae59e | Synthetic PNG16, BT.2020 HLG cICP |

The two additional JXL files have the original 4096 x 4098 RGB (96,96,96)
pixels. Encode the Pillow PNG source with the same FFmpeg command above;
embed a Little CMS sRGB ICC profile or the modified rTRC used by
`different_rgb_profile` in the resource test. Both JPEG XL files retain
their ICC-only data profile. The AVIF and HEIF regressions insert an ICC
property into the existing compact single-item fixture at test time and
correct its explicit extent offset; they do not rewrite encoded pixels.
The PNG16 sources are 6000 x 4000 noninterlaced grayscale images with three
horizontal bands, values 0, 32768 and 65535, at rows 0–1332, 1333–2665 and
2666–3999 respectively. Each uses filter zero, zlib level 9, standard
CRC-protected IHDR/cICP/IDAT/IEND chunks and full-range RGB CICP.
No decoded golden raster or external download is required.

## Colored and higher-precision reference ICC regressions

| Artifact | SHA-256 | Generation |
| --- | --- | --- |
| still-icc-alpha.avif | 29dcd1242f735731675c5fa328bacfd85eb649be4428540d0ca2323e5245d632 | Pillow AVIF quality 100, speed 10, one thread, 4:4:4, sRGB ICC |
| still-icc-alpha10.heif | 372bcd682905572c775d8716cfe16ec70ccedfa0baf09fa116d6a9cf242e361a | libavif 1.2.1 lossless AV1, 10-bit 4:4:4 with alpha, rebranded HEIF, sRGB ICC |
| still-icc-alpha16.jxl | 807c1e8891f3710b3ed2ba9581c3a8e09c386e5315031153c4dc936b343237f9 | FFmpeg libjxl lossless RGBA16, effort 2, one thread, sRGB ICC |

Both are 4096 x 4098 with three equal horizontal bands of 1366 rows.
The AVIF source bands are RGBA8 (32,96,160,128), (80,144,40,192) and
(176,64,40,64), using a Pillow/Little CMS reference sRGB ICC. RGB
comparison allows three codes; alpha must match exactly. The HEIF
fixture uses 10-bit bands (128,384,640,512), (320,576,160,768) and
(704,256,160,256). Encode with libavif 1.2.1, full range, identity
matrix (Y=G, U=B, V=R), BT.709 primaries, sRGB transfer, planar alpha,
reference Little CMS sRGB ICC, one thread, speed 10, quality and alpha
quality 100, zero quantizers. Replace the AVIF brand in the ftyp box
with mif1, retaining the AV1 items and alpha association. The exact
RGBA16 oracle scales each 10-bit code by 65535/1023 with nearest-integer
rounding. Direct libheif decoding confirms all three original 10-bit
RGBA samples and the reference ICC under worker AS/CPU limits. The
JPEG XL source is a filter-zero RGBA16 PNG with the same reference ICC, with
bands (8192,24576,40960,32768), (20480,36864,10240,49152) and
(45056,16384,10240,16384). The exact integer JPEG XL oracle uses
`ffmpeg -threads 1 -i source.png -threads 1 -c:v libjxl -distance 0
-effort 2 -pix_fmt rgba64le -frames:v 1 still-icc-alpha16.jxl`.
The existing AVIF and HEIF test-time ICC insertion also constructs
conflicting BT.2020 PQ and HLG declarations by updating or appending
the NCLX property and the required container associations and offsets.
A test shortens the conflicting PQ HEIF single-item extent to one byte
while preserving valid metadata, to require rejection before decoding.
No further dependencies or downloads are required.
