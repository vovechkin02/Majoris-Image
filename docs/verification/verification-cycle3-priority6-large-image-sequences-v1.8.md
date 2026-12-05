# Cycle 3, Priority 6 — Large-image and persistent sequence processing

## Scope

Base: `Majoris-Image-2.0.1-Cycle3-Priority5-Image-Collections-Multipart(1).zip`.
Majoris Engineering Standards v1.8, existing ABI baselines, dependencies,
format families and benchmark sources are unchanged. The new public
`MediaFrameSource` stream contract and corresponding registry methods are
additive. The existing in-memory `PixelBuffer` limit is unchanged.

- Native APNG range export uses one forward traversal and one worker, retaining
  the canvas and only the necessary PREVIOUS rectangle. Protocol 10 and the
  `apng-range` capability distinguish the new operation; older workers retain
  the indexed route. The range writer stages normalized PNG records using
  existing transformation, color, source verification and publication policies.
- APNG assembly reads bounded encoded records directly from the staging stream;
  GIF/WebP staging copies records in 256 KiB chunks. The complete encoded staging
  stream still exists until assembly. This is not concurrent encoding or a
  persistent playback session for every codec.
- File-backed MIF2 media exchange accepts tightly packed native-endian float32
  linear sRGB RGBA, with exact length, finite sample and alpha validation. Limits
  are 16,384 pixels per edge and 67,108,863 pixels (1 GiB including header).
  The original MIF1 and bounded preview contracts remain unchanged. Import uses
  private file ownership and bounded copies; rendering/export uses existing
  codec, raster, sandbox and publication limits.
- Farbfeld uses a checked mapped input and lazy endian conversion, with a
  scanline output writer. Its output remains within the 256 MiB publication
  budget. This does not expand all other still codec limits.

## Verification

| Check | Result |
| --- | --- |
| Existing Python release tests | 68/68 passed |
| Native APNG forward range assertions | 66 passed |
| Native sequence writer assertions | 55 passed |
| Native media transport assertions | 24 passed |
| Native Farbfeld helper assertions | 14 passed |
| Vala declaration documentation | 760/760 |
| Python declaration documentation | 280/280 |
| Native header documentation | 124/124 |
| Native definition documentation | 337/337 |
| Python, XML/UI and shell syntax | 29, 4 and 2 files passed |
| Full Meson/Vala/GTK/libvips build and integration | Not run |
| Installed GIR/ABI verification | Not run |
| Full 8K rendering/export and performance measurements | Not run |

The 159 standalone assertions exercised the actual compiled production C
modules: `apng-reader.c`, `sequence-writer.c` (AVIF-enabled), `motion-photo.c`
and `farbfeld.c`, compiled with optimization and warnings treated as errors.
The sequence writer also compiled in the reduced profile. Independent PQ/HLG
and SDR APNG fixtures checked all forward ranges against indexed results,
including alpha, disposal, frame durations and timestamps. Abort callbacks,
invalid ranges, truncated records and CRC corruption were rejected. The writer
was tested with SDR and HDR samples, 1,024 frames, malformed streams and failed
output cleanup. Media validation checked a sparse 7680 x 4320 MIF2 file with
530,841,600 pixel bytes, including rejection of a nonfinite last alpha sample.
Farbfeld helper checks verified dimensions, length bounds and exact RGB/RGBA
row packing. These do not qualify the integrated libvips adapters or measure
peak resident memory.

Six existing test executables were extended: imaging, encoder catalog, worker
protocol, decoder selection, Core API and cross-format export. No new test
executables, Meson registrations or benchmarks were added. The environment
lacks Meson, valac and the full development dependency set. Run the complete
Debian 13 build, integrated tests, security suite and installed ABI/GIR checks.
The earlier mandatory libuhdr deployment requirement remains outstanding.

## Remaining work

Persistent native playback and decoder sessions for other sequence codecs,
concurrent producer/encoder assembly, retained codec state in JPEG XL/HEIF/
AVIF, broader scanline and tile coverage, and actual large-image memory
measurements remain outstanding. The single APNG worker retains existing
CPU, wall-clock and address-space limits; very long ranges can reach those
limits earlier than independent worker invocations. It reports staging start
and completion, not individual frame progress. File-backed media import
extends transport, not a real-time GPU path or a guarantee that every codec
can export a complete 8K frame. Existing codec-specific limits still apply.
