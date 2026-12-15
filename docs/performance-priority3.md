# Optimisation Priority 3 — Bounded HDR conversion reuse

## Scope and baseline

Baseline: qualified Majoris Image 0.1.39, GitHub commit
`21cadea799dc7a527190d63210353c0294fbe8dc`. Priority 1 found repeated GDK
wrapper allocations in `download_strip`, while the live linear strip was
bounded to 1 MiB. Priority 2 improved the scalar tone mapper and preserved
exact output. This priority removes redundant conversion-path allocation and
setup without changing the scalar algorithm, colour policy, source and output
precision, image dimensions, worker, IPC, sandbox, preparation admission or
public interfaces. Engineering Standards v1.8 §16.3 applies.

## Implementation

Only `src/gtk/texture-color.c` changes production behavior.

- Borrow the immutable source rows directly **only** for straight
  `GDK_MEMORY_R32G32B32A32_FLOAT`, aligned float storage, the already-validated
  tight stride and length, and a source color state that compares equal to
  `gdk_color_state_get_srgb_linear()` using `gdk_color_state_equal`. Equality
  may conservatively return false; that keeps the GDK path. No inference from
  HDR, CICP numbers or bit depth alone bypasses conversion.
- For all other accepted layouts and color states, use one fallibly allocated
  tightly packed float scratch buffer, one memory texture builder and one
  downloader for the entire preparation. The scratch is bounded to 1 MiB and
  private to that preparation. The builder's fixed geometry/format/stride and
  source color state, and the downloader's format and destination color state,
  are configured once. Each strip updates height/bytes and the source texture.
- Use `gdk_texture_downloader_download_into` to fill the reusable buffer. For
  single-strip converted images, keep the converted rows for the second pass.
  For larger converted images, convert each strip again in the second pass;
  never cache the entire converted image.
- Keep the global visible-peak pass, mapping pass, row/strip cancellation,
  first-mapped-strip test checkpoint and 16-bit straight-alpha SDR result.
  Preserve all previous input geometry and byte limits. One cleanup path
  releases the downloader, builder, scratch and any unpublished output on
  success, cancellation or allocation/construction failure. The result owns
  its output through `GBytes`; it never refers to the reusable scratch.
- Keep all Priority 1 profile stages and payload contracts. The two strip
  samples now report logical linear row bytes, which may be borrowed source
  bytes rather than a new allocation. The `fallback-ready` sample follows
  temporary resource cleanup.

The minimum GTK requirement remains 4.18. The public APIs used here were
introduced in 4.10 (`download_into`, `set_texture`) or 4.16 (color-state
comparison and memory texture builder). Reviewed the exact GTK 4.18.6 sources:

- [Downloader](https://github.com/GNOME/gtk/blob/4.18.6/gdk/gdktexturedownloader.c):
  `set_texture` only replaces the texture reference. For actual conversions,
  `download_bytes` and `download_into` both use `gdk_texture_do_download` with
  the selected format, color state and tight destination stride. In the
  exact-format/exact-color memory texture case, the old `download_bytes`
  returns shared source bytes rather than allocating a conversion buffer.
- [Memory texture](https://github.com/GNOME/gtk/blob/4.18.6/gdk/gdkmemorytexture.c):
  storage sanitization preserves sample bytes; `gdk_memory_texture_download`
  uses GDK's memory conversion, not a new Majoris color implementation.
- [Builder](https://github.com/GNOME/gtk/blob/4.18.6/gdk/gdkmemorytexturebuilder.c):
  setting bytes takes a reference and builds use current validated properties.
- [Color state](https://github.com/GNOME/gtk/blob/4.18.6/gdk/gdkcolorstate.c):
  CICP construction resolves matching standard states; the candidate still
  requires the actual resulting GDK equality check.

### Structural allocation reduction

For a 4096 x 4096 image there are 256 strips per pass (16 rows per strip).
The following counts describe explicit calls in Majoris Image, not all GTK,
GLib, allocator or driver allocations. They are not elapsed-time benchmarks.

| Workload | Resource | Before | After |
| --- | --- | ---: | ---: |
| Aligned exact linear-sRGB RGBA32F | Builder objects | 512 | 0 |
| Same | Downloader objects | 512 | 0 |
| Same | Strip textures and byte slices (each) | 512 | 0 |
| Same | Actual GDK color conversions | 0 | 0 |
| Same | Explicit allocated conversion buffers | 0 | 0 |
| Converted maximum image | Builder objects | 512 | 1 |
| Same | Downloader objects | 512 | 1 |
| Same | Strip textures and byte slices (each) | 512 | 512 |
| Same | GDK conversion calls | 512 | 512 |
| Same, conversion needed | Caller-visible conversion-buffer allocations | 512 | 1 |
| Converted image fitting one strip | Conversion calls | 2 | 1 |
| Same | Builder/downloader objects (each) | 2 | 1 |

These are source-level reductions. The direct case already benefited from
GDK's zero-copy download-bytes behavior; its improvement is removing wrapper
churn, not eliminating 512 expensive color transforms or saving another full
image allocation. The native and SDR payloads remain 256 and 128 MiB at maximum
float size. The explicit conversion scratch peak remains bounded to 1 MiB
per conversion, not a claimed reduction in whole-process RSS. GDK may still
allocate internal working memory and (for misalignment) sanitized strip copies.
The two-slot limit is unchanged. The demonstrated GTK/Mesa first-paint
retention is intentionally outside this priority.

## Regression coverage

The existing `test-image-loading` integration test now compares the actual
async fallback with the former per-strip GDK download path, using the unchanged
Priority 2 scalar implementation on the reference rows. The reference assembles
only small, deterministic test images, not production-sized cached images.
Each output is compared row by row at full 16-bit precision, including alpha;
no tolerance is added. Ten cases (540,197 pixels) exercise:

- aligned and deliberately unaligned linear-sRGB float samples;
- extended linear BT.2020 and Display P3 float samples;
- PQ and HLG 16-bit RGB, and ordinary 8-bit nonlinear sRGB conversion;
- one-pixel/single-strip, multi-strip and odd final strips;
- 8192-wide rows, translucent samples, invisible highlights, negative/out-of-gamut
  samples and late visible highlights.

All existing malformed response, native format, scalar exact-output,
concurrent admission, cancellation, rendering and installed API tests remain
unchanged. No new mandatory Meson test group is necessary: the added cases run
in the existing loading integration group. The optional `fallback-conversions`
mode runs only these cases for focused comparison. It prints actual async task
elapsed microseconds, excluding reference generation and comparison; there is
no nondeterministic timing threshold in the ordinary integration suite.

## Local implementation verification

The four replaced originals were reconstructed from the archived baseline and
checked against the exact GitHub Git blob SHA-1 identities. The original
private header and Priority 2 tone-map source and test hashes also matched.
The original Engineering Standards v1.8 text was not changed. Direct Git clone
remains blocked by DNS. The ZIP is a source overlay; no fixtures or LFS files
are supplied or removed.

Actual local checks:

- 58/58 existing Python offline regression tests (8 documentation, 19
  qualification, 25 fixture and 6 profiling evidence tests) passed on the
  local reference tree, not a rebuilt complete current checkout.
- 100 original offline fixture cases and pixel references verified; 37/37
  represented families. The 119-case qualified corpus is preserved in GitHub,
  not downloaded or requalified here.
- Unchanged exact Priority 2 tone-map tests passed at GCC `-O0`, `-O2`, `-O3`
  and with UBSan; the actual committed tone-map source and test were verified
  by blob identity.
- A temporary local C test-double harness extracted the exact old and new
  strip/preparation functions and linked the real Priority 2 tone mapper. Nine
  deterministic cases including the maximum-size direct path matched complete
  output bytes under the simulated conversion operations. It checked explicit
  builder/downloader/strip counts, scratch-address reuse, allocation-failure,
  cancellation and malformed-stride cleanup. It passed normally and under
  ASan/UBSan with leak detection. This harness is not a GTK implementation or
  color oracle and is not part of the delivered source; its results establish
  control flow and ownership only. Real GTK byte-equivalence is still required.
- Declaration checker: 1,139/1,139 documented in the local reference tree;
  all 59 detected declarations in the four delivered source files documented.
  Forward/reverse patch application and byte equality of all four applied
  replacement files passed; `git diff --check` passed.

No actual GTK4 SDK, Vala or Meson is installed in the local implementation
environment. The new real-GDK test executable could not be compiled or run
here. No end-to-end timing gain, actual GDK allocation count, physical HDR
result, fresh installed ABI result or fresh Debian package result is claimed.

## Target qualification and matched benchmark

On the already qualified Debian 13 environment, use the existing SDK patches.
Build the normal debug and release configurations. Apply the regression-only
changes to a clean baseline worktree as well so both benchmark executables
run the same test code and deterministic inputs. Do not copy the old production
implementation into the candidate. Keep both source revisions identifiable.

```sh
meson compile -C build test-image-loading profile-hdr-memory majoris-image-decode
xvfb-run -a build/tests/test-image-loading tests/fixtures fallback-conversions
xvfb-run -a meson test -C build --print-errorlogs
```

Repeat the isolated conversion cases several times in alternating baseline and
candidate order with matching CPU affinity/build flags. For the allocation
comparison, use Heaptrack on this mode and compare only stacks rooted in the
production `create_sdr_fallback` and `download_strip`, not the test-only
`reference_fallback` or unrelated GTK initialization. For example:

```sh
mkdir -p build/priority3-conversion-trace
xvfb-run -a heaptrack -o build/priority3-conversion-trace/conversions \
  build/tests/test-image-loading tests/fixtures fallback-conversions
```

Reuse Priority 1's existing profiling workload in both builds with the same
renderer, backend, image hashes, compiler flags and sizes; compare medians,
variation, fallback stage timings, allocation stack counts and current/peak
RSS separately. Keep the baseline/candidate raw logs as release artifacts.

```sh
xvfb-run -a python3 -B tests/performance/profile_memory.py \
  --build-dir build --evidence-dir build/priority3-memory
xvfb-run -a python3 -B tests/performance/profile_memory.py \
  --build-dir build --evidence-dir build/priority3-heaptrack \
  --scenario repeat --single-side 2048 --cycles 3 --profiler heaptrack
xvfb-run -a python3 -B tests/release/check_qualification.py \
  --catalog tests/fixtures-qualified/catalog.json \
  --evidence-dir build/priority3-release-evidence
```

Require all 21 mandatory Meson groups, the ten new exact real-GDK comparisons,
138 numerical comparisons, 138 installed presentations, cancellation/admission,
sandbox, installed ABI and Debian packages/autopkgtest to pass. Do not weaken
numerical tolerances, limits or SDK policy. Rerun the original maximum HDR
qualification scenario and record its actual memory/time. Retain any timing
regression or variance in the report; do not infer whole-pipeline improvements
from structural allocation counts. Physical HDR qualification remains a
separate hardware requirement.

If the target shows any genuine numerical difference, correct the GDK download
or reuse contract narrowly, or revert the offending optimization. Do not
change color mathematics or introduce a custom conversion or rendering engine.
Priority 4 remains in-place orientation and is not part of this change.

## Debian 13 qualification results

The target runs used Debian 13 in WSL2 on an AMD Ryzen 7 7700X, with
GCC 14.2.0, GTK 4.18.6 and the qualified codec SDK. The matched baseline
used the Priority 2 production code plus the candidate's regression
tests. The qualified candidate's production Git blob is
`035dd9ec15a3dc2cb7cfd56c3efebd7e52ed51cb` for `texture-color.c`.
Both builds used Meson's default debug (`-O0`) and release
(`-O3`) configurations. The native renderer and fixture settings were
matched within each experiment.

The candidate passed 21/21 mandatory Meson test groups in each
configuration. The ten new cases passed exact 16-bit RGBA comparison
against the former GTK download path in both configurations. The
declaration checker passed with 1,142/1,142 declarations documented.
The one-file production change preserves the Priority 2 tone mapper,
public declarations, fixtures and SDK policy. Source review confirmed
the exact-layout guard, bounded scratch, two-pass global peak handling,
and cleanup of temporary resources.

Both strict release gates passed 138/138 independent numerical
comparisons and 138/138 installed GTK presentations. Strict verification
checked 119 cases across all 37 format families against catalog SHA-256
`790579fcfe4c2a861aad13772f8d3b1f2c2ed6ecbe6758ec50012cd8ac32b6ca`.
The actual worker sandbox, loading cancellation, concurrent admission,
resource limits and installed C, Vala and GIR/typelib consumers passed.

The original strict maximum-size offscreen workload measured 2,783.8 ms
and 1,002,320 KiB peak consumer RSS on Priority 2, versus 2,759.1 ms and
1,001,580 KiB on Priority 3. These are single observations per build.

Debian build dependencies and the binary-package build passed. The
disposable Debian installation passed the installed-consumer gate with
138/138 GTK presentations, and the QEMU `installed-api` autopkgtest
passed. Inspection confirmed the same exported symbol inventory, SONAME
and shared-library dependencies as Priority 2, and the packages excluded
the profiler and benchmark executables.

The isolated conversion runs alternated baseline and candidate on
logical CPU 15. Three processes per build mode ran all ten tests,
including conversion of samples in one strip, on an odd final strip,
and in wide rows. An additional temporary driver reused the same
regression helper and Priority 1 probes for 2048 × 2048 linear BT.2020
float and 31 × 17 PQ 16-bit input. It ran four alternating pairs in each
mode and verified every output byte against the old download path.
Full async timing excludes reference generation and output comparison.
Its process-memory counters include the exact-output test harness.
The very short PQ case is dominated by probe and async overhead in the
instrumented runs. In the isolated case labels, GDK formats 17, 11 and
5 denote straight RGBA float32, uint16 and uint8 respectively.

The existing widget profiler ran five cycles per scenario. Repeat and
replacement used the 4096 × 4096 TIFF with SHA-256
`a0e7240d6406fd63e2f20c00fb9e50a197b40e4574f3bfa34cca8ccf8eab4b64`.
Concurrent loading used two 2048 × 2048 views and TIFF SHA-256
`f29683dfdeaf5c60858c4a059ea6433b8da8a209a74a16d3133f1895aa1f3fda`.
The concurrent stage intervals span the two views from earliest start
to latest finish. The profiler reported `GskGLRenderer` on
`GdkWaylandDisplay`, at scale 1 with a 640 × 480 viewport.

### Heaptrack allocation measurements

Counts below sum allocation calls with `create_sdr_fallback` on the
production stack. They exclude the regression reference and profiling
probe allocations. A single conversion or wrapper construction can
generate multiple allocation calls.

| Workload | Stack scope | Priority 2 | Priority 3 |
| --- | --- | ---: | ---: |
| Ten async regression cases | All production fallback allocators | 600 | 418 |
| Ten async regression cases | Within `download_strip` | 570 | 332 |
| Ten async regression cases | With `gdk_texture_downloader_new` on the stack | 36 | 8 |
| Ten async regression cases | With `gdk_texture_downloader_download_bytes` on the stack | 252 | 0 |
| 2048 × 2048 BT.2020 plus single-strip PQ | All production fallback allocators | 3,358 | 2,586 |
| 2048 × 2048 BT.2020 plus single-strip PQ | Within `download_strip` | 3,352 | 2,566 |
| 2048 × 2048 BT.2020 plus single-strip PQ | With `gdk_texture_downloader_new` on the stack | 130 | 2 |
| Three direct 2048 × 2048 loads | All production fallback allocators | 3,081 | 9 |
| Three direct 2048 × 2048 loads | Within `download_strip` | 3,072 | 0 |
| Three direct 2048 × 2048 loads | With `gdk_texture_downloader_new` on the stack | 384 | 0 |

Heaptrack reported zero bytes outstanding at exit for direct production
fallback stacks. In the mixed conversion trace it reported 24 bytes in
the same internal GTK call chain in each build. The removed direct
allocation calls were predominantly wrapper churn. The nine remaining
calls cover the mapped output, its bytes wrapper and its texture for
each of the three loads. Instrumented peak RSS was 524,784 KiB on the
baseline and 525,120 KiB on the candidate.

### Performance assessment

The release widget profiles measured a 0.9% faster median fallback on
repeat, 0.1% slower on replacement and 1.0% faster with two concurrent
views. Median load-to-paint movements ranged from 0.2% faster to 1.2%
slower, with overlapping ranges in every pair. Peak RSS differed by at
most 668 KiB across the six matched widget profiles. Settled memory
reached comparable plateaus, and both fallbacks overlapped in all
concurrent cycles.

The 2048 × 2048 BT.2020 test measured effectively equal median fallback
time in debug and a 1.1% increase in release, within overlapping ranges.
Eight additional alternating release pairs confirmed two small-input
slowdowns. The 257 × 259 unaligned linear-sRGB case changed from 4.04 to
4.61 ms and the same-size linear BT.2020 case from 3.67 to 4.08 ms.
Those are 0.57 ms and 0.41 ms respectively, or 14.1% and 11.0%.
The isolated 31 × 17 PQ single-strip case changed from 0.11 to 0.09 ms
in the same follow-up. The 1 × 1 debug timing includes first-task
scheduling and had overlapping ranges. The allocation reduction is
established. The matched widget and large conversion measurements
show no material end-to-end regression or measurable RSS benefit.

### Isolated GTK conversion workloads

Debug

| Dimensions, GDK format, CICP and alignment | Median ms before / after | Range ms before / after | Reduction |
| --- | ---: | ---: | ---: |
| 1x1 format 17 CICP 1/8 unaligned 0 | 0.21 / 1.32 | 0.20–1.34 / 0.26–1.43 | -533.2% |
| 257x259 format 17 CICP 1/8 unaligned 0 | 6.40 / 5.92 | 5.44–6.40 / 5.39–6.48 | +7.5% |
| 257x259 format 17 CICP 1/8 unaligned 1 | 5.89 / 6.22 | 5.86–6.02 / 6.12–6.77 | -5.6% |
| 257x259 format 17 CICP 9/8 unaligned 0 | 5.68 / 6.00 | 5.57–5.97 / 5.99–6.36 | -5.6% |
| 257x259 format 17 CICP 12/8 unaligned 0 | 5.55 / 5.57 | 5.51–6.02 / 5.54–5.68 | -0.5% |
| 8192x9 format 17 CICP 9/8 unaligned 0 | 6.49 / 6.28 | 6.27–6.92 / 6.17–6.30 | +3.2% |
| 257x259 format 11 CICP 9/16 unaligned 0 | 10.15 / 10.26 | 10.08–11.00 / 10.23–10.40 | -1.1% |
| 257x259 format 11 CICP 9/18 unaligned 0 | 5.23 / 5.17 | 5.23–5.26 / 5.04–5.19 | +1.1% |
| 31x17 format 11 CICP 9/16 unaligned 0 | 0.14 / 0.15 | 0.13–0.18 / 0.14–0.21 | -10.9% |
| 257x259 format 5 CICP 1/13 unaligned 0 | 5.70 / 5.46 | 5.62–5.80 / 5.46–5.48 | +4.2% |

Release

| Dimensions, GDK format, CICP and alignment | Median ms before / after | Range ms before / after | Reduction |
| --- | ---: | ---: | ---: |
| 1x1 format 17 CICP 1/8 unaligned 0 | 0.19 / 0.17 | 0.15–0.27 / 0.14–0.23 | +11.1% |
| 257x259 format 17 CICP 1/8 unaligned 0 | 4.50 / 4.40 | 4.40–4.59 / 4.39–4.44 | +2.2% |
| 257x259 format 17 CICP 1/8 unaligned 1 | 4.22 / 4.62 | 4.07–4.40 / 4.45–5.08 | -9.4% |
| 257x259 format 17 CICP 9/8 unaligned 0 | 3.80 / 4.15 | 3.60–3.96 / 4.00–5.21 | -9.3% |
| 257x259 format 17 CICP 12/8 unaligned 0 | 3.60 / 3.62 | 3.60–3.62 / 3.59–4.26 | -0.3% |
| 8192x9 format 17 CICP 9/8 unaligned 0 | 4.07 / 4.25 | 4.02–4.07 / 3.99–4.56 | -4.4% |
| 257x259 format 11 CICP 9/16 unaligned 0 | 8.47 / 8.85 | 8.35–8.82 / 8.34–9.03 | -4.4% |
| 257x259 format 11 CICP 9/18 unaligned 0 | 3.56 / 3.60 | 3.55–3.57 / 3.56–3.69 | -0.9% |
| 31x17 format 11 CICP 9/16 unaligned 0 | 0.16 / 0.09 | 0.14–0.17 / 0.07–0.09 | +45.4% |
| 257x259 format 5 CICP 1/13 unaligned 0 | 4.22 / 4.33 | 4.20–4.33 / 4.23–4.56 | -2.5% |

### Additional 2048 × 2048 converted and single-strip runs

Debug

| Workload | Stage | Median ms before / after | Range ms before / after | Reduction |
| --- | --- | ---: | ---: | ---: |
| 2048 × 2048 linear BT.2020 | First fallback pass | 33.39 / 33.30 | 32.42–34.09 / 32.32–34.59 | +0.3% |
| 2048 × 2048 linear BT.2020 | Second fallback pass | 357.15 / 355.98 | 355.47–371.15 / 348.26–365.28 | +0.3% |
| 2048 × 2048 linear BT.2020 | Full fallback | 394.28 / 394.17 | 393.31–409.47 / 384.63–402.94 | +0.0% |
| 2048 × 2048 linear BT.2020 | Async elapsed | 396.38 / 395.82 | 394.81–411.24 / 386.48–404.95 | +0.1% |
| 31 × 17 PQ | First fallback pass | 1.55 / 1.57 | 1.49–1.70 / 1.54–1.67 | -0.8% |
| 31 × 17 PQ | Second fallback pass | 1.13 / 1.14 | 1.09–1.22 / 1.12–1.18 | -0.7% |
| 31 × 17 PQ | Full fallback | 3.85 / 3.83 | 3.65–3.96 / 3.78–3.92 | +0.6% |
| 31 × 17 PQ | Async elapsed | 4.44 / 4.43 | 4.21–4.53 / 4.31–4.45 | +0.2% |

| Process memory after both cases | Baseline range | Candidate range |
| --- | ---: | ---: |
| HWM KiB | 187,632–187,764 | 187,684–187,720 |
| RSS KiB | 25,032–25,100 | 25,020–25,136 |
| glibc mapped bytes | 0–0 | 0–0 |
| glibc arena used bytes | 960,112–963,664 | 959,600–967,184 |

Release

| Workload | Stage | Median ms before / after | Range ms before / after | Reduction |
| --- | --- | ---: | ---: | ---: |
| 2048 × 2048 linear BT.2020 | First fallback pass | 18.40 / 19.27 | 18.01–18.87 / 18.85–19.36 | -4.8% |
| 2048 × 2048 linear BT.2020 | Second fallback pass | 240.79 / 243.25 | 234.26–251.66 / 237.87–250.94 | -1.0% |
| 2048 × 2048 linear BT.2020 | Full fallback | 263.44 / 266.43 | 256.52–275.20 / 261.02–274.46 | -1.1% |
| 2048 × 2048 linear BT.2020 | Async elapsed | 265.18 / 268.30 | 258.42–277.62 / 262.82–276.60 | -1.2% |
| 31 × 17 PQ | First fallback pass | 1.71 / 1.60 | 1.54–1.80 / 1.41–1.89 | +6.7% |
| 31 × 17 PQ | Second fallback pass | 1.12 / 1.12 | 1.04–1.23 / 1.00–1.17 | -0.1% |
| 31 × 17 PQ | Full fallback | 3.95 / 3.89 | 3.66–4.13 / 3.51–4.24 | +1.6% |
| 31 × 17 PQ | Async elapsed | 4.61 / 4.47 | 4.24–4.68 / 4.07–4.81 | +3.1% |

| Process memory after both cases | Baseline range | Candidate range |
| --- | ---: | ---: |
| HWM KiB | 187,624–187,852 | 187,540–187,696 |
| RSS KiB | 24,964–25,188 | 24,940–25,096 |
| glibc mapped bytes | 0–0 | 0–0 |
| glibc arena used bytes | 961,280–966,512 | 960,352–967,536 |

### Existing GTK profile workloads

#### Debug repeat

| Stage | Median ms before / after | Range ms before / after | Reduction |
| --- | ---: | ---: | ---: |
| First fallback pass | 97.55 / 97.77 | 94.75–97.89 / 90.63–99.36 | -0.2% |
| Second fallback pass | 1,413.74 / 1,428.47 | 1,406.56–1,431.99 / 1,417.88–1,452.08 | -1.0% |
| Full fallback | 1,525.77 / 1,540.47 | 1,519.13–1,537.88 / 1,529.98–1,565.70 | -1.0% |
| Ready to paint | 354.12 / 382.26 | 328.48–517.76 / 356.29–485.52 | -7.9% |
| Load to paint | 7,474.16 / 7,502.26 | 7,389.47–7,715.97 / 7,462.25–7,601.28 | -0.4% |

| Memory and concurrency | Baseline | Candidate |
| --- | ---: | ---: |
| Peak RSS KiB | 1,338,276 | 1,337,608 |
| Peak sampled RSS KiB | 1,033,656 | 1,033,200 |
| Settled RSS KiB, five cycles | 638,016 / 640,432 / 640,432 / 640,432 / 640,432 | 637,544 / 639,976 / 639,976 / 639,976 / 639,976 |
| Settled mapped bytes, five cycles | 451,088,384 / 451,088,384 / 451,088,384 / 451,088,384 / 451,088,384 | 451,088,384 / 451,088,384 / 451,088,384 / 451,088,384 / 451,088,384 |
| Settled arena bytes, five cycles | 101,334,096 / 101,326,304 / 101,326,464 / 101,326,800 / 101,327,280 | 101,332,608 / 101,324,896 / 101,324,976 / 101,325,280 / 101,326,080 |
| Destroyed RSS KiB | 637,768 | 637,312 |

#### Debug replace

| Stage | Median ms before / after | Range ms before / after | Reduction |
| --- | ---: | ---: | ---: |
| First fallback pass | 98.13 / 96.64 | 94.11–99.18 / 93.05–98.68 | +1.5% |
| Second fallback pass | 1,418.06 / 1,415.24 | 1,414.47–1,421.81 / 1,410.62–1,440.78 | +0.2% |
| Full fallback | 1,528.77 / 1,530.33 | 1,527.81–1,533.39 / 1,517.02–1,552.89 | -0.1% |
| Ready to paint | 347.80 / 333.43 | 321.24–414.01 / 320.23–432.20 | +4.1% |
| Load to paint | 7,456.80 / 7,476.43 | 7,421.78–7,518.68 / 7,444.25–7,543.90 | -0.3% |

| Memory and concurrency | Baseline | Candidate |
| --- | ---: | ---: |
| Peak RSS KiB | 1,338,072 | 1,338,152 |
| Peak sampled RSS KiB | 1,033,408 | 1,033,468 |
| Settled RSS KiB, five cycles | 1,030,988 / 1,033,408 / 1,033,408 / 1,033,408 / 1,033,408 | 1,031,060 / 1,033,468 / 1,033,468 / 1,033,468 / 1,033,468 |
| Settled mapped bytes, five cycles | 853,749,760 / 853,749,760 / 853,749,760 / 853,749,760 / 853,749,760 | 853,749,760 / 853,749,760 / 853,749,760 / 853,749,760 / 853,749,760 |
| Settled arena bytes, five cycles | 101,335,376 / 101,327,328 / 101,327,216 / 101,327,440 / 101,328,016 | 101,330,704 / 101,322,736 / 101,323,072 / 101,323,488 / 101,323,968 |
| Destroyed RSS KiB | 637,520 | 637,580 |

#### Debug concurrent

| Stage | Median ms before / after | Range ms before / after | Reduction |
| --- | ---: | ---: | ---: |
| First fallback pass | 44.02 / 45.04 | 38.08–50.24 / 35.14–51.23 | -2.3% |
| Second fallback pass | 382.29 / 384.29 | 379.98–421.61 / 369.30–401.96 | -0.5% |
| Full fallback | 425.29 / 430.45 | 417.54–464.98 / 405.44–451.76 | -1.2% |
| Ready to paint | 183.82 / 177.71 | 170.04–270.53 / 176.08–262.09 | +3.3% |
| Load to paint | 2,162.63 / 2,170.14 | 2,156.55–2,252.34 / 2,154.09–2,232.71 | -0.3% |

| Memory and concurrency | Baseline | Candidate |
| --- | ---: | ---: |
| Peak RSS KiB | 767,668 | 767,632 |
| Peak sampled RSS KiB | 616,356 | 616,120 |
| Settled RSS KiB, five cycles | 419,728 / 419,728 / 419,728 / 419,732 / 419,732 | 419,496 / 419,496 / 419,496 / 419,496 / 419,496 |
| Settled mapped bytes, five cycles | 227,401,728 / 227,401,728 / 227,401,728 / 227,401,728 / 227,401,728 | 227,401,728 / 227,401,728 / 227,401,728 / 227,401,728 / 227,401,728 |
| Settled arena bytes, five cycles | 101,304,848 / 101,304,768 / 101,239,296 / 101,305,264 / 101,239,232 | 101,307,072 / 101,241,024 / 101,241,728 / 101,307,504 / 101,241,856 |
| Destroyed RSS KiB | 417,068 | 416,832 |
| Cycles with both fallbacks overlapping | 5/5 | 5/5 |

#### Release repeat

| Stage | Median ms before / after | Range ms before / after | Reduction |
| --- | ---: | ---: | ---: |
| First fallback pass | 36.67 / 37.90 | 33.66–38.17 / 33.25–42.19 | -3.3% |
| Second fallback pass | 1,019.38 / 1,004.73 | 1,003.20–1,024.09 / 983.12–1,029.17 | +1.4% |
| Full fallback | 1,068.26 / 1,058.15 | 1,048.08–1,077.09 / 1,028.15–1,082.48 | +0.9% |
| Ready to paint | 359.16 / 385.29 | 329.42–483.17 / 278.96–493.44 | -7.3% |
| Load to paint | 6,711.42 / 6,723.52 | 6,677.76–6,762.15 / 6,580.28–6,775.17 | -0.2% |

| Memory and concurrency | Baseline | Candidate |
| --- | ---: | ---: |
| Peak RSS KiB | 1,338,200 | 1,338,480 |
| Peak sampled RSS KiB | 1,033,628 | 1,033,796 |
| Settled RSS KiB, five cycles | 637,976 / 640,404 / 640,404 / 640,404 / 640,404 | 638,140 / 640,572 / 640,572 / 640,572 / 640,572 |
| Settled mapped bytes, five cycles | 451,088,384 / 451,088,384 / 451,088,384 / 451,088,384 / 451,088,384 | 451,088,384 / 451,088,384 / 451,088,384 / 451,088,384 / 451,088,384 |
| Settled arena bytes, five cycles | 101,329,584 / 101,328,768 / 101,322,032 / 101,322,192 / 101,322,848 | 101,334,736 / 101,335,968 / 101,334,320 / 101,334,240 / 101,330,944 |
| Destroyed RSS KiB | 637,740 | 637,908 |

#### Release replace

| Stage | Median ms before / after | Range ms before / after | Reduction |
| --- | ---: | ---: | ---: |
| First fallback pass | 37.05 / 36.53 | 33.29–38.23 / 30.44–37.72 | +1.4% |
| Second fallback pass | 1,005.72 / 1,006.36 | 997.14–1,009.85 / 988.14–1,017.38 | -0.1% |
| Full fallback | 1,057.64 / 1,058.33 | 1,042.03–1,061.93 / 1,036.69–1,062.62 | -0.1% |
| Ready to paint | 352.95 / 340.78 | 294.02–453.20 / 314.54–456.18 | +3.4% |
| Load to paint | 6,684.77 / 6,669.24 | 6,667.93–6,763.03 / 6,663.90–6,747.98 | +0.2% |

| Memory and concurrency | Baseline | Candidate |
| --- | ---: | ---: |
| Peak RSS KiB | 1,338,080 | 1,338,368 |
| Peak sampled RSS KiB | 1,033,696 | 1,033,568 |
| Settled RSS KiB, five cycles | 1,031,224 / 1,033,696 / 1,033,696 / 1,033,696 / 1,033,696 | 1,031,140 / 1,033,568 / 1,033,568 / 1,033,568 / 1,033,568 |
| Settled mapped bytes, five cycles | 853,749,760 / 853,749,760 / 853,749,760 / 853,749,760 / 853,749,760 | 853,749,760 / 853,749,760 / 853,749,760 / 853,749,760 / 853,749,760 |
| Settled arena bytes, five cycles | 101,330,928 / 101,333,008 / 101,331,632 / 101,331,328 / 101,327,568 | 101,334,048 / 101,333,152 / 101,326,720 / 101,326,592 / 101,327,008 |
| Destroyed RSS KiB | 637,808 | 637,680 |

#### Release concurrent

| Stage | Median ms before / after | Range ms before / after | Reduction |
| --- | ---: | ---: | ---: |
| First fallback pass | 35.93 / 34.38 | 30.62–39.35 / 23.51–36.48 | +4.3% |
| Second fallback pass | 275.09 / 279.32 | 268.13–314.70 / 269.26–289.02 | -1.5% |
| Full fallback | 313.27 / 310.22 | 290.68–349.42 / 302.64–321.44 | +1.0% |
| Ready to paint | 177.75 / 186.40 | 167.52–285.35 / 176.50–288.82 | -4.9% |
| Load to paint | 1,925.73 / 1,947.96 | 1,923.29–1,995.15 / 1,918.97–2,020.62 | -1.2% |

| Memory and concurrency | Baseline | Candidate |
| --- | ---: | ---: |
| Peak RSS KiB | 768,100 | 768,156 |
| Peak sampled RSS KiB | 616,044 | 616,392 |
| Settled RSS KiB, five cycles | 419,420 / 419,420 / 419,420 / 419,420 / 419,420 | 419,768 / 419,768 / 419,768 / 419,768 / 419,768 |
| Settled mapped bytes, five cycles | 227,401,728 / 227,401,728 / 227,401,728 / 227,401,728 / 227,401,728 | 227,401,728 / 227,401,728 / 227,401,728 / 227,401,728 / 227,401,728 |
| Settled arena bytes, five cycles | 101,212,336 / 101,301,760 / 101,236,736 / 101,237,376 / 101,302,560 | 101,217,520 / 101,219,328 / 101,307,488 / 101,308,096 / 101,242,112 |
| Destroyed RSS KiB | 416,756 | 417,104 |
| Cycles with both fallbacks overlapping | 5/5 | 5/5 |

## Qualification status and retained evidence

Priority 3 passed automated qualification. The candidate preserves exact
output, resource limits, concurrency, the installed ABI and the fixture
corpora. Heaptrack demonstrated fewer allocations on both paths. The
small-input latency trade-offs are recorded above. Physical HDR display
qualification remains a separate hardware check.

The individual conversion runs, follow-up timings, profiler JSON and
logs, Heaptrack traces, Meson test logs and strict evidence are in
`build/priority3/`. The native Debian and QEMU evidence directories are
`build/priority3-debian-installed/` and `build/priority3-autopkgtest/`.
