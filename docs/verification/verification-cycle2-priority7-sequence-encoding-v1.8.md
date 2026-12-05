# Cycle 2, Priority 7 — Animation and multipage encoding

## Scope and decisions

Input: `Majoris-Image-2.0.1-Cycle2-Priority6-Frame-Selector-Completion(1).zip`.
The existing export Facade and source-protected publication transaction are
retained. The new native sequence writer uses libpng/zlib, libavif and libtiff
inside the existing worker. It adds independent-frame APNG (8/16-bit SDR or
16-bit Rec.2020 PQ/HLG), AVIF animation (8/10/12-bit SDR or 10/12-bit PQ/HLG),
and multipage TIFF (8/16-bit SDR or float32 linear sRGB). TIFF pages can differ
in geometry. The separate GIF/WebP implementation retains its existing wire
version and still-export code paths. Three additive sequence timing/repeat
properties are validated, snapshotted, and resolved in Core. The explicit
version-7 worker request cannot be downgraded to a legacy animation or HDR
request. Existing API/ABI baseline files are unchanged; the new symbols must
be compiled and inspected on the release runner.

The APNG writer uses complete SOURCE-blended RGBA frames and independent
zlib streams. Its native reader reopens that bounded profile with exact
integer samples and timing. Other APNG layouts retain the existing Glycin
compositing path. This is not a general native delta-frame APNG decoder.
AVIF availability is tied to the installed libavif encode/decode support.
Standard Debian packaging requires the sequence dependency; the explicit
reduced development profile can omit it. libtiff is a new required build
dependency. No video decoding or video-backed motion-photo handling was added.

The existing aggregate sequence limits and mandatory metadata removal remain.
HEIF and JPEG XL animation encoding, gain-map animation, general HDR APNG
composition, arbitrary per-frame metadata retention, and incremental source
decoding are outstanding. The previously documented libuhdr packaging/backport
requirement is unchanged. This source release does not imply that every
animation-capable container or source variant is supported.

## Checks executed

| Check | Result |
| --- | --- |
| Existing Python release-policy unit tests | 68 passed |
| Python syntax | 29 files parsed |
| XML/UI syntax | 4 files parsed |
| Shell syntax | 2 files checked |
| Declaration documentation | Vala 690/690; Python 278/278; native headers 66/66; native definitions 191/191 |
| Production sequence-writer C module | Compiled with `-Wall -Wextra -Werror` with and without libavif |
| Standalone native container and malformed-input checks | 44 passed |
| Bundled engineering standard | Byte-identical to input and supplied v1.8 |
| Existing benchmark sources and ABI baseline files | Unchanged |
| Complete native Meson/Vala/GTK worker build | Not run; toolchain and development dependencies unavailable |
| Existing native integration/security and installed ABI/GIR tests | Not run |

Standalone execution used the production `native/sequence-writer.c`, not a
Python reimplementation. The enabled build command was:

```sh
cc -std=gnu11 -Wall -Wextra -Werror -DIMAGE_CODEC_AVIF_SEQUENCE=1 \
  -shared -fPIC native/sequence-writer.c -o /tmp/libimage_sequence.so \
  $(pkg-config --cflags --libs libpng zlib libtiff-4 libavif)
```

The reduced build omitted the define and libavif. The temporary test harness
passed private IAS1 streams to the native functions through ctypes. TIFF
staging used the worker-equivalent `/job` directory. Independent fixture
construction and comparison used Python, Pillow, NumPy and tifffile; these are
not new production or Meson test dependencies. Checks covered exact APNG
RGBA samples (including partial alpha) and native frame timestamps, count,
loop and durations for 8-bit SDR, 16-bit SDR, PQ and HLG; independent Pillow
APNG 8-bit decode; CRC corruption and truncated staging rejection; AVIF
8/10/12-bit SDR and 10-bit PQ/12-bit HLG actual encoding and libavif read-back;
and variable-size TIFF 8/16-bit integer and float32 samples and ICC retention
verified independently with tifffile. TIFF test profiles were supplied by the
fixture; full ImageKit linear-profile staging is not qualified by this test.

The existing decoder-selection, headless Core, installed encoder catalog,
and worker-protocol test executables now cover representative new APIs and
round trips. No new test registrations or benchmark workloads were added.
Run the existing native unit, integration and security suites, installed
consumer/ABI checks, and Debian package qualification using the matched Core
and worker before release acceptance. Standalone codec success is not a
substitute for those checks.
