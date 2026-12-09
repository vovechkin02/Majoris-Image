# Priority 3: Practical fidelity and metadata consistency

## Scope

Baseline: Priority 2 Code Consolidation source archive. Retain every existing
codec and ordinary viewing, conversion, cropping and HDR operation. No new
specialist authoring modes are introduced. Earlier Codex qualification applies
to the earlier tested source, not this revision.

## Implementation

- WebP animation conversion now uses the existing global descriptive metadata
  filtering pipeline. A bounded RIFF reader extracts EXIF and XMP; a streaming
  writer attaches the filtered payloads to a clean encoded animation. Only the
  RIFF length and descriptive VP8X flags change in existing container data.
  Frame payloads, timing, canvas, alpha flags and ICC chunks remain unchanged.
  Independent metadata read-back verifies the selected descriptive tags. The
  writer refuses duplicate descriptive chunks and invalid container framing;
  replacement of the staged file is transactional. IPTC is not supported by
  this carrier. The new capability flag prevents older workers from silently
  promising WebP animation metadata retention.
- Whole-document conversion planning is now exposed through the additive
  `EncoderRegistry.plan_complete_document()` method. It shares the actual
  animation and collection planning rules, reporting the negotiated profile,
  precision and metadata policy. The original request remains unchanged.
  The plan is not a measurement of colors outside the destination gamut.
- Independent WebP VP8X ICC signaling is recognized even if the loader fails to
  expose a profile. Such unverified profile data must not become a verified
  fallback color state.
- The private MIF2 transport edge limit increases from 16,384 to 32,768 pixels.
  Total staged pixels (67,108,863), the 1 GiB byte limit and the at-most-256 KiB
  conversion block are unchanged. Wide rows are split into successive blocks;
  the worker reads the identical contiguous straight-alpha float RGBA layout.
  MIF1 preview limits and public Media source limits are unchanged.
- Updated current format, API, metadata and product documentation. The existing
  ABI baseline inventories, codec dependencies and worker protocol version
  remain in place; the new method and worker capability are additive.

## Executed verification

- `python3 -m unittest discover -s tests/release -p 'test_*.py'`: 99 passed.
- `python3 tests/release/check_source_docs.py`: 2,831/2,831 declarations
  documented (934 Vala, 388 Python, 433 native headers, 1,076 native definitions).
- Standalone metadata carrier suite compiled with GCC, `-Wall -Wextra -Werror`
  and undefined-behavior sanitization against installed zlib and libheif:
  passed, with the AV1 item serialization subcase skipped because the installed
  libheif lacks an AV1 encoder. The new WebP native cases exercise exact chunk
  preservation, EXIF/XMP read-back, padding, duplicate metadata rejection,
  malformed framing and transaction protection.
- Independent local experiment using Pillow's real WebP codec: a lossless
  three-frame WebP with an ICC profile was passed through the native carrier
  writer. Reopening confirmed exact decoded RGBA equality, frame durations,
  loop count and ICC bytes; EXIF was readable and the preexisting chunk bytes
  were unchanged except for RIFF length and descriptive feature flags.
  This experiment is supplemental evidence, not an end-to-end ImageKit test.

Reproduce the standalone carrier suite on a system with zlib/libheif headers:

```sh
gcc -std=c11 -Wall -Wextra -Werror -D_POSIX_C_SOURCE=200809L \
  -fsanitize=undefined -I native tests/unit/test-metadata-carrier.c \
  native/metadata-carrier.c native/metadata-heif.c \
  $(pkg-config --cflags --libs zlib libheif) -o /tmp/imagekit-metadata-test
/tmp/imagekit-metadata-test
```

## Qualification pending

The new APNG/WebP/APNG public integration, privacy, installed GI and wide-row
Glycin/MIF2 tests require the complete Meson target build. The local environment
lacks that build and codec development stack. No fresh full compilation, Debian
package build or installed consumer result is claimed. Existing native tests
remain registered and existing numerical fidelity assertions remain intact.

## Remaining scope limits

Generic Glycin 1 ICC output does not expose the verified decoded color state
needed for strict conversion. The independent WebP indication improves fail-
closed classification, but does not eliminate the upstream restriction.
Common sequence gamut negotiation does not guarantee exact retention of colors
outside Rec.2020 or independent per-frame profiles. The plan exposes the target
profile but does not report pixel-level gamut loss. Timed HEIF/AVIF descriptive
track metadata, further collection carriers and arbitrary private metadata
remain restricted. Do not copy primary still-item metadata onto a timed track
without verifying its scope. Full-resolution source decoding beyond the existing
aggregate limits and destination codec limits remains unsupported in fallback
routes. Wider private transport does not create a region decoder or increase
its aggregate memory budget.
