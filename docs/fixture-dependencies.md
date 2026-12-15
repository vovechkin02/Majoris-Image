# Fixture development dependencies

These dependencies are for fixture generation and independent validation.
They do not link into the production library. Offline Meson source-color tests
require Pillow, NumPy, the Ghostscript gray/CMYK reference profiles (`libgs-common`),
and `cjxl`; other Python integrity/regression checks use only Python 3.11+.

Use a dedicated virtual environment and the development requirement manifest:

```sh
python3 -m venv .venv-fixtures
. .venv-fixtures/bin/activate
python -m pip install -r tests/requirements-fixtures.txt
```

The target environment must also provide the following independently installed
utilities and shared libraries. Availability and exact package names vary by
Debian repository and version; build the upstream utilities where necessary.
Do not enable decoder security bypass flags.

| Dependency | Required capabilities |
| --- | --- |
| FFmpeg and ffprobe | libaom AV1, AVIF muxer, libjxl encoder/decoder, EXR, float RGB |
| ImageMagick `magick` | PSD, PSB, SVG, PAM, WBMP, Farbfeld, Q16 or higher |
| libjxl tools | `cjxl` and `djxl` with animated PNG input/output |
| libheif tools | `heif-enc`, `heif-dec`, `heif-info`, uncompressed and HEVC encoders/decoders |
| LibRaw | C API, including development option setters; `LIBRAW_LIBRARY` can select a library |
| Little CMS 2 | `liblcms2` shared library for generated ICC profiles |
| Khronos KTX-Software | `ktx2ktx2`, `ktx validate`, `ktx extract` |
| Arm ASTC encoder | `astcenc` with LDR and HDR EXR decoding |
| libultrahdr | `ultrahdr_app` supporting linear half-float output |
| libavif tools (`libavif-bin` on Debian) | `avifdec --info` reporting animation repetition count |

Use upstream documentation to install exact compatible versions. The commands
used by the adapters follow [KTX tools](https://github.khronos.org/KTX-Software/ktxtools/index.html),
[ASTC encoder](https://github.com/ARM-software/astc-encoder),
[Ultra HDR CLI](https://manpages.debian.org/unstable/libuhdr-bin/ultrahdr_app.1.en.html)
and [libavif tools](https://github.com/AOMediaCodec/libavif).
The single uncompressed DX10 RGBA16F DDS fixture uses a bounded, test-only
Python binary16 reader; DirectXTex is not required. This does not implement
production DDS support.
The frozen corpus was generated locally with Pillow 12.3.0, NumPy 2.3.5,
tifffile 2026.5.15, OpenCV 4.13.0, FFmpeg and libheif. These are tested versions,
not a lockfile guaranteeing byte-identical codec output across environments.

`--full` requires the HEVC, Khronos, libjxl and ASTC generation tools. The validator always attempts every encoded case; missing tools
are failures, not successful comparisons. Native and full-toolchain validation
must be rerun on Debian. Strict qualification also requires the pinned RAW
files to be imported; the PngSuite cases and their oracles are bundled.
