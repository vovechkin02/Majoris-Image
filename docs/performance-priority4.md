# Optimization Priority 4 — In-place EXIF orientation

## Scope and implementation

Base: `86e5b4726f3a3207fb0b155f19ddfeed08661fff` (Priority 3 qualified in
`93845d6682a4c59a6a3172df76b41e0102b84e7e`). Product version 0.1.39 is
unchanged. Engineering Standards v1.8 §16.3 applies. This priority removes
one full decoded allocation for the three non-transposing orientations.

- Keep the existing private `orient_image()` signature and all decoder call
  sites. Move that one routine to `src/worker/orientation.c` so the actual
  production code can be linked directly into a small native unit test.
- Orientation 1 remains a no-op. Orientation 2 swaps complete pixel tuples
  within each row. Orientation 3 reverses the contiguous tuple sequence.
  Orientation 4 swaps corresponding tuples in opposite rows. Odd centers
  and degenerate rows/columns require no special copies.
- Each swap uses 16 bytes of automatic scratch storage, with no heap
  allocation. The existing validated straight RGBA8, RGBA16 and RGBA32F
  layouts are preserved byte-for-byte. Guard the supported tuple lengths
  before using the scratch buffer. Do not interpret, convert or round samples.
- Orientations 5–8 retain the original out-of-place coordinate mapping,
  dimension exchange, fallible allocation, ownership transfer and status
  on allocation failure. No in-place matrix transposition or new cache.
- No change to the worker protocol, resource limits, sandbox, dependencies,
  public API, HDR tone mapper, output color policy or fixture data. The
  private worker retains its established libc-only conventions.
- Register one focused mandatory Meson group, `EXIF orientation pixel
  fidelity`, and add it to the existing strict required-test inventory (22
  groups total). No changes to the existing regression expectations.
- Keep allocation-contract regression coverage in that same test group: a
  test-only GNU linker malloc wrapper counts successful-path attempts and
  denies allocation for all eight orientations at all three storage depths.
  The test forces assertions on even in a release build with NDEBUG.
  The production worker has no allocator hook or extra dependency.
- Restore the exact already-qualified Priority 2 report from
  `93845d6682a4c59a6a3172df76b41e0102b84e7e` and delete only the two
  obsolete root Priority 2 delivery files. The restored report has Git blob
  `c649314e651436729c78632cd0828fdac1a9f5d8`; no earlier production
  optimization is replaced.

## Earlier implementation verification (retained evidence)

In the first overlay, the four replaced baseline files, unchanged private header, existing raster
unit runner and Engineering Standards document were checked against their
exact GitHub blob SHA-1 identities. No full current checkout was downloaded.
The original 0.1.39 offline reference tree plus previous overlays was used
for the offline checks; it is not the entire post-Codex tree.

- Native test: 384 exact cases (16 dimensions × eight orientations × three
  storage depths), including single pixel, odd/even and degenerate dimensions,
  8192-wide/tall images, arbitrary tuple bytes, unchanged metadata and retained
  pointer identity for orientations 1–4. Invalid orientation and storage
  depth rejected without mutation. The reference computes inverse coordinates
  and compares each complete tuple, not only checksums.
- GCC 14.2 at -O0/-O2/-O3 and Clang -O2, with -Wall -Wextra -Werror: passed.
  GCC ASan/UBSan with leak detection: passed.
- Temporary local driver linked the exact baseline routine under a renamed
  symbol and the candidate. Nine full 4096 × 4096 cases (depths 8, 16, 32;
  orientations 2, 3, 4) matched every output byte, totalling 1,409,286,144
  compared bytes. Temporary GNU linker malloc-denial driver confirmed no
  allocation for 1–4 and transactional STATUS_LIMIT for 5–8; no additional
  framework or runtime fault injection was delivered in the first overlay.
- Existing 58 offline Python regressions passed (8 documentation, 19
  qualification, 25 fixtures, 6 profiling). Declaration documentation passed
  1,146/1,146 on the local reference tree. Existing Priority 2 scalar tests
  passed at GCC -O0/-O2/-O3. The 100 offline fixture cases and their pixel
  references verified; the qualified 119-case corpus remains in GitHub.

## Earlier matched orientation benchmark (retained evidence)

`tests/performance/benchmark-orientation.c` uses a fresh process for each
observation and a 4095 × 4093 RGBA image filled with deterministic opaque
sample bytes. Only the orientation call is timed; input allocation, filling
and checksum are excluded. `getrusage(RUSAGE_SELF)` records process peak RSS
in KiB, not decoder SDK or GTK/GPU memory. FNV-1a is a secondary check;
exact comparisons are performed separately as described above.

Local Debian 13 container, GCC 14.2.0; both variants pinned to logical CPU 2.
Three pairs per configuration, order baseline/candidate, candidate/baseline,
baseline/candidate. The baseline is extracted unchanged from the Git-verified
`decode-worker.c`. All 81 pairs (162 observations) matched checksums. Every
one of the 27 configuration medians improved. The complete raw data is in
[performance-priority4-benchmarks.tsv](performance-priority4-benchmarks.tsv).

| Flags | Channel bits | EXIF | Median before (ms) | Median after (ms) | Time reduction | Median RSS before/after (KiB) |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| -O0 | 8 | 2 | 107.63 | 86.41 | 19.7% | 131,328 / 95,248 |
| -O0 | 8 | 3 | 103.56 | 94.03 | 9.2% | 131,328 / 95,248 |
| -O0 | 8 | 4 | 106.28 | 93.79 | 11.8% | 131,328 / 95,248 |
| -O0 | 16 | 2 | 124.56 | 91.40 | 26.6% | 262,272 / 131,328 |
| -O0 | 16 | 3 | 123.77 | 87.26 | 29.5% | 262,272 / 131,328 |
| -O0 | 16 | 4 | 119.48 | 91.76 | 23.2% | 262,272 / 131,328 |
| -O0 | 32 | 2 | 149.20 | 98.56 | 33.9% | 524,160 / 262,272 |
| -O0 | 32 | 3 | 165.07 | 96.96 | 41.3% | 524,160 / 262,272 |
| -O0 | 32 | 4 | 146.74 | 102.52 | 30.1% | 524,160 / 262,272 |
| -O2 | 8 | 2 | 77.88 | 24.23 | 68.9% | 131,328 / 95,248 |
| -O2 | 8 | 3 | 72.19 | 22.76 | 68.5% | 131,328 / 95,248 |
| -O2 | 8 | 4 | 70.44 | 22.52 | 68.0% | 131,328 / 95,248 |
| -O2 | 16 | 2 | 87.06 | 34.85 | 60.0% | 262,272 / 131,328 |
| -O2 | 16 | 3 | 84.02 | 34.83 | 58.5% | 262,272 / 131,328 |
| -O2 | 16 | 4 | 87.19 | 35.35 | 59.5% | 262,272 / 131,328 |
| -O2 | 32 | 2 | 131.77 | 41.90 | 68.2% | 524,160 / 262,272 |
| -O2 | 32 | 3 | 129.71 | 52.91 | 59.2% | 524,160 / 262,272 |
| -O2 | 32 | 4 | 122.66 | 39.55 | 67.8% | 524,160 / 262,272 |
| -O3 | 8 | 2 | 78.18 | 24.54 | 68.6% | 131,328 / 95,256 |
| -O3 | 8 | 3 | 74.79 | 22.75 | 69.6% | 131,328 / 95,256 |
| -O3 | 8 | 4 | 67.24 | 26.22 | 61.0% | 131,328 / 95,256 |
| -O3 | 16 | 2 | 94.23 | 35.40 | 62.4% | 262,272 / 131,328 |
| -O3 | 16 | 3 | 93.81 | 38.30 | 59.2% | 262,272 / 131,328 |
| -O3 | 16 | 4 | 99.86 | 37.75 | 62.2% | 262,272 / 131,328 |
| -O3 | 32 | 2 | 149.55 | 46.52 | 68.9% | 524,160 / 262,272 |
| -O3 | 32 | 3 | 140.04 | 48.88 | 65.1% | 524,160 / 262,272 |
| -O3 | 32 | 4 | 136.34 | 45.97 | 66.3% | 524,160 / 262,272 |

The 16- and 32-bit benchmarks show approximately half the previous process
peak. The 8-bit candidate measurements have a higher measured RSS floor
than its 64 MiB payload (about 93 MiB); a preliminary shell-run screening
recorded about 64 MiB. The raw final run is retained without adjustment.
These are standalone observations, not guaranteed worker or full-view speedups.
For a 4096 × 4096 image, the eliminated full-buffer allocation is exactly
64, 128 or 256 MiB for 8-, 16- or 32-bit channels, respectively. The existing
allocation for dimension-changing orientations remains unchanged. No claim
is made about reducing Priority 1's GTK/Mesa memory retention.

## Closure recheck

The follow-up overlay independently retrieved the exact four changed existing
source/build/qualification files from the current GitHub revision, plus the
unchanged private header, project build file,
qualification regression, engineering standards, prior reports, and obsolete
delivery metadata. Local bytes matched each retrieved Git blob SHA-1.
The first overlay's patch applied cleanly; the production orientation routine
is unchanged from that overlay. Engineering Standards v1.8 was reapplied
without introducing new production architecture, format behavior, or a test framework.

| Verification | Recheck result |
| --- | --- |
| Direct native unit at GCC 14.2.0, -O0/-O2/-O3, -DNDEBUG, -Wall -Wextra -Werror | Passed at all three levels: 384 byte-exact mapping/metadata/allocation-count cases, 24 explicit allocator-denial cases, and invalid orientation/depth/empty geometry/null pixel checks. |
| ASan + UBSan | Passed with leak detection disabled. LeakSanitizer itself was unavailable under the container's ptrace environment; leak checking is not claimed for this run. |
| Exact original implementation comparison | Passed all nine 4096 × 4096 orientations 2–4 at depths 8/16/32, comparing 1,409,286,144 bytes using memcmp, not just checksums. |
| Offline declaration coverage | 1,151/1,151 documented. |
| Offline documentation, qualification, fixture tests | 8/8 + 19/19 + 25/25 passed. |
| Previous memory-profile tests | 4/6 passed; two could not execute their fixture/runner workloads because the existing Python dependency tifffile is absent. No tests were changed or disabled to make them pass. |
| Offline fixture integrity | All 100 bundled cases and their exact pixel references verified, covering 37/37 format families. |
| Existing Priority 2 scalar test | Passed at -O2. |
| Complete Meson worker/GTK, strict 119-case corpus, ABI/GIR and packaging | Not run; the full current checkout, qualified codec/GTK SDK and Meson/Vala are unavailable. |

The native suite uses the production orientation translation unit linked with
`-Wl,--wrap=malloc` only for the test. Reproduce the release-assertion check
without the codec SDK:

```sh
cc -std=gnu11 -O2 -DNDEBUG -Wall -Wextra -Werror -Isrc/worker \
  tests/unit/test-orientation.c src/worker/orientation.c \
  -Wl,--wrap=malloc -o /tmp/test-orientation
/tmp/test-orientation
```

A second matched benchmark used the same 4095 × 4093 opaque byte workload
with GCC 14.2.0 on x86-64 Debian 13, -O2 and CPU 0. All 27 pairs
(54 observations) matched checksums. The raw observations are in
[performance-priority4-recheck.tsv](performance-priority4-recheck.tsv).

| Channel bits | EXIF | Median before (ms) | Median after (ms) | Time reduction | Median RSS before/after (KiB) |
| ---: | ---: | ---: | ---: | ---: | ---: |
| 8 | 2 | 80.33 | 25.30 | 68.5% | 131,328 / 65,920 |
| 8 | 3 | 71.00 | 23.57 | 66.8% | 131,328 / 65,920 |
| 8 | 4 | 71.33 | 23.50 | 67.1% | 131,328 / 65,920 |
| 16 | 2 | 102.86 | 33.85 | 67.1% | 262,272 / 131,328 |
| 16 | 3 | 86.75 | 38.74 | 55.3% | 262,272 / 131,328 |
| 16 | 4 | 104.39 | 37.65 | 63.9% | 262,272 / 131,328 |
| 32 | 2 | 183.23 | 47.26 | 74.2% | 524,160 / 262,272 |
| 32 | 3 | 166.99 | 47.39 | 71.6% | 524,160 / 262,272 |
| 32 | 4 | 195.88 | 66.02 | 66.3% | 524,160 / 262,272 |

All nine recheck configurations improved median standalone elapsed time;
process peak RSS was approximately halved at all three depths.
These are isolated routine observations, not complete decoding or rendering
performance measurements.

## Target reproduction and closure

Use the qualified Debian 13 SDK environment and preserve the existing
fixture and LFS corpora. The baseline function can be extracted with:

```sh
mkdir -p build/orientation-bench
git show 86e5b4726f3a3207fb0b155f19ddfeed08661fff:src/worker/decode-worker.c \
  > build/orientation-bench/baseline-worker.c
{
  printf '#include "decode-private.h"\n#include <stdlib.h>\n#include <string.h>\n'
  sed -n '/^\/\*\* Applies the eight standard EXIF\/TIFF orientations/,/^\/\*\* Extracts orientation/{ /^\/\*\* Extracts orientation/d; p; }' \
    build/orientation-bench/baseline-worker.c
} > build/orientation-bench/baseline.c
for opt in 0 2 3; do
  cc -std=gnu11 -O"$opt" -Wall -Wextra -Werror -Isrc/worker \
    tests/performance/benchmark-orientation.c build/orientation-bench/baseline.c \
    -o "build/orientation-bench/baseline-O$opt"
  cc -std=gnu11 -O"$opt" -Wall -Wextra -Werror -Isrc/worker \
    tests/performance/benchmark-orientation.c src/worker/orientation.c \
    -o "build/orientation-bench/candidate-O$opt"
done
```

Run each executable with depth `8`, `16` or `32` and orientation `2`, `3`
or `4`; pin to the same quiet CPU, alternate order and retain multiple raw
observations per configuration. Output fields: depth, orientation, elapsed
ms, peak RSS KiB, checksum. Verify matching checksums and exact unit results.

Build both debug and release configurations (using the established SDK setup).
Run the direct native test and all mandatory groups:

```sh
for mode in debug release; do
    prefix="$(realpath -m "build/priority4-$mode-install")"
    meson setup "build/priority4-$mode" --buildtype="$mode" \
        --prefix="$prefix" --libdir=lib --libexecdir=libexec
    meson compile -C "build/priority4-$mode"
    meson test -C "build/priority4-$mode" 'EXIF orientation pixel fidelity' --print-errorlogs
    xvfb-run -a meson test -C "build/priority4-$mode" --print-errorlogs
    meson install -C "build/priority4-$mode" --no-rebuild
    xvfb-run -a python3 -B tests/release/check_qualification.py \
        --installed-prefix "$prefix" --libdir lib \
        --catalog tests/fixtures-qualified/catalog.json \
        --evidence-dir "build/priority4-$mode-installed-evidence"
done
xvfb-run -a python3 -B tests/release/check_qualification.py \
    --catalog tests/fixtures-qualified/catalog.json \
    --evidence-dir build/priority4-strict-evidence
```

The final strict gate creates its own default debug build; running it again
from a release directory would not qualify release code. The explicit
release build, test and installed-only strict run above cover the optimized
installed worker and consumers. Validate the exact registration/result
inventories in both build modes with the existing `verify_results()` gate.
Require all 22 groups, all 138 independent comparisons, all 138 installed presentations, unchanged ABI,
GIR/typelib, decoder sandbox, cancellation, concurrency, binary Debian
packages and installed-api autopkgtest. Confirm the standalone test and
benchmark are excluded from installed packages. Retain raw target evidence.
No changes to tolerances, policy, worker budgets or unrelated code are needed.
Physical HDR qualification remains separate.

Meson, Vala and the complete codec/GTK SDK are unavailable in the local
implementation container, so complete worker/GTK compilation and target
qualification are not claimed. The standalone production routine and permanent
regression test are compiled and tested locally; no large fixture payloads
are in this overlay. The implementation is complete within its defined
boundary; Codex must complete target qualification before marking the
priority fully qualified. Priority 5
(JPEG scanline output) is not part of this work.

## Debian 13 target results

The overlay applied to `86e5b4726f3a3207fb0b155f19ddfeed08661fff`.
The commit containing this report identifies the candidate tree. Its
production orientation source is Git blob
`cd80781ceb5c29254636719f6f651ec79cccf674`. The
restored Priority 2 report matches Git blob
`c649314e651436729c78632cd0828fdac1a9f5d8`. The two obsolete
Priority 2 transport files were removed.

Both clean Meson builds passed all 22 mandatory groups, including the
orientation regression. The existing qualification checker verified
both registered test inventories against the results. The production
orientation unit passed 384 byte-exact cases, 24 allocation-denial
cases and invalid-input rejection with GCC 14.2.0 and Clang 19.1.7
at `-O0`, `-O2` and `-O3`, using `-DNDEBUG -Wall -Wextra -Werror`.
The test verified that its assertions remained active. Combined ASan
and UBSan with leak detection, and a separate LeakSanitizer build,
also passed. The declaration checker passed 1,154/1,154 declarations.

The change keeps one private worker routine and its existing callers.
Orientation 1 is a no-op. Orientations 2–4 swap whole RGBA tuples
using 16 bytes of automatic storage. Orientations 5–8 preserve the
existing mapping, one fallible allocation and transactional failure.
They traverse the existing source and destination in 32 × 32 regions
to keep writes local. The traversal uses scalar copies directly into
the destination and allocates no temporary tile.
The exact comparisons include alpha, arbitrary HDR sample bytes,
dimensions, metadata and buffer ownership. The worker still uses its
libc conventions. The change adds no public interface, dependency,
strategy class, cache, SIMD path or parallel mode.

The installed debug, release and Debian package each passed all 138
GTK presentations and the installed C, Vala and GIR/typelib consumers.
Package build dependencies and the Debian binary build passed. The
rebuilt disposable Debian 13 VM passed the existing `installed-api`
autopkgtest with the final candidate packages. The
public symbol inventory, SONAME, native shared-library dependencies
and Debian dependency fields matched Priority 3. Package inspection
confirmed the orientation test and benchmark are absent from binary
packages.

The strict gate passed all 22 mandatory groups, 138 independent numerical
comparisons and 138 installed GTK presentations. Verification covered
119 canonical fixtures across all 37 format families. The catalog SHA-256
is `790579fcfe4c2a861aad13772f8d3b1f2c2ed6ecbe6758ec50012cd8ac32b6ca`.
The existing sandbox, worker limits, cancellation, concurrency and
lifecycle checks passed. The strict maximum HDR fixture measured
2,797.6 ms and 1,001,780 KiB peak consumer RSS in one observation. This
fixture covers the existing decode-to-paint path and has no paired
orientation-specific pipeline timing.

### Matched standalone performance

The supplied overlay's transposed path reproduced a meaningful timing
regression. In six interleaved `-O2` comparisons for 8-bit channels,
orientation 5 took 90.57 ms on the baseline and 106.13 ms on the
overlay. Orientation 8 took 94.18 ms and 108.67 ms. Both showed similar
differences at `-O3`. Changing the coordinate calculation alone
left the slowdown in place. The final candidate uses a bounded
traversal order while retaining the same mapping and allocation.
Raw measurements for the supplied overlay and the targeted recheck
remain in `build/priority4-overlay-evidence/`.

The target was Debian 13.5 on WSL2, Linux
`6.18.58.1-microsoft-standard-WSL2`, with an AMD Ryzen 7 7700X.
The benchmark was pinned to logical CPU 15. Both variants used GCC 14.2.0
with `-std=gnu11 -Wall -Wextra -Werror` and matching optimization levels.
The baseline routine was extracted from the qualified parent. A
temporary copy of the supplied driver selected all eight orientations
at 4096 × 4096 and counted allocation calls and requested bytes only
inside the orientation routine. Each configuration ran three pairs
in fresh processes, reversing order for pair two. Full comparisons
used a separate driver and compared complete output buffers.

The individual times, peak RSS, output checksums, allocator counts and
requested sizes are in
[performance-priority4-target.tsv](performance-priority4-target.tsv).
Peak RSS covers the standalone process. Timed intervals cover only the
orientation routine.

All 432 observations matched the corresponding checksum and allocation
contract. Orientations 2–4 removed one allocation of exactly 64, 128
or 256 MiB at 8, 16 or 32 bits per channel, respectively. Orientations
5–8 retained one allocation of the same size. Orientation 1 made no
allocation in either build.

At `-O2`, orientations 2–4 were 71.7–82.9% faster and orientations
5–8 were 13.7–31.9% faster. At `-O3`, the intervals were 71.2–82.5%
and 13.4–32.1%, respectively. Every timed non-identity configuration
improved its median at all three optimization levels. These
measurements establish the cost of the orientation routine. A
decode-pipeline speedup has not been measured.

Full-image comparison verified 3,758,096,384 output bytes.

| GCC | Channel bits | EXIF | Median before / after (ms) | Range before / after (ms) | Median RSS before / after (KiB) | Reduction |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| -O0 | 8 | 1 | 0.000 / 0.000 | 0.000–0.000 / 0.000–0.000 | 66,824 / 66,852 | — |
| -O0 | 8 | 2 | 73.589 / 56.958 | 72.377–75.178 / 56.484–57.380 | 132,536 / 66,956 | +22.6% |
| -O0 | 8 | 3 | 78.477 / 56.543 | 77.647–84.263 / 55.704–58.769 | 132,360 / 66,844 | +27.9% |
| -O0 | 8 | 4 | 73.453 / 54.442 | 72.997–73.692 / 54.199–55.039 | 132,380 / 66,844 | +25.9% |
| -O0 | 8 | 5 | 109.413 / 83.716 | 106.846–109.473 / 83.483–84.074 | 132,496 / 132,516 | +23.5% |
| -O0 | 8 | 6 | 142.375 / 90.840 | 138.483–146.843 / 89.785–92.179 | 132,372 / 132,484 | +36.2% |
| -O0 | 8 | 7 | 140.499 / 91.496 | 137.175–144.850 / 90.636–119.344 | 132,544 / 132,492 | +34.9% |
| -O0 | 8 | 8 | 118.958 / 85.540 | 117.402–119.600 / 84.916–86.340 | 132,372 / 132,372 | +28.1% |
| -O0 | 16 | 1 | 0.000 / 0.000 | 0.000–0.000 / 0.000–0.000 | 132,364 / 132,372 | — |
| -O0 | 16 | 2 | 106.608 / 58.158 | 105.017–107.555 / 56.539–59.095 | 263,452 / 132,388 | +45.4% |
| -O0 | 16 | 3 | 109.899 / 56.213 | 108.572–119.958 / 54.289–56.218 | 263,588 / 132,516 | +48.9% |
| -O0 | 16 | 4 | 110.087 / 56.941 | 103.492–111.840 / 54.075–56.976 | 263,556 / 132,496 | +48.3% |
| -O0 | 16 | 5 | 152.476 / 121.107 | 145.112–155.253 / 118.789–132.552 | 263,584 / 263,604 | +20.6% |
| -O0 | 16 | 6 | 162.109 / 121.352 | 158.121–167.594 / 121.320–124.095 | 263,444 / 263,588 | +25.1% |
| -O0 | 16 | 7 | 156.824 / 121.961 | 154.289–160.225 / 120.661–123.872 | 263,452 / 263,584 | +22.2% |
| -O0 | 16 | 8 | 149.675 / 117.775 | 144.402–151.682 / 117.539–118.850 | 263,588 / 263,432 | +21.3% |
| -O0 | 32 | 1 | 0.000 / 0.000 | 0.000–0.000 / 0.000–0.000 | 263,452 / 263,432 | — |
| -O0 | 32 | 2 | 164.025 / 61.863 | 162.563–169.497 / 61.333–62.700 | 525,712 / 263,604 | +62.3% |
| -O0 | 32 | 3 | 165.490 / 61.233 | 164.236–166.443 / 60.863–64.632 | 525,760 / 263,588 | +63.0% |
| -O0 | 32 | 4 | 163.339 / 59.528 | 161.920–163.506 / 59.504–59.679 | 525,760 / 263,588 | +63.6% |
| -O0 | 32 | 5 | 202.511 / 191.593 | 201.098–204.673 / 188.060–192.400 | 525,588 / 525,588 | +5.4% |
| -O0 | 32 | 6 | 209.847 / 192.733 | 209.768–210.355 / 190.804–192.976 | 525,588 / 525,588 | +8.2% |
| -O0 | 32 | 7 | 209.361 / 189.208 | 207.931–218.007 / 189.197–208.938 | 525,588 / 525,588 | +9.6% |
| -O0 | 32 | 8 | 208.415 / 193.079 | 205.001–212.439 / 189.722–195.976 | 525,588 / 525,576 | +7.4% |
| -O2 | 8 | 1 | 0.000 / 0.000 | 0.000–0.000 / 0.000–0.000 | 66,848 / 66,844 | — |
| -O2 | 8 | 2 | 63.284 / 17.286 | 62.558–63.838 / 17.190–17.307 | 132,520 / 66,980 | +72.7% |
| -O2 | 8 | 3 | 58.510 / 16.567 | 58.195–60.314 / 16.340–16.708 | 132,544 / 66,856 | +71.7% |
| -O2 | 8 | 4 | 60.369 / 15.607 | 58.386–60.538 / 15.088–15.747 | 132,500 / 66,844 | +74.1% |
| -O2 | 8 | 5 | 89.777 / 69.072 | 87.982–92.488 / 68.562–71.727 | 132,360 / 132,372 | +23.1% |
| -O2 | 8 | 6 | 107.758 / 73.441 | 104.881–110.751 / 72.816–74.360 | 132,500 / 132,372 | +31.8% |
| -O2 | 8 | 7 | 107.971 / 73.925 | 106.557–110.275 / 73.041–74.753 | 132,372 / 132,488 | +31.5% |
| -O2 | 8 | 8 | 94.274 / 72.751 | 90.281–102.836 / 71.141–73.772 | 132,536 / 132,380 | +22.8% |
| -O2 | 16 | 1 | 0.000 / 0.000 | 0.000–0.000 / 0.000–0.000 | 132,488 / 132,352 | — |
| -O2 | 16 | 2 | 92.832 / 25.534 | 90.208–95.942 / 24.573–30.105 | 263,568 / 132,372 | +72.5% |
| -O2 | 16 | 3 | 91.202 / 23.516 | 89.123–91.521 / 23.060–24.153 | 263,568 / 132,372 | +74.2% |
| -O2 | 16 | 4 | 90.705 / 22.735 | 90.091–94.380 / 22.102–23.282 | 263,444 / 132,372 | +74.9% |
| -O2 | 16 | 5 | 126.115 / 102.300 | 124.842–142.758 / 102.239–102.469 | 263,588 / 263,556 | +18.9% |
| -O2 | 16 | 6 | 130.755 / 103.496 | 129.151–131.537 / 103.275–104.517 | 263,560 / 263,420 | +20.8% |
| -O2 | 16 | 7 | 132.723 / 103.250 | 127.686–137.352 / 100.997–104.266 | 263,560 / 263,560 | +22.2% |
| -O2 | 16 | 8 | 128.109 / 102.012 | 123.915–128.374 / 101.518–105.600 | 263,464 / 263,444 | +20.4% |
| -O2 | 32 | 1 | 0.000 / 0.000 | 0.000–0.000 / 0.000–0.000 | 263,444 / 263,588 | — |
| -O2 | 32 | 2 | 152.051 / 32.240 | 151.207–152.564 / 31.492–32.252 | 525,596 / 263,420 | +78.8% |
| -O2 | 32 | 3 | 151.064 / 26.810 | 146.427–151.750 / 26.615–27.279 | 525,736 / 263,436 | +82.3% |
| -O2 | 32 | 4 | 151.486 / 25.858 | 150.636–153.901 / 25.758–26.174 | 525,608 / 263,452 | +82.9% |
| -O2 | 32 | 5 | 185.106 / 158.542 | 183.481–185.889 / 158.179–161.867 | 525,596 / 525,588 | +14.4% |
| -O2 | 32 | 6 | 187.180 / 158.814 | 186.601–188.775 / 158.767–161.141 | 525,596 / 525,576 | +15.2% |
| -O2 | 32 | 7 | 191.175 / 158.433 | 189.602–201.664 / 158.177–161.181 | 525,608 / 525,596 | +17.1% |
| -O2 | 32 | 8 | 184.764 / 159.427 | 183.698–185.122 / 159.401–161.642 | 525,608 / 525,588 | +13.7% |
| -O3 | 8 | 1 | 0.000 / 0.000 | 0.000–0.000 / 0.000–0.000 | 66,844 / 66,964 | — |
| -O3 | 8 | 2 | 61.677 / 14.084 | 61.444–62.733 / 14.013–14.447 | 132,520 / 66,836 | +77.2% |
| -O3 | 8 | 3 | 61.545 / 14.516 | 59.802–62.219 / 14.488–14.865 | 132,360 / 66,980 | +76.4% |
| -O3 | 8 | 4 | 58.647 / 16.903 | 58.269–58.796 / 16.426–17.850 | 132,392 / 66,856 | +71.2% |
| -O3 | 8 | 5 | 87.459 / 70.450 | 87.053–92.728 / 67.683–70.514 | 132,372 / 132,372 | +19.4% |
| -O3 | 8 | 6 | 108.297 / 73.539 | 103.335–110.101 / 72.060–73.917 | 132,372 / 132,516 | +32.1% |
| -O3 | 8 | 7 | 107.275 / 73.983 | 102.259–107.417 / 72.396–74.794 | 132,372 / 132,372 | +31.0% |
| -O3 | 8 | 8 | 92.652 / 70.373 | 88.401–93.072 / 70.279–71.089 | 132,516 / 132,364 | +24.0% |
| -O3 | 16 | 1 | 0.000 / 0.000 | 0.000–0.000 / 0.000–0.000 | 132,372 / 132,392 | — |
| -O3 | 16 | 2 | 92.205 / 22.978 | 91.340–92.930 / 22.838–23.017 | 263,420 / 132,488 | +75.1% |
| -O3 | 16 | 3 | 92.549 / 22.901 | 92.328–94.336 / 22.690–23.324 | 263,592 / 132,380 | +75.3% |
| -O3 | 16 | 4 | 90.151 / 23.085 | 89.509–93.762 / 22.223–23.381 | 263,452 / 132,392 | +74.4% |
| -O3 | 16 | 5 | 125.576 / 98.680 | 121.819–133.609 / 98.085–99.271 | 263,444 / 263,572 | +21.4% |
| -O3 | 16 | 6 | 132.013 / 103.423 | 129.185–136.146 / 102.747–103.734 | 263,444 / 263,556 | +21.7% |
| -O3 | 16 | 7 | 131.057 / 103.255 | 130.273–137.845 / 102.252–106.999 | 263,452 / 263,444 | +21.2% |
| -O3 | 16 | 8 | 122.707 / 100.400 | 121.702–125.421 / 98.932–101.368 | 263,592 / 263,452 | +18.2% |
| -O3 | 32 | 1 | 0.000 / 0.000 | 0.000–0.000 / 0.000–0.000 | 263,444 / 263,444 | — |
| -O3 | 32 | 2 | 152.442 / 29.505 | 151.026–152.447 / 29.252–29.632 | 525,736 / 263,556 | +80.6% |
| -O3 | 32 | 3 | 150.962 / 28.652 | 150.291–153.258 / 28.043–28.860 | 525,712 / 263,444 | +81.0% |
| -O3 | 32 | 4 | 151.375 / 26.489 | 150.037–151.980 / 25.896–27.149 | 525,588 / 263,428 | +82.5% |
| -O3 | 32 | 5 | 185.866 / 160.885 | 185.335–186.143 / 154.684–162.329 | 525,596 / 525,588 | +13.4% |
| -O3 | 32 | 6 | 192.792 / 157.074 | 191.216–208.034 / 156.667–158.160 | 525,608 / 525,588 | +18.5% |
| -O3 | 32 | 7 | 190.785 / 159.827 | 190.584–218.929 / 156.974–159.955 | 525,576 / 525,716 | +16.2% |
| -O3 | 32 | 8 | 184.359 / 155.978 | 183.650–185.375 / 154.597–158.414 | 525,588 / 525,576 | +15.4% |

## Completion

Priority 4 passed the Debian 13 acceptance criteria. The final source
passed byte-exact, allocation, sanitizer, ABI, sandbox, installed
consumer and Debian package qualification. The measured transpose
regression in the supplied overlay was resolved in the final candidate.
Physical HDR display qualification remains a separate hardware check.

The detailed test logs, package and ABI inventory, complete full-image
comparison, and strict release evidence are in `build/priority4/`.
Installed Debian and QEMU evidence are in
`build/priority4-debian-installed/` and `build/priority4-autopkgtest/`.
