# Priority 7 — Animation and sequence export

## Scope

Base: `Majoris-Image-2.0.1-Priority6-Image-Frame-Selector(1).zip`.
Majoris Engineering Standards v1.8 is unchanged. The Core export Facade
adds `encode_animation()` and `encode_sequence()`; existing methods and
worker protocol versions remain supported. The capability catalog gains an
additive animation mode, with actual timed saver/verification decoder and
PNG staging availability. A legacy worker that omits this fact does not
advertise animation. Protocol version 4 isolates the new staging operation.

The animation path uses sequential selected-document export to normalized
8-bit SDR sRGB PNG frames and a bounded private IAS1 stream. The new worker
writer assembles GIF/WebP with selected frame delays and source loop count,
then validates the reopened output timeline before publication. Exact
millisecond or centisecond timing is required as appropriate; unsupported
range, timing, codec, metadata, precision or alpha combinations fail
explicitly. The original source pin and source stamp are retained through
final animation publication. Batch extraction uses the existing per-file
transaction and deliberately allows partial completion on failure.

The implementation supports a bounded range (128 frames, 32 Mi pixels across
source and output separately, 16,383-pixel output edge, 32 MiB per staged PNG,
128 MiB total staging). APNG, HEIF, AVIF and HDR animation **output** and
embedded-video motion-photo decoding are not implemented. Input support
requires existing verified indexed decoding. Long APNG conversion may be
expensive because the still-export pipeline can repeat full-resolution
frame decoding; no unmeasured production optimization is claimed. The
Priority 5 live arbitrary-angle preview and Priority 6 filmstrip remain
outside this pass.

## Checks performed

| Check | Result |
| --- | --- |
| Existing Python release-policy tests | 68 passed |
| Python syntax | 29 files parsed |
| XML/UI syntax | 4 files parsed |
| Shell syntax | 2 files checked |
| Declaration documentation | Vala 587/587; Python 277/277; native headers 47/47; native definitions 143/143 |
| Engineering standard | Byte-identical to supplied v1.8 |
| Existing ABI baseline and benchmark source files | Byte-identical to input |
| Native compilation, native tests, actual GIF/WebP output and compiled ABI | Not run: Meson, valac, GLib and libvips development dependencies unavailable |

Three existing native suites are extended: decoder selection/composited
APNG, installed encoder catalog, and worker protocol. Cases cover trimmed
GIF/WebP conversion, APNG-to-WebP with Glycin, frame count, delay, loop count,
pixels, batch still extraction, invalid ranges, duplicate destinations,
cancellation, catalog mode facts and request version 4. No new registered
benchmark or test executable is added. The decoder integration timeout is
raised to 90 seconds to accommodate the representative export cases.

On a configured Debian 13 runner, build Core, GTK and the worker, run the
regular unit/integration/security tests and installed ABI/GI verification
in both Glycin configurations. Confirm the animation writer compiles and
links against the intended libvips version, the actual animated output
matches the selected range, and the existing crop and frame selector APIs
continue to work. Run the existing benchmarks only if performance-sensitive
changes are subsequently made. Do not treat these static checks as native
qualification.
