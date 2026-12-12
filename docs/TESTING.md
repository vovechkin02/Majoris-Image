# Testing Majoris-Image

The [baseline inventory](verification/test-inventory-2.0.0.md) records the original tests,
dependencies, fixtures, and assertion gaps. See the
[qualification report](verification/verification-test-quality.md) for observed results.
The [v1.6 adoption evidence](verification/verification-gof-vala.md) records historical routing,
ownership, ABI, compiler, and matched performance checks. The unit registration
`Private decoder routing compatibility` protects exact legacy loader identities
and preserves worker routing for unknown/custom labels. Existing decoder,
protocol, lifecycle, and tile suites exercise the behavior behind those routes.

Test sources live under `tests/unit/`, `tests/integration/`, and
`tests/security/`. Shared runners and fixture generators are in
`tests/support/`, performance workloads are in `tests/benchmarks/`, and
package and installed checks are in `tests/release/`. Meson suite membership
is independent of the source directory. Meson display names are sentence case.
The historical baseline and verification reports use the names from their runs. Shared fixture targets still write to
`build/tests/`, including the `large.tiff` used by installed qualification.

## Current scope and historical verification

The active API is ABI 4. Retired filmstrip, timeline, media-edit and motion-pair
workflows are not release requirements for this component. Their historical
test descriptions are preserved in the companion documentation archive.
The current Meson registrations and release gate determine mandatory tests.

## Specialist authoring retirement

Current runtime tests require retired independent rendition-pair operations
and automatic DDS/KTX/KTX2 mipmap generation to reject without modifying
output. Existing native generator tests use `native_fixture_api`, built
separately with `IMAGE_CODEC_TEST_FIXTURES`; production uses `native_api`.
They retain the historical fixture and decoding assertions. Earlier
implementation notes below describing successful public pair authoring or
automatic texture mip generation are historical, not current API contracts.
Ordinary single-source HDR conversion, existing texture level decoding and
supplied-level collection conversion continue to require regression coverage.

## Native consolidation (0.1 Priority 9)

The required `Typed worker operation compatibility` test exercises the actual
operation enum, every existing protocol token, rejection of noncanonical
spellings and the export/ICC policy groups. Desktop thumbnail registration
integration additionally rejects invalid modes and missing templates; existing
baseline, native, Glycin and system comparisons remain required. The existing
ICC budget, metadata carrier, HEIF sequence, JPEG XL gain-box and icon tests
cover the migrated allocation families. See [native boundaries](native-boundaries.md).

## Mutable GTK canvas (0.1 Priority 8)

`GTK canvas pixel presentation and lifecycle` exercises GtkBuilder, rendered
texture readback, dirty-region isolation, coalesced writes, sampling margins,
transparent pixels, viewport round trips, physical actual-size alignment,
source replacement, unmap/remap, and HDR fallback without source mutation.
The existing X11 input tests at scales 1 and 2 also cover primary contact,
middle-button pan, source-replacement cancellation and no implicit writes.
The existing HDR presentation and GDK texture tests include the in-memory
sRGB tone-mapped encoding. Hardware stylus pressure and physical HDR output
remain target qualification requirements. See the
[0.1.7 verification report](verification/verification-0.1.7-image-canvas.md).

## Large mutable raster (0.1.18)

`Large mutable raster import and export` uses the real sandboxed worker for a
24 MP RGBA8 round trip, selected-region export, mutation during staging,
cancellation, and HDR half-float export. The existing mutable storage, crop
geometry and canvas tests also exercise the separated byte budget, exact crop
output coordinates and large canvas dirty-tile updates. These new compiled
checks are required, not recorded as passed until executed on the target stack.

The 0.1.22 suite retains the original actual-size and tiny-region phases and
adds 4 MP regional export, rotated/mirrored 24 MP PNG import, complete fitted
canvas coverage and fitted dirty-region rendering. Reduced sampling tests
cover partial edge blocks, HDR values, straight-alpha filtering, cancellation,
all 16 exact import orientations, and resolution/filter changes. The nine
phase measurements remain mandatory in three isolated benchmark repetitions.
See [large-raster qualification](large-raster.md).

## Mutable pixel storage (0.1 Priority 7)

`Mutable pixel storage and snapshots` exercises the public Vala bindings for
all six layouts, sRGB quantization, half-float subnormals and ties-to-even,
straight alpha, packed/padded rows, range rejection, atomic invalid-region
rollback, stale revision rejection, reentrancy, snapshot independence and
cancellation. The existing consumer codec matrix now also exports a compact
SDR and floating-point HDR mutable raster and reimports original pixels.
These compiled cases require the normal target build. See
[0.1.6 verification](verification/verification-0.1.6-mutable-pixels.md).

## Typed rectangular crop (0.1 Priority 6)

The existing `Original-resolution crop and geometry fidelity` integration
suite exercises `ImageCrop` for all eight EXIF orientations, SDR/HDR sample
precision and alpha, a small preview, exact extraction beyond the 4096-pixel
preview limit, original-resolution export, invalid geometry, cancellation,
and changed-source rejection. The GTK integration suite covers typed capture,
orientation, guide changes, retained frame/page identity and canceled page
navigation. Existing X11 input coverage also checks start-corner anchoring of
constrained new selections. Low-level arbitrary-angle codec tests remain pending the typed processing migration; the GTK crop control is rectangular only.

Run the existing registered integration suites in a full target build; the
new source assertions are not evidence of a passing compiled run. See the
[0.1.5 verification report](verification/verification-0.1.5-rectangular-crop.md).

## Ordinary codec conversion matrix

`Consumer codec conversion matrix` is a required Core integration suite, not
another specialist layout test. It queries the typed installed output catalog and
requires 34 successful ordinary conversions in a full build (33 in a reduced
build that explicitly lacks Ultra HDR). Each catalog entry gets one crop
conversion through the typed `ImageConverter.convert_crop()` API, using
an independently generated 128 × 128 asymmetric SDR raster or an HDR PNG
constructed from known linear samples via `ImageConverter.convert_pixels()`. A 16-pixel source preview cannot supply
the original 64 × 64 crop. Reopen the output and check format identity,
geometry, still-image identity, dynamic range, opaque alpha, interior numerical
pixels, and representative declared precision. Source bytes must remain intact.
The typed plan and execution both select Ultra HDR automatically for the HDR-only JPEG case. The
matrix now additionally converts each generated output back to PNG using its
original source, checks every advertised HDR-preserving and HDR-to-SDR still
mode, tests continuous alpha modes (including the negotiated BMP and JP2
layouts), and checks 16-bit and wide-gamut output plus failed-publication safety.
The expected HDR format inventory is checked separately from the catalog.
Existing detailed metadata, sequence and specialist compatibility regressions
remain registered. This bounded hub-and-spoke matrix does not exercise every
ordered source/destination pair or replace real-image qualification.

```sh
meson test -C build --print-errorlogs 'Consumer codec conversion matrix'
```

### Matched ordinary workload performance

The matched collector now requires five additional decoded-output workloads:
small 16-bit PNG open, 12-megapixel JPEG open, crop/quarter-turn rendering and
thumbnail generation from that JPEG, and complete GIF frame traversal. The
synthetic JPEG uses the existing deterministic prime-period fixture pattern;
it is photographic-sized but not a licensed camera photograph. Its generator
runs with the existing build fixture target, and preserves the old tiny JPEG
for correctness tests. Each workload records the same fixture digest, actual
request timings and a stable SHA-256 digest of canonical decoded pixels and
geometry. The animation digest also includes frame order, timing and loop
count. Thumbnail read-back and hashing occur after request timing; raw process
wall time and sampled memory are still available and include this verification.
No URI- or timestamp-dependent PNG metadata enters the thumbnail fingerprint.

The matched comparator rejects missing, malformed, or different output digests
and invalid timing samples. Earlier performance evidence is not comparable to
this revised harness; use the existing `qualify_matched.py` workflow to build
both source versions with the same current benchmark and fixture definitions.
Existing APNG scaling, scheduler, viewer lifecycle and RSS acceptance checks
remain mandatory. The five new consumer workloads are qualification additions,
not a claim of measured speed improvement. Actual application and hardware
performance still require target qualification.

## Declaration documentation coverage

Majoris engineering standards v1.8 requires meaningful declaration-adjacent
comments on handwritten Vala, C/C++ and Python source. The unit suite registers
`Source declaration documentation`; the same check can be run without compiling:

```sh
python3 tests/release/check_source_docs.py
```

The unit suite also registers `Glycin source precision reconciliation`.
It compiles the exact internal source-depth policy with a minimal set of
supporting files and exercises absent, contradictory and invalid worker and
animation depth declarations. A known 16-bit animation must not be published
as an accepted 8-bit fallback. This deterministic policy test is not a
replacement for end-to-end Glycin decoding on Debian.

The Python `Performance baseline acceptance policy` test additionally rejects
blocked or incomplete measurement reports, missing schema-3 metadata and
missing host/toolchain information. The collector emits
`status=measured_not_compared` after successful collection; that value permits
a baseline comparison, but it is **not** a release qualification by itself.
A successful qualification still requires matched baseline/candidate evidence
and every mandatory workload within the established budgets.

The checker reports Vala declaration comments, Python AST docstrings, native
header declarations and recognized C/C++ definitions. It checks presence and
placement of comments, **not** correctness or quality of technical prose.
Reviewers must verify accurate parameter, ownership, nullability, threading,
error, cancellation, numerical-unit and lifetime descriptions. It deliberately
excludes generated or vendored files and does not replace `valac`, Valadoc,
GObject introspection, native compilation or runtime tests.

## Development and extended suites

Build on Linux with the dependencies listed in `debian/control`. Install
Bubblewrap with working unprivileged user and network namespaces. GTK
integration uses GTK4 4.16 or later, Xvfb, Xauth, and XTest. The Core-only
workflow can omit those GTK test dependencies. Glycin loader packages, libavif
and compatible libheif, libultrahdr, and the GIR compiler enable their respective
build variants.

```sh
meson setup build -Dglycin=enabled -Dsequence=enabled -Dintrospection=enabled
meson test -C build --suite unit --suite integration --suite security --print-errorlogs
python3 tests/release/qualify.py build --variant full
meson setup headless -Dgtk=false -Dglycin=enabled
python3 tests/release/qualify.py headless --variant headless
meson setup native -Dglycin=disabled -Dsequence=disabled
python3 tests/release/qualify.py native --variant native
```

The `unit`, `integration`, and `security` suites run by default. The headless
build checks that the Core library does not link GTK or GDK. `extended`
adds full 8K tile rendering and repeated GTK lifecycle tests.
`interoperability` requires the external RAW input set. With no configured RAW
directory, Meson explicitly skips that test. Missing files in a configured
manifest fail. GTK commands use the available display or report a skip.
The release gate requires the Xvfb/XTest tests and rejects mandatory skips.

```sh
meson configure build -Dextended_tests=true
meson test -C build --suite extended --print-errorlogs
meson test -C build --suite security --print-errorlogs
```

Run `meson test -C build --list` for the exact test names. The optional
`platform` suite exercises the viewer on an existing Wayland compositor.
Configure `-Dwayland_tests=true`, expose the compositor socket to the test
process, and run `meson test -C build --suite platform --print-errorlogs`.
Native Wayland gestures and physical HDR display output require separate
validation.

Each isolated test owns its HOME, XDG directories, staging files, and child
process group. The cache publication test deliberately shares a cache only
among its own clients. Set `IMAGEKIT_KEEP_TEST_ARTIFACTS=1` to retain isolated
artifacts and `IMAGEKIT_TEST_TRACE=1` to print seeded trial inputs. Meson writes
individual failures and diagnostics under `meson-logs`. Never point a failure
injection test at application data.

## Fixtures and RAW qualification

Meson generates the tiled BigTIFF, animated GIF and WebP, ICC-tagged images,
and malformed container variations in the build tree. Build those fixtures
with `meson compile -C build`. Small redistributable fixtures are documented in
[the fixture README](../tests/fixtures/README.md).

Obtain the nine CC0 camera files from the
[raw.pixls.us catalog](https://raw.pixls.us/) and rename them to the paths in
[the qualification manifest](../tests/fixtures/raw-qualification.tsv).
Match by SHA-256. The manifest records camera, developed dimensions, orientation,
precision, embedded preview, and provenance. Pass `-Draw_fixtures=/absolute/path`
and run `meson test -C build --suite interoperability --print-errorlogs`.
RAW decoded dimensions and precision depend on the approved LibRaw behavior
for these files. Additional camera variants require separate qualification.

## Sanitizers and fuzzing

```sh
meson setup sanitize -Dgtk=false -Dglycin=disabled -Dsequence=enabled \
  -Dultrahdr=disabled -Dwarning_level=3 -Db_sanitize=address,undefined -Db_lundef=false
ASAN_OPTIONS=detect_leaks=0:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1 \
  meson test -C sanitize --print-errorlogs \
  'OpenEXR region decoding' 'Native image processing references' 'Thumbnail PNG decoding and validation' \
  'Native parser fuzz smoke' 'Worker protocol round trips and validation' \
  'Bounded worker output validation'
```

The sandbox enforces a 2 GiB address-space ceiling, so ASan-instrumented worker
processes cannot reserve their shadow address space there. Keep sandbox
qualification in the regular build. The sanitizer build exercises the same
native parsers directly. Strict-warning builds still report existing generated
Vala C warnings.
The [final closure report](verification/verification-release-2.0.md) distinguishes clean
first-party Vala compilation from remaining generated C and XTest deprecation
failures under repository-wide warnings as errors.

The deterministic harness mutates PNG, ICC, timed-track, and float buffer inputs.
The protocol property test exercises the production manifest and request parsers.
The native harness also supports Clang libFuzzer.

```sh
CC=clang CXX=clang++ meson setup fuzz -Dgtk=false -Dglycin=disabled \
  -Dsequence=enabled -Dlibfuzzer=true -Db_sanitize=address,undefined -Db_lundef=false \
  -Dc_args=-fsanitize=fuzzer-no-link -Dcpp_args=-fsanitize=fuzzer-no-link
meson compile -C fuzz fuzz-imagekit
python3 tests/security/seed_fuzz.py fuzz/corpus
ASAN_OPTIONS=detect_leaks=0:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1 \
  fuzz/tests/security/fuzz-imagekit -max_len=524288 -max_total_time=90 -timeout=5 fuzz/corpus
```

Use a disposable working directory for libFuzzer so its crash inputs are
preserved as artifacts. Feed a specific crash file as the positional corpus
argument to reproduce it.

## Benchmarks

Run the GTK benchmarks separately from the regular tests:

```sh
meson test -C build --benchmark --verbose \
  'GTK tile planning and progressive rendering' \
  'GTK ImageView snapshots and progressive presentation'
```

The first benchmark exercises the production tile-cache source with the generated
BigTIFF at HD, 4K, 5K, shifted 8K, and ultrawide sizes. It times repeated cache
calls separately from tile decoding and reports the host process peak RSS. The
second benchmark requires Xvfb and exercises snapshot construction and progressive
presentation with one and two mapped viewers at scale 1. For the baseline,
methodology, and verification results, see [GTK viewport optimization](verification/gtk-viewport-optimization.md).

Run `meson test -C build --benchmark --verbose` for the registered
`performance` workloads. Public API workloads use five samples, report median, P95, range,
CPU time, sampled host and worker RSS, sandbox launches, concurrency, and
temporary disk usage. Polling can miss short-lived workers, which are still
counted by their launch records. A missing RSS sample is reported as
`null`. Cache effects are evaluated through warm-open workloads and launch
counts. CPU time includes waited child processes. The warm result measures
repeated verified preload-cache hits separately from setup.

The Glycin conversion benchmarks use deterministic buffers in each Glycin
memory layout. They call the production asynchronous converter without starting
a loader. Each workload launches a fresh process, then repeats conversions in
that process. Each CSV row contains the workload, cold or warm status, wall
and process CPU time in microseconds, peak RSS in KiB, output dimensions,
source pixels per second, SHA-256 of the complete RGBA32F output, RSS before
and after the conversion, and the second output hash for mixed conversions. The
frame fixture substitutes Glycin's accessors because Glycin 1 has no public
frame constructor. The sandboxed frame benchmarks report the actual Glycin
memory format, loader time, and conversion time for real fixtures. The
decoder-selection integration test and the public API `fallback` and
`fallback16` workloads exercise installed loaders through Core. Pass
`--fault-worker BUILD/tests/security/worker-fault` to force QOI fallback on
hosts whose native stack decodes QOI and to run `fallback16`. The latter uses
the fault worker only as a custom backend so the real worker can verify color.

```sh
meson test -C build --benchmark --verbose 'Glycin pixel conversion (large-rgb8)'
meson test -C build --benchmark --verbose 'Glycin pixel conversion (concurrent-rgb16-gray16)'
meson test -C build --benchmark --verbose 'Sandboxed Glycin loading and conversion (RGB16 PNG)'
meson test -C build --benchmark --verbose 'Render recipe copy' 'Render recipe default-comparison'
```

See the [render options and Glycin verification report](verification/verification-render-glycin.md)
and the [16-bit Glycin conversion study](verification/verification-glycin-16bit.md)
for the before-and-after measurements.

For a standalone baseline, pass the built benchmark and worker to
`tests/benchmarks/run_benchmarks.py`, `--output result.json`, and one or more
`MODE=FIXTURE` arguments. Pass `--baseline previous.json` to compare workloads
with the same fixture hash. Cross-machine timings do not gate functional tests.
For scheduled comparisons use the same runner and build settings.
The `render=FIXTURE` workload measures transformed direct rendering, including
source-freshness checks. `Headless Core API` also covers deterministic post-decode
source mutations, deleted sources, malformed manifests, cancellation, cleanup,
and successful rendering after failures using its existing Bubblewrap launcher.

For Core and sandbox timing, configure both comparison builds with
`-Dworker_profiling=true`. The runner enables `MAJORIS_IMAGE_PROFILE=1` in
the benchmark process. Ordinary builds default to worker profiling disabled.
JSON samples include stage durations in microseconds and event or byte counts.
Sandbox runtime includes Bubblewrap startup, worker initialization, operation
execution, diagnostics, and reaping. The worker reports initialization and
operation timing separately. Lazy decoders can do work while materializing the
output, so worker operation time includes output serialization.

For a real non-native GIO source, run the existing runner under a session bus
with the GVfs HTTP backend available. The loopback server exercises the GVfs
transport and WorkerClient staging without reaching outside the machine.

```sh
dbus-run-session -- python3 tests/benchmarks/run_benchmarks.py --build build \
  --worker build/src/worker/majoris-image-worker \
  --executable build/tests/benchmarks/majoris-image-benchmark --loopback-gvfs \
  gvfs=tests/fixtures/rgb16.png gvfs-cancel=tests/fixtures/rgb16.png \
  gvfs-write-error=tests/fixtures/rgb16.png
```

The cancellation case interrupts the next read after a partial file appears.
The write failure case uses `prlimit` to force a short write followed by a
write error. Both cases check that the temporary directory is clean and the
sandbox never starts. Both use synthetic HTTP payloads. Add
`gvfs-limit=tests/fixtures/rgb16.png` to test rejection of a 1 GiB plus one-byte
source. The limit case needs at least 1 GiB of temporary storage per sample. Pass `--remote-uri`
with `gvfs=REFERENCE_FILE` to measure another GVfs URI serving the reference
bytes. Record the scenario as unavailable if the backend cannot open the URI.

For non-native **export destinations**, run the loopback WebDAV probe below.
It needs `gio`, a GVfs WebDAV backend, and a disposable D-Bus session on Linux.
It builds deterministic PNGs with exact encoded sizes, checks SHA-256 by HTTP
readback, samples the GVfs daemon separately, and verifies destination bytes and
staging cleanup after injected faults. Streaming and staged promotion are
experiments in the benchmark executable. The validated full-payload probe
compares the old bytes helper with explicit open, write, and close. Finalization
errors must fail the explicit-close probe and the public encoder.

```sh
meson compile -C build
dbus-run-session -- python3 -B tests/benchmarks/benchmark_remote_export.py \
  build/tests/benchmarks/benchmark-export-transfer tests/fixtures/rgb8.png \
  --output webdav.json
```

Use `--sizes 1024 1048576 16777216 67108864 134217728 268435456` to
include the entire transfer range outside the fast suite. `--skip-faults`
isolates performance sampling. To also exercise the public encoder and
decode the downloaded artifacts, add the following arguments and have
`vips` and `vipsheader` available. Generate the source first with
`meson compile -C build 'large and animated fixtures'`. Add
`--formats png tiff jxl uhdr` on a build with Ultra HDR enabled.

```text
--public-benchmark build/tests/benchmarks/majoris-image-benchmark
--worker build/src/worker/majoris-image-worker
--fault-worker build/tests/security/worker-fault
--source build/tests/large.tiff
--protected-source-cases
```

The fault worker exits successfully without creating an encoded file so the
runner can verify that validation fails before any PUT and cleans up the job.
The protected-source cases inspect the descriptor passed to Bubblewrap, gate
the real sandbox at known stages, and check the server's request log, stored
bytes, and temporary objects. Run with the same fixture and `--samples` on
both revisions for a performance comparison. The JSON includes individual
native, WebDAV creation, and WebDAV replacement samples. Use a small PNG and
the generated large TIFF in separate runs.
See the [non-native export verification](verification/verification-non-native-export.md)
for results and backend limitations.

To measure the first presented RAW preview, use the same runner with
`majoris-image-view-benchmark` as the executable and run it under
`xvfb-run -a` with `GDK_BACKEND=x11 GDK_SCALE=1 GSK_RENDERER=cairo`.
Pass `raw-first=/path/to/350D.CR2`. The `gtk-preview` phase measures the
first `PREVIEW_READY` notification and the workload ends after the developed
document is presented. See the [Core and worker verification report](verification/verification-core-worker.md).

The native benchmark calls the production MIF1 writer and JPEG XL encoder.
It uses five samples each for the first and second operation in separate
processes. JSON reports operation timing and CPU time, fixture time, process
peak RSS, libvips tracked memory, output size and digest, and failure counts.
It reports native P95 when at least 20 samples complete per phase.

```sh
meson compile -C build majoris-image-native-benchmark
VIPS_CONCURRENCY=2 python3 tests/benchmarks/run_benchmarks.py --native \
  --build build --executable build/tests/benchmarks/majoris-image-native-benchmark \
  --output result.json mif1-lazy-16mp jxl-rgba-16mp
```

Use `--baseline previous.json` to check matching fixtures and compare timings.
A MIF1 digest mismatch fails the comparison. `--references NEW_DIRECTORY`
retains the first cold output from each workload for direct comparison.

## Bounded worker output

Run the private descriptor-reader tests together with the sandbox and thumbnail
cache regressions.

```sh
meson test -C build --print-errorlogs \
  'Bounded worker output validation' \
  'Worker timeout, cancellation, crash and response validation' \
  'Cross-process thumbnail publication' \
  'Shared desktop thumbnail cache integration'
```

The desktop cache suite also checks exact-tier lookup, larger-tier reuse,
sandboxed reduction, weak and strong identity, and original-source changes
during reduction. The native PNG test verifies donor identity inheritance. Both installed package
cycles compile the same public desktop-cache client against installed VAPI and
run the cross-process suite. The separate performance workload uses a generated
4000 × 3000 JPEG, three independent isolated runs and four measured cache
paths: original-source generation, exact hit, larger-tier reduction and
already-fitting larger-tier reuse. It checks dimensions, URI, strong stamp,
publication and donor preservation. Each observation measures wall-clock
client invocation latency (including process startup and output reading), and
counts instrumented Bubblewrap starts; no decoder is expected on either hit.
The already-fitting scenario stages previously generated valid thumbnail bytes
in a larger tier. Setup of the larger donor is outside the measured interval.
The workload does not report GPU, worker or process RSS, or claim matched
performance acceptance.

```sh
meson test -C build --benchmark --print-errorlogs 'Shared desktop thumbnail cache performance'
```

The full release and publication gates require all twelve thumbnail observations
in addition to the existing twenty-seven raster observations.
The direct tests inject faults at specific system calls in the production
reader. The sandbox suite also cancels and truncates a read after the worker has
exited. The performance suite includes an isolated comparison against the
previous asynchronous GIO sequence, using generated files and checking their
SHA-256 digests.

```sh
meson compile -C build benchmark-worker-output
python3 tests/benchmarks/benchmark_worker_output.py \
  build/tests/benchmarks/benchmark-worker-output --samples 5 --output worker-output.json
```

See [worker output verification](verification/verification-worker-output.md) for the
security contract, measured results, and release checks.

### Matched performance release acceptance (v1.8)

The separate `tests/release/compare_performance.py` gate rejects timing
regressions, incompatible environments, changed fixture/output hashes,
missing workloads, and high measurement variance. For preview and large tiled
viewer memory it validates raw samples and requires median, p95 and sample
maximum to remain within the applicable limits. Separate mandatory preview
and large-image `peak-rss` workloads use the Linux process `VmHWM` counter,
which captures transient peaks between ordinary live RSS samples. Live and peak
RSS use the same relative/absolute budgets; retained RSS uses its separate
absolute allowance. Timing workloads also require raw independent samples:
the gate recalculates median, MAD, minimum, maximum and p95 and rejects
inconsistent timing summaries. Excessive memory or timing variability and
malformed evidence are inconclusive. The GTK benchmark requires weak-reference confirmation that
all eight viewers are released after each cycle; host RSS alone is insufficient.
Its acceptance behavior is
exercised in the `Performance baseline acceptance policy` unit test. Run
`python3 tests/release/test_compare_performance.py` without compiling if needed.

A baseline **must** use the same benchmark implementations as the candidate;
`prepare_baseline.py` produces an isolated previous-source tree with the
benchmark/fixture-harness files synchronized, while verifying that every other
file is byte-for-byte unchanged. Do not compare historical sequential-viewer
measurements against the new simultaneous-viewer benchmark.

The full workflow and its `--record-baseline`/`--baseline` commands are in the
[README](../README.md#performance-qualification-for-glycinapng-and-gtk-lifecycles).
`qualify_performance.py` writes independent measurements, a comparison report
and per-stage logs. It returns nonzero for unavailable compilers, failed builds,
failed tests, missing measurements, incompatible baselines or regressions.
Without `--baseline` it never declares performance qualified. Physical GPU
usage is recorded separately and remains `not_measured` unless sampled under a
real compositor with appropriate driver telemetry. Do not report the host-RSS
gate as proof of GPU-memory reclamation.

## Installed tests and release qualification

Build full Majoris packages with `dpkg-buildpackage -us -uc -b` using the
required container-capable libuhdr development and runtime backport packages.
The explicitly reduced `pkg.majoris-image.nogainmap` build is diagnostic only. Install the five packages into a disposable
Debian 13 environment with build tools, Python GI, Xvfb, and Bubblewrap. Verify
installation, removal, and reinstallation. Run the following from the
package-test environment with the generated fixture available.

```sh
python3 tests/release/installed_consumers.py /absolute/build/tests/large.tiff
```

The fixture argument is required; `delta-pq.apng` must be present in the same
generated fixture directory. The workflow compiles its C and Vala
consumers using installed headers and bindings, verifies ABI 4 and the GTK
ready/error state, loads both typelibs, instantiates the widget through
GtkBuilder, and runs Files, Photos, and thumbnail consumers. Photos renders,
exports, reopens, and compares dimensions and representative RGBA pixels.
The installed fidelity consumer also captures a Media HDR frame, changes the
viewer source, exports the crop, reopens it, and saves a second crop as PQ PNG.
It checks all visible channels, alpha, precision, cancellation, explicit SDR
conversion, and captured HDR APNG frame export after clearing the selector.
The same scenario runs against the build tree. Installed tests clear library,
worker, pkg-config, and typelib overrides to exercise Debian system packages.
Set `MAJORIS_TEST_STRESS=1` to include the concurrent installed workloads.

Full qualification requires a GTK build with `-Dextended_tests=true`,
`-Dintrospection=enabled`, `-Dglycin=enabled`, `-Dsequence=enabled`,
`-Dultrahdr=enabled`, the manifest-pinned RAW directory, and a licensed
real-world still-image corpus (`-Dimage_corpus=/absolute/path/images.tsv`).
Use `sh tests/release/qualify-debian.sh build` on a disposable, provisioned
Debian runner. This builds the exact current source snapshot, performs two
complete package installation cycles and invokes the software release gate.
See [the current release guide](RELEASE.md) for source identity, evidence and
artifact retention. Running the lower-level release gate directly requires
`--installed --package-evidence` from that runner.
The runner checks that required tests exist and actually passed, including the
complete 8K test, recent crop, HDR, metadata and timing regressions, and the
installed Ultra HDR consumer. Qualification removes historical log candidates
before testing and rejects incomplete or contradictory result records. The
protected release CI runner provides RAW inputs, `IMAGEKIT_IMAGE_CORPUS`, and
vendor runtime. Per-commit CI covers full, headless, native-only, sanitizer,
and Debian-installed variants. Nightly CI adds extended rendering,
benchmarks, and prolonged fuzzing.

Before producing a release source archive, use
`python3 tests/release/check_release_modes.py archive.tar.gz` on a POSIX host to verify
the executable bits in the source, Git index when present, archive and extracted scripts.

### Real-world still-image corpus

The release profile requires an externally supplied, licensed corpus of five to
twelve distinct still images. It is not needed for ordinary developer or
headless qualification. The manifest and files must share a directory. Supply
one tab-separated row per image, with these fields in order:

```text
filename  category  MIME  oriented_width  oriented_height  hdr  alpha  source_bits  sha256  license  provenance
```

Use actual tabs (not spaces) and prefix the optional header with `#`. The five
required categories are `camera-sdr`, `phone-hdr`, `wide-gamut`, `transparent`,
and `high-precision`. HDR/alpha fields are `true` or `false`; high-precision
images must have more than eight source bits. Record dimensions, range, alpha,
precision and color provenance from trusted independent tools or known capture
settings, not by running ImageKit to generate its own expectations. Record a
license permitting use in the private test environment and the original source
or capture provenance. Do not commit private or unlicensed images. Compute each
SHA-256 after obtaining the actual file. There is no bundled external corpus.

```sh
meson configure build -Dimage_corpus=/absolute/path/images.tsv
meson test -C build --print-errorlogs 'Real-world still-image fidelity'
```

The test rejects incomplete manifests, unsafe filenames, symlinks, changed
hashes and invalid category declarations before decoding. Each image is opened
with a bounded preview, thumbnailed, cropped from original coordinates, and
converted to PNG (SDR) or floating-point TIFF (HDR). It checks declared source
facts, output geometry, alpha, range, precision, working-space pixel agreement,
and source byte identity. Its working-space round trip is not an independent
ICC or physical-monitor accuracy oracle. The fixture provider must independently
select supported source variants. Unexpected unsupported operations fail the
qualification rather than silently skipping inputs.

## Matched Debian and physical-GPU qualification (v1.8)

The release comparison must build an **earlier implementation and the current
implementation on the same Debian machine**, using an identical copied
benchmark harness. Do not use historical measurements from another machine
or older instrumentation as the baseline. The earlier archive is never edited;
`prepare_baseline.py` creates a separate reference source tree and records the
source SHA-256 values. Runtime C/C++/Vala algorithms are not substituted.
For the audited Codex 0.1.34 or 0.1.39 archives only, explicitly pass
`--repair-disabled-glycin` to enable the existing private rotation helper in
the Glycin-disabled reference Core build. The helper body is unchanged; the
repair is restricted to known file SHA-256 preimages, and both pre/post hashes
are recorded. The candidate includes the same guard correction. Without the
flag, no production source in the reference is altered. Use the correctly
packaged nested source ZIP, not the outer Windows qualification archive.

From a clean checkout, on Debian 13 with all required native development
packages installed, run:

```sh
python3 tests/release/qualify_matched.py \
  --baseline-archive /path/to/earlier-Majoris-Image.zip \
  --source "$PWD" \
  --workdir /tmp/majoris-image-matched-$(date +%s) \
  --output /tmp/majoris-image-matched-report.json \
  --samples 7
```

The command builds Core, GTK and tests with **Glycin enabled and disabled**,
runs their registered tests, runs the Glycin-enabled performance suite,
captures separate 10/50/100-frame APNG, scheduler and multi-viewer memory
measurements, and enforces schema-3 regression comparison against the new complete harness fingerprint. It records the
source and archive fingerprints, command logs, measurement files, and explicit
status for both native build profiles. Its final `passed_cpu_only` status
requires successful matched CPU/RSS comparisons; this is **not** GPU or RAW
qualification. A missing native compiler, library, baseline, or result is
`blocked`/`failed`, never a pass. Use a fresh work directory for each run.

### Real-camera RAW interoperability

Supply the nine independently licensed real-camera source files named in
`tests/fixtures/raw-qualification.tsv`. Files are **not** downloaded by the
qualification scripts. The preflight checks filename, metadata fields,
license/provenance, SHA-256 and symlink avoidance before native tests begin:

```sh
python3 tests/release/verify_raw_fixtures.py \
  --root /absolute/path/to/licensed-raw-samples \
  --output /tmp/majoris-image-raw-preflight.json
```

Pass `--raw-fixtures /absolute/path/to/licensed-raw-samples` to
`qualify_matched.py` to enable real-camera RAW interoperability tests in **both**
Glycin build configurations and validate the same files against the same
manifest. Without supplied samples, the JSON reports `not_measured`; do not
interpret the synthetic RAW/unit fixtures as a substitute.

For final real-application and physical-display records, follow
[target-system qualification](target-qualification.md). The matched report
includes a full candidate source fingerprint and indicates whether the GPU
workload came from its own candidate build.

### Physical graphics-memory measurement

Run from a **real X11/Wayland session** on the target Majoris GPU rather than
Xvfb with the Cairo software renderer. Add `--require-gpu` to the matched
qualification command. Once the candidate native build passes, the command
locates the compiled viewer-lifecycle benchmark via Meson introspection and
executes its eight-viewer tiled workload under the current session.

The collector first attempts Linux DRM fdinfo **resident** memory grouped by
GPU client and device (where drivers expose those counters), then an NVIDIA
`nvidia-smi` compute-process fallback. It does not substitute driver-wide
allocation counters, assume compositor allocations belong to ImageKit, or
claim physical HDR scanout. A driver that exposes neither usable per-process
counter, or reports no nonzero residency, produces `not_measured` and makes
`--require-gpu` fail closed. Preserve the compositor/driver versions and the
collected JSON with the release evidence. The GPU check is a standalone
**candidate** measurement; it is not a matched GPU-regression comparison and
cannot certify a universal per-process GPU-memory budget across drivers.

A missing or unverified graphics session must be recorded as blocked. No
benchmark can prove GPU resource reclamation for every driver from host RSS
alone. Review `docs/verification/verification-platform-qualification-v1.8.md`
for the environment and remaining native release gates.

### Extended tiled-viewer memory investigation

Use the **optional** diagnostic after native compilation when six-cycle tiled
viewer RSS remains elevated, or when `VmHWM` disagrees with sampled `VmRSS`.
It keeps the normal six-cycle matched release gate unchanged and adds an
independent 20-cycle investigation with eight concurrently mounted viewers.
Run with the built benchmark path obtained from Meson introspection:

```sh
python3 tests/benchmarks/diagnose_viewer_memory.py \
  /absolute/path/to/benchmark-viewer-lifecycle \
  /absolute/path/to/build/tests/large.tiff \
  --cycles 20 --viewers 8 --mode tiled --xvfb \
  --output /tmp/imagekit-viewer-diagnosis.json \
  --log /tmp/imagekit-viewer-diagnosis.log
```

Alternatively, add `--diagnose-viewer-memory` to `qualify_matched.py` to
execute the 20-cycle investigation **after** a successful matched CPU gate.
Use `--diagnostic-cycles N` to select 5–50 cycles. The diagnostic enables
`IMAGEKIT_MEMORY_DIAGNOSTICS=1` in the benchmark, which records `/proc/self/status`
and `/proc/self/smaps_rollup` counters for initial, loaded, released, and final
stages. It also counts rendered GSK texture nodes while the viewers are alive
and requires normal weak-reference finalization after each cycle. A missing
`smaps_rollup` field is recorded as unavailable, not silently treated as zero.

Interpret retained anonymous, file-backed and private-dirty RSS, PSS and swap
as **attribution clues**, not proof of a leak or of retained GPU allocations.
The diagnostic separately flags a `VmHWM` counter smaller than sampled RSS;
that evidence must not override the fail-closed peak-memory release gate.
The diagnostic is not a substitute for identical baseline/candidate samples,
a working physical-GPU measurement, or a leak profiler with allocation stacks.

### GPU profiler subprocess safety

`tests/benchmarks/measure_gpu_memory.py` now redirects child stdout to a
temporary file, enforces a deadline (default 900 seconds), caps child-output
size (default 8 MiB), and terminates/reaps its POSIX process group on timeout
or output-limit failure. It retains at most the last 64 KiB of diagnostics in
JSON. Override with `--timeout-seconds` and `--max-output-mib` within the
supported bounds. The result is `failed` for timeouts or exceeded output
limits and `not_measured` for a successful run lacking usable GPU counters.
`measured` documents process-level GPU telemetry only; it does not mean that
a matched baseline GPU-memory regression comparison has passed.

### Encoder capability discovery

The `Installed encoder catalog and option validation` integration test checks
format aliases, SDR/HDR precision, compression constraints, optional gain-map
availability, pre-cancellation and early rejection of a missing codec. Run it
with the enabled and disabled Ultra HDR build profiles as appropriate:

```sh
meson test -C build 'Installed encoder catalog and option validation' --print-errorlogs
```

The test uses the actual sandboxed worker and adds no performance benchmark.


### Cross-format export qualification

The `Full-resolution cross-format export` integration test checks JPEG to
PNG to TIFF, optional still GIF/JP2 output, and a 5001-by-2 QOI fixture.
On a Glycin-only QOI route it exercises full-resolution fallback transport,
alpha, crop/rotation, source preservation, and canceled publication. A build
without a QOI decoder must reject the export without altering the existing
destination. The existing Glycin native unit suite also checks a full-width
16-bit frame and rejection beyond the transport dimension limit. The worker
protocol suite checks additive source-stage error compatibility. No new
benchmark workloads are registered.

```sh
meson test -C build 'Full-resolution cross-format export' --print-errorlogs
meson test -C build --suite unit --suite security --print-errorlogs
```

Run with Glycin enabled and disabled on Debian 13, including the installed
Glycin QOI loader for the enabled profile. A native QOI saver/loader may make
the integration path native instead of fallback; the native Glycin unit
case still tests unscaled conversion directly. Optional GIF/JP2 paths are
exercised only when advertised by the installed encoder catalog.


### Explicit export policy qualification

The existing catalog test now checks profile/precision/alpha capability
fields and rejects invalid requests. The headless Core test exercises HDR
JPEG XL export with preserved range, HDR-to-SDR 16-bit PNG, strict rejection
of range and transparency mismatches, linear-light compositing against an
sRGB background, and SDR-to-float OpenEXR without added highlights. The
cross-format test includes explicit alpha compositing through the wide QOI
route. The protocol test covers legacy defaults, the version-2 envelope,
round-trip properties, downgrade rejection, and export-error mapping.

```sh
meson test -C build 'Installed encoder catalog and option validation' \
  'Headless Core API' 'Full-resolution cross-format export' \
  'Worker protocol round trips and validation' --print-errorlogs
```

Run in both Glycin configurations and run the normal unit, integration and
security suites before release. No new test registration or benchmark is
required. Optional gain-map capabilities are checked against the actual
build profile; gain-map encoding and physical HDR display are not established
by static validation alone.


### Selected-frame and page export qualification

The existing headless integration case exports page one of a two-page TIFF
from a small preview, verifies the full-resolution single-page output and
checks cancellation and stale-source rejection without destination changes.
The existing decoder-selection integration case exports native GIF/WebP
frames, an optional AVIF sequence frame, and composited APNG frames when
Glycin is available. The output must contain one image, with the selected
pixels and alpha. The worker protocol test checks version 3, missing or
invalid selection fields, and downgrade rejection. Run the existing tests:

```sh
meson test -C build 'Headless Core API' \
  'Decoder selection and composited APNG frames' \
  'Worker protocol round trips and validation' --print-errorlogs
```

Run on both Glycin-enabled and disabled builds, with the existing unit,
integration, and security suites for release. No new test registrations or
benchmark workloads are required.

### Crop surface regression coverage

Priority 5 extends the existing `GTK input and accessibility at scale 1` and
`scale 2` registrations with GtkBuilder construction, crop-handle dragging,
keyboard movement and resizing, and orientation-dependent input. The existing
`GTK view lifecycle and navigation` test also checks ratio constraints,
zoom/pan invariance, recipe preservation, invalid rectangles, actual selected
pixel export, cancellation and disposal. No additional benchmark registration
is required. Native execution requires GTK4/Xvfb/XTest and the configured worker.


### Timed animation and batch export

The existing `Decoder selection and composited APNG frames` integration test
now also exercises trimmed GIF-to-WebP and WebP-to-GIF conversion, composited
APNG-to-WebP when Glycin is available, and batch still extraction. It checks
output frame count, dimensions, delays, loop count, selected pixels, duplicate
destinations and canceled/invalid-range publication. The encoder catalog and
worker-protocol tests cover additive animation availability and version 4
request validation. Run the normal integration and security suites; no new
benchmark matrix is required for this feature.


### Required still-codec qualification

The existing installed encoder catalog and full-resolution cross-format export
cases require every baseline still codec. The cross-format test now checks the
new BMP/ICO/QOI/TGA/DDS and Netpbm paths plus existing JPEG, GIF, JP2, WebP,
AVIF, HEIF/HEIC and JXL on a small canvas, without skipping missing codecs.
The existing Core API case checks Radiance and PFM HDR round trips and extended
samples. The fixture generator no longer writes an empty JP2 placeholder.
Run the configured Debian 13 build and the existing tests with all mandatory
packages installed. Gain-map and timed-sequence extensions keep their existing
qualification profiles; they are not claimed complete by this change.


### HDR still output qualification

The existing native imaging test checks inverse transfer reference values,
invalid peak rejection, PQ/HLG PNG, HEIF and AVIF round trips (16-bit PNG,
10-bit PQ and 12-bit HLG HEIF/AVIF), color signaling and alpha. Its existing
JPEG, HEIF and AVIF gain-map cases are mandatory in the full build. The
catalog test requires all direct HDR modes; the headless integration test
exercises HDR PNG export and rejects an incompatible luminance policy without
changing the destination. The worker protocol test checks version 5,
selection, luminance values, missing fields and downgrade rejection. No new
benchmark matrix is registered. Run existing native, integration and security
suites and the installed consumer checks on the full Debian/Majoris profile.


### Cycle 2: full-resolution fallback and metadata

The existing Glycin unit executable compares MIF2 rows with the original
float conversion and runs a synthetic 4097-by-4096 frame through a counting
stream with a 256 KiB conversion-allocation ceiling. The native image
processing test maps a sparse MIF2 file above the preview limit and checks
its final pixel, rejects it on the MIF1 route, and rejects truncation.
The existing APNG integration fixture contains a synthetic artist and GPS
metadata block; the decoder-selection test checks selected-frame export with
preserve, remove-gps, and remove-identifying, rejects metadata-incompatible
GIF output, and checks that the source and previous destination survive.
These are extensions of existing executables and registrations, not new
benchmark workloads. Run with Glycin enabled and the real APNG loader:

```sh
meson test -C build --print-errorlogs \
  'Glycin frame layouts and resampling' \
  'Native image processing references' \
  'Decoder selection and composited APNG frames'
```

Also run the regular correctness and security tests in the diagnostic
Glycin-disabled configuration. Native compiler, actual metadata round trips,
large-image output and performance remain release qualification requirements.


### Cycle 2 crop surface qualification

The existing `Render recipe copying and compatibility` executable now checks
version-3 recipe copying, safe inscribed trim dimensions and invalid small
crops. `Worker protocol round trips and validation` covers version 6 combined
with selected HDR export, downgrade rejection and missing trim fields. The
existing scale-1/scale-2 GTK input tests include rotated handle dragging and
same-sized source replacement. The GTK lifecycle test checks changed live
snapshot nodes, exact trimmed export dimensions, constant-channel corner
samples, captured recipe independence and noninitial frame identity. Installed
GI coverage checks the additive crop and recipe properties. No new Meson test
or benchmark registration is needed. Physical touch and live HDR display
qualification require an appropriate GTK session and hardware.

### Extended sequence regression coverage

The existing decoder-selection test exercises 16-bit SDR and PQ APNG,
PQ AVIF when the sequence codec is installed, constant delay, loop override,
selected frame samples and native APNG reopening. The headless Core test
combines two TIFF pages and reopens page one; catalog and protocol tests
check required mode availability, timing conversion and version-7 downgrade.
No Meson test registration or benchmark is added. Full native qualification
must run on the Debian build with the required gain-map package and codecs.


### Incremental sequence processing (Cycle 2, Priority 8)

The existing bounded-worker-output unit executable now checks actual IAS1
record bytes and interrupted or truncated appends. The existing native imaging
suite checks an APNG beyond the old 128-frame limit and truncated input. The
catalog and decoder-selection integration suites verify format-specific limits,
progress ordering and cancellation after one frame has staged. No new Meson
registrations or benchmark matrix is added. Use the normal unit, integration,
security and installed-API qualification suites on Debian with all dependencies.
Standalone codec validation is recorded separately from integrated execution.


### Animation codec expansion (Cycle 3, Priority 4)

The existing decoder-selection integration executable now exercises JPEG XL
SDR and HDR animation output, HEIF SDR and HDR image-sequence output when the
sequence profile is enabled, and native PQ/HLG delta APNG even without Glycin.
The generated APNG fixtures include an excluded default poster, 16-bit Sub
filter rows, split fdAT data, offsets, SOURCE/OVER, PREVIOUS and BACKGROUND.
The encoder catalog test checks both new animation modes. The release profile
requires JPEG XL, AVIF and HEIF sequence flags; the normal HEIF build also
checks sequence encoding APIs at configuration time. No new registered test
executables or benchmarks are introduced. The standalone APNG/sequence writer
checks do not replace the integration, security and installed ABI suites.


### Independent collections (Cycle 3, Priority 5)

The existing imaging test executable adds a focused ICO/ICNS test for distinct
sizes, alpha, selected entries and malformed staging. The existing Core API
integration case exercises DDS/KTX/KTX2 arrays, SDR HEIF, direct-PQ AVIF and
multipart OpenEXR via the public multipage export transaction. Catalog and
worker protocol tests check mandatory collection facts and downgrade rejection.
No new test executable, Meson registration, or benchmark is introduced. The
standalone native checks described in the verification report do not replace
the full native integration suite.


### Large-image and native range processing (Cycle 3, Priority 6)

Existing catalog, cross-format, decoder-selection, Core API, protocol and
native imaging tests cover the APNG range capability and version 10 request,
selected PQ/HLG delta frame export, mapped Farbfeld region reads, file-backed
media rendering/export, short/overlong/canceled row streams, transport magic
separation, and range callback ordering and timing. No new test registration
or benchmark is introduced. The verification report distinguishes the
standalone production C tests from the target native integration tests.


### Source metadata preservation (Cycle 3, Priority 7)

Existing Core, native imaging, encoder catalog and worker protocol executables
exercise selected TIFF page metadata, page-local assembly and removal, exact
source ICC bytes, source PNG mastering retention without stale content-light
values, and protocol version 11 downgrade/missing-field rejection. The existing
multipage TIFF fixture has distinct creator/description fields while its pixel
strips, geometry and sample depth are unchanged. Independent standalone native
checks use libtiff/libpng/zlib and independent TIFF/PNG readers; they do not
substitute for the full Vala/GTK/LittleCMS integration and ABI qualification.

### Native HDR presentation (Cycle 3, Priority 8)

Existing presentation policy, floating-point texture, tile coverage and view
lifecycle tests cover the added submitted status, asynchronous PQ conversion,
cancellation and matching preview/tile color states. The existing Wayland
lifecycle registration enables `GDK_DEBUG=color-mgmt`. On a compatible HDR
session, additionally set `IMAGEKIT_REQUIRE_HDR_SUBMISSION=1` to require
`HDR_SUBMITTED` before restoring SDR. The ordinary platform test also accepts
SDR fallback on unsupported sessions. Physical monitor qualification requires
independent compositor and luminance measurements, as described in
`docs/hdr-presentation.md`. No new Meson test registration or benchmark is added.


### Fourth-cycle HDR metadata continuation

`HEIF HDR metadata conversion and attachment` exercises the production
metadata adapter, including component order, integer units and invalid values.
`Native image processing references` also covers authored static metadata
and mastering retention in actual HEIF/AVIF-to-PNG exports; this requires
the mandatory HEVC and AV1 encoders. See the continuation verification report
for the checks actually executed.


### Fourth-cycle HDR representation continuation

`HDR display and ISO gain-map references` checks explicit HLG parameters,
analytical reconstruction at multiple headroom levels, gamma, malformed
metadata, and numeric limits. `JPEG XL gain-map raster round trip` checks
native encoding, decoding, HDR sample accuracy, alpha and malformed box
rejection; the positive round trip is skipped if the link probe fails. For
production qualification, a skipped positive round trip is an outstanding
requirement, not a pass. Recipe and worker protocol tests cover version 4/12
serialization, missing fields, downgrade and selection rejection. The catalog
test checks the worker's reported JPEG XL gain-map availability.

Cycle 4 HDR interoperability adds `JPEG XL gain-box framing and expansion
budget`, `HDR ICC matrix colorants and malformed profiles`, and `PQ and HLG
APNG static metadata round trip` to the native unit suite. The encoder catalog
integration test checks the new APNG capability fact. The standalone reference
tests do not substitute for the full worker/codec integration and ABI/GIR gates.

The HDR rendition continuation expands the reference suite to signed forward
and backward headroom weighting, unequal offsets, alternate math-space flags,
and all supported structured RGB-primary conversion pairs. The APNG static
metadata suite also exercises source-mastering retention, stale cLLI removal,
explicit replacement, missing/conflicting metadata rejection, and bounded
staging-record reads. The worker integration test exercises APNG source
retention; it requires the complete native build. Full gain-map builds require
libjxl bundle API link success, and the catalog test checks the actual build
flag rather than assuming availability.

The alternate ICC continuation adds `ICC decoder allocation budget` and expands
the matrix reference suite with inverse conversion, in-place transforms and
nonfinite/singular rejection. The JPEG XL codec suite builds compressed
alternate ICC bundles from generated RGB matrix profiles and checks HDR samples,
alpha and malformed-profile rejection. This codec test is not qualified until
it runs with a compatible libjxl development/runtime pair.


### Fourth-cycle HDR collection metadata

The native HEIF HDR metadata unit test covers explicit and retained item
metadata matching for PQ/HLG, absent or stale content-light data, invalid
mastering and invalid item indexes. The worker protocol security test checks
version 13, downgrade rejection and mandatory retention flags. Core
integration tests exercise explicit AVIF item metadata, selected item
retention during collection re-export, and HDR APNG-to-HEIF/AVIF mastering
retention without stale source content-light values. These integration tests
require the full codec and worker build and functioning HEVC/AV1 plugins.


### Fourth-cycle JPEG XL authoring profiles

`HDR display and ISO gain-map references` checks all six combinations
of SDR/PQ/HLG base and scalar/RGB map against independent transfer and endpoint
reconstruction formulas, including black, near-black, saturated highlights,
10,000-nit samples, invalid inputs, exact metadata lengths and the original
37-byte metadata contract. HLG tests check the Rec.2020 transform, black,
colored highlights, the 1000-nit white endpoint, scene-gamut overflow, and
peak-dependent display reconstruction. `JPEG XL gain-map raster round trip`
additionally checks actual encoded base and alternate transfer signaling,
HLG intensity target, bundle direction,
map component counts, reconstruction accuracy and straight alpha in each
profile. The catalog and worker protocol suites cover the new capability,
versions 14 and 15, downgrade rejection, sequence rejection, format restrictions and
composition with HLG render recipe version 4. Native codec and worker tests
require the complete development/runtime toolchain and are not replaced by
the standalone reference tests.

### Priority 2 rendition-pair and AVIF qualification

The native HDR reference tests exercise both reconstruction endpoints of
independent SDR/HDR RGB pairs, all three base transfers, negative gains,
black-to-bright transitions and invalid samples. The JPEG XL native codec
fixture checks original base color signaling, reopened HDR pixels and rejection
of swapped invalid SDR input. It requires the matched libjxl bundle interface.
The sequence metadata fixture checks ordinary AVIF PQ/HLG encodes and verifies
that disabled content-light export fails before writing; the explicitly enabled
configuration must additionally pass nonzero CLL read-back checks. Run the
complete Meson, worker, security, ABI/GIR, packaging and formatter suites before
shipping.

### Post-Codex regression rerun

Run the full build and existing qualification suite without disabling any
features or changing the public ABI baseline. In particular, rerun the
`Headless Core API`, `Decoder selection and composited APNG frames`,
`Installed encoder catalog and option validation`, `HDR display and ISO
gain-map references`, `JPEG XL gain-map raster round trip`, and `PQ and HLG
sequence static metadata round trip` targets. The headless test now exercises
all three independent rendition base transfers through the public export API.
The sequence target also tests staged SDR, PQ, and HLG JPEG XL output with exact
sample and timeline read-back. The enabled AVIF sequence profile now requires a successful content-light
configuration probe and full PQ/HLG 10/12-bit round trips. The external library
patch and dependency instructions are in `debian/dependencies/libavif`. Preserve the
original 293-symbol Core ABI expectation and run installed consumer checks
before reporting release qualification.

### Post-Codex still-format variants

The `test-still-variants` native target exercises transparent PSD/PSB merged
previews, legacy ICNS entries and masks, BC1/BC3 DDS framing, KTX2 zlib
round trips and bounded malformed-data rejection, and JP2 codestream extraction.
The cross-format and catalog integration targets cover the added public
format/options. Run all targets with the full dependency profile; see the
Priority 2 verification report for the distinction between standalone
checks and unexecuted integration qualification.

### Compressed texture and JPEG 2000 icon regression cases

The native still-variant suite also exercises BC1/BC2/BC3 still and DX10 array
framing, distinct odd-sized layers and alpha, lossless JPEG 2000-backed ICNS
RGBA8 output, Zstandard still and streamed array round trips, invalid layer
indices, truncated inputs and exact stream completion. Public catalog,
cross-format and Core integration cases exercise the added options. The
standalone native suite passed; full Vala/worker qualification was not run
in the current environment.

The still-variant native test covers 1-, 4-, and 8-bit exact BMP and ICO
palettes, binary icon masks, palette overflow, and KTX 1 BC1/BC2/BC3 still and
array round trips with independent header and malformed-length checks. The
public encoder catalog, still export and collection integration tests also
exercise the new worker modes.

The `test-bmp-rle` target independently checks encoded and absolute packet
forms, alternating nibbles, word padding, long runs, and invalid indices.
The `test-ktx2-block-layout` target independently supplies known BC blocks,
checks the descriptor and level alignment, and verifies selected pixels and
malformed framing. The full `test-still-variants` target additionally exercises
actual backend RLE4/RLE8 and KTX2 BC still/array round trips. Public still,
collection and encoder catalog tests cover the new negotiated options.

The `BC4 and BC5 still and array round trips` unit target checks all six
container/profile combinations, partial blocks, independent endpoint vectors,
invalid channels, layer bounds and truncation. The `TIFF compression selection
and lossless samples` target verifies exact decoded 8/16/32-bit sample rows and
compression tags for each configured lossless mode. The existing catalog,
cross-format and Core integration targets exercise the new public selections.

The `Texture mip chains, cubemaps and signed data blocks` unit target
checks signed endpoints, interpolation, descriptor framing, RGBA8 cube and
mip geometry, page order, truncation and invalid indices. The `Texture
layout collection assembly` target exercises the production staged PNG
collection transaction, verifies each decoded surface and rejects invalid
geometry without leaving output. The existing unsigned BC and KTX2 block
framing targets remain registered.

The extended `Texture layout collection assembly` test exercises 72 real
PNG-staged combinations of DDS/KTX/KTX2, cube/mip/combined layouts, and
RGBA8/BC1–BC5 (including signed BC4/BC5). It checks every selected surface
and invalid geometry, truncated records, and lossless rejection. The
`test-icns-indexed` target checks the fixed Macintosh palettes and all eight
indexed icon size/depth combinations with alpha, invalid colors, and
truncated directory data. See the latest verification report for executed
and unexecuted checks.

The generated mipmap and raster sample-layout tests exercise DDS/KTX/KTX2
odd-sized and one-pixel dimensions, alpha-weighted linear-light filtering,
exact base samples, RGB555 and V4 BGRA BMP, and grayscale/gray-alpha PAM
headers and samples at 8/16-bit precision. The public catalog and cross-format
export tests cover the new selectors and capability flags.

### Explicit sample precision and generated compressed mipmaps

`test-precision-layouts` uses OpenJPEG and libtiff to reopen output and compare
component depth, exact integer samples, alpha, plane organization, tile edges
and invalid inputs. Version 0.1.40 replaces the retired generated mipmap test with
`test-texture-mip-decoding`, which checks fixed source mip surfaces across DDS,
KTX and KTX2, including all seven BC profiles and out-of-range page rejection.
The catalog and protocol regressions check rejection of retired geometry
selectors. The generated BC3 authoring path is no longer present.

The existing native texture collection suite now exercises 96 layout/profile
combinations, including 24 single-level cube arrays. It additionally tests 28
KTX2 BC/supercompression still/array combinations, checking decoded block bytes
with independent zlib/Zstandard calls, layer selection and malformed input.
The existing precision-layout suite adds four float TIFF combinations with
exact decoded samples, partial tiles, negative values, highlights and invalid
sample rejection. Public integration tests cover the capability catalog,
BC-supercompressed KTX2 still export and linear HDR TIFF planar/tiled export.
These public integration cases require the complete native worker build.


### Irreversible precision and explicit TIFF collection layouts

`test-precision-layouts` exercises reversible and irreversible JP2/J2K
precision, checks the actual wavelet transform and sample precision, and
compares decoded error against a smooth opaque fixture. It also verifies
synthetic opaque alpha for float gray TIFF and rejects non-neutral and
nonfinite input. `test-tiff-layout-collection` exercises production IAS1
assembly for four explicit TIFF layouts at three precisions, verifying both
pages' samples, layout tags and ICC byte retention, including odd tile edges.
The full native `test-imaging` gray TIFF regression separately exercises
real generated ICC interpretation through the Vips adapter.

The advanced native texture suite tests 15 DDS/KTX/KTX2 profiles, every
finite binary16 encoding, malformed payloads, and independent two-level,
two-layer fixtures. The separate HDR ASTC test target requires actual
astcenc and covers all 14 footprints. Both targets, along with the previous
12 native parity targets, are mandatory in the release inventory. Public
worker round trips and catalog checks require the full build.


The advanced native suite also covers 4,608 deterministic BPTC blocks across
all 36 BC6H signed/unsigned and BC7 mode profiles. The checked-in reference
hashes are generated from an independent Mesa software OpenGL decoder;
BC6H compares exact binary32 sample bits and BC7 compares decoded bytes.
The collection matrix checks five sample profiles, three containers and
seven explicit geometries (105 combinations), including decoded sample checks,
page selection and invalid geometry/record rejection. The public catalog
and core API tests cover the added capability flags and staged collection
paths. They must be run with the full native worker build.

### Specialist-codec qualification

`Specialist JPEG, Basis and OpenEXR layouts` is a mandatory native regression
registration. It exercises the production predictive JPEG adapter at 8, 12,
and 16 bits, 12-bit DCT, Basis ETC1S/UASTC/UASTC-Zstandard stills, tiled/gray/
source-window EXR, exact grayscale PFM and four direct HDR TIFF layout modes.
The existing advanced texture suite checks all five locally testable advanced
formats across three containers for generated levels as well as the prior
BPTC corpus and explicit collections. The legacy texture collection suite now
includes mipmapped 2D and cube arrays. Catalog tests cover the new public
selectors and reject invalid predictive combinations. Run the entire configured
Meson suite, installed consumers, ABI/GIR and package qualification against the
actual source, rather than treating previous build-closure artifacts as new
results. Missing new codec dependencies must fail configuration.

The advanced texture suite additionally compares balanced BPTC encoding against
original fixed-mode encoders in DDS, KTX and KTX2 and verifies big-endian KTX1
float samples. The expanded ASTC test exercises raw HDR and sRGB and both
explicit LDR container profiles at every standardized 2D footprint. OpenEXR
unit cases exercise named integer-channel and overscan preservation and read
back generated mip/rip levels with the independent OpenEXR API. These latter
cases require the full required library development environment; consult the
latest verification report for the locally executed checks.

The parity-closure regression additions cover linear BC7 still, generated
mip and mipmapped cube-array profiles, explicit mode-4 selection, KTX1
horizontal orientation and channel mapping, DDS/KTX2 alpha association,
and KTX2 zero mip-count input. Native OpenEXR and worker integration cases
exercise new named FLOAT channels, invalid names and mismatched page counts;
these latter cases require Codex's complete development environment. The
fixture `named-planes.tiff` is a generated four-page grayscale TIFF.

### Priority 3 colorimetric qualification

`HDR ICC colorimetric LUT and ICC.2 contracts` checks a sampled PQ LUT,
separate color and alpha code maxima, D50 XYZ reference-white normalization,
ICC.2 matrix and floating CLUT pipelines, and malformed or unsupported tags.
The HDR reference suite exercises peak-derived HLG gamma. Sequence tests check
APNG forward-range metadata, native AVIF decoded content-light fields and
PQ/HLG 10/12-bit sequence readback. Run the complete installed release suite
with the required patched libavif and iccDEV development/runtime packages.

### Priority 3 continuation regression coverage

The PNG gain-map suite includes independent SDR/HDR pairs with all three base
transfers and malformed pair rejection. ICC MPE tests validate both branches,
selection cases, nested calls, resource budgets, explicit reversible
connections and spectral projections. The CMM execution suite includes
conditional and nested calculator fixtures. The HEIF sample-description
suite independently exercises 32-bit and 64-bit chunk offsets, distinct
mastering/content-light fields and unchanged media/timing. The native HDR
sequence suite and public integration tests must also pass actual libheif
encode/decode and PNG pair worker round trips in the full profile.


### Extended spectral, LUT gain-map and item measurement regressions

The existing HDR representation suite checks quantization-aware light
measurement for PQ and HLG at 10, 12 and 16 bits. The ICC MPE suite checks a
three-to-four-to-three spectral chain with offsets and invalid channel
continuity. The ICC transform suite includes independent PNG gain-map
carriers with PQ and SDR relative-colorimetric LUTs and rejected ambiguous
or nonrelative profiles. Its full CMM execution requires the configured
LittleCMS and iccDEV dependencies. The HEIF HDR metadata suite now includes
actual two-item HEIF/AVIF PQ/HLG collection encode/decode checks for distinct
mastering, black-item omission, measured content light and stale metadata
rejection. Public integration additionally checks per-item AVIF measurement
and the worker capability catalog. No existing regression target is removed.

### Priority 3 regression closure

The ICC.2 matrix/CLUT, curve, calculator, spectral and rectangular nonlinear
execution tests are independently registered, so an initialization failure
in one group does not prevent the remaining groups from running. The native
MPE suite additionally verifies channel-changing nonlinear spectral suffixes
and rejects malformed continuity and excessive resource use. The worker
protocol regression accepts valid PNG, HEIF and AVIF sequence mastering
retention and checks that invalid selections are still rejected. Native
HEIF sequence tests explicitly select the HEIF decoder. The deterministic
`hdr-light-pages.tiff` collection replaces an ambiguous gradient comparison
with independent ST 2084 references for both peak and frame-average light
levels. The reference native measurement test asserts 11 and 108 nits on the
10-bit PQ grid. Full CMM and public worker execution require the complete
configured build.


### Cross-carrier independent renditions and extended ICC regressions

The existing native imaging target exercises independently supplied SDR/HDR
pairs in JPEG Ultra HDR, HEIF and AVIF, checking both decoded renditions and
transparency rejection. Core API tests check case-insensitive carrier selection,
readback and unsupported transfer/extension rejection. The ICC.1 execution
target additionally assembles independent JPEG XL LUT-based gain-map bundles.
The bounded ICC MPE target checks rectangular nested calculators and dense
same/different-grid dense bispectral projection including off-diagonal
fluorescence, invalid channel counts and invalid spectral white data. The standalone HDR reference
target checks Ultra HDR raw-pair conversion, bounds and alpha rejection.
Full codec and CMM execution remains part of the required full-profile suite.


### Sparse fluorescence, calculator environments and explicit pair primaries

The standalone MPE target covers terminal sparse matrix LUTs with all four
storage encodings (UInt8, UInt16, Float16 and Float32), distinct incident and
outgoing wavelength ranges, compact row offsets and malformed columns. It
also validates packed rectangular CLUTs, explicit immutable environment
values, undefined flags, reserved signatures and branch-length rewriting.
The independently registered `HDR ICC.2 calculator environment execution`
target checks a bound application value through the actual CMM. Worker
protocol tests verify versions 16 and 17 without weakening earlier checks.
The HDR reference target checks both gain-map endpoints in explicit Display
P3 and Rec.2020 spaces, including negative working RGB channels and invalid
HLG primaries. PNG and Core API round trips check the widened carrier
contract. Full CMM and carrier execution still require the configured
native libraries and the worker sandbox.


The material-link suite separately validates composition and actual iccDEV
execution. It tests named channel reordering, all four default encodings,
subset flags, malformed names, invalid white points and immutable configuration.
The PNG gain-map regression and public Core API test use the independent
`custom-rgb-gamma.icc` fixture. Worker protocol tests reject conflicting and
downgraded ICC envelopes 18/19. JPEG XL sequence tests check native luminance
metadata in addition to their existing pixel and timing contracts.


### Custom HDR ICC and OpenEXR reference white

The mandatory native custom ICC endpoint test covers SDR, PQ and HLG bases,
quantized signed gain ratios, invalid profiles and samples. Independent
LittleCMS-generated ICC fixtures exercise native PNG/JPEG XL carrier round
trips and the public worker API, including capability and envelope checks.
The OpenEXR suite checks authored reference-white attributes, decoded RGB
calibration, unchanged alpha and per-part metadata preservation. Full
codec, worker, installed ABI and package qualification remains required.

### Reversible LUTs and five-carrier wide-gamut rendition pairs

The `Reversible ICC.1 LUT gain-map authoring` unit target exercises separate
relative-colorimetric input and inverse LUT fixtures for SDR, PQ and HLG.
It checks actual PNG/JPEG XL carrier reconstruction, input profile identity,
missing inverse and unspecified-primary rejection. The HDR reference suite
checks selected P3/Rec.2020 sample preparation outside the sRGB gamut, and
the native imaging suite checks both decoded Ultra HDR renditions. Worker
protocol and public integration tests exercise all three conventional RGB
gamuts for JPEG, HEIF and AVIF. The existing full release inventory includes
this additional target; dependency-reduced arithmetic checks are not a
substitute for the full codec/CMM qualification.


### Native material devices and conventional-primary HDR LUTs

The material composition and MPE validation suites exercise Gray, CMYK and
standardized multi-ink identification profiles (including 3-channel non-RGB
and 32-channel extended devices), device-width continuity, named channels
and defaults, and dense and terminal sparse spectral projection. The
standalone material suite also exercises actual libtiff reads of original
8/16-bit multi-ink classic TIFF and BigTIFF pages, both byte orders, separate
planes, tiled/stripped layouts and explicitly declared straight alpha. It
checks every sample, exact profile bytes, page count and orientation, and
rejects associated alpha and out-of-budget device signatures. The material CMM target
also checks original 8/16-bit TIFF raster samples, separate alpha, CMYK black
channel contribution, multi-ink final-colorant contribution and
XYZ-to-working-RGB conversion. The mandatory
`Conventional CICP primaries retain HDR ICC LUT processing` target exercises
native TIFF annotation and lazy pixel conversion, using a conventional-primary
PQ ICC with a deliberately distinct relative-colorimetric LUT and rejecting a
perceptual-only profile. Standalone structural tests do not qualify the
iccDEV/libvips integration; those targets must run in the complete build.

## Image-control scope regression

The RenderOptions unit suite covers all 18 legacy adjustment properties,
including direct validation, serialized recipe rejection, copy preservation,
and neutral geometry-only recipes. The lossless JPEG integration suite also
checks that ordinary export and preview reject a removed photographic effect
without publishing a file. The GTK crop integration and recipe benchmark now
exercise sampling and geometry rather than creative adjustments. Existing
HDR, ICC, crop, and conversion tests remain mandatory.

### Crop and geometry fidelity

```sh
meson test -C build "Original-resolution crop and geometry fidelity" "Decoder selection and composited APNG frames" "Glycin frame layouts and resampling" --print-errorlogs
```

The focused integration test uses eight independently encoded orientation fixtures,
a 16-bit PNG and HDR PNG with deliberately tiny previews, TIFF export, and a
translucent HDR rotation pattern. The decoder-selection regression tests selected
fallback previews with rotation and mirroring. The Glycin unit suite compares
file-backed selected-crop bytes to direct conversion and rejects invalid geometry.
See [Priority 6 verification](verification/verification-priority6-crop-geometry.md)
for the current execution status.


### Priority 7: bounded large-image and animation navigation

`Bounded APNG container timing` compiles the production timing scanner with
zlib. It checks default-image and poster layouts, exact duration conversion,
count mismatches, malformed CRCs, zero delays, out-of-bounds rectangles, sequence
numbers, truncated input and empty poster data. Existing decoder selection
integration covers native APNG, JPEG XL, AVIF and HEIF duration tables against
decoded manifests, independent returned timing arrays, exact-edge cache reuse,
HDR frame pixels and selected-frame export. Core API integration verifies
source-stamped adjacent preload overlap and existing cancellation behavior.
The private routing test rejects unknown or fallback timing routes. Run the
existing GTK lifecycle and matched performance suites for end-to-end animation
and memory qualification. See [Priority 7 verification](verification/verification-priority7-performance.md).


### Stabilization Priority 5: target-gamut SDR presentation

The existing native HDR presentation reference suite checks luminance,
wide-gamut chroma, alpha, all retained tone modes, HLG SDR transport,
cancellation and invalid descriptions. The policy, floating-point GDK texture
and tile integration suites exercise distinct tone-mapped encodings and
preview/tile agreement. The existing platform preflight Python suite checks
the deterministic display-patch generator, PNG CRCs, tags and reference samples.
No new mandatory test registration or runtime dependency is required.
Generate physical qualification reference patches and follow the measurement
procedure in [HDR presentation](hdr-presentation.md#physical-display-procedure).
A full target-toolchain run and measured hardware results are still required.


## Stabilization Priority 6 — presentation hot path

The existing native HDR presentation suite includes exact scalar parity for
normal, boundary and extreme finite inputs. Headless API tests exercise
reselection of a native page, precancellation and changed-source rejection.
The performance suite includes `benchmark-presentation` (all nine encodings
and all three wide-gamut tone placements), with output fingerprints and raw
timing samples. See the [Priority 6 performance report](verification/verification-stabilization-priority6.md)
for the dependency-free paired build procedure. Native microbenchmarks do not
replace the complete matched application benchmark or physical GPU evidence.

## Final publication evidence

The mandatory `Final publication evidence policy` suite exercises substituted
source files and modes, omitted test results, package archive substitution,
placeholder maintainer identities, and mismatched target evidence. These
synthetic unit tests validate the policy, not actual production artifacts or
hardware. Follow [release readiness](RELEASE.md) for the final gate.

### Priority 4 viewer regression coverage

The existing GTK viewer integration test covers stream ownership, encoded byte
loading, opened-document loading, invalid page selection, cancellation before
page publication, and typed playback state. The existing X11 input test checks
public coordinate round trips at both configured device scales, under zoom,
pan, all quarter turns and mirror combinations, without another test window.
Tile coverage continues to exercise the shared viewport transform, including
outer crop rotation. These checks require the target GTK build and test runner;
source-level checks are not a substitute for execution.


## Production candidate checks (0.1.9)

Run the release-policy unit tests and source-documentation check without native
build dependencies:

```sh
python3 -m unittest discover -s tests/release -p 'test_*.py'
python3 tests/release/check_source_docs.py
```

These checks include negative cases for incomplete release and application
evidence. They do not compile or run the native code. On the provisioned
release runner, follow [release readiness](RELEASE.md). The installed consumer
runner compiles the public typed Core tests, canvas rendering test and C widget
input test against installed VAPI and headers. The Vala and C canvas tests run
at scales 1 and 2. The shared installed HDR crop/frame workflow also exercises
snapshot export and explicit SDR conversion. The protected package gate runs
these installed checks in both clean installation cycles.

For publication, [target qualification](target-qualification.md) additionally
requires actual Paintbrush use and physical stylus observations; mocked input
or policy tests do not satisfy this requirement.
