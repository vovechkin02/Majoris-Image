# Cycle 2, Priority 8 — Incremental sequence processing

Input: `Majoris-Image-2.0.1-Cycle2-Priority7-Animation-Multipage-Encoding(1).zip`.
Engineering Standards v1.8 and existing ABI baseline files are unchanged.

## Implementation

- Native container export uses one indexed original-resolution worker render
  per image, with a source probe sidecar from that operation. The original
  native source pin is reused. Remote source staging is performed once.
- Composited APNG container export uses a private source snapshot and retains
  one forward Glycin decoder cursor, independently of the viewer's cursor.
  The decoder still owns its full source frame. Single-frame fallback retains
  its existing color and metadata checks through the shared staging method.
- The existing validated output reader appends IAS1 headers and payloads off
  the main context with a fixed 256 KiB chunk. A failed append invalidates the
  private stream; it is never published. Frame worker directories are released
  after staging, without an intermediate still publication.
- Native APNG output compresses RGBA scanlines directly, retaining one encoded
  PNG payload but no full decoded APNG output raster. TIFF copies one encoded
  page to a private random-access spool in 256 KiB chunks and writes scanlines.
  libpng error recovery releases the compressor and row allocation.
- APNG and TIFF permit 1,024 images, 536,870,912 cumulative source pixels and
  processed pixels separately, and 512 MiB encoded staging. The per-image
  32-Mi-pixel, 16,383-edge, 32 MiB encoded frame and 256 MiB final output
  limits remain. Native APNG reading recognizes the expanded range. GIF, WebP
  and AVIF keep their original limits, because their assembly paths may retain
  aggregate state. The final native writer checks output size between images.
- Batch still extraction permits 1,024 distinct destinations, and native
  indexed stills skip preliminary previews. Fallback batch extraction retains
  the existing selected-document path and per-file publication semantics.
- The additive `sequence_progress` signal reports staging, encoding, publishing
  and completion. Batch counts are published files. The first destination
  identifies a batch. Cancellation/failure is reported by the async operation;
  completion is emitted only after successful publication. Final assembly is
  indeterminate. The catalog advertises the expanded limits only with the
  worker's incremental capability fact; updated container export requires a
  matched worker. No changes to existing IAS1 layout or request versions.

## Verification performed

| Check | Result |
| --- | --- |
| Existing Python release tests | 68/68 passed |
| Python syntax | 29 files |
| XML/UI syntax | 4 files |
| Shell syntax | 2 files |
| Declaration documentation | Vala 697/697; Python 278/278; native headers 68/68; native definitions 196/196 |
| Standalone production sequence-writer compilation | Passed with `-Wall -Wextra -Werror`, with and without AVIF; AVIF-enabled `-O2` build also passed |
| Standalone long-sequence and independent read-back checks | 57/57 passed |
| Additional 16-bit SDR/PQ/HLG and CRC checks | 12/12 passed |
| Full Meson/Vala/GTK/libvips build and native integration | Not run; required compiler and development packages unavailable |
| Existing ABI baseline and benchmark source files | Byte-identical to input |

Standalone compilation used the installed libpng 1.6.48, libtiff 4.7.0,
libavif 1.2.1, and zlib, compiling `native/sequence-writer.c` directly into a
shared library. A temporary ctypes/Pillow harness constructed IAS1 streams and
called the production C entry points. The tests wrote 1,024 8x8 APNG frames,
130 512x512 frames (34,078,720 cumulative pixels, exceeding the former limit),
and 257 variable-size TIFF pages; native APNG read-back and independent Pillow
checks verified counts, samples, timing, loop count, TIFF dimensions and ICC
presence. They also rejected 1,025 frames, AVIF above 128, truncated APNG/TIFF
staging and inconsistent canvases, removing failed outputs. The additional
checks generated 16-bit RGBA PNG samples with SDR/PQ/HLG signaling, confirmed
exact encoded sample recovery after assembly, and corrupted IDAT CRCs to
exercise libpng recovery and cleanup. These are standalone codec tests, not
end-to-end application results or a performance benchmark.

The existing native imaging and bounded-worker-output unit executables and
catalog/decoder integration suites contain additional regression cases. No new
Meson test registration or benchmark matrix was introduced. Run the full
existing unit/integration/security and installed API/ABI suites on Debian 13
with the required native dependencies in both supported build configurations.
The new GLib streaming helper and Vala integration are not compiled here.

## Remaining limitations and decisions

Native codecs still open their input per worker invocation; some APNG and
native sequence decoders rescan or seek through earlier input. Persistent
native decode sessions, parallel producer/consumer encoding and removal of
whole-sequence encoded staging are not implemented. The final worker still
retains its original address-space, CPU and wall-time bounds; a long or complex
sequence may fail before its count limit. The enlarged budgets are cumulative
work limits, not guaranteed capacities for every file. No end-to-end throughput
or peak-RSS improvement is asserted without measurements. HEIF/JXL animation,
other outstanding format/HDR features and the previously documented libuhdr
package dependency remain outside this pass. Video-backed motion photos remain
assigned to the media library. No native release qualification is claimed.
