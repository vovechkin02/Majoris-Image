# Testing and fixture policy

## Current tests

| Registered Meson test | Suite | Contract |
| --- | --- | --- |
| ImageView type registration | unit | GType name and GTK subtype |
| ImageView construction and GtkBuilder | integration | Direct construction and parent ownership |
| Source declaration documentation | unit | Declaration documentation coverage |
| Documentation checker regression | unit | Missing/filler summaries and declaration scope |
| Foundation qualification regression | unit | Exact passing registration inventory, timeout ownership, generated GIR callable/property contract, real linker map on synthetic ELF symbols and Debian dependency metadata |
| Fixture catalog integrity and oracle regression | unit | Asset hashes, comparison contracts, acquisition and strict gate regressions |
| EXIF orientation pixel fidelity | unit | Exact pixel tuples, geometry and metadata for all eight EXIF orientations, in-place ownership and allocation failure handling |
| Bounded encoded input allocation | unit | Actual worker input reader; exact bytes at growth boundaries and both encoded limits, small-input allocation size, short reads, I/O errors, allocation failure and release |
| Host encoded input allocation and ownership | unit | Initial and growth allocation denial, original pointer preservation, zero-copy immutable transfer, final-reference destruction using the private host allocator |
| ImageView preparation admission notifications | unit | Two-slot cap, cross-context release, release-before-registration, armed-poll wakeup, real cross-thread and already-pending cancellation, concurrent release/cancellation and slot recovery |
| ImageView async result identity | unit | Headless GTask source tags, all 12 mismatched finish combinations, and preservation of recorded success and timeout after caller cancellation |
| Standard raster decoder pixels and rejection | unit | 31 frozen raster oracles, seven decoded lossy references, 18 supplemental cases, default sequence and malformed inputs |
| Legacy bitmap decoder pixels and rejection | unit | All 18 frozen legacy inputs plus focused numerical and rejection groups covering every family, including maxval, alpha, palettes, padding, XPM2 LF/CRLF raster boundaries, weak-signature precedence and resource bounds |
| Texture and icon decoder pixels and rejection | unit | 15 frozen base-level/default icon oracles; analytical BC, mip, KTX byte order/swizzle, compressed levels, ICO mask, ICNS JP2 and upstream ASTC/Basis cases |
| Additional still-image decoder pixels and rejection | unit | Nine frozen JP2/J2K/PSD/PSB/SVG/SVGZ/RAW cases and targeted compression, precision, profile, opaque PSD/PSB RGB8, vector resource, orientation and malformed-input checks |
| HDR and modern decoder pixels and rejection | unit | 16 frozen HDR/modern cases, seven reader-specific supplemental cases, PFM/RGBE bounded dimension parsing, explicit RGBE chromaticities (including zero-white-x conversion) and scanline edge cases, default sequence and rendition checks; strict release also requires three HEVC cases |
| Source color and gain map fidelity | unit | Four ICC PNG sources, calibrated BMP/TIFF, TGA correction, Radiance calibration, PNG light metadata, analytic AVIF/legacy Apple/native ISO HEIF reconstruction, embedded RGB/gray/CMYK profiles, custom gain axes, CICP-qualified ICC, ordinary HDR ICC, full-headroom equivalence, gain gamma/offsets and HDR-base cases, 16-bit native HEIF gain samples, matching apertures, and mandatory target ISO HEIF/ICC AVIF, custom EXR and JXL profile cases |
| SDR fallback numerical fidelity | unit | Monotonic highlight shoulder, wide-gamut compression, SDR values, straight alpha, cancellation, invalid sample rejection and global-peak equivalence across padded/partial strips |
| ImageView isolated loading and rendering | integration | File, stream, bytes, 25 raster, nine legacy, eight texture/icon, seven additional-family and 23 modern/HDR texture checks, including integer/float precision and source color state, three additional ICC/gain-map cases, simulated HDR/SDR destination switching, cancellable asynchronous fallback and cached pixel checks, fit, centering, gutters, clear/failure, pending stream cancellation/detach/disposal; canceled queued stream remains unread and reusable, fallible host input and slot recovery |
| ImageView maximum raster sandbox rendering | integration | Generated full 8192 x 8192 RGBA8 QOI, mandatory isolated loading and mapped rendered pixel, positive load/render time and consumer peak RSS; missing registration or measurement fails release qualification |
| ImageView large HDR sandbox rendering | integration | 24 MP PQ PNG16, native source color and samples, mapped SDR fallback pixels, simulated destination selection, cancellation during real fallback and positive timing/RSS evidence |
| ImageView large HLG sandbox rendering | integration | Separate 24 MP HLG PNG16 process, native source color and samples, mapped SDR fallback pixels, simulated destination selection and positive timing/RSS evidence |
| Indexed images and animation fidelity | unit | Frozen frame/page/representation pixels, timings, loops, APNG disposal and blending, texture offsets, all Netpbm raster encodings, unselected-raster validation and binary collection delimiter disambiguation, JPEG XL, bounded AVIF ranges and index bounds |
| Worker resource and performance qualification | unit | Synthetic 24/30.72 MP DNG under AS/CPU caps, large integer stills and exact 256 MiB payload boundaries, reference ICC v2 and equivalent/nonmatching v4 profiles across eligible still codecs, colored AVIF RGBA8, HEIF 10-bit RGBA in 16-bit storage, and JPEG XL RGBA16 reference-ICC samples, conflicting PQ/HLG with ICC, asymmetric 48 MP JPEG and PNG samples, color-state and sample fidelity, ordinary and RAW limits, APNG latency, long APNG/GIF/WebP/TIFF indexed fidelity and malformed-input probes |
| HDR memory evidence regression | unit | Stage order, memory counters, large-workload dimensions, paint/readback separation, bounded admission, retained evidence and invalid transcript rejection |
| Sequence performance evidence regression | unit | Complete worker header and pixel checks, positive resource metrics, native meter input-size isolation, ordered wraparound, minimum holds, exact publication deadline, paint/memory evidence consistency, additive playback tail summaries and exact PSD partial-opacity benchmark workload |
| SVG raster resolution and limits | unit | Native SVG/SVGZ sampling density, intrinsic CSS viewport, invalid arguments, nonvector and resource-limit rejection |
| ImageView viewing interactions | integration | Mapped fit, actual size, anchored scroll and drag controller signals, keyboard, view rotation, clipping, child resize, HDR/SDR transform parity, SVG/SVGZ refresh and supersession, reentrant playback and same-frame selection superseding manual selection, cancellation from a playing notification, real manual frame transition |
| ImageView sandbox failure is closed | integration | Missing worker fails without fallback |
| ImageView validates isolated worker response | integration | Additional malformed legacy and Priority 9 metadata cases plus the original response cases, active cancellation and deadline with a late caller cancellation from the FAILED notification; header-first/trailing/partial and cross-chunk float and integer opacity validation, partial-payload cancellation, host configuration and desktop environment hidden, read-only root, no-new-privileges, network and kernel limits; two stalled streams and slot reuse, actual encoded backing release while HDR fallback is held |
| ImageView selection cancellation and deadline | integration | Stalled indexed decode, cross-thread caller cancellation, deadline-first classification despite late caller cancellation, retained ready texture and metadata, slot reuse |

All standard tests run offline. Source-color tests use Pillow, the Ghostscript
gray/CMYK reference profiles (`libgs-common`) and `cjxl`; these are test-only
dependencies. Synthetic legacy HEIF probes use an AV1 auxiliary and do not replace
qualification with real Apple HEVC photographs. The release runner additionally builds and tests a
fresh private installation, verifies installed C/Vala/GI interfaces, exact ABI
exports, exact GIR callable identities and readable/non-writable metadata,
runtime property flags, and requires real
image loading despite an invalid test-worker override. The instrumented tests
are built and run separately, never compiled against the installed public VAPI.
Strict mode additionally runs independent fixture qualification, expanded
indexed/texture and HEVC pixel comparisons, all catalog presentations through
the installed public API, and maximum HDR and SDR resource measurements with positive elapsed time, peak RSS and installed SDR and HDR viewport pixel verification. The maximum SDR, separate PQ and HLG GUI tests and worker resource suite run exclusively. Large HDR GUI measurements include load, fallback, mapped render and viewport readback, but precede full source texture validation. `--foundation-only` excludes strict external
fixture qualification but includes mandatory native/GUI tests and installed
loading. `--installed-prefix /usr --libdir lib/<multiarch> --foundation-only`
checks an existing Debian installation only. See [packaging](packaging.md).
Failed build and validation work trees are retained; successful ones are deleted.

The standalone worker test uses controlled checked-in fixtures; the widget
never invokes the decoder without bubblewrap. Native integration runs require a
working graphical session or Xvfb plus sandbox support. Missing namespaces
fail the sandboxed loading tests, rather than becoming a passing skip.

## XPM2 raster line endings

The existing Legacy bitmap decoder pixels and rejection test checks wide plain
XPM2 rows with LF and CRLF terminators, including raster byte lengths 4094,
4095 and 4096, the maximum supported image width, multibyte symbols up to
32 characters, two distinct rows, transparent palette entries and a final
row at EOF. Short and oversized rows must be rejected without partial
responses. The quoted XPM3 control retains its original row capacity and
rejects a carriage return inside a raster string.

The regression uses analytical complete wire responses and is exercised by
the existing mandatory native test; no fixture regeneration, new test
registration or resource-limit change is required. The native comparison
passed all 58 focused requests. See [qualification](qualification.md)
for the baseline results and retained evidence.

## Long-sequence performance

See [Final Correctness Priority 2](final-correctness-priority2.md) for the
opt-in matched worker and mapped GTK sequence profiler, extended AVIF/JPEG XL
and larger APNG/TIFF workloads, bounded automatic wraparound, worker resource
observations and target measurement status. The Sequence performance evidence
regression adds a mandatory test name; no additional runtime dependencies
are introduced. See [Sequence Optimization Priority 1](sequence-optimization-priority1.md)
for the validated JPEG XL selection regression, lossy and dependent crops,
internal reference frames, custom ICC and integer HDR/alpha, malformed tails,
command-sensitive request routing, and matched full-load versus repeat-selection
profiling with `--candidate-validated-jxl`.
For the event-driven automatic playback measurement correction and its matched
reassessment, see [Sequence Measurement Priority 1](sequence-measurement-priority1.md).
Unlike production comparisons, that experiment must retain the old polling
probe in the baseline checkout.
[Sequence Measurement Priority 2](sequence-measurement-priority2.md) documents
the additive per-round and pooled publication tail metrics, final-frame
intervals and offline summarization of retained raw reports with declared binary and
mapped-view consistency checks.
[AVIF sequence optimization](sequence-optimization-avif.md) adds exact
adjacent-frame comparisons, range and byte-budget rejection, and mapped
lookahead consumption, pause and manual-selection invalidation in the
existing indexed and GTK tests. The selection-deadline test adds synthetic
zero-output fallback, malformed range response rejection, and active-range
pause/replacement regressions. The test registration inventory is unchanged.

## Netpbm collection performance

The opt-in `tests/performance/profile_netpbm.py` compares the original reader
and the optimized candidate using the existing native worker meter. All
measured indexed requests must match an independent analytical response
(header and every RGBA byte). Workloads cover PBM (1, 4 and 8 pages),
full-range and restricted 8/16-bit PGM, 8-bit PPM and 16-bit RGBA PAM
(1 and 8 pages), with first, middle and last selections. All encoded
collections fit the existing 32 MiB input ceiling. The test runner does
not modify production code, relax resource limits or time GTK rendering.

On the qualified Debian 13 toolchain, from the updated candidate checkout,
build both revisions with identical release settings and the same installed
codec SDKs. Use fresh worktree/build/report paths:

```sh
git worktree add --detach ../majoris-netpbm-baseline 768990c1c8fab07907f98803abbea86a4b80ddc6
meson setup ../majoris-netpbm-baseline/build-perf ../majoris-netpbm-baseline --buildtype=release --prefix=/usr
meson compile -C ../majoris-netpbm-baseline/build-perf majoris-image-decode
meson setup build-netpbm-perf --buildtype=release --prefix=/usr
meson compile -C build-netpbm-perf majoris-image-decode measure-sequence-worker

python3 -B tests/performance/profile_netpbm.py \
    --baseline-worker ../majoris-netpbm-baseline/build-perf/src/worker/majoris-image-decode \
    --candidate-worker build-netpbm-perf/src/worker/majoris-image-decode \
    --worker-meter build-netpbm-perf/tests/performance/measure-sequence-worker \
    --baseline-revision 768990c1c8fab07907f98803abbea86a4b80ddc6 \
    --candidate-revision "$(git rev-parse HEAD)" \
    --scope native-release \
    --build-description 'Debian 13, matched release builds; record actual compiler and codec versions' \
    --rounds 9 --output build-netpbm-perf/matched-netpbm.json
```

Use the actual committed candidate ID and record the exact compiler versions,
build options and dependency versions. Retain the JSON report and its binary
and fixture hashes with qualification evidence. Each round reverses worker
order, validates the complete response, and records raw elapsed/CPU milliseconds
and peak worker RSS in KiB, with per-selection medians. Elapsed time includes
the response pipe; the meter does not count the Python fixture buffer as worker
RSS. Use the same machine and avoid simultaneous loads. Repeat the measurement
with `--case pgm16-full-1 --rounds 21` for the full-range 16-bit single-image
control, using a fresh output path. Any repeatable native single-image regression
requires investigation; do not assert timing thresholds in ordinary unit tests.

The existing Sequence performance evidence regression includes the Netpbm
workload, oracle, run-order and incorrect-response tests. No new mandatory
test registration is added. See [qualification](qualification.md) for the
retained local evidence and its limitations.

## BMP fixed-byte decoding performance

The existing raster regression checks both BGRX row orientations, arbitrary
unused bytes, exact opaque RGBA8 output, truncated raster rejection, and
explicit 32-bit RGB/alpha masks. The existing color regression also compares
32-bit BGRX with independently checked 24-bit V4 calibrated and V5 embedded
ICC output. No mandatory test registration or frozen fixture changes are needed.

The opt-in `tests/performance/profile_bmp.py` compares the baseline and
candidate with the existing worker meter. All four workloads are 3072 by
2048 pixels, below the 32 MiB ordinary encoded-input limit: bottom-up and
top-down BGRX, 24-bit BGR and explicit 32-bit alpha bitfields. Each response
must match its independent complete metadata and pixel oracle.

Use matched native release builds on the same machine and installed codec
SDK versions. From the committed candidate checkout, use fresh worktree,
build and report paths:

```sh
git worktree add --detach ../majoris-bmp-baseline 76cf656cc33d0c895490ab32cb763a5e7935ce93
meson setup ../majoris-bmp-baseline/build-perf ../majoris-bmp-baseline --buildtype=release --prefix=/usr
meson compile -C ../majoris-bmp-baseline/build-perf majoris-image-decode
meson setup build-bmp-perf --buildtype=release --prefix=/usr
meson compile -C build-bmp-perf majoris-image-decode measure-sequence-worker

python3 -B tests/performance/profile_bmp.py \
    --baseline-worker ../majoris-bmp-baseline/build-perf/src/worker/majoris-image-decode \
    --candidate-worker build-bmp-perf/src/worker/majoris-image-decode \
    --worker-meter build-bmp-perf/tests/performance/measure-sequence-worker \
    --baseline-identity 76cf656cc33d0c895490ab32cb763a5e7935ce93 \
    --candidate-identity "$(git rev-parse HEAD)" \
    --scope native-release \
    --build-description 'Debian 13, matched release builds; record actual compiler and codec versions' \
    --rounds 21 --output build-bmp-perf/matched-bmp.json
```

Retain the raw report, including identities, input and response hashes,
alternating measurements and elapsed/CPU/RSS medians. CPU and elapsed time
should improve for both BGRX orientations without additional worker RSS or
a repeatable material regression in either control. Results are not universal
timing guarantees; do not impose timing thresholds in mandatory unit tests.
The worker-only report does not qualify GTK presentation or the sandbox.
Run the existing mandatory and release qualification gates separately.
The qualified native run is retained in
[bmp-native-release.json](evidence/bmp-native-release.json), with results
in [qualification](qualification.md).

## PCX raw scanline performance

The existing mandatory legacy regression compares raw and RLE PCX with
independent complete wire oracles for padded two-row monochrome, packed
2/4-bit, planar 1/2-bit, indexed8, gray8 and RGB images. It covers high bytes,
row and plane boundaries, truncated raster/palette data and trailing bytes.
The 45 supplemental requests comprise 16 exact valid responses and 29
malformed controls. No frozen fixtures or test registration are changed.

The opt-in `tests/performance/profile_pcx.py` reuses the existing worker
meter and reports matched raw RGB, grayscale, 4-bit indexed, repeated RLE
RGB and literal RLE RGB workloads. Each 3072-by-2048 input fits the ordinary
32 MiB encoded-input limit. Every invocation must match its independent
complete metadata and pixel oracle. Use fresh paths and matched native
release builds with identical installed SDK and compiler versions:

```sh
git worktree add --detach ../majoris-pcx-baseline 8ed18136bd658706ba6b5c063d24644aefd183ab
meson setup ../majoris-pcx-baseline/build-perf ../majoris-pcx-baseline --buildtype=release --prefix=/usr
meson compile -C ../majoris-pcx-baseline/build-perf majoris-image-decode
meson setup build-pcx-perf --buildtype=release --prefix=/usr
meson compile -C build-pcx-perf majoris-image-decode measure-sequence-worker

python3 -B tests/performance/profile_pcx.py \
    --baseline-worker ../majoris-pcx-baseline/build-perf/src/worker/majoris-image-decode \
    --candidate-worker build-pcx-perf/src/worker/majoris-image-decode \
    --worker-meter build-pcx-perf/tests/performance/measure-sequence-worker \
    --baseline-identity 8ed18136bd658706ba6b5c063d24644aefd183ab \
    --candidate-identity "$(git rev-parse HEAD)" \
    --scope native-release \
    --build-description 'Debian 13, matched release builds; record actual compiler and codec versions' \
    --rounds 21 --output build-pcx-perf/matched-pcx.json
```

Record the raw evidence, including source and response hashes, worker and
meter identities, alternating timings and separate child RSS. Repeat
measurements with fresh reports when controls fluctuate. Require preserved
pixel/status behavior, lower raw elapsed and CPU medians, no increased
worker RSS and no repeatable material regression in either RLE control.
Do not assert timing thresholds in mandatory tests or treat the worker-only
measurement as GTK, sandbox or installed qualification. Run the existing
mandatory and release gates separately. The local reduced-worker results
and limitations are recorded in [qualification](qualification.md). The
[native report](evidence/pcx-native-release.json) and
[native repeat](evidence/pcx-native-release-repeat.json) retain the
qualified release-worker measurements.

## PSD/PSB opaque RGB8 decoding performance

The existing mandatory Additional still-image decoder pixels and rejection
test covers raw, PackBits, ZIP and ZIP prediction composites, including
16/32-bit precision, merged alpha, indexed, grayscale, CMYK and ICC.
The supplemental opaque RGB8 matrix adds 216 requests (72 valid complete
wire oracles and 144 malformed controls) across PSD/PSB, all four
compression modes, three geometries and three to five stored channels.
Only the first three channels are displayed when merged alpha is absent.
The 128-by-2 cases exercise all 256 byte values in every channel.
Truncated and trailing composite data must be rejected without output.
The closure regression adds 12 exact responses across PSD and PSB raw,
ZIP and ZIP prediction: every 8-bit sample/alpha pair and all 65,536
16-bit grayscale values, including single-precision rounding and merged
white-matte removal. The existing embedded ICC and other representation
controls are retained. No fixture regeneration or new mandatory test
registration is required.

The opt-in `tests/performance/profile_psd.py` compares matched release
workers with the existing meter. Five 3072-by-2048 workloads fit the
ordinary 32 MiB encoded-input limit: raw opaque RGB PSD, ZIP opaque RGB
PSB, 16-bit grayscale, the original binary merged-alpha control, and
a partial-opacity RGB8 control. The latter repeats exact white-matte
pairs at alpha 51, 85 and 170, including opaque and transparent endpoints
and clamping. The four historical source and response identities are
unchanged. Every response must match its independent complete metadata
and pixel oracle. The registered Sequence performance evidence regression
checks the new control's full input and expected output.

The native [first run](evidence/psd-native-release.json),
[repeat](evidence/psd-native-release-repeat.json) and
[CPU-pinned check](evidence/psd-native-release-control-check.json) retain
the individual measurements. The [qualification record](qualification.md#native-release-qualification)
documents the original open merged-alpha control gate. For closure, compare the new candidate against both the original pre-fast-path baseline and the previously tested implementation (evidence commit `fa032975d7384d6b2a446497ecc40255ab8354e9`).

Use the same machine, release options and installed SDKs for both builds,
with fresh build and report paths. Commit the candidate before recording
its Git identity; do not identify an uncommitted build by its parent HEAD:

```sh
git worktree add --detach ../majoris-psd-baseline 4e064f7d5811bc7946c98247c89127e9ec94f698
meson setup ../majoris-psd-baseline/build-perf ../majoris-psd-baseline --buildtype=release --prefix=/usr
meson compile -C ../majoris-psd-baseline/build-perf majoris-image-decode
meson setup build-psd-perf --buildtype=release --prefix=/usr
meson compile -C build-psd-perf majoris-image-decode measure-sequence-worker

python3 -B tests/performance/profile_psd.py \
    --baseline-worker ../majoris-psd-baseline/build-perf/src/worker/majoris-image-decode \
    --candidate-worker build-psd-perf/src/worker/majoris-image-decode \
    --worker-meter build-psd-perf/tests/performance/measure-sequence-worker \
    --baseline-identity 4e064f7d5811bc7946c98247c89127e9ec94f698 \
    --candidate-identity "$(git rev-parse HEAD)" \
    --scope native-release \
    --build-description 'Debian 13, matched release builds; record actual compiler and codec versions' \
    --rounds 21 --output build-psd-perf/matched-psd.json
```

For the second comparison, add a fresh detached worktree at
`fa032975d7384d6b2a446497ecc40255ab8354e9`, build the same worker with
the same release options, and use its worker and commit ID as the
baseline arguments in the same profiler. Use a new output path for
each run. Retain the original baseline comparison as well; the closure
candidate must preserve the large RGB8 gains and recover the repeatable
merged-alpha slowdown, not merely improve relative to the regressed
implementation.

The [native closure measurements](qualification.md#psdpsb-native-qualification-closure--0139)
record two 21-round runs against each baseline with all workers and
the meter pinned to logical CPU 2. All five workloads passed.

Retain all raw samples, input/response hashes, worker and meter identities,
elapsed/CPU medians and separate child RSS. Confirm opaque RGB improvement
without increased worker RSS or a repeatable material regression in any
of the three controls. Repeat with a fresh report when
controls fluctuate, including a matched CPU-pinned run if necessary. Do not assert
timing thresholds in ordinary unit tests. Run the existing native mandatory
suite, including actual embedded ICC conversion, and the established
foundation, strict, package and installed release gates separately. The
worker-only measurement does not qualify GTK presentation or sandboxing.
See [qualification](qualification.md) for the reduced-worker evidence.

## Frozen corpus

`tests/fixtures/catalog.json` includes 100 encoded files, 116 selection-specific
pixel references, and three additional ICC-to-sRGB references. All 37 required
format families are represented, including a synthetic Bayer DNG. There are 15
HDR fixtures. Of the 100 cases, 97 are generated and three are original
PngSuite images. Priority 4 tests 31 eligible frozen raster cases plus 18
focused supplemental cases and seven decoded lossy oracles. See
[the supplemental corpus](../tests/fixtures/raster/README.md) for provenance and
regeneration. The PngSuite gAMA=1.0 references retain their source
samples; the raster presentation test derives an sRGB oracle independently.
Priority 7 reuses the 18 original PBM/PGM/PPM/PAM/PCX/XBM/XPM/WBMP/Farbfeld
fixtures and generates small analytical cases in the native legacy test, with
no new external fixture or runtime dependency. The 0.1.21 PCX regressions
cover equal explicit palettes, a coincidental raster marker, low-bit appended
palettes, grayscale-hint precedence and malformed trailers. Priority 5 tests 16 additional frozen still-image/HDR cases plus seven
[reader-specific regressions](../tests/fixtures/modern/README.md). Priority 6 adds ICC and calibrated-color comparisons, an AVIF gain-map oracle,
and synthetic native ISO HEIF precision, profile, alpha and geometry regressions.
The existing color suite additionally generates custom ICC base/alternate,
CICP-qualified CLUT and HDR ICC cases, plus native uncompressed 16-bit HEIF
gain maps using `make-heif-gainmap16`. Matching apertures, HLG source metadata
and mismatched geometry are checked without a new test framework. Equivalent
profiled/unprofiled AVIF and HEIF cases check full headroom beyond the PQ
ceiling, non-unit gamma/offsets and HDR-base preservation. Ordinary PQ/HLG ICC
images and conflicting HDR declarations have numerical and rejection oracles.
The GTK test requests fallback generation, dispatches a cancellation idle on the
initiating context and verifies the existing source texture survives.
The mandatory real HEVC ISO generation/decoding test still requires the full
target toolchain. The compound HEIF color fixture also exercises the GTK path.
Unsupported color representations remain rejected. Priority 11 tests every
frozen animation frame and selectable representation using the indexed protocol,
plus an independent test-only lossless JPEG XL animation generator. Numerical
APNG probes cover straight-alpha linear-light OVER for SDR, gamma, PQ/HLG and
embedded ICC, and rejection of late image-wide color metadata. A mapped-widget
regression cancels an active wrap by hiding the widget and checks the full
remaining play budget after remapping. Failed selection must retain READY.
The existing upstream Basis tests additionally generate two layers and two mip
levels with distinct colors for each encoding. Their target execution remains
required. Timed HEIF tracks remain unsupported.

In addition to the original baseline, the corpus includes non-square EXIF
orientation, odd row widths, a 1x1 PNG, high-precision RGBA PNG and tiled TIFF,
16-bit PGM/PPM, multi-resolution ICO/ICNS, GIF disposal and partial frames,
PQ and HLG AVIF, linear float JPEG XL, half-float EXR, floating-point DDS and
KTX1, and generated Display P3, Adobe RGB and ProPhoto RGB ICC profiles.

The expanded baseline adds animated AVIF, a two-item HEIF collection, layered
PSD and PSB composites, BC3 alpha DDS, two KTX mip levels, zlib-supercompressed
KTX2, and an odd-sized Adam7 PNG. The `--full` generator additionally requires
HEVC HEIF SDR/PQ/HLG, an HEVC collection, floating-point KTX2, lossless animated
JPEG XL and odd-sized nonconstant ASTC. All seven cases passed independent,
native and mapped installed-widget qualification. Additional
format variants, including HEIF timed sequences, Basis transcoding, BC6H/BC7,
EXR multipart images, complex gain maps and detailed color metadata, belong with
the readers that implement them; do not construct specialist authoring test suites
before those readers exist.

### Fixture contract

Each case has an ID, source, generator or external provenance, encoded path,
SHA-256, exact size, format, variant, dimensions, orientation, source precision,
color interpretation, dynamic range, image/frame counts, timing and optional
loop count. Reference records define canonical layout, actual selection geometry,
maximum and mean numerical errors, and optionally per-channel error limits.
`frames_per_image` permits unequal frame inventories. `verify_observation()`
requires the actual pixel layout and uses selection-specific geometry and optional
selection metadata; callers must not substitute expected data for observations.

Canonical layouts are top-down straight `RGBA8`, `RGBA16LE`, `RGBF32LE` and
`RGBAF32LE`. Integer samples are encoded RGB; float HDR samples are linear in
the documented fixture space. RAW development is an explicitly versioned LibRaw
policy rather than a unique mathematically correct rendering. Unknown real RAW
source bit depth and source orientation are recorded as null unless a reviewed
source entry supplies `source_bit_depth` or `source_orientation` (EXIF values
1–8). The developed pixel reference has already had LibRaw's viewing orientation
applied; its orientation does not establish the original source orientation.
`verify_observation()` does not assert those two unknown external RAW values;
known values, selected dimensions, layout, color and pixels remain mandatory.
Synthetic and non-RAW fixtures cannot use null for these fields.

ICC cases include both encoded values and a separate relative-colorimetric sRGB
oracle. Independent checks confirm the encoded family from signatures or decoder
identification, essential source orientation, depth and alpha where observable,
PNG cICP/ICC, AVIF/HEIF nclx, HEIF item metadata, linear JXL precision, and
animation loop/timing where applicable. The required variant gate checks
format and essential properties, not only fixture IDs. For the five mandatory
encoded variants it also observes actual stored PSD/PSB layer counts (baseline
8-bit layer info), KTX2 Zlib supercompression, DDS BC3 compression and PNG Adam7
interlacing from the encoded bytes, then requires those observations in fresh
validation evidence. These are test-only checks, not public ImageView metadata
requirements or general-purpose parsers. AVIF infinite looping
is checked using libavif; JPEG XL looping is checked through decoded APNG. These checks do not establish exhaustive metadata conformance for
every format. Future production tests must observe actual metadata and pixels.

## Generation and independent validation

See [fixture dependencies](fixture-dependencies.md). Use a fresh output directory:

```sh
mkdir -p build
python3 -B tests/support/make_fixtures.py build/generated-fixtures \
  --complete-from tests/fixtures/catalog.json
python3 -B tests/support/validate_encodings.py \
  --catalog build/generated-fixtures/catalog.json \
  --report build/fixture-validation.json
python3 -B tests/support/make_extended_fixtures.py build/extended-fixtures
```

The release workflow preserves every frozen case and adds only the seven missing
target variants. `--full` remains available for separate regeneration studies;
its regenerated references are not a substitute for the frozen release corpus.
Without `--full` or `--complete-from`, the generator produces the 97 generated frozen cases using
the locally available encoders. The three independently sourced PngSuite files
and their oracles are copied from the bundled corpus during reference acquisition
and integration; they are not generated. Output byte identity can vary by codec versions and profile
timestamps; review regenerated snapshots before replacing the frozen assets.
The normal tests do not regenerate or download anything. The validator no longer
contains an unconditional format bypass: it attempts KTX conversion/extraction,
ASTC decompression, full Ultra HDR reconstruction and precision-preserving DDS
conversion via independent tools. An unavailable tool or numerical mismatch is a
failed result. Every selection reports image/oracle hashes, actual decoded hash,
comparison errors, decoder identity, reported version (or an explicit unavailable
version), selected metadata evidence and status in JSON. See the actual
[qualification evidence](qualification.md).

The extended generator creates four bounded negative candidates per frozen case
plus targeted malformed dimensions, compressed streams, ICC/CICP, animation
rectangles, offsets, ASTC blocks and SVG resources/expansion. It also creates
seven performance fixtures: large PNG and JPEG, tiled floating-point TIFF,
BC1 DDS, large SVG, long GIF animation and multipage TIFF. These are test inputs,
not evidence of sandbox or production performance correctness. Extended assets
are generated in build directories and are not bundled. Pass `--catalog PATH`
to `make_extended_fixtures.py` to use an expanded or imported catalog instead
of the frozen corpus.

## External reference acquisition and integration

`tests/fixtures/sources.json` contains twelve selected real-camera release assets
from the [CC0 sample collection](https://github.com/tellodaniel/revelraw-sample-raw-files/releases/tag/v1),
originally from raw.pixls.us. Exact hashes are from the
[published release asset listing](https://github.com/tellodaniel/revelraw-sample-raw-files/releases/expanded_assets/v1).
The release identifies the upstream RAW archive IDs and camera models. Two
other release assets identified as containing GPS metadata were not selected.
Each selected file has a 40 MiB reviewed upper bound and a published SHA-256;
exact file sizes are recorded after verified acquisition. The selected files,
camera identities, image content and metadata were reviewed. See the
[RAW fixture notice](../tests/fixtures-qualified/external/raw/NOTICE.md).
The source manifest also includes three independently sourced PNG cases from
Go 1.23.2's PngSuite collection (1-bit grayscale, 4-bit indexed, 8-bit RGBA).
The original files and their redistribution notice are bundled under
`tests/fixtures/external/pngsuite/`. Numerical straight RGBA8 oracles were
created with Go's standard `image/png` decoder, then compared using Pillow.
Go is not a normal build or test dependency. Other candidate corpora remain
available for targeted reader qualification; asset-specific provenance and
oracles are required before adding them.

```sh
python3 -B tests/support/reference_images.py build/reference-cache --fetch
python3 -B tests/support/reference_images.py build/reference-cache
python3 -B tests/support/import_references.py build/reference-cache \
  build/qualified-fixtures --catalog build/generated-fixtures/catalog.json
```

Alternatively, `--import-from /path/to/reviewed-assets` imports known local bytes
into the cache. `--manifest` selects an explicitly reviewed source manifest. A
source entry specifies ID, format, HTTPS URL, revision, license, attribution,
license URL, review note, artifact path and checksum with exact size or upper
bound. RAW entries carry model, make, raw_format and coverage fields. Imported
RAW references use the defined external LibRaw development policy; this is not
an independent check of LibRaw against itself, but provides a reference for the
later production decoder. Non-RAW sources must supply reviewed `expected`,
`references` and `reference_basis`; place the checksum-pinned reference payloads
in the cache before integration. Bundled assets and their oracles seed the
cache offline; an exact previously imported bundled case is reused, not duplicated. The importer makes a new catalog with actual
verified artifacts and provenance. It does not modify the original corpus.

Acquisition is opt-in and uses HTTPS, path validation, bounded reads and pinned
checksums. Never assume a repository code license applies to every image asset.

## Strict qualification

The release corpus is in `tests/fixtures-qualified/` and contains the 100
frozen cases, seven additional generated variants and twelve approved camera
files. For Git checkouts, enable Git LFS and retrieve the qualified corpus
before running the release job. A runner using `actions/checkout` should set
`lfs: true`. The offline Meson tests continue to use `tests/fixtures/`.

```sh
git lfs pull --include='tests/fixtures-qualified/**'
python3 -B tests/support/verify_fixtures.py
python3 -B tests/support/verify_fixtures.py --require-all \
  --catalog tests/fixtures-qualified/catalog.json
xvfb-run -a python3 -B tests/release/check_qualification.py \
  --catalog tests/fixtures-qualified/catalog.json \
  --evidence-dir build/release-evidence
```

The strict gate uses a separately defined mandatory-case and external-category
inventory and validates all approved assets against the integrated catalog.
It executes fresh comparisons and matches the report's exact selection inventory,
image/oracle identities and tolerance results. Editing descriptive pending text
or replaying a stale report cannot satisfy the gate. The offline baseline
omits the seven target-generated cases and twelve real-camera assets.
Priority 2 requires representative external RAW and independent PNG references,
not a separately downloaded photograph or conformance corpus for every format.
Generated fixtures with independent comparison provide the other baseline
oracles. Reader-specific external and advanced variants are added alongside their
readers, without weakening the complete 37-family viewing requirement.

## Viewing Priority 3 performance investigation

Use the existing opt-in memory profiler as described in
[Viewing Priority 3](viewing-priority3.md). The large integer raster workloads
record preparation, frame-clock paint, viewport readback and teardown.
Use the explicit paint-only diagnostic for matched measurements without
offscreen readback. The JSON retains raw `kernel_hwm_kib` readings and uses
the cumulative observed maximum for stage deltas because kernel RSS accounting
can produce a decreasing observation. These measurements supplement mandatory
rendering qualification.

## GTK and HDR qualification

The native and strict software gates passed the production decoder and GTK
presentation tests for the qualified cases across all 37 required format
families. See [qualification](qualification.md) for the observed results. Use 640 x 480 logical pixels for compact widget tests, 800 x 600
for standard interaction integration and 960 x 720 for a future interactive demo. Wait for
actual mapping/allocation before geometry-dependent actions. The current widget
creates source-tagged static SDR/HDR GDK textures. Separate encoded HDR,
texture precision, compositor
capability and physical output evidence. Windows 11 has HDR enabled on the WSL
host, but WSLg HDR remains unverified. Headless screenshots cannot prove HDR output.

Priority 8 checks retain all original fixture references. The mandatory texture
suite runs upstream ASTC and Basis tool-generated cases, ETC/EAC endpoint cases and the frozen
oracles. A developer-only `--native-subset` argument permits the explicit local
subset when external codec libraries are unavailable; it is not used by Meson
or release qualification. The two frozen ASTC cases, signed BC4, BC6H, BC7 and
upstream ASTC/Basis and ETC/EAC cases require target libraries and tools.
The same suite tests first stored subresources, packed masks and unsigned HDR
layouts, PQ/HLG metadata, classic indexed ICNS palettes and masks, and ICNS
ARGB. ASTC-compatible UASTC HDR 4x4 has a target-only positive block test and
locally runnable inconsistent-descriptor rejection checks. The default 2D view
does not qualify interactive subresource selection.

The focused Priority 8 closure adds legacy luminance/alpha and packed RGB/RGBA
comparisons, including big-endian KTX1, and malformed KTX2 descriptor geometry,
plane, model and sample checks. Mandatory target cases verify KTX1 linear ASTC
HDR inference, explicit LDR rejection and linear LDR interpretation. Native
subset results do not establish upstream ASTC pixel correctness.

## Priority 9 native and camera qualification

`test_additional_worker.py` is a mandatory offline Meson test. It retains all nine
original inputs and references, compares JPEG 2000 samples with independently
generated Pillow/OpenJPEG fixtures, checks Photoshop raw/RLE/ZIP/prediction with
analytical tuples, checks ICC conversion and HDR float preservation, and tests
SVG transparency, UTF-16, viewBox, physical sizing, embedded resources, blocked
external files and malformed/bounded gzip. The LibRaw synthetic DNG and rotated
variant compare against the existing independent C-API development policy at
16-bit output; the original frozen eight-bit oracle must still match the upper
byte of each developed sample. This verifies integration and policy, not the
accuracy of one demosaic algorithm against another. The GTK integration test
exercises each new family and four malformed metadata layouts.

The strict installed release gate now invokes the same test's explicit real-camera
qualification mode on the integrated fixture catalog. To run separately:

```sh
OMP_NUM_THREADS=1 python3 -B tests/unit/test_additional_worker.py \
  build/src/worker/majoris-image-decode build/qualified-fixtures --external-raw
```

The mode verifies pinned hashes, requires a successful RAW worker response and
compares its oriented 16-bit pixels with the external LibRaw C-API output.
Missing or resource-limited camera files are reported and prevent a passing real
camera gate. No sample is automatically downloaded; qualification is subject to
the current request limits and installed codec versions. The twelve pinned real-camera files passed strict qualification; additional
models remain unverified until their own files pass.

## Priority 10 viewing qualification

The native resolution suite runs the real isolated-worker executable directly
for numerical comparison, including SVG and SVGZ at several raster resolutions,
a subpixel feature that resolves only at higher density, physical units, invalid
CLI arguments and bounded allocation. This does not qualify sandbox execution.
The mapped interaction test requests an 800 x 600 logical window, verifies its
actual child allocation, renders snapshot nodes to a texture and compares color
samples. A deliberate sibling visibility change triggers reallocation without
assuming an exact window-manager geometry. The test inspects and emits the
actual GTK controller signals; these are not hardware-injected events and do
not qualify touchscreen gestures or backend input delivery. It also tests
view geometry after source reload and HDR/SDR switching, vector metadata and
refresh supersession, and uses the actual widget device scale in raster requests.
The corrected interaction suite also tests wheel-equivalent smooth deltas,
resolved pinch-center magnification and baseline resets, minimum and maximum
zoom, invalid nonfinite input, manual zoom bounds after resize and rotation,
a failed vector worker start followed by recovery, and active cancellation on
clear and normal unparent/dispose. The scroll and pinch checks exercise the
production geometry path with resolved units/centers through test-only hooks.
The failed-start check uses a test-build-only invalid worker path override,
not a mutable environment or a production fault-injection option.
Both tests are mandatory in the existing exact-name qualification inventory.
Run the mapped test additionally with `GDK_SCALE=2` on a suitable X11 display
and with the target Wayland configuration; confirm the actual GTK scale factor
and test physical wheel, drag and pinch delivery. Native mapped GTK tests
passed on WSLg Wayland and Xvfb; those automated tests do not qualify
physical input delivery or physical HDR output.

## Priority 12 resource and lifecycle qualification

`test_resource_worker.py` generates larger DNGs temporarily with the existing
synthetic sensor generator, compares sampled interior colors with the small
reference and checks the complete 16-bit payload length under `prlimit` AS/CPU
caps. It measures a fixed 24-frame APNG workload and requires exact selected
pixels without machine-dependent latency assertions. It also executes fixed
truncations and one deterministic mutation per represented family. These are
bounded native regression probes, not exhaustive fuzzing or proof of isolation.
The existing GTK malformed-worker test checks header-first and chunked payload
handling, trailing bytes, cancellation during a partial response and kernel
sandbox restrictions, including direct `statvfs()` read-only mount status in
addition to a root write probe. The valid cross-chunk HDR response places its visible
peak at the last pixel, requiring the SDR result from earlier strips to use the
same shoulder. The malformed-worker integration also starts two stalled loads
in separate widgets, cancels a third waiting request, cancels both admitted
requests, and requires slot reuse and successful recovery. A second admission
regression uses three 1024 x 1024 float HDR responses, each requiring sixteen
conversion strips per pass. A test-only checkpoint after the first tone-mapped
strip holds two admitted fallback workers; a third request must remain waiting.
Canceling the first lets the third reach the checkpoint while the second stays
held. Releasing the checkpoint must produce two READY images and zero active
slots. The checkpoint is compiled only into the non-installed loading test,
and responds to the real request cancellation token. These tests exercise the
real private preparation path, not a mock scheduler. The standalone C
fallback test compares contiguous and split-row processing, including a peak
in a final partial strip, hidden RGB, padded input, cancellation in both passes
and invalid samples. The interaction test verifies that early preparation does
not shorten a frame's display delay. Run all mandatory tests on the target;
local subset measurements do not qualify unavailable codecs, actual GTK
interaction, the full sandbox, real-camera compatibility or hardware output.

Meson owns individual test deadlines (75 or 180 seconds as registered). The
private-home wrapper no longer applies an independent 60-second deadline;
standalone invocations must supply an external deadline if needed. Its
regression checks that no timeout is passed to the child, that ordinary and
skip exit statuses are forwarded, and that temporary homes are removed on
normal child exit. The release runner retains its separate overall command
limit. No production request deadline or worker resource limit changes.


## Priority 14 final qualification

The strict gate requires the original 100 cases and their exact reference
contracts, all seven target-generated variants and all twelve pinned RAW
assets. A larger catalog may add cases but cannot remove, replace or weaken
frozen cases or remove approved source identities. An approved case must be
external and match the reviewed format, artifact path, verified SHA-256, exact
size or upper size bound and provenance, including published provenance and
checksum URLs when supplied. Generated substitutes cannot satisfy approved IDs.
The baseline remains immutable. `--complete-from` copies a verified corpus into a new location and
adds only missing target variants; failed generation removes the incomplete
copy. Use the acquisition and import commands above to integrate pinned RAW.

The installed Vala consumer loads every canonical image or frame selection on
a mapped widget, checks source metadata, waits for a frame clock update and
renders via the public paintable and GSK renderer. Its exact ordered pass
inventory must match the verified catalog plan. Numerical fidelity is checked
separately by the decoder suites and independent decoder report; rendering a
nonempty snapshot does not by itself certify pixel fidelity. The expanded
indexed and texture suites use the same frozen numerical assertions for newly
generated variants. Pinned camera decoding is bounded by production AS/CPU
limits and a 20-second deadline, with the existing developed-pixel comparison.

A fresh installed consumer loads a 4096 x 4096 compressed float TIFF, within
the ordinary encoded/decoded limits, and reports elapsed time and Linux
`VmHWM`. A fresh instrumented consumer runs the existing concurrent HDR
admission and cancellation test and reports its own `VmHWM` and complete
workload monotonic elapsed time in microseconds. The strict gate requires one
positive observation of each. This duration includes the existing deterministic
test synchronization and cancellation; it is not a pure decode benchmark. These are host
consumer peak RSS measurements, not summed worker/GPU/process-wide bounds.
The maximum-size test records the actual encoded identity. No new memory
ceiling or performance claim is inferred from unexecuted tests.

Pass `--evidence-dir` with a new directory to retain logs, exact selection
plans, Meson results, independent comparison JSON and a scope-marked summary
on automated success. On failure, the runner prints and retains its work tree.
`--foundation-only` and `--installed-prefix` are partial gates and do not
certify a complete release. Run binary package build and autopkgtest separately
as described in [packaging](packaging.md).

### Actual output observation (not an offscreen HDR test)

Use the existing instrumented interaction executable on the target desktop,
not under Xvfb or a forced test destination. Build first with all dependencies.
Set the existing test-worker path to the real sandboxed build worker:

```sh
export MAJORIS_IMAGE_TEST_WORKER="$PWD/build/src/worker/majoris-image-decode"
build/tests/test-view-interactions --output-hdr tests/fixtures/images/png-pq16.png
build/tests/test-view-interactions --output-hdr tests/fixtures/images/png-hlg16.png
build/tests/test-view-interactions --output-hdr tests/fixtures/images/pfm-le.pfm
```

For an actual SDR destination, repeat with `--output-sdr` for these three
sources, and with `tests/fixtures/images/png-rgb.png` for ordinary SDR. Repeat
the SDR source on the actual HDR destination using `--output-hdr`. The test
checks actual compositor feedback and the selected source/fallback texture,
then keeps the mapped window visible for 30 seconds. Missing HDR feedback is
not a pass for HDR; the SDR mode also covers conservative fallback on systems
without HDR feedback. Record OS, compositor and session/backend versions,
monitor identity, display mode, color profile, scale, calibration and actual
feedback. Record measured patch luminance/color with a calibrated instrument,
reference white and display headroom against the source transfer and active
output policy. Inspect SDR appearance, HDR highlights, clipping, color and
transparency against the existing numerical references. Record physical wheel,
drag, touchpad/pinch and scale-change behavior separately. Do not infer physical
HDR from a screenshot, offscreen texture, source metadata or Windows HDR being
enabled. A passing surface observation is not a physical-luminance certificate.
Actual hardware observations, full-codec runtime tests, and installed binary
package results are required before claiming Priority 14 runtime completion.
