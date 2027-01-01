# Identifier naming migration — 0.1.40 Priority 1 native qualification

Implementation `5ca30e6e1b3970281a026fda1e96a09b506b1814` was qualified against GitHub main
baseline `3f7c202582860fea5c6aa2e0e2946adef6f23132`. The supplied
800-file archive passed CRC and SHA-256 verification. The integration
retained Engineering Standards v1.10, previously hydrated LFS assets,
historical evidence and executable Debian entry points. It removed the
obsolete ABI 0 runtime install manifest.

Native builds used Debian 13.5 amd64 under WSL2 6.18.58.1, GCC 14.2.0,
Vala 0.56.18, Meson 1.7.0, Ninja 1.12.1, GTK 4.18.6 and GLib/GObject/GIO
2.84.4. Qualification used the existing pinned codec SDKs, Bubblewrap
namespaces, Xvfb, WSLg Wayland, D-Bus and the fixture Python environment.
Compiler commands confirmed NDEBUG only in the designated build and
GLib assertions active in both. The warning changes were limited
to renamed identifiers in existing Vala diagnostics.

Both release and NDEBUG passed 31/31 mandatory tests on Xvfb and on
Wayland, with zero skips or timeouts. Declaration documentation passed
1,473/1,473, documentation regressions 8/8, qualification tooling 26/26
and fixture infrastructure 25/25. Binding checks accepted generated
include guards and rejected legacy native and private bridge names.

The generated public C types and constructor, private loader and
decoded-image types, and all four native bridge declarations matched
the naming contract. GType and GtkBuilder tests passed. The installed
header, VAPI and dependency list, GIR and typelib kept the intended
public boundary and Vala and GIR namespaces. The actual 44 dynamic
symbols matched the export map and the library advertised SONAME
`libmajoris-image.so.1`. A newly linked consumer requires ABI 1.
The ABI 0 consumer requires `libmajoris-image.so.0` and its legacy
constructor fails to link against ABI 1. Consumers must rebuild
and relink.

Foundation and strict passed on both display backends with 119 cases
across 37 format families, 138 independent numerical comparisons
and 138 staged-install GTK presentations per strict run. Installed C,
Vala and PyGObject consumers, sandbox and resource checks passed.

Debian packaging passed all 31 tests. The new runtime
`libmajoris-image-1` conflicts with and replaces `libmajoris-image-0`.
The exact runtime, development and GIR packages passed installed-only
foundation and strict qualification and the machine-isolated
`installed-api` test in Debian 13 QEMU. The packaged export inventory,
SONAME, worker path and development and introspection files were
verified. The implementation needed no follow-up changes.

Priority 1 is closed for native software. Physical HDR scanout remains
unverified. Detailed toolchain, build, test, ABI and package evidence
is retained in `build-naming-evidence/`.

# Identifier naming migration — 0.1.40 Priority 1 closure candidate

This closure changes only installed-binding validation, its existing regression
suite and this qualification record. Vala 0.56.18 generates a filename-derived
C include guard (for example `__MAJORIS_IMAGE_H__`, including path-derived
variants). The former substring check for uppercase package prefixes rejected
that legitimate generated guard. The installed-binding gate now checks
standalone legacy macros, preserving the guard while continuing to reject
legacy C types, symbols and macros. It also rejects private load-source and
selection-request async/finish declarations in the installed C header and VAPI.
No generated artifact is rewritten to conceal a failure.

Local verification: 1,473/1,473 recognized declarations documented; 8/8
documentation, 26/26 foundation tooling and 25/25 fixture infrastructure
regressions passed. The new positive and negative binding tests cover
filename/path-derived guards, the retained Vala namespace, old symbols and
macros, and all four private bridge entries in C and Vala. In-memory mutation
checks detected both restoration of the former substring check and removal of
the private bridge checks; the restored tests passed. The request bridge
(one case) and admission (six cases) also passed again in normal and NDEBUG
reduced C builds using the same GLib SDK/runtime.

All production sources, export map, ABI version, build/packaging metadata,
standards and fixture files are unchanged from the naming migration below.
The 31 mandatory Meson test registrations are unchanged. Actual Vala-generated
artifacts, complete native Meson/GTK integration, installed ABI 1 and Debian
qualification remain pending on the target host. The synthetic bindings test
the gate, not the compiler output; neither this closure nor the earlier
ABI 0 record substitutes for native qualification.

# Identifier naming migration — 0.1.40 Priority 1 candidate

Base: the supplied Engineering Standards v1.10 Priority 1 archive
(0.1.39). This candidate deliberately migrates the public native C/GType
identities and adds no viewing or decoding functionality. The Vala namespace
`Majoris.Image` and GIR namespace `MajorisImage` (0.1) remain unchanged.
An empty C prefix on the nested Vala namespace generates concise type and
function names, including private decoder types and request bridge entries.
The private selection bridge is now `image_view_select_request_async/finish`.
Native headers, export allowlist, binding filters, installed tests and Debian
metadata use the new names. The previous 44 permitted exports map one-to-one
to 44 renamed exports; no legacy aliases are provided.

The product version is 0.1.40 and the incompatible native SONAME is
`libmajoris-image.so.1`. The Debian runtime package is `libmajoris-image-1`,
which conflicts with and replaces the old runtime because they share the
installed worker path. The source-level member API, worker protocol, codec
implementations, fixtures and resource limits are unchanged. Consumers must
rebuild/relink native code and migrate GtkBuilder GType names. See
[API compatibility](api.md#compatibility) and [packaging](packaging.md).

Local candidate checks:
- 1,470/1,470 recognized declarations documented.
- 8 documentation, 24 foundation tooling and 25 fixture infrastructure
  regressions passed, including the synthetic ELF export boundary, rejection
  of legacy GIR identities and the private-header filter.
- The real GLib request bridge (one case) and preparation admission (six
  cases) passed in normal and NDEBUG reduced C builds, with private Vala
  operations stubbed for the bridge test. GCC 14.2.0 and GLib 2.84.4 were used.
- Vala 0.56.18 compiler source was inspected for namespace prefix, generated
  method/finish naming, GType and GIR behavior. This is not a compilation test.

Full native Vala/Meson/GTK compilation, generated C header, VAPI, GIR and
typelib inspection, actual dynamic export/SONAME verification, the 31 mandatory
Meson tests, strict corpus and Debian packaging/installed-only/autopkgtest
qualification remain required on the target host. The local environment
does not provide the native Vala, GTK and Meson development toolchain.
Do not claim the previous ABI 0 native qualification as evidence of ABI 1.
Physical HDR and licensing remain outside the naming migration.

# Engineering Standards v1.10 alignment — Priority 1 candidate

Base: `3f7c202582860fea5c6aa2e0e2946adef6f23132`, the completed native
GLib Priority 2 qualification. The supplied v1.10 standard replaces v1.9
without editing its provisions. The contributor policy records bounded
naming and compatibility exceptions, the README status summarizes the
latest native result, and the handwritten task bridge declarations
document parameters, ownership, context, callbacks and errors.

The alignment changes documentation only; no implementations, declarations,
public identifiers, build configuration, exports, tests, fixtures or previous
qualification evidence are changed. All 1,469 recognized declaration comments,
8 documentation, 23 foundation tooling and 25 fixture regression checks
passed. The six admission and one request-task cases passed in both normal
and NDEBUG reduced native builds. The request-task object matched the base
byte for byte in each build; the export map and 31 mandatory test registrations
were unchanged. The reduced build used GCC 14.2.0, GLib/GObject/GIO 2.84.4
runtime and matching upstream headers with locally generated configuration
and visibility headers.

Fresh full Meson/Vala/GTK, native display, installed API and Debian package
qualification of this documentation-only candidate was not run locally;
the GLib Priority 2 record below remains the latest completed native matrix.
Remaining minimum-SDK and performance-probe reproducibility verification,
optional callback-based test wait refinements, and any organization-wide
standards revision are separate work. Physical output qualification and
project licensing remain separate decisions.

# GLib Priority 2 qualification — 0.1.39

Implementation `91f387ea9b01df19fa43b711880ac1ddd548d4d4` passed the full native release and
NDEBUG matrix, with 31/31 tests in each build on both Xvfb and Wayland.
Foundation and strict passed on both backends, including 138 independent
comparisons and 138 staged-install presentations per backend. Debian
packages passed the mandatory build tests, installed-only foundation
and strict qualification, and machine-isolated installed API autopkgtest.

The event-driven admission improvement held for real queued file and
stream requests, and the public API and ABI were preserved.
[GLib Priority 2 results and raw evidence](glib-priority2.md)

# GLib Priority 1 qualification — 0.1.39

Implementation `089d44910429ccf1a66595e769768df00d29c160` integrates the GLib Priority 1 archive
on base `650efe4`. All 789 archive files passed CRC verification and
matched the working tree after accounting for line endings and hydrated
Git LFS assets. Archive SHA-256 is
`7d9fbbab562e606a30a028c06828f90c9ce0c4f085d962e79efc53b6981b5220`.
Engineering Standards v1.9 replaces the current standard and removes
the obsolete pattern attribution. Both directly executed Debian
packaging files have Git mode `100755`.

The native builds used Debian 13.5 amd64 under WSL2 6.18.58.1, GCC
14.2.0, Vala 0.56.18, Meson 1.7.0, Ninja 1.12.1, GLib 2.84.4 and
GTK 4.18.6. The established codec SDKs and Bubblewrap namespaces were
available. The release and NDEBUG builds introduced no new compiler
diagnostics. Declaration documentation passed 1,425/1,425. Documentation
regressions passed 8/8, qualification tooling 23/23 and fixture
infrastructure 25/25.

All 30 mandatory tests passed on Xvfb and WSLg Wayland. Both release
builds passed five tone-mapping, four input-memory and one headless
request-identity GLib cases. The request test checked all 12 mismatched
async finish combinations and verified that late cancellation leaves
recorded success and timeout results intact. The NDEBUG mutation runs
detected missing tag validation, an incorrect tag, automatic GTask
cancellation, and acceptance of zero HDR headroom. The restored focused
tests passed in the disposable tree.

Existing worker resource, sequence performance evidence and maximum
rendering controls passed. The release worker and production tone-map
object matched the preceding qualified build byte for byte. The only
production C change tags and validates the existing public tasks, and
the worker build explicitly lists GObject. The public header, VAPI,
GIR and typelib matched the previous release build. The library retained
44 exported symbols and SONAME `libmajoris-image.so.0`.

Foundation passed. Strict passed on Xvfb and Wayland using the established
fixture Python environment, with 119 fixtures across 37 format families,
138 independent comparisons and 138 staged-install presentations on each
backend. Installed C, Vala and PyGObject consumers, sandbox operation and
maximum raster and HDR controls passed.

Debian binary packaging passed all 30 mandatory package-build tests.
The resulting runtime, development and GIR packages passed installed-only
foundation, installed-only strict and the machine-isolated
`installed-api` autopkgtest in Debian 13 QEMU with working Bubblewrap
namespaces. The packages retain the expected API files, runtime
dependencies and private worker in `/usr/libexec`. Build, test,
mutation, performance and package evidence is retained in
`build-glib-priority1-evidence/`.

Physical HDR scanout remains unverified.

# PSD/PSB native qualification closure — 0.1.39

Candidate `8045efaabc2bb9602f31a7c6364e9d05551d7c97` was committed
before measurement. The [original baseline](evidence/psd-closure-native-original-1.json)
is `4e064f7d5811bc7946c98247c89127e9ec94f698`. The
[previous baseline](evidence/psd-closure-native-previous-1.json) is
`fa032975d7384d6b2a446497ecc40255ab8354e9`, which retains the production
reader from `10ec4643eafee4203b5b4138e3048c2583c9108a`. The closure ZIP
passed CRC and SHA-256 verification and matched the 784 files in the
checkout, accounting for line endings and hydrated LFS assets.

All three workers used matched Meson release builds with prefix `/usr`
on Debian 13.5 amd64, WSL2 kernel 6.18.58.1, GCC 14.2.0, Vala 0.56.18,
Meson 1.7.0 and Ninja 1.12.1. The SDK included GTK 4.18.6, GLib 2.84.4,
Little CMS 2.16, zlib 1.3.1, libavif 1.2.1, libheif 1.23.6,
libjxl 0.11.2, libuhdr 2.0.2, KTX 4.4.2 and ASTC 5.2. Native
display probes selected GTK's GL renderer with llvmpipe and Mesa 25.0.7
on Xvfb and WSLg 1.0.79 Wayland. Bubblewrap namespaces worked.

Both baseline workers matched the candidate on all 262 focused
non-ICC requests. The 113 valid requests matched the complete wire
response, including the twelve exhaustive integer-sample cases. All
149 malformed requests matched the expected status and emitted zero
output. The real embedded ICC case matched across all three workers,
with linear RGBA approximately
`(0.215867579, 0.215863898, 0.215861633, 1.0)` and identical metadata.

Four sequential 21-round runs on logical CPU 2 of the Ryzen 7 7700X
verified 840 complete worker responses. The original baseline reports
are [run 1](evidence/psd-closure-native-original-1.json) and
[run 2](evidence/psd-closure-native-original-2.json). The previous
baseline reports are [run 1](evidence/psd-closure-native-previous-1.json)
and [run 2](evidence/psd-closure-native-previous-2.json). Median values
are shown as baseline → candidate.

| Baseline and run | Workload | Elapsed (ms) | CPU (ms) | Peak RSS (KiB) |
| --- | --- | ---: | ---: | ---: |
| original-1 | raw-rgb-psd | 148.87 → 73.04 (-50.9%) | 123.31 → 46.54 (-62.3%) | 60,292 → 60,336 |
| original-1 | rgb-zip-psb | 126.14 → 49.76 (-60.6%) | 119.80 → 43.32 (-63.8%) | 60,296 → 60,396 |
| original-1 | gray16-control | 159.98 → 159.58 (-0.3%) | 120.84 → 119.97 (-0.7%) | 78,724 → 78,732 |
| original-1 | alpha8-control | 180.61 → 169.70 (-6.0%) | 148.03 → 137.26 (-7.3%) | 66,436 → 66,424 |
| original-1 | partial-alpha8-control | 233.54 → 225.75 (-3.3%) | 200.68 → 192.32 (-4.2%) | 66,460 → 66,424 |
| original-2 | raw-rgb-psd | 151.05 → 74.08 (-51.0%) | 124.92 → 48.03 (-61.5%) | 60,280 → 60,300 |
| original-2 | rgb-zip-psb | 129.34 → 51.58 (-60.1%) | 123.11 → 45.30 (-63.2%) | 60,340 → 60,360 |
| original-2 | gray16-control | 161.18 → 158.76 (-1.5%) | 122.08 → 119.88 (-1.8%) | 78,744 → 78,728 |
| original-2 | alpha8-control | 180.51 → 170.69 (-5.4%) | 148.20 → 138.28 (-6.7%) | 66,452 → 66,456 |
| original-2 | partial-alpha8-control | 233.72 → 226.10 (-3.3%) | 201.01 → 192.79 (-4.1%) | 66,444 → 66,424 |
| previous-1 | raw-rgb-psd | 74.54 → 73.90 (-0.9%) | 48.11 → 47.43 (-1.4%) | 60,304 → 60,320 |
| previous-1 | rgb-zip-psb | 51.77 → 50.89 (-1.7%) | 45.62 → 44.88 (-1.6%) | 60,368 → 60,340 |
| previous-1 | gray16-control | 149.09 → 145.72 (-2.3%) | 123.31 → 120.06 (-2.6%) | 78,744 → 78,716 |
| previous-1 | alpha8-control | 186.83 → 172.26 (-7.8%) | 154.24 → 139.18 (-9.8%) | 66,456 → 66,456 |
| previous-1 | partial-alpha8-control | 236.25 → 223.96 (-5.2%) | 203.11 → 191.18 (-5.9%) | 66,496 → 66,480 |
| previous-2 | raw-rgb-psd | 74.17 → 74.04 (-0.2%) | 47.49 → 47.48 (-0.0%) | 60,292 → 60,256 |
| previous-2 | rgb-zip-psb | 51.49 → 51.12 (-0.7%) | 45.07 → 44.83 (-0.5%) | 60,384 → 60,380 |
| previous-2 | gray16-control | 164.30 → 161.57 (-1.7%) | 124.16 → 121.86 (-1.9%) | 78,732 → 78,792 |
| previous-2 | alpha8-control | 187.44 → 172.35 (-8.1%) | 154.09 → 138.57 (-10.1%) | 66,424 → 66,440 |
| previous-2 | partial-alpha8-control | 237.99 → 223.76 (-6.0%) | 203.99 → 191.19 (-6.3%) | 66,456 → 66,500 |

Against the original baseline, opaque RGB8 elapsed time fell 50.9–60.6%
and CPU time fell 61.5–63.8%. Merged-alpha CPU time fell 6.7–7.3%
against the original baseline and 9.8–10.1% against the previously
regressed implementation. Grayscale and partial-opacity controls
improved against both baselines. The maximum absolute median RSS
difference was 100 KiB, below 0.17% of the paired baseline. The
performance gate passed.

Declaration coverage passed 1,414/1,414. Documentation regressions
passed 8/8, qualification tooling 23/23, fixture infrastructure 25/25
and native performance evidence regressions 25/25. Release compilation
introduced no new compiler diagnostics. The public C header, VAPI,
GIR, typelib and shared library matched the previous native release
artifacts byte for byte. The shared library retained 44 exports and
SONAME `libmajoris-image.so.0`. No follow-up production changes were
needed.

All 29 mandatory tests passed on Xvfb and again on WSLg Wayland with
separate retained test logs. Foundation and strict release qualification
passed, including sandbox and resource limits, installed C, Vala and
PyGObject consumers, and maximum raster and HDR checks. Strict verified
119 qualified cases across 37 families, including twelve pinned RAW
assets, 138 independent comparisons and 138 staged-install
presentations. The independent checks used the established fixture
Python environment with OpenCV.

The amd64 runtime, development and GIR packages built after dependency
verification, with all 29 package-build tests passing. The packaged
runtime retained the 44 exports, matching SONAME and executable private
worker. Debian 13 QEMU installed those exact packages and passed the
machine-isolated `installed-api` test and the installed-only foundation
and strict gates. Package identities, testbed metadata and complete
native and guest logs are retained in the build evidence directory.

PSD/PSB Priority 1 is complete. Physical HDR scanout remains unverified.

# PSD/PSB partial-opacity qualification coverage — 0.1.39

This qualification pass adds one partial-opacity RGB8 PSD workload to
the existing opt-in profiler and one full input/output contract check to
the registered Sequence performance evidence regression. No production
decoder, API, ABI, dependency, resource limit, fixture or test registration
changed from the integer-sample closure candidate below. The modified
reader retains Git blob identity `e96da5315e2797ecd7ba7b4d7c5cdacf24cd127d`.

The new 3072-by-2048 raw PSD control repeats eight exact white-matte
sample pairs, of which six have fractional alpha (51, 85 or 170),
one has zero alpha and one is opaque. It exercises clamping and
nontrivial matte removal. The encoded length is 25,165,870 bytes,
within the ordinary 32 MiB limit. Its complete metadata and pixel oracle
matched the original baseline, previous implementation, closure
candidate and UBSan reduced-worker builds. All four historical workload
source and response SHA-256 values are unchanged. No historical result
was replaced.

Three fresh 21-round matched measurements use the same retained
GCC 14.2.0 -O3 reduced-worker builds and meter described below:
[original baseline](evidence/psd-partial-alpha-reduced-baseline.json),
[previous implementation](evidence/psd-partial-alpha-reduced-current.json)
and [repeat](evidence/psd-partial-alpha-reduced-current-repeat.json).
All 630 measured invocations had exact complete wire responses.
The reports include all raw metrics, source and response hashes,
binary identities and meter hashes. The original baseline is
`4e064f7d5811bc7946c98247c89127e9ec94f698`; the previous
implementation evidence commit is
`fa032975d7384d6b2a446497ecc40255ab8354e9`.
The reduced harness stubs ICC, so these results are not native release
qualification.

Median elapsed/CPU time in milliseconds (baseline / candidate);
median peak RSS in KiB was unchanged in every comparison:

| Workload | Original elapsed | Original CPU | Previous elapsed | Previous CPU | Repeat elapsed | Repeat CPU | RSS |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| raw-rgb-psd | 214.15 / 53.45 | 194.71 / 37.40 | 52.10 / 53.62 | 36.40 / 35.62 | 55.42 / 52.04 | 36.68 / 36.11 | 43,776 |
| rgb-zip-psb | 207.82 / 50.17 | 202.36 / 42.72 | 46.62 / 47.81 | 41.29 / 42.16 | 51.75 / 47.76 | 42.16 / 42.12 | 43,776 |
| gray16-control | 206.20 / 196.95 | 181.22 / 174.38 | 199.77 / 196.98 | 182.25 / 178.46 | 201.78 / 194.33 | 178.80 / 172.75 | 62,208 |
| alpha8-control | 248.54 / 236.67 | 225.50 / 211.98 | 247.92 / 239.08 | 220.50 / 215.86 | 233.98 / 236.46 | 220.07 / 218.16 | 49,920 |
| partial-alpha8-control | 358.40 / 339.60 | 332.76 / 317.69 | 353.14 / 348.73 | 334.09 / 315.54 | 351.24 / 339.08 | 319.10 / 319.38 | 49,920 |

Against the original qualified baseline, the new partial-opacity
control improved 5.25% elapsed and 4.53% CPU. Against the previous
implementation it improved 1.25–3.46% elapsed; CPU improved 5.55%
in the first run and increased 0.09% in the repeat. The historical
binary-alpha control improved CPU by 0.87–2.11% against the previous
implementation, while elapsed was mixed (3.57% faster and 1.06% slower).
ZIP RGB CPU rose 2.10% in the first previous-implementation comparison
and fell 0.10% in the repeat; raw RGB elapsed rose 2.92% then fell
6.10%. No change in median RSS was observed. These results retain
the large original RGB improvements and support proceeding to native
measurement, but cannot establish recovery of the native regression.

Local declaration documentation passed 1,414/1,414; documentation
regressions 8/8, qualification tooling 23/23, fixture infrastructure
25/25 and sequence evidence 25/25 (including the compiled meter).
All 100 bundled fixtures and their references passed across 37 families.
All 12 prior exhaustive integer-sample regressions passed again on
the four retained reduced builds. Strict LFS content, native ICC,
full native build, mandatory native tests, sandbox, package and
installed gates were not run here. Native tools and SDKs are unavailable.

Native performance and full release qualification remain pending.
Run the five-workload matched profiler against both baselines using
the documented release build procedure, with fresh reports and repeat
measurements if any controls fluctuate. Do not change thresholds,
omit a control, or close the native gate using the reduced results.
If native performance still shows a repeatable material regression,
investigate that specific path before claiming qualification.

# PSD/PSB integer-sample closure candidate — 0.1.39

Based on evidence commit `fa032975d7384d6b2a446497ecc40255ab8354e9`,
whose production implementation is `10ec4643eafee4203b5b4138e3048c2583c9108a`.
The sole production change specializes existing normalized reads for
8-bit and 16-bit samples, avoiding a dynamic byte count per sample.
The opaque RGB8 fast path, normalization, alpha semantics, ICC path,
representation boundaries, API, ABI and limits remain unchanged.

The existing mandatory additional-worker test now exercises every RGB8
sample/alpha pair and every grayscale16 sample, across PSD and PSB raw,
ZIP and ZIP-predicted composites (12 requests, 65,536 pixels each).
An independent binary32 oracle checks exact output. All 262 non-ICC
requests (113 valid, 149 rejected) matched across the original qualified
baseline, current production implementation, candidate and candidate
UBSan reduced-worker builds. The native ICC regression remains in the
mandatory suite but was not exercised by these local builds.

Three 21-round matched measurements used the existing worker meter,
four 3072-by-2048 workloads, and the same GCC 14.2.0 -O3 reduced harness
described in the prior implementation record below (504 verified worker
invocations). Reports retain raw observations, response hashes and build
identities: [original qualified baseline](evidence/psd-closure-reduced-baseline.json),
[current implementation](evidence/psd-closure-reduced-current.json) and
[independent current repeat](evidence/psd-closure-reduced-current-repeat.json).
The original qualified baseline is
`4e064f7d5811bc7946c98247c89127e9ec94f698`. The candidate identity is
the Git blob SHA-1 of the modified reader.

Median elapsed and CPU times in ms (respective baseline / candidate);
median peak RSS in KiB was unchanged:

| Workload | Original elapsed | Original CPU | Current elapsed | Current CPU | Repeat elapsed | Repeat CPU | RSS |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| raw-rgb-psd | 220.66 / 62.18 | 202.54 / 41.84 | 55.28 / 50.04 | 37.16 / 35.30 | 60.27 / 55.20 | 37.26 / 37.09 | 43,776 |
| rgb-zip-psb | 212.46 / 53.88 | 202.34 / 45.96 | 49.89 / 49.64 | 43.58 / 41.31 | 48.61 / 48.80 | 42.24 / 43.06 | 43,776 |
| gray16-control | 212.38 / 199.96 | 189.67 / 176.02 | 200.90 / 196.56 | 181.52 / 177.58 | 197.21 / 191.62 | 175.72 / 172.17 | 62,208 |
| alpha8-control | 251.94 / 242.55 | 231.65 / 216.86 | 244.20 / 235.74 | 218.37 / 214.41 | 237.66 / 234.48 | 214.58 / 216.61 | 49,920 |

The original RGB8 performance gains are retained and grayscale control
CPU improves against both baselines. Merged-alpha elapsed improves in
both current comparisons, but CPU improves about 1.8% in the first run
and worsens about 0.9% in the repeat. ZIP RGB CPU also worsens about 1.9%
in the repeat against current production. These reduced results do not
establish recovery of the previously observed native merged-alpha CPU
regression. Native closure therefore remains open. Repeat matched native
release measurements against the original qualified baseline and the
current implementation, then run the documented full release gates with
hydrated strict fixtures; do not mark performance qualified if a
repeatable material control regression remains.

Local declaration documentation passed 1,413/1,413, documentation
regressions 8/8, qualification tooling 23/23, fixture infrastructure
25/25 and sequence evidence 24/24. All 100 bundled fixtures across
37 families and 24 strict LFS pointer identities passed verification.
Actual strict LFS objects were not hydrated. The reader compiled with
-Wall -Wextra -Werror. Native SDK/build tools were unavailable;
no native, installed, sandbox or packaging gates are claimed for this
candidate.

The roadmap, README and testing guidance distinguish existing native
software qualification from the open control performance gate and
unqualified closure candidate. All prior native evidence is retained
unchanged below.

# PSD/PSB opaque RGB8 performance Priority 1 — 0.1.39

Based on qualified commit `4e064f7d5811bc7946c98247c89127e9ec94f698`,
unprofiled 8-bit RGB composites without merged alpha now write existing
planar bytes directly to opaque RGBA8 after all image, resource, section,
compression and plane validation. Extra unmarked channels remain ignored.
The general normalized-sample path and all ICC, merged transparency,
grayscale, indexed, CMYK, high-precision and HDR behavior are unchanged.
No API, ABI, dependency, resource limit, fixture or mandatory test
registration changes are required.

The existing Additional still-image decoder pixels and rejection test
adds 216 requests: 72 exact valid RGB8 composites and 144 truncated or
trailing-data rejections. It covers PSD/PSB, all four compression modes,
every byte value, odd and single-pixel dimensions and extra channels.
Matched reduced baseline, candidate and UBSan candidate builds passed
all 216 new requests and 34 existing non-ICC PSD/PSB requests (including
four frozen cases). All 250 baseline/candidate/UBSan statuses and complete
responses matched: 101 valid and 149 rejected. The existing native ICC
regression is retained but was not executed locally.

Two separate 21-round matched measurements of four 3072-by-2048 workloads
(336 verified worker invocations) used GCC 14.2.0 -O3 and the existing
worker meter. The reduced harness uses the actual PSD reader, zlib
decompression, shared geometry, allocation, encoded input, validation
and transport, plus the ordinary 32 MiB encoded-input ceiling. It stubs
ICC conversion and is neither a native full SDK worker nor an installed
or sandboxed test. It is not shipped as a production worker.
[Run 1](evidence/psd-reduced-worker.json) and
[run 2](evidence/psd-reduced-worker-repeat.json) retain raw observations,
source/response hashes, binaries, meter and build identities.

Median elapsed and CPU times in ms (baseline / optimized), and peak RSS
in KiB (unchanged in both runs):

| Workload | Run 1 elapsed | Run 1 CPU | Run 2 elapsed | Run 2 CPU | RSS |
| --- | ---: | ---: | ---: | ---: | ---: |
| raw-rgb-psd | 213.64 / 61.93 | 194.96 / 37.14 | 221.50 / 60.97 | 199.73 / 41.10 | 43,776 |
| rgb-zip-psb | 220.19 / 60.64 | 211.97 / 51.29 | 215.67 / 54.08 | 207.09 / 46.34 | 43,776 |
| gray16-control | 208.02 / 197.97 | 182.32 / 180.17 | 218.98 / 212.11 | 189.98 / 187.73 | 62,208 |
| alpha8-control | 253.56 / 238.91 | 231.38 / 217.60 | 271.47 / 254.91 | 237.67 / 228.72 | 49,920 |

Raw opaque RGB PSD elapsed medians improved 71.0–72.5% and CPU medians
79.4–81.0%; ZIP RGB PSB elapsed improved 72.5–74.9% and CPU improved
75.8–77.6%. Both controls improved in elapsed and CPU medians in the two
release-optimized reduced-worker runs, with no increase in peak RSS.
Earlier exploratory -O2 prototypes showed 3.9–6.3% increases in grayscale
control CPU medians; the -O3 measurements above did not reproduce them.
Confirm the absence of repeatable material control regressions in matched
native release builds. These measurements are workload-specific and do
not establish native or installed performance guarantees.

Local declaration documentation passed 1,411/1,411; documentation
regressions 8/8, qualification tooling 23/23, fixture infrastructure 25/25
and sequence evidence 24/24. All 100 bundled fixtures and their references
passed across 37 families. The 24 strict LFS pointer identities match the
existing catalog, but the actual objects must be hydrated for strict
qualification. The changed reader compiled with -Wall -Wextra -Werror.

## Native release qualification

Baseline `4e064f7d5811bc7946c98247c89127e9ec94f698` and candidate
`10ec4643eafee4203b5b4138e3048c2583c9108a` were built with identical
release options on Debian 13.5 amd64 under WSL2 (kernel 6.18.58.1 and
WSLg 1.0.79). The builds used GCC 14.2.0, Vala 0.56.18, Meson 1.7.0,
Ninja 1.12.1, GTK 4.18.6, GLib 2.84.4, Little CMS 2.16 and zlib 1.3.1.
The decoder SDKs included libavif 1.2.1, libheif 1.23.6, libjxl 0.11.2,
libuhdr 2.0.2, KTX 4.4.2 and ASTC 5.2.

The Additional still-image decoder test passed on both native workers.
All 250 non-ICC responses matched byte for byte, including metadata.
The 149 rejected requests produced zero output, and the 101 accepted
requests retained their exact responses. Both workers passed the real
embedded ICC fixture. The converted linear RGBA pixel was approximately
`(0.215867579, 0.215863898, 0.215861633, 1.0)` with identical metadata.

The [first run](evidence/psd-native-release.json), [repeat](evidence/psd-native-release-repeat.json)
and [CPU-pinned check](evidence/psd-native-release-control-check.json)
each verified all 168 complete responses across 21 rounds per workload.
The tables use the worker meter's medians.

| Run | Workload | Elapsed baseline → candidate (ms) | CPU baseline → candidate (ms) | Peak RSS baseline → candidate (KiB) |
| --- | --- | ---: | ---: | ---: |
| 1 | raw-rgb-psd | 140.46 → 61.93 (-55.9%) | 125.57 → 45.52 (-63.7%) | 60,180 → 60,164 |
| 1 | rgb-zip-psb | 134.69 → 58.14 (-56.8%) | 122.57 → 45.81 (-62.6%) | 60,224 → 60,228 |
| 1 | gray16-control | 169.77 → 171.38 (+0.9%) | 123.38 → 126.17 (+2.3%) | 78,652 → 78,640 |
| 1 | alpha8-control | 159.49 → 166.54 (+4.4%) | 143.21 → 149.71 (+4.5%) | 66,368 → 66,348 |
| 2 | raw-rgb-psd | 136.98 → 60.07 (-56.1%) | 122.22 → 45.32 (-62.9%) | 60,204 → 60,192 |
| 2 | rgb-zip-psb | 134.87 → 58.25 (-56.8%) | 123.24 → 45.95 (-62.7%) | 60,224 → 60,268 |
| 2 | gray16-control | 168.49 → 170.47 (+1.2%) | 124.99 → 124.76 (-0.2%) | 78,600 → 78,612 |
| 2 | alpha8-control | 161.08 → 165.71 (+2.9%) | 144.49 → 149.55 (+3.5%) | 66,308 → 66,360 |
| Pinned | raw-rgb-psd | 152.36 → 75.47 (-50.5%) | 125.80 → 49.01 (-61.0%) | 60,304 → 60,304 |
| Pinned | rgb-zip-psb | 130.77 → 53.18 (-59.3%) | 123.68 → 46.51 (-62.4%) | 60,368 → 60,388 |
| Pinned | gray16-control | 149.67 → 151.16 (+1.0%) | 123.37 → 124.31 (+0.8%) | 78,772 → 78,800 |
| Pinned | alpha8-control | 185.36 → 188.54 (+1.7%) | 150.83 → 155.76 (+3.3%) | 66,488 → 66,464 |

Opaque RGB elapsed time fell 50.5–59.3% and CPU time fell 61.0–63.7%.
The largest absolute change in median peak RSS was 52 KiB. Grayscale
elapsed time increased 0.9–1.2%, with CPU changes ranging from a 0.2%
decrease to a 2.3% increase. The merged-alpha control remains open.
Its median CPU time rose 3.3–4.5% across the three runs, including the
pinned run, and elapsed time rose 1.7–4.4%. GCC emitted extra stack
traffic in the unchanged generic pixel loop. Diagnostic variants did
not reliably recover the CPU time, so the supplied implementation was
retained and the performance gate remains unresolved.

Native documentation coverage passed 1,411/1,411, along with all
supporting checks. All 29 mandatory tests passed on Xvfb and all 29
passed on WSLg Wayland. Foundation and strict qualification passed,
including 138 strict independent comparisons and maximum-resource
checks. The public header, VAPI, GIR, typelib and shared library matched
the baseline byte for byte. The library retained 44 exported symbols
and SONAME `libmajoris-image.so.0`.

The Debian runtime, development and GIR packages built successfully
with all 29 package-build tests passing. Installed-only foundation and
strict qualification passed using those exact packages in a disposable
Debian 13 QEMU testbed. The machine-isolated installed API autopkgtest
also passed, exercising namespaces, Xvfb, consumer loading and the
installed private worker. Physical HDR scanout remains unverified.

# PCX raw scanline performance Priority 1 — 0.1.39

Based on qualified commit `8ed18136bd658706ba6b5c063d24644aefd183ab`,
uncompressed PCX rows use a checked read-only span of the existing encoded
input. Only RLE rows require temporary scanline storage. The existing
RLE helper, pixel conversion, palette/trailer interpretation, validation,
input and output limits, and transport remain unchanged. There are no API,
ABI, dependency, test registration or fixture changes.

The mandatory legacy regression adds 45 requests: 16 exact valid raw/RLE
responses and 29 malformed controls. All 182 legacy requests passed on
matched baseline, optimized and UBSan reduced-worker builds; all 182
baseline/candidate statuses and complete responses matched, including 88
successful outputs and 94 rejections. All existing XPM2 regressions remain
included.

The opt-in measurement uses the existing worker meter and 3072-by-2048
workloads within 32 MiB. Two separate 21-round runs (420 worker invocations)
were verified against complete independent wire oracles. The reports
[run 1](evidence/pcx-reduced-worker.json) and
[run 2](evidence/pcx-reduced-worker-repeat.json) retain all raw observations,
binary/source identities and hashes. GCC 14.2.0 -O2 matched reduced legacy
worker builds use actual legacy decode, encoded input, geometry, allocation,
validation, dispatch and transport helpers with the ordinary 32 MiB limit.
They are not native SDK workers and are not shipped as such.

Median elapsed and CPU time in ms (baseline / optimized), and peak RSS in
KiB (unchanged in both runs):

| Workload | Run 1 elapsed | Run 1 CPU | Run 2 elapsed | Run 2 CPU | RSS |
| --- | ---: | ---: | ---: | ---: | ---: |
| raw-rgb | 100.96 / 71.61 | 74.52 / 45.66 | 100.10 / 69.92 | 75.95 / 45.38 | 43,784 |
| raw-gray | 74.90 / 60.18 | 60.03 / 45.96 | 69.10 / 59.15 | 54.71 / 47.03 | 31,496 |
| raw-indexed4 | 65.75 / 63.47 | 53.67 / 52.00 | 60.93 / 56.20 | 51.81 / 45.18 | 28,424 |
| rle-rgb-repeat | 42.76 / 43.05 | 32.38 / 32.84 | 38.53 / 40.56 | 31.22 / 33.20 | 25,992 |
| rle-rgb-literals | 104.34 / 111.29 | 81.78 / 84.05 | 100.03 / 101.32 | 79.06 / 77.22 | 43,784 |

Raw RGB elapsed medians improved 29–30% and CPU medians 39–40%. Raw gray
elapsed improved 14–20%; raw indexed elapsed improved 3–8%. RSS was
unchanged. Repeat-heavy RLE CPU medians increased 1.4% and 6.3%; literal
RLE CPU medians increased 2.8% in one run and decreased 2.3% in the other.
The RLE helper remains unchanged, but variation in the controls warrants
native matched measurements before the performance priority is closed.
These are workload-specific observations, not a universal guarantee.

Local declaration documentation passed 1,406/1,406; documentation
regression 8/8, qualification tooling 23/23, fixture infrastructure 25/25,
and sequence evidence regression 24/24. All 100 bundled fixture files
and their references passed across 37 families; all 24 strict LFS pointer
identities match the existing catalog, but the actual objects must be
hydrated for strict native qualification.

### Native Debian 13 release qualification

The 808-entry ZIP contained 770 files and matched SHA-256
`bd6a016ec769a7a3f3ff340e0ecbd7e140c29716f1a1944a48e603d1347b1a94`.
The baseline was `8ed18136bd658706ba6b5c063d24644aefd183ab` and the
tested implementation was `00fe71c609ea74f5928f574ddb4ae0f989ceedb7`.
All 24 LFS objects matched their pinned hashes and sizes. The pointers
and frozen fixtures were retained.

The builds used identical Meson release options and prefix `/usr` on
Debian 13.5 under WSL2 kernel 6.18.58.1. The toolchain was GCC/G++ 14.2.0,
Vala 0.56.18, Meson 1.7.0, Ninja 1.12.1, GTK 4.18.6 and GLib 2.84.4.
The pinned SDKs included libavif 1.2.1, libheif 1.23.6, libjxl 0.11.2,
libultrahdr 2.0.2, KTX 4.4.2 and ASTC 5.2. Native display tests used
GSK OpenGL with Mesa 25.0.7 on WSLg 1.0.79 and Xvfb. Bubblewrap namespaces
worked. No new compiler diagnostic messages appeared. The generated public
C header, VAPI, GIR, typelib and shared library matched the baseline byte for byte,
with all 44 exports and SONAME `libmajoris-image.so.0` preserved.

| Gate | Observed result |
| --- | --- |
| Declarations and supporting tests | 1,406/1,406 declarations. All 56 standalone regressions passed. |
| Fixtures | 100 bundled, 119 strict, 37 format families and twelve pinned camera RAW assets |
| Differential audit | 182/182 identical complete responses and statuses, including 16 valid and 29 malformed new PCX requests |
| Native display suites | 29/29 on Xvfb and 29/29 on WSLg Wayland |
| Foundation and strict | Installed consumers, GIR, typelib and ABI passed. 138 independent comparisons and 138 staged-install presentations passed. |
| Debian packaging | All 29 package-build tests passed |
| Installed-only | Foundation and strict passed with the three exact new packages |
| Installed API | Existing autopkgtest passed in the machine-isolated Debian 13.8 QEMU guest |

The candidate and baseline passed the same expanded legacy test. The audit
compared complete wire metadata, pixels and exit status. All rejected
inputs returned no bytes. Native suites completed without failures,
skips, timeouts or unexpected passes. Strict qualification covered maximum
SDR and HDR preparation, sandboxed loading and resource checks. The
installed-only strict gate passed all 138 presentations against the
actual packages. Package inspection verified dependency metadata and the
private worker at `/usr/libexec/majoris-image-decode`.

### Matched PCX worker performance

The native reports use the supplied profiler and existing worker meter.
Each run contains 21 alternating rounds on five workloads, for 210
verified responses per report. The original 32 MiB encoded-input ceiling
and worker resource limits were used. Every complete response matched
its independent pixel and metadata oracle. Raw observations and worker,
meter, source and response hashes are retained in the
[first native report](evidence/pcx-native-release.json) and
[repeat native report](evidence/pcx-native-release-repeat.json).
The reduced-worker results above are historical.

| Run | Workload | Elapsed baseline → candidate (ms) | CPU baseline → candidate (ms) | Peak RSS baseline → candidate (KiB) |
| --- | --- | ---: | ---: | ---: |
| 1 | raw-rgb | 68.41 → 63.88 (-6.6%) | 53.64 → 48.30 (-9.9%) | 60,200 → 60,212 |
| 1 | raw-gray | 60.35 → 57.32 (-5.0%) | 45.34 → 44.01 (-2.9%) | 47,940 → 47,920 |
| 1 | raw-indexed4 | 58.99 → 56.78 (-3.7%) | 43.94 → 42.64 (-3.0%) | 44,856 → 44,876 |
| 1 | rle-rgb-repeat | 48.56 → 47.99 (-1.2%) | 35.77 → 35.10 (-1.9%) | 42,448 → 42,440 |
| 1 | rle-rgb-literals | 77.77 → 77.01 (-1.0%) | 61.77 → 61.37 (-0.7%) | 60,224 → 60,228 |
| 2 | raw-rgb | 69.59 → 63.94 (-8.1%) | 53.46 → 48.87 (-8.6%) | 60,352 → 60,384 |
| 2 | raw-gray | 60.55 → 58.25 (-3.8%) | 47.23 → 44.13 (-6.6%) | 48,112 → 48,112 |
| 2 | raw-indexed4 | 57.72 → 56.50 (-2.1%) | 43.32 → 43.54 (+0.5%) | 45,020 → 45,040 |
| 2 | rle-rgb-repeat | 48.61 → 47.70 (-1.9%) | 35.54 → 34.23 (-3.7%) | 42,544 → 42,604 |
| 2 | rle-rgb-literals | 77.90 → 77.65 (-0.3%) | 63.00 → 62.65 (-0.6%) | 60,372 → 60,404 |

Raw RGB and grayscale elapsed and CPU medians improved in both runs.
Indexed elapsed improved in both runs. Indexed CPU increased by 0.5% in
the repeat, while the pooled median of all 42 samples per worker fell
from 43.48 to 42.94 ms. Pooled raw RGB elapsed and CPU fell from 69.30 to
63.89 ms and 53.61 to 48.43 ms. The repeat-heavy RLE control improved in
both runs. Literal-heavy RLE pooled CPU changed from 61.98 to 62.07 ms.
Peak RSS medians differed by at most 60 KiB across the ten comparisons.
No repeatable material RLE or worker memory regression was observed.

Qualification needed no changes to the supplied implementation. The raw
path uses the checked encoded span and RLE retains its existing scratch
buffer and decoder. No new runtime dependencies, frameworks, resource
limits or test registrations were introduced. Logs, package files, ABI
checks and installed qualification evidence are in
`build-pcx-priority1/`. Physical HDR scanout remains unverified.

# XPM2 CRLF Raster Boundary Correctness Priority 1 — 0.1.39

Based on qualified commit `a1da938122ef05deca325608cd90d965a771c2e8`,
plain XPM2 raster line storage now reserves space for the optional carriage
return before the newline in addition to the terminating NUL. Previously
the row buffer could reject a valid CRLF row of 4095 bytes or longer, while
the identical LF raster succeeded. The existing 4096-byte minimum buffer
capacity is retained; only plain XPM2 may require one additional byte.
Quoted XPM3 capacity, exact raster length, palette lookup, alpha, geometry
and resource limits are unchanged.

The existing Legacy bitmap decoder pixels and rejection test includes 58
focused requests: 25 valid exact-wire cases and 33 malformed controls.
It exercises the 4094/4095/4096-byte boundary, both line endings, two
distinct rows, transparent and opaque colors, multibyte symbols up to 32
characters, the 8192-pixel side limit, a final row at EOF, and a quoted
XPM3 control. Short and oversized rows and embedded carriage returns in
XPM3 strings are rejected without partial output.

Local GCC 14.2.0 -O2 reduced-worker builds used the actual legacy reader,
shared input, geometry, allocation, validation and transport helpers and
the relevant content dispatch, with the ordinary encoded-input ceiling.
The candidate and an additional UBSan build each passed all 137 legacy
requests, including the 58 new requests. Across all 58 baseline/candidate
comparisons, 12 valid CRLF inputs were newly accepted, and all remaining
responses were unchanged. The original reader fails the newly registered
boundary regression. This reduced harness is not a full native worker
and is not shipped as one.

Declaration documentation passed 1,402/1,402, documentation regressions
8/8, qualification tooling regressions 23/23, fixture infrastructure
regressions 25/25 and sequence evidence regressions 24/24. All 100 bundled
fixtures and their references were verified across 37 format families.
The 24 retained Git LFS pointer identities match the strict catalog;
the actual objects must be hydrated before strict qualification.

### Native Debian 13 release evidence

The 805-entry candidate ZIP matched SHA-256
`7f278abeb24ab282e446a17046c3e5d48734f4b65580bea3b33f57f3eb533b9e`
and the supplied workspace. The native comparison baseline was
`a1da938122ef05deca325608cd90d965a771c2e8`. The tested implementation
and regression sources are recorded at `886b28ac5d1efa55d066dd160603c5180781c880`.
All 24 LFS assets were retrieved and verified against their size and
SHA-256. Their tracked pointers and the frozen references were retained.

Both builds used Debian 13.5 on WSL2 kernel 6.18.58.1, GCC/G++ 14.2.0,
Vala 0.56.18, Meson 1.7.0, Ninja 1.12.1, GTK 4.18.6 and GLib 2.84.4.
Meson used release settings and prefix `/usr`. The pinned stack included
libavif 1.2.1, libjxl 0.11.2, libheif 1.23.6, libultrahdr 2.0.2,
KTX 4.4.2 and ASTC 5.2. GSK OpenGL used Mesa 25.0.7 on WSLg Wayland and
Xvfb. Bubblewrap namespace creation passed. No new compiler diagnostic
messages were observed. The generated public C header, VAPI, GIR and
shared library matched the baseline byte for byte. All 44 exports and
SONAME `libmajoris-image.so.0` were preserved.

| Gate | Observed result |
| --- | --- |
| Declaration documentation | 1,402/1,402 |
| Fixture coverage | 100 bundled cases, 119 strict cases, 37/37 families |
| Native legacy worker | 137/137 requests |
| Focused XPM | 58/58, including 25 valid and 33 malformed |
| Native suites | 29/29 on Xvfb and 29/29 on WSLg Wayland |
| Foundation | C, Vala, PyGObject, GIR, typelib and ABI passed |
| Strict | 138 independent comparisons and 138 staged-install presentations |
| Debian packaging | All 29 package-build tests passed |
| Installed-only | Foundation and strict passed with the three exact new packages |
| Installed API | Existing autopkgtest passed under machine isolation |

The full native worker corrected all 12 previously rejected valid CRLF
requests. The remaining 46 focused statuses and outputs were unchanged
against the baseline. The candidate matched exact pixel and metadata
oracles at 4,094, 4,095 and 4,096 raster bytes, at the 8,192-pixel width
limit, with symbols up to 32 bytes, both line endings and final rows at
EOF. Transparency and opaque palette entries remained exact. Malformed
controls produced zero output. Plain XPM2 adds at most one byte to row
capacity, and quoted XPM3 capacity is unchanged. The native suites had
zero failures, skips, timeouts or unexpected passes. No extra profiling
was indicated by the native tests.

Strict qualification included the twelve pinned camera RAW assets,
maximum SDR and HDR preparation and sandboxed loading. Package inspection
verified the contents, modes and dependencies of `libmajoris-image-0`,
`libmajoris-image-dev` and `gir1.2-majorisimage-0.1`, including the private
decoder at `/usr/libexec/majoris-image-decode`. The exact newly built packages
were tested in the disposable Debian 13.8 QEMU guest with functional
namespaces. Installed strict passed 138 presentations and maximum SDR
and HDR checks.

Build logs, the differential audit, strict evidence, package files and
installed results are retained in `build-xpm2-priority1/`. Qualification
required no implementation changes beyond the supplied correction and
tests. Historical BMP and Netpbm evidence was preserved. Physical HDR
scanout remains unverified.

# BMP fixed-byte decoding performance Priority 1 — 0.1.39

Based on commit `76cf656cc33d0c895490ab32cb763a5e7935ce93`, the existing
BMP pixel loop now uses direct BGR/BGRX byte conversion for ordinary
uncompressed 32-bit BI_RGB as well as 24-bit BGR. BI_RGB always ignores
the fourth source byte and emits opaque RGBA8. The mask validation, explicit
bitfield path, high-precision path, RLE, row bounds, orientation, allocation,
color management and final transport remain unchanged. No API, ABI,
dependency, fixture, resource limit or test registration change is required.

The [matched reduced-worker report](evidence/bmp-reduced-worker.json)
records 21 alternating rounds for four 3072-by-2048 workloads (168 verified
worker invocations). Every metadata and pixel byte matched an analytical
oracle. The ordinary BGRX encoded size is 25,165,878 bytes, below the
32 MiB non-RAW input ceiling. The earlier exploratory 48 MiB BMP decoder
probe did not exercise a valid full-worker input and is superseded by
these bounded workloads. GCC 14.2.0 -O2 matched extracted BMP decoder builds
used actual shared geometry, validation, transport and bounded input helpers.
The reduced harness applies the normal 32 MiB BMP admission limit, and
stubs ICC/calibrated conversion; it is not a production worker and is not
shipped as one. The existing worker meter captures separate child RSS.

Median elapsed/CPU times in ms and peak RSS in KiB:

| Workload | Elapsed before / after | CPU before / after | RSS before / after |
| --- | ---: | ---: | ---: |
| BGRX bottom-up | 162.97 / 79.40 | 143.39 / 45.81 | 49,920 / 49,920 |
| BGRX top-down | 164.35 / 63.17 | 138.92 / 42.94 | 49,920 / 49,920 |
| BGR24 control | 55.65 / 52.11 | 39.76 / 36.52 | 43,648 / 43,648 |
| Explicit RGBA bitfields control | 215.99 / 214.48 | 194.12 / 193.94 | 49,792 / 49,792 |

The BGRX medians improve by 2.05–2.60 times elapsed and 3.13–3.24 times CPU.
Neither control exhibits a material median regression in this matched report.
These observations do not establish native GTK, sandboxed or installed
performance. Follow the [native reproduction recipe](TESTING.md#bmp-fixed-byte-decoding-performance)
with matched release workers and record actual toolchain/SDK versions.

Local validation:

- Reduced baseline, candidate and UBSan candidate: 12 BMP raster requests
  each (nine exact valid responses, three rejected malformed inputs).
  Also 96 independent patterned BMP requests across the three variants:
  both BGR/BGRX layouts, both orientations, four geometries and truncation.
- Declaration documentation 1,401/1,401; documentation regression 8/8;
  qualification gate regression 23/23; fixture infrastructure 25/25;
  sequence evidence regression 24/24. The 100 bundled fixtures and their
  references verify across all 37 format families.
- The native color regression now compares calibrated and embedded-ICC BGRX
  with the existing checked BGR24 inputs. Real color conversion and the full
  native worker, GTK, sandbox, packaging and installed qualification were
  not run locally: Meson, Vala and native development SDKs are unavailable.
  The strict all-assets verification cannot pass in this source archive
  until the 24 Git LFS objects (12 camera assets and 12 pixel references)
  are hydrated; their pointer identities match the qualified catalog.
- No new hardware qualification is claimed. Earlier qualified evidence below
  remains historical for the release before this production change.

### Native Debian 13 qualification

The 804-entry ZIP matched the candidate worktree and had SHA-256
`ce43e1d1daac83aea14505960c123be9ae8709f22a4b60a4aeb2d1514b5e6a5f`.
The measured baseline was `76cf656cc33d0c895490ab32cb763a5e7935ce93`.
The candidate implementation was committed before measurement at
`197cb0b1e1537ecaec6ef8732eabb6965ca2d572`. All 24 LFS objects were
hydrated from their verified hashes and sizes. The pointers remained
unchanged.

Both builds used Debian 13.5 on WSL2 kernel 6.18.58.1 with identical Meson
release options at optimization level 3 and prefix `/usr`. The toolchain
was GCC/G++ 14.2.0, Vala 0.56.18, Meson 1.7.0, Ninja 1.12.1, GTK 4.18.6
and GLib 2.84.4. The established codec SDKs included libavif 1.2.1,
libjxl 0.11.2, libheif 1.23.6, libultrahdr 2.0.2, KTX 4.4.2 and ASTC 5.2.
The display tests used GSK OpenGL and Mesa 25.0.7 on WSLg Wayland and
Xvfb. Bubblewrap namespace creation passed. The candidate introduced
no new compiler diagnostic messages. The header, VAPI, GIR and shared
library matched the baseline byte for byte, including all 44 exports
and SONAME `libmajoris-image.so.0`.

The [native release report](evidence/bmp-native-release.json) contains
four workloads with 21 alternating rounds each. All 168 complete
responses matched independent metadata and pixel oracles. Both BGRX
inputs are 25,165,878 bytes and remain under the ordinary 32 MiB
encoded-input ceiling. Each timing and RSS observation refers to the
metered child process with the existing resource limits.

| Workload | Elapsed before → after (ms) | CPU before → after (ms) | Peak RSS before → after (KiB) |
| --- | ---: | ---: | ---: |
| bgrx-bottom-up | 112.13 → 68.43 | 96.74 → 53.14 | 66,232 → 66,216 |
| bgrx-top-down | 110.87 → 69.30 | 95.03 → 53.13 | 66,192 → 66,208 |
| bgr24-control | 63.79 → 62.70 | 48.69 → 46.94 | 60,084 → 60,064 |
| rgba-bitfields-control | 143.21 → 144.41 | 126.20 → 127.55 | 66,220 → 66,216 |

Median BGRX elapsed fell 39.0% bottom-up and 37.5% top-down. CPU fell
45.1% and 44.1%. The 24-bit control improved slightly, and the explicit
bitfields control varied by about 1% in elapsed and CPU time. Worker
peak RSS medians differed by no more than 20 KiB. These observations
show no material control or memory regression. The separate
reduced-worker measurements are historical.

| Gate | Result |
| --- | --- |
| Source and fixtures | 1,401/1,401 declarations, 8 documentation, 23 qualification tooling and 25 fixture regressions passed |
| Fixture coverage | 100 bundled cases, 119 strict cases and 37 format families |
| Mandatory Xvfb and WSLg Wayland tests | 29/29 on each display |
| Foundation | C, Vala, PyGObject, GIR, typelib and ABI passed |
| Strict | 138 independent comparisons and 138 staged-install presentations |
| Debian packaging | All 29 package-build tests passed |
| Installed-only | Foundation and strict passed with the exact new packages |
| Installed API | Autopkgtest passed in a machine-isolated Debian QEMU guest |

Native suites recorded zero failures, skips, timeouts or unexpected passes.
BMP regression coverage included both row orientations, arbitrary unused
fourth bytes, exact opaque RGBA8, truncation with zero output, BGR24,
explicit bitfields, RGB565 and high-precision samples. The native worker
passed real V4 calibrated color and V5 embedded ICC comparisons for BGRX.
Strict qualification included twelve pinned camera RAW files and maximum
SDR, maximum HDR and concurrent HDR preparation checks.

Package inspection verified `libmajoris-image-0`, `libmajoris-image-dev`
and `gir1.2-majorisimage-0.1`, dependency metadata and the executable
worker at `/usr/libexec/majoris-image-decode`. The guest used Debian
13.8 and kernel 6.12.117. Installed strict qualification passed all 138
catalog presentations and both maximum raster checks. The build, test,
ABI, package and installed evidence is retained in `build-bmp-perf/`.
Qualification required no further production edits or dependencies.
Physical HDR scanout remains unverified.

# Netpbm Collection Performance Evidence Priority 2 — 0.1.39

Based on qualified commit `b0819db51eae78dc98c915627986b2b95240178c`,
this evidence-only candidate adds the matched Netpbm runner described in
[testing](TESTING.md#netpbm-collection-performance). Production code, ABI,
protocol, resource limits, dependencies, fixtures and test registration
inventory are unchanged. The original unoptimized comparison baseline is
`768990c1c8fab07907f98803abbea86a4b80ddc6`, not the already optimized
Priority 2 archive used for the preceding delimiter-regression comparison.

Local GCC C11 -O2 reduced-worker builds used the identical extracted
legacy-worker harness, shared geometry, indexed output and encoded-input
helpers and the actual reader sources, whose Git blob hashes match the pinned
revisions. The existing compiled native meter measured nine alternating rounds
for 15 workloads and 31 selections (558 worker invocations). All responses
matched independent analytical headers and complete pixel payloads. The
[raw local report](evidence/netpbm-reduced-worker.json) retains input and
response hashes, worker and meter hashes, scope, build settings and every
measurement. These are reduced-worker measurements, not a fresh Debian release
or sandbox qualification. The local harness is not shipped as an alternative
worker; the native reproduction recipe uses the actual Meson-built workers.

First-page eight-image medians (elapsed/CPU in ms; peak worker RSS in KiB):

| Workload | Elapsed before / after | CPU before / after | RSS before / after |
| --- | ---: | ---: | ---: |
| PBM | 430.00 / 78.86 | 421.20 / 68.86 | 37,708 / 21,256 |
| PGM8 full | 118.25 / 31.18 | 107.94 / 24.53 | 17,232 / 13,064 |
| PGM8 restricted | 119.68 / 62.27 | 111.56 / 55.30 | 17,228 / 13,064 |
| PGM16 full | 155.67 / 53.79 | 138.84 / 36.94 | 33,612 / 25,352 |
| PGM16 restricted | 157.24 / 83.75 | 138.41 / 65.79 | 33,612 / 25,352 |
| PPM8 | 169.12 / 59.42 | 150.59 / 39.80 | 33,616 / 29,448 |
| PAM16 alpha | 59.08 / 46.50 | 49.43 / 33.83 | 21,324 / 19,208 |

All multi-image median elapsed and CPU observations improved, including
middle and last selections. Single-image child RSS was unchanged for all
seven controls. Full-range PGM16 single-image medians increased from
24.37 to 29.36 ms elapsed and 20.70 to 24.02 ms CPU. A further 21 alternating
rounds (42 more validated invocations) measured 27.08 to 28.67 ms elapsed
and 22.64 to 25.18 ms CPU, with unchanged 11,016 KiB RSS; see the
[control report](evidence/netpbm-reduced-worker-pgm16-control.json).
This residual local cost merits matched native confirmation; no speculative
decoder change or performance-neutral claim is made.

### Matched Debian 13 release evidence

The 762-entry archive matched SHA-256
`3388059f8e1aaa4c4623dbac2e329c3af89a800ba71c013be3c6899c35c9ee6c`.
The benchmark compared the original unoptimized commit
`768990c1c8fab07907f98803abbea86a4b80ddc6` with production commit
`b0819db51eae78dc98c915627986b2b95240178c`. All 42 production entries
matched the qualified candidate's Git blobs. The fresh library and worker
were byte-identical to the earlier qualified Netpbm release build.
Git LFS retrieval and integrity checks passed, and the 24 hydrated files
matched their pinned sizes and hashes.

Both workers used identical Meson release options and resource limits
on Debian 13.5, WSL2 kernel 6.18.58.1, GCC/G++ 14.2.0, Vala 0.56.18,
Meson 1.7.0, Ninja 1.12.1, GTK 4.18.6 and GLib 2.84.4. The pinned
codec SDKs included libavif 1.2.1, libjxl 0.11.2, libheif 1.23.6,
libultrahdr 2.0.2 and KTX 4.4.2. The renderer was GSK OpenGL with Mesa
25.0.7 on WSLg Wayland and Xvfb. The fixture environment used Python
3.13.5, Pillow 12.3.0, NumPy 2.2.4 and tifffile 2025.3.30. Bubblewrap
namespaces worked. No new compiler diagnostics were observed.

The nine-round [native report](evidence/netpbm-native-release.json)
covers 15 workloads, 31 selections and 558 invocations. The 21-round
[single-image controls](evidence/netpbm-native-controls.json) add 126
invocations. Each invocation matched the exact analytical metadata and
pixel payload. The reports contain worker, meter, fixture and response
SHA-256 hashes and all per-round measurements. The retained reduced-worker
reports remain historical.

First selection medians for the eight collections are shown below.
The complete 31-selection table is in `build-netpbm-perf/matched-netpbm.md`.

| Workload | Elapsed before → after (ms) | CPU before → after (ms) | Peak RSS before → after (KiB) |
| --- | ---: | ---: | ---: |
| pbm-4 | 72.59 → 40.46 | 63.13 → 31.13 | 52,068 → 35,616 |
| pbm-8 | 96.10 → 42.51 | 86.08 → 32.31 | 54,168 → 37,692 |
| pgm8-full-8 | 75.89 → 32.25 | 70.66 → 27.77 | 33,684 → 29,540 |
| pgm8-restricted-8 | 75.37 → 46.65 | 70.61 → 42.30 | 33,664 → 29,480 |
| pgm16-full-8 | 91.93 → 45.49 | 84.34 → 36.66 | 50,120 → 41,804 |
| pgm16-restricted-8 | 89.96 → 58.05 | 82.55 → 51.30 | 50,088 → 41,792 |
| ppm8-8 | 91.02 → 46.59 | 84.33 → 40.73 | 50,080 → 45,868 |
| pam16-alpha-8 | 44.93 → 38.88 | 40.61 → 34.99 | 37,792 → 35,640 |

All 24 multi-image selections improved in median elapsed and CPU time.
The native controls did not reproduce the reduced-worker full-range PGM16
slowdown. Full-range PGM16 CPU moved from 25.89 to 25.62 ms,
restricted PGM16 from 26.04 to 26.08 ms, and full-range PGM8 from 22.48 to
22.05 ms. The elapsed ranges overlapped for all three controls. Median
peak RSS changed by no more than 24 KiB. The 0.04 ms restricted PGM16
increase was within observed round variation, with a median paired
change of −0.27 ms. No material single-image regression was established.

| Gate | Observed result |
| --- | --- |
| Source, fixture and tooling | 1,398 declarations, 56 supporting regressions, 24 tooling regressions, 100 bundled cases, 119 strict cases, 37 families and 768 exact analytical presentations |
| Native tests | 29/29 on Xvfb and 29/29 on WSLg Wayland |
| Targeted tests | Sequence performance evidence and indexed image fidelity passed separately |
| Foundation | Installed C, Vala, PyGObject, GIR, typelib and ABI passed |
| Strict | 138 independent comparisons and 138 staged-install presentations |
| Debian packaging | All 29 package-build tests passed |
| Installed-only | Foundation and strict passed against the three exact new packages |
| Installed API | Autopkgtest passed under machine isolation in Debian QEMU |

All native suites completed without failures, skips, unexpected passes
or timeouts. The 44 exports and SONAME `libmajoris-image.so.0` were
preserved. The package inspection, qualification logs and exact package
files are retained in `build-netpbm-perf/`. The delivered source and
test implementation needed no repairs. No runtime dependency, worker
protocol, registration or production source changed. Physical HDR scanout
remains unverified.

# Netpbm Collection Delimiter Correctness Priority 1 — 0.1.39

This candidate extends the Netpbm Priority 2 optimization below (GitHub base
`768990c1c8fab07907f98803abbea86a4b80ddc6`, source archive SHA-256
`8654f222a7e1d64545f3223b916c14c3c53a1c7c565b9a7038f81020a2661`).
For binary P4/P5/P6 raster delimiters, CR followed by a first sample of LF
is no longer mistaken for CRLF when a complete next-image magic immediately
follows the CR-only raster. The existing exact remaining-length case is
preserved. Otherwise CRLF remains preferred, including ambiguous inter-image
gaps. Only a bounded magic-token check is added; the normal parser still
validates every subsequent header and raster. No scanning, backtracking,
new protocol, dependency or allocation is introduced.

The mandatory indexed worker test now checks CR, CRLF and LF delimiters,
odd-width PBM, 8/16-bit PGM and PPM, header comments and byte values resembling
whitespace or magic, first/middle/last selections, default selection, exact
pixels and metadata, plain/PAM following images, invalid tails and limits.
The previous Priority 2 worker fails the new CR-only collection regression.
Warning-clean optimized and UBSan reduced native workers using the actual
legacy reader and shared geometry, indexed output and input helpers passed
the 51 legacy test groups and expanded Netpbm suite. Declaration coverage
is 1,382/1,382; all 77 supporting regressions passed, 100 bundled fixture files
and all 37 format families verified, and all 768 available analytical sequence
presentations matched.

The Priority 2 selected-raster optimization is retained. A local audit build
counted one RGBA allocation for the first and last selections of an eight-page
PBM collection and an eight-page collection containing the repaired delimiter.
Ordinary eight-page PBM responses matched the previous candidate byte for byte.
Five alternating reduced-worker meter rounds showed unchanged median child
peak RSS (21,256 KiB); elapsed medians for first/last selection were 22.65/22.22
ms before and 23.84/25.45 ms after. These short local measurements are not
a native performance qualification or evidence of a statistically established
regression. No new performance claim is made. Reproducible Netpbm performance
evidence remains a separate Priority 2 follow-up.

### Debian 13 release qualification

The 759-entry candidate ZIP matched SHA-256
`2db021929b301733cffd2ec01e62d86298e414f118a080046d57a6eeba4eef85`.
The Git baseline was `768990c1c8fab07907f98803abbea86a4b80ddc6`. The
workspace matched the candidate, and the candidate differed from the
Priority 2 archive in the six scoped files. Git LFS retrieval and integrity
checks passed. The 24 hydrated assets matched their pinned hashes and sizes
and the workspace pointers remained intact.

The native build used Debian 13.5 on WSL2 kernel 6.18.58.1, GCC/G++ 14.2.0,
Vala 0.56.18, Meson 1.7.0, Ninja 1.12.1, GTK 4.18.6 and GLib 2.84.4.
Meson used release optimization with `--prefix=/usr`. Both displays used
GSK OpenGL and Mesa 25.0.7. The established pinned codec dependencies
and bubblewrap namespaces worked. The native release introduced no compiler
diagnostics relative to the preceding qualification. The packaged and native
libraries retained the same 44 exports and SONAME `libmajoris-image.so.0`.

| Gate | Observed result |
| --- | --- |
| Declarations | 1,382/1,382 |
| Standalone checks | 8 documentation, 23 qualification tooling, 25 fixture tests passed |
| Fixture verification | 100 bundled, 119 strict, 37 families and 768 exact analytical presentations |
| Mandatory tests | 29/29 on Xvfb and 29/29 on WSLg Wayland |
| Targeted indexed test | Passed separately under Xvfb |
| Foundation | Installed C, Vala and PyGObject, GIR, typelib and ABI passed |
| Strict | 138 independent comparisons and 138 staged-install presentations across 119 cases |
| Debian packages | All 29 package-build tests passed |
| Installed-only qualification | Foundation and strict passed against the three newly built packages |
| Installed API | Autopkgtest passed in a machine-isolated Debian 13.8 QEMU guest |

The mandatory suites had zero failures, skips, timeouts or unexpected passes.
The full worker produced exact P4/P5/P6 pixels for CR-only, CRLF and LF
delimiters, including eight- and sixteen-bit samples and an LF first raster
byte. First, middle, last and default selection metadata matched. Malformed
and truncated tails, invalid unselected rasters and oversized collections
continued to fail without a response payload. Only the selected raster is
materialized. The same regression failed on the disposable build with the
Priority 2 delimiter behavior, which returned status 3 instead of a valid
first indexed response for the CR-only case.

Package inspection verified `libmajoris-image-0`, `libmajoris-image-dev`,
`gir1.2-majorisimage-0.1`, dependency metadata, modes and the private decoder
at `/usr/libexec/majoris-image-decode`. The installed strict gate passed 138
presentations and maximum SDR/HDR checks. The exact packages, build logs,
negative-control transcript and release evidence are in
`build-netpbm-release/`. Physical HDR scanout remains unverified.

Nine alternating rounds compared the Priority 2 archive with the candidate
using the existing native worker meter and identical release settings.
The 15 first, middle, last and single-image indexed cases produced
byte-identical responses across both workers. Default responses also
matched. The largest median elapsed increase was 0.83 ms, and the
largest median worker peak RSS increase was 60 KiB. The P4 eight-page
first selection measured 43.31 to 41.38 ms elapsed, 33.34 to 32.59 ms
CPU and 37,872 to 37,828 KiB peak RSS. No material regression was
observed. The complete per-selection table and raw elapsed, CPU and RSS
samples are in `build-netpbm-release/matched-netpbm.md` and
`build-netpbm-release/matched-netpbm.json`. The wider Priority 2
benchmark remains separate.

# Netpbm Collection Optimization Priority 2 — 0.1.39

Based on `768990c1c8fab07907f98803abbea86a4b80ddc6`, Netpbm collection
selection now allocates and normalizes only the requested raster. Every
header, geometry, raster span, plain sample and restricted-range binary
sample is still validated. Packed PBM and full-range binary samples may
advance over a checked span without decoding discarded pixels. Collection
count, selection metadata, output format, limits and failure behavior
are preserved. No new protocol, cache, public API or dependency is added.
The separately identified CR/LF delimiter ambiguity in binary collections
is outside this optimization; delimiter handling is unchanged.

Warning-clean optimized and UBSan reduced native workers built from the
actual legacy reader and shared geometry, indexed output and input
helpers passed all 51 legacy test groups and the expanded Netpbm indexed
regressions. All seven raster encodings, full and restricted maxima,
alpha and both storage precisions are covered. Unselected malformed
rasters, unsupported tuples, invalid geometry and collection limits still
reject without pixels. The same suite passed the baseline. A deterministic
80-collection differential probe compared 480 valid and malformed
selection responses against the baseline without any difference. Declaration
coverage remained 1,380/1,380. All 77 supporting regressions passed
(8 documentation, 23 qualification tooling, 25 fixture and 21 profiler).
Bundled verification passed 100 files and all 37 families; all 768
available analytical sequence presentations matched.

Local performance evidence used the existing native sequence meter,
identical reduced-worker builds (C11, GCC -O2), indexed selections and
five alternating baseline/candidate rounds with binary stdout discarded
during timing. Selected responses were compared byte for byte separately.
PBM frames were 2048 x 2048 zero-packed rasters. PGM frames were
1024 x 1024 repeating byte ramps (0..255 or 0..31, respectively).
Medians below are milliseconds; peak RSS is the metered child, not the
GTK consumer or total process tree.

| Selection | Baseline elapsed | Candidate elapsed | Baseline CPU | Candidate CPU |
| --- | ---: | ---: | ---: | ---: |
| PBM 1 page | 52.51 | 52.78 | 52.27 | 52.51 |
| PBM 4 pages, first | 223.43 | 55.86 | 222.46 | 54.89 |
| PBM 8 pages, first | 374.97 | 58.59 | 372.94 | 56.50 |
| PBM 8 pages, last | 384.46 | 59.67 | 381.79 | 56.51 |
| PGM 8 pages, full range, first | 121.68 | 27.79 | 113.62 | 19.10 |
| PGM 8 pages, restricted range, first | 114.09 | 56.77 | 109.01 | 53.26 |

An audit build counted eight RGBA allocations on the baseline eight-page
workloads and one on the candidate. First-page eight-page PBM child peak
RSS was 37,708 versus 21,256 KiB; both last-page readings were about 21 MiB.
The small single-page full-range PGM control measured 17.98 versus 17.60
ms; its restricted-range counterpart measured 14.59 versus 16.93 ms.
Nine additional alternating rounds at 2048 x 2048 measured 68.08 versus
63.21 ms (full range) and 70.34 versus 65.20 ms (restricted range). These
local timings are not a native sandbox or mapped GTK performance claim.

At the time of this earlier Priority 2 candidate, native qualification
was pending. The combined implementation subsequently passed the native
gates recorded in the Priority 1 entry above. Its full matched native
performance comparison against the original reader remains pending. Physical
HDR scanout remains unverified.

# Linear HDR Parser Correctness Priority 1 — 0.1.39

Based on `c71507d2e54b63dbbebe2e7466eb3c51fc904f4c`, PFM and Radiance RGBE
now reject negative and unrepresentable dimensions before narrowing, while
representable dimensions exceeding existing limits retain the resource-limit
status. Explicit RGBE primaries are validated as complete finite coordinate
tuples and passed through the existing calibrated-color path even when white
x is zero. No public API, decoder resource policy or unrelated reader changed.

Focused native tests linked the actual linear readers and Little CMS color
path in a reduced worker, using warning-clean optimized and UBSan builds.
New header regressions, existing PFM/RGBE variants and all three frozen
linear HDR pixel references passed in both builds. The positive zero-white-x
regression uses an independent Bradford-adapted linear RGB matrix reference
and fails when only the original conversion bypass is restored. The header
regressions also fail against the original reader. Documentation coverage is
1380/1380; all 77
documentation, qualification, fixture and sequence-profiler regression
tests passed, including the compiled native resource meter. Bundled fixture
verification passed for all 100 files and 37 represented families.

### Debian 13 release qualification

The 759-entry closure ZIP matched SHA-256
`66491d6a5229384f267eb46b0dd3a912294528525628b284ccdf8eba00afaf6f`.
The baseline was `c71507d2e54b63dbbebe2e7466eb3c51fc904f4c`. Git LFS
retrieval and integrity checks passed. All 24 hydrated assets matched their
pinned SHA-256 and sizes. The commit preserves their tracked LFS pointers.

The fresh Meson release build used `--prefix=/usr` on Debian 13.5 under WSL2
kernel 6.18.58.1, with GCC/G++ 14.2.0, Vala 0.56.18, Meson 1.7.0, Ninja
1.12.1, GTK 4.18.6 and GLib 2.84.4. The existing codec stack included
Little CMS 2.16, libavif 1.2.1, libjxl 0.11.2, libheif 1.23.6 and
libultrahdr 2.0.2. The native display tests used WSLg Wayland and Xvfb
with GSK OpenGL on Mesa 25.0.7. Bubblewrap namespace creation passed.
The candidate produced no new compiler diagnostics compared with the
native baseline. Both the staged install and the binary package retained
the exact 44 baseline exports and SONAME `libmajoris-image.so.0`.

| Gate | Result |
| --- | --- |
| Declaration coverage | 1,380/1,380 |
| Standalone regressions | 8/8 documentation, 23/23 qualification tooling, 25/25 fixture |
| Fixture verification | 100 bundled cases, 119 strict cases and all 37 families |
| Sequence fixture verification | Five workloads and 768 exact presentations |
| Native Wayland suite | 29/29 |
| Xvfb integration | 9/9 |
| Profiler with native meter | 21/21 |
| Foundation | C, Vala, PyGObject, GIR, typelib and ABI passed |
| Strict | 119 cases, 138 independent comparisons and 138 staged-install presentations |
| Debian package build | 29/29 mandatory tests passed |
| Installed-only foundation and strict | Passed against the three newly built packages |
| Installed API autopkgtest | Passed under machine isolation |

The native suites reported zero failures, skips, timeouts or unexpected
passes. Strict qualification included all twelve pinned camera RAW files.
The HDR and modern worker test executed `verify_linear_headers()`. Both
formats rejected negative, unrepresentable and malformed dimensions,
and representable oversized dimensions retained resource-limit status.
Malformed RGBE coordinate tuples stopped decoding even when a valid tuple
followed. All three frozen PFM/RGBE references matched exactly.

The zero-white-x RGBE fixture produced linear RGBA
`(6.700910, 0.450526, 0.357818, 1.000000)` to six decimal places, within
the existing absolute tolerance below 0.002. A disposable build with only
the original zero-x bypass restored failed at `RGBE zero-x conversion`.
The candidate passed the same invocation. The audit copy was restored and
the deliberately regressed worker removed.

Package inspection verified `libmajoris-image-0`, `libmajoris-image-dev`,
and `gir1.2-majorisimage-0.1`, their dependencies and the executable
decoder at `/usr/libexec/majoris-image-decode`. The exact package files
were installed in a disposable Debian 13.8 QEMU guest with functional
namespaces. Installed strict qualification passed 138 catalog
presentations and both maximum raster render checks. The native and
installed qualification logs, archive and fixture checks, regression and
audit results, package files, and package inspection are retained under
`build-linear-hdr-priority1/`. Previous qualification records are retained.
Physical HDR scanout remains unverified.

# AVIF sequence optimization closure — 0.1.39

The closure passed the native release build, all 29 Wayland tests, all nine
Xvfb integration tests, all 21 profiler regressions, the foundation and strict
gates, Debian package construction, installed-only qualification and the
machine-isolated installed API autopkgtest. The strict run passed 119 cases
across 37 families, 138 independent comparisons and 138 staged-install
presentations. The library retained all 44 public exports and its SONAME.

Against the fresh baseline at `2ad5a3c79fa2be9748217c970ff1d8b0b54b221c`,
AVIF's late-frame median fell from 66.81 to 40.16 ms on Wayland and from
64.79 to 40.15 ms on Xvfb. Cold range starts kept the late-frame p95 at
71.68 and 69.86 ms respectively. All nine workloads completed four rounds
on each display. See [AVIF sequence optimization](sequence-optimization-avif.md)
for the candidate identity, resource observations, test results and evidence.
Physical HDR scanout remains unverified.

# Sequence Measurement Priority 2 qualification — 0.1.39

Playback tail reporting passed the Debian 13 release build, all 29
mandatory Wayland tests, all nine Xvfb integration tests, 21 profiler
regressions and the foundation and strict gates. The strict run passed
119 cases across 37 format families, 138 independent comparisons and
138 staged-install presentations. All 42 production files were preserved.

The retained Priority 1 Wayland and Xvfb profiles passed independent
summary verification. AVIF's event-driven late-frame median was 66.75 ms
on Wayland and 66.15 ms on Xvfb, compared with overall medians of about
41 ms. See [Sequence Measurement Priority 2](sequence-measurement-priority2.md)
for the full window and late-frame comparisons and evidence. Debian
binary packaging, installed-only qualification and physical HDR status
retain their existing records.

# Sequence Measurement Priority 1 qualification — 0.1.39

The corrected playback profiler passed 29/29 native tests on WSLg Wayland,
9/9 Xvfb integration tests, 14/14 native-meter profiler regressions, and the
foundation and strict gates on Debian 13. The strict run passed 119 cases,
138 independent comparisons and 138 staged-install presentations.

Four alternating rounds of nine workloads compared the original polling
probe at `8cd8bf9742d1b23a7a0fe8ad8b0b1ea9cad7b630` with the corrected
event-driven probe using one shared worker binary. Patterned APNG measured
104.94 to 40.64 ms on Wayland and 104.05 to 40.66 ms on Xvfb. All 42
production files were preserved. See
[Sequence Measurement Priority 1](sequence-measurement-priority1.md)
for the measurements and evidence. Debian binary package qualification
remains historical. Physical HDR scanout remains unverified.

# Sequence Optimization Priority 2 qualification — 0.1.39

The GIF closure passed the Debian 13 release build, all 29 native tests, the
foundation and strict release gates, Debian packaging, installed-only
foundation and strict verification, and the installed API autopkgtest in a
machine-isolated Debian guest. Strict qualification covered 119 cases across
37 format families, 138 independent comparisons and 138 installed
presentations, including twelve pinned camera RAW files.

Against baseline `b8d1be4372f729142405ef3cd201f73de863bc84`, both matched
display runs passed all nine workloads. GIF repeat worker selection improved
3.7–4.7×. The median mapped GIF interval fell from 74.7 to 41.3 ms on
Wayland and from 73.5 to 41.4 ms on Xvfb. JPEG XL held at approximately
41 ms on both displays. See
[Sequence Optimization Priority 2](sequence-optimization-priority2.md)
for the exact candidate identity, results, evidence and physical HDR
limitation.

# Sequence Optimization Priority 1 qualification — 0.1.39

The JPEG XL indexed selection closure passed native Debian 13 release
compilation and 29/29 mandatory tests. The sandboxed routing regression and
ordinary-versus-validated JPEG XL comparisons passed. Foundation, strict
release, Debian packaging, the installed API test and installed-only strict
qualification passed. The strict gate covered 119 cases, 138 independent
comparisons, 138 installed presentations, all 37 format families and twelve
pinned camera RAW assets.

Four matched rounds of all nine workloads passed on both actual WSLg Wayland
and Xvfb against `6c53d10018cbd18283af60c77f1b11a0a8511fb9`. JPEG XL repeat
worker requests improved from roughly 704–712 ms to 21 ms, while the median
mapped frame interval improved from about 724 ms to 40.8 ms on both displays.
All observed automatic publications were painted. Initial validation was
preserved and unrelated workloads showed no material regression. See
[Sequence Optimization Priority 1](sequence-optimization-priority1.md) for
the measured timing, CPU and memory data and the physical HDR limitation.

# Final Correctness Priority 2 qualification — 0.1.39

The measurement closure retains the qualified production source from commit
`02a862605daa0f128a71cad092c54a2eb4834f75`. The Debian 13 release build, all
29 mandatory tests, all 1,330 declaration checks, 67 Python regressions and
12 HDR profiler regressions passed. All 1,856 generated fixture oracle
comparisons passed. Foundation, strict and installed-only qualification
passed, including 119 qualified cases, 138 independent numerical comparisons,
138 installed presentations and twelve pinned camera RAW fixtures. Debian
binary construction and installation passed, including all 29 tests.

Four rounds of nine sequence workloads passed on each of actual WSLg Wayland
and Xvfb. Every automatic sequence completed 32 advances across wraparound
with full mapped paint coverage. JPEG XL was the largest measured bottleneck
(roughly 709–721 ms per worker selection in Wayland), followed by GIF and
late AVIF traversal. The patterned APNG playback cadence also exceeded its
minimum frame hold. The evidence does not justify a production change that
preserves the current complete-stream validation and bounded isolated design.
See [Priority 2 measurements](final-correctness-priority2.md#sequence-performance-results)
for the full timing, CPU, RSS and mapped-paint inventory. Physical HDR scanout
remains separately unverified.

# Final Correctness Priority 1 qualification — 0.1.39

This source update is based on GitHub commit
`89a7a2b789006c338d7740a7b95114acc7cd99dd` and does not change the public
API, codec catalog, sandbox or resource limits. It fixes reentrant playback
ownership, selection cancellation/deadline classification and inconsistent
opaque integer decoder responses. The final closure also prevents reentrant
same-frame selections from being superseded and checks cancellation after
playing notifications. See
[Final Correctness Priority 1](final-correctness-priority1.md) for the
implementation, corrective findings, SDK versions and matched measurements.

The public GTask completion path was corrected after native regressions exposed
late caller cancellation overriding an already recorded load or selection
deadline. The package and installed API continue to expose the same 0.1.39
contract. Qualification used the exact frozen catalog and LFS camera corpus
and the full pinned HEIF/Ultra HDR SDK documented in [packaging](packaging.md).

| Candidate check | Observed result |
| --- | --- |
| Source checks | 1,290/1,290 declarations documented, 56 core and 12 profiler regressions passed, 100 frozen cases and 37/37 format families verified. |
| Native compilation | Clean debugoptimized build on Debian 13.5 using GCC/G++ 14.2.0, Vala 0.56.18, Meson 1.7.0, GTK 4.18.6 and GLib 2.84.4. |
| Mandatory Meson suite | 28 passed, zero failures, skips, unexpected passes or timeouts. |
| Foundation gate | Fresh installation, C/Vala/PyGObject consumers, GIR/typelib, exact exports, callable signatures, dependency metadata and SONAME passed. |
| Strict format gate | 119 qualified cases, 138 independent numerical comparisons, 138 installed presentations, maximum SDR/HDR rendering, concurrent HDR admission and recovery, twelve pinned camera RAW fixtures, extended codecs and indexed sequences passed. |
| Matched performance | 32 alternating Xvfb raster profiles, 8 actual Wayland profiles, and matched GIF and cancellation measurements passed. Median load-to-ready increases were at most 0.53% in Xvfb. Peak memory was comparable and heap attribution identified the same dominant Mesa/GTK allocation group. |
| Debian package build | All 28 mandatory tests passed during `dpkg-buildpackage -us -uc -b`; the three 0.1.39 binary packages were constructed and installed successfully. The packaged multiarch public API and 138 installed presentations passed. |
| Actual Wayland | Five required mapped viewing-interaction, ordinary loading, maximum SDR and large PQ/HLG fallback tests passed. No Wayland color-management protocol was advertised. Physical HDR scanout remains unverified. |

### Strict qualification measurements

| Workload | Observed elapsed time (ms) | Consumer peak RSS (KiB) |
| --- | ---: | ---: |
| Installed maximum 8192 × 8192 SDR raster | 1,204.1 | 1,308,884 |
| Installed maximum 4096 × 4096 floating-point HDR raster | 1,483.0 | 1,000,540 |
| Concurrent HDR admission and slot reuse | 861.276 | 212,216 |

These are whole-process observations from the final strict gate. The matched
performance measurements use the existing instrumented, non-installed consumer.
The complete baseline/candidate timing and RSS/PSS medians, allocation trace
findings, and evidence locations are recorded in
[Final Correctness Priority 1](final-correctness-priority1.md#matched-performance-verification).

Historical qualification results for the preceding commits follow below.

# Viewing Priority 3 qualification closure

Viewing Priority 3 passed native compilation, numerical regressions,
foundation and strict release qualification on Debian 13.5. The complete
matched renderer performance investigation is recorded in
[Viewing Priority 3](viewing-priority3.md). Version 0.1.39 was retained.

| Preceding candidate check | Observed result |
| --- | --- |
| Build and declaration documentation | Clean debugoptimized build, including the non-installed profiler. 1,255/1,255 declarations documented. |
| Independent regressions | 56 core and 12 profiler tests passed, 100 frozen cases and 37/37 format families verified. |
| Mandatory native suite | 27 passed, zero failures, skips, unexpected passes or timeouts. |
| Foundation qualification | Fresh compilation, installed C/Vala/PyGObject consumers, GIR/typelib, exact exports and SONAME passed. |
| Strict qualification | 119 cases, 138 independent pixel comparisons, 138 installed presentations, maximum-size viewport checks, concurrent HDR preparation, twelve camera RAW files and extended codec/sequence checks passed. |
| Matched performance | 40 Xvfb scenario reports and eight actual WSLg Wayland reports passed. PQ/HLG preparation improved approximately 11–13%, with comparable peak process memory. |
| Renderer attribution | Paint-only heaptrack trace attributes the dominant additional SDR allocations to the Mesa Gallium/GTK rendering path. No further production allocation change was indicated. |
| Native Wayland | SDR and HDR fallback viewport verification and viewing interactions passed. No color-management protocol was advertised. Physical HDR scanout remains unverified. |
| Debian packages | `dpkg-checkbuilddeps` and binary construction passed, including all 27 tests. Runtime, development and introspection contents and dependency metadata verified. The profiler was absent from the packages. |

The profiler corrected a demonstrated kernel VmHWM accounting fluctuation,
retaining raw observations and deriving the cumulative observed maximum for
stage deltas. The added regression brought the profiler suite to 12 tests.
Vala-generated C, nested GIR namespace and unused test-hook warnings remain
visible. No handwritten production C warnings were introduced.

### Strict qualification measurements

| Workload | Elapsed time (ms) | Consumer peak RSS (kB) |
| --- | ---: | ---: |
| Native maximum SDR raster | 1383.896 | 1330104 |
| Native large PQ PNG | 1712.905 | 1196416 |
| Native large HLG PNG | 1571.760 | 1197092 |
| Installed maximum SDR raster | 1250.9 | 1281064 |
| Installed maximum HDR raster | 1634.3 | 975036 |
| Concurrent HDR preparation and slot reuse | 821.218 | 159064 |

These are fresh-process Xvfb release-gate observations. The matched baseline
comparison uses the dedicated profiler and its identical probes on both
revisions. Local qualification and performance evidence is preserved under
`build-priority3/`.

# Viewing Priority 2 qualification closure (preceding revision)

The Viewing Priority 1 and 2 candidate passed automated native qualification
on Debian 13.5 under WSL2 with Xvfb. The implementation history is recorded in
[Viewing Priority 1](viewing-priority1.md) and [Viewing Priority 2](viewing-priority2.md).
Version 0.1.39 was retained.

| Check | Preceding candidate result |
| --- | --- |
| Clean debugoptimized compilation | Passed with GCC 14.2, Vala 0.56.18, Meson 1.7.0, GTK 4.18.6, GLib 2.84.4 and Python 3.13.5. |
| Declaration documentation | 1,249/1,249 documented. |
| Independent regressions | 56/56 core Python tests and 8/8 memory evidence tests passed. Frozen catalog verified all 100 cases and 37/37 format families. |
| Mandatory native suite | 27 passed, zero failures, skips, unexpected passes or timeouts on the final runs. |
| Foundation qualification | Passed fresh compilation, temporary installation, C, Vala and PyGObject consumers, GIR, typelib, exact exports and SONAME. |
| Strict qualification | Passed 119 fixture cases, 138 independent numerical comparisons, 138 installed presentations, maximum-size viewport pixel checks, concurrent HDR preparation and all twelve external RAW fixtures. |
| Debian binary packages | Build dependencies and binary construction passed. All 27 tests passed during the final package build. Runtime, development and introspection package contents, dependency metadata and SONAME were inspected. |

The native tests exercised host and worker allocation/ownership, queued stream
cancellation, early encoded-storage release, exact 256 MiB response limits,
large integer and HDR raster fidelity, reference ICC recognition, and early
HEIF conflicting ICC/PQ/HLG rejection. The original assertions and resource
limits were preserved.

### Preceding rendering observations

| Xvfb workload | Elapsed time (ms) | Consumer peak RSS (kB) |
| --- | ---: | ---: |
| Native maximum SDR raster | 2,344.203 | 1,383,580 |
| Native large PQ PNG | 3,575.053 | 1,249,896 |
| Native large HLG PNG | 3,203.781 | 1,249,516 |
| Installed maximum SDR raster | 1,298.7 | 1,310,184 |
| Installed maximum HDR raster | 2,515.7 | 1,001,676 |
| Concurrent HDR preparation and slot reuse | 969.985 | 212,888 |

These observations are from the successful strict run. Consumer RSS is the
process high-water mark. Physical HDR output, manual viewing interactions on
target hardware, GPU memory and matched baseline performance remain unverified.

### Corrections and environmental findings

- Vala 0.56 rejected the throwing subprocess waits inside the new regression's
  `finally` block. The waits now handle errors explicitly, preserving process
  termination, cancellation and all assertions.
- The generated Debian introspection package omitted its GTK and GLib typelib
  dependencies. The package now declares both explicitly and the rebuilt
  metadata confirms their presence.
- The required KTX 4.4.2, libultrahdr 2.0.2, libheif 1.23.6 plugins, pinned
  bcdec and detex headers, and Bubblewrap isolation were verified. The strict
  corpus was retrieved through Git LFS. The validator used the documented
  isolated Python environment and upstream Ultra HDR 2.0.2 JPEG reference CLI.
- An initial strict run timed out in fixture infrastructure on the Windows
  mounted filesystem. A clean Linux-filesystem copy passed the same gate with
  the original test limits. Debian recipe modes were restored from Git on a
  temporary Linux copy after Windows file modes caused an installation error.
- Compilation still emits Vala-generated C warnings, a nested GIR namespace
  warning and unused test-hook warnings across the separate test executables.
  The ABI and consumer checks passed. No compiler warning flags were changed.

The local evidence is in `build-qualification/foundation-evidence/`,
`build-qualification/strict-evidence-retry/` and
`build-qualification/package-evidence/`. The qualification corrections did not
expand viewing functionality, change the public API, or introduce new runtime
abstractions.

---

# Production qualification — 0.1.39

The complete C, C++, and Vala build and the strict release gate passed on
Debian 13.5 in WSL2 under Xvfb. Qualification used Meson 1.7.0, Vala 0.56.18,
GCC 14.2, GTK 4.18.6, KTX-Software 4.4.2, ASTC Encoder 5.2, LibRaw 0.21.4,
and the sandbox-compatible libheif and libultrahdr SDK builds described in
[packaging](packaging.md).

| Check | Observed result |
| --- | --- |
| Foundation and strict release gates | Passed. Each ran all 20 mandatory Meson tests with zero failures or skips. |
| Canonical corpus | 119 cases, all 37 format families, 138 selections and three additional ICC reference payloads. The gate checked preservation of all 100 frozen cases. |
| Independent numerical comparisons | 138 passed, zero failed, including the twelve previously blocked comparisons. [Per-selection evidence](qualification-0.1.39-independent.json) |
| Installed GTK rendering | 138 presentations passed through the sandboxed worker and a mapped installed ImageView. |
| ABI and bindings | C, Vala and PyGObject consumers passed. Generated header, VAPI, GIR and typelib passed inspection and use. Exact exports and SONAME passed. |
| Sandbox and lifecycle | Actual namespace and mount checks, hidden host configuration and desktop, no-new-privileges and kernel limits passed. Malformed response rejection, the worker deadline, cancellation, cleanup, and preparation slot reuse passed. |
| Native resource and rejection cases | 148 deterministic rejection probes across 37 families passed. The standalone numerical tone-mapping test also passed with UBSan. |
| Debian package build | `dpkg-checkbuilddeps` and `dpkg-buildpackage -us -uc -b` passed, including all 20 mandatory tests. The three packages' contents, file modes, and dependency metadata were inspected. |
| Debian autopkgtest | The repository's `installed-api` test passed in a disposable Debian 13 QEMU guest with the actual binary packages installed. |
| Debian installed-only strict gate | Passed against the packages in `/usr` in a disposable Debian root with private mount and PID namespaces at native CPU speed. The earlier software-emulated QEMU run stopped with a decoder failure at the first real RAW file. |
| Physical HDR and SDR | Pending manual target qualification. WSLg exposed a 3,840 × 2,160 Weston RDP Wayland output at 60 Hz and scale factor 1, without the color-management protocol. Xvfb was used for automated rendering. |

The [release corpus](../tests/fixtures-qualified/catalog.json) retains the 100
frozen cases, HEVC HEIF SDR, PQ, HLG and collection, floating-point KTX2,
animated JPEG XL, and odd-size ASTC. All twelve approved camera originals were
downloaded, verified and imported with independent LibRaw references. Their
identities, checksums and source terms are in the
[approved manifest](../tests/fixtures-qualified/sources.json) and
[RAW notice](../tests/fixtures-qualified/external/raw/NOTICE.md).

The corpus contains 294,739,581 encoded bytes and 965,258,972 numerical reference
bytes. Git LFS clean and smudge reproduced the catalog SHA-256 of all 24
camera payloads covered by the LFS attributes, totaling 1,259,175,569 bytes. The working tree contains
the verified asset bytes. GitHub publication and remote LFS and CI verification
are pending owner approval of the project license, copyright notices, and
maintainer identity.

### Resource measurements

| Scenario | Observed result |
| --- | --- |
| Maximum-size 4,096 × 4,096 HDR | 2,967.8 ms and 1,001,964 kB consumer peak RSS |
| Maximum-size HDR with the actual Debian packages | 2,217.1 ms and 971,348 kB consumer peak RSS |
| Concurrent HDR preparation, cancellation and slot reuse | 976,649 µs including test synchronization and 213,276 kB consumer peak RSS |
| Installed corpus including twelve camera RAW files | Individual camera loads took 521.1–2,413.7 ms. Peak consumer RSS across the full 138-presentation run was 1,806,836 kB. |
| Synthetic RAW under integration CPU and address-space caps | 1.43 s at 6,000 × 4,000 and 1.49 s at 6,400 × 4,800 |
| APNG selected-frame tests | Exact pixels. Median pipe-inclusive times for frames 0, 12, and 23 were 63.2, 56.5, and 56.9 ms. |

Consumer RSS reports process high-water marks. Worker, GPU and total system
memory are outside these numbers.

### Corrected defects

- Corrected Meson's build ordering and generated C paths for the Vala, GIR and
  typelib targets. The installed compiler-generated header excludes the two
  internal decoder types.
- Reworked private Vala async return values and cleanup to compile on the
  target. Preparation admission and release now occur in the same coroutine,
  closing a cancellation race that could retain a slot.
- Normalized single-image worker responses to still-image timing and added
  host validation for contradictory timing. The existing malformed-response
  regression now reports the failed selector.
- Corrected Ultra HDR decoder configuration after probing and packaged
  single-task gain reconstruction. Configured HEIF tile and codec decoding
  for the same sandbox limit and retained source NCLX on supporting libheif
  versions. The libde265 SDK patch honors the one-thread request.
- Corrected the KTX 4.4.2 conversion utility invocation and preserved the HLG
  tag in the native 16-bit HEIF gain-map test generator. The frozen encoded
  bytes, numerical references and tolerances were preserved.
- Used the mapped widget's snapshot method for the raster integration test
  after a fresh paint. The strict installed consumer also rendered every
  canonical selection in a mapped window.

The working evidence directories are `build/foundation-complete-evidence/`,
`build/release-target-evidence/`, `build/debian-binaries/`,
`build/debian-installed-evidence/`, and `build/autopkgtest-verified-evidence/`.
The Debian package build log is `build/debian-packages-verified.log`.
See `build/qualification-summary.json` for the run summary and
[testing](TESTING.md) for the physical output, input and scaling procedure.

---

# Priority 14 qualification contract closure — 0.1.39 (retained history)

The remaining identified qualification-contract deficiencies are closed. The
viewer, native worker, public interfaces, resource limits and frozen corpus
are unchanged. Full runtime and physical hardware qualification is not complete.

An approved fixture ID now requires external classification and a matching
reviewed format, artifact path, SHA-256, exact size or upper size bound. The
existing catalog byte verification establishes the actual file identity;
coverage counts only approved cases that pass these checks and the existing
pixel-contract and provenance checks. Published provenance and checksum URLs
are also checked when present. The regression reproduces a synthetic DNG
relabeled as the pinned Sony DSC-F828 SRF, then checks a falsely external
substitute, mismatched path, hash, format, exact size, upper bound and provenance.
A valid test-only approval is counted without hiding the remaining missing
assets. No test-only approval or replacement asset is included in the corpus.

The existing concurrent HDR scenario now records monotonic elapsed time in
microseconds alongside consumer peak RSS. The strict automated gate requires
exactly one positive observation of each in the retained log. Elapsed time
includes the admission/cancellation test synchronization; it is not a pure
codec benchmark. No extra resource scenario, production timing mechanism or
performance threshold is introduced.

## Actual local verification

| Check | Result |
| --- | --- |
| Python regression tests | 52/52 (8 documentation, 19 qualification, 25 fixtures) |
| Declaration documentation | 1085/1085 |
| Approved external asset regression | Passed, including actual pinned-ID substitution |
| Concurrent HDR evidence regression | Passed, including missing, nonpositive, duplicate and wrong-unit observations |
| Frozen fixtures | 100 cases, 116 selection references, three extra ICC references, 37 families; unchanged |
| Independent comparisons | 104/116 passed, 12 blocked by missing tools |
| Standalone tone mapping and UBSan | Passed |
| Malformed-worker C helper compilation | Passed with warnings as errors |
| Strict preflight | Correctly rejected seven missing variants and twelve missing camera assets |
| Complete-from generation | Attempted; HEVC encoder unavailable; partial output removed |
| Full foundation build | Attempted; Meson missing |
| Debian binary package build | Attempted; unmet development dependencies |

The independent comparison run reproduced the entire existing machine-readable
[0.1.38 report](qualification-0.1.38-independent.json) exactly (JSON content
comparison). The report is retained without duplication. Its twelve unresolved
comparisons still require KTX, ASTC, Ultra HDR and AVIF inspection utilities.
The earlier 457 native regression groups are historical, not rerun here.

Remaining gates: acquire and integrate twelve actual hash-pinned camera assets;
generate seven target variants; execute complete independent and native
comparisons, full GTK/Vala build and installed selection tests, sandbox and
resource measurements, actual GIR/typelib/ABI verification, Debian binary build
and autopkgtest, and physical HDR/SDR and input/scale observations on the target.
The elapsed-time instrumentation is source-only until the GTK integration test
executes. No physical output or target timing/RSS measurement is claimed.
License and maintainer metadata remain owner decisions. See the existing
[testing instructions](TESTING.md) and [packaging instructions](packaging.md).

This closes the identified source-level qualification contract, not all
qualification execution. Do not expand viewing scope or relax the gates to
obtain a passing release result.

---

# Priority 14 final qualification gates — 0.1.38

The final qualification implementation is delivered, but **full runtime and
hardware qualification is not complete**. No installed C/C++/Vala source,
public interface, codec, resource policy, or original fixture is changed.

## Freshly executed verification

| Check | Result |
| --- | --- |
| Python regressions | 50/50 (8 documentation, 18 qualification, 24 fixtures) |
| Declaration documentation | 1082/1082 |
| Frozen corpus | 100 cases, 116 selected references, three extra ICC references, 37 families; unchanged |
| Independent comparison report | 104/116 passed; 12 blocked by missing inspection/decoding utilities |
| Tone mapping and UBSan | Passed |
| Malformed-worker C helper compilation | Passed |
| Maximum-size compressed TIFF test input generation | Passed; 4096 x 4096 float RGB, 2,529,536 encoded bytes; GTK measurement not executed |
| Strict preflight on included corpus | Correctly failed; missing seven target variants and twelve pinned camera assets |
| Target-only generation | Attempted; HEVC encoder unavailable, incomplete output removed |
| Full foundation build | Attempted; missing Meson |

The actual independent report is retained as
[qualification-0.1.38-independent.json](qualification-0.1.38-independent.json).
The 12 blocked comparisons comprise six KTX selections, two ASTC selections,
one Ultra HDR JPEG selection and three AVIF repeat-metadata inspections. These
are failed qualification entries, not successful codec assertions. The 457
native worker regression groups reported by earlier milestones are historical,
not freshly reproduced here. The new 50 Python regression results check the
fixture and release-gate logic, not the compiled GTK widget.

Missing target-generated cases: `astc-odd`, `heif-hevc`, `heif-hevc-collection`,
`heif-hlg`, `heif-pq`, `jxl-animation`, `ktx2-float`. All twelve pinned actual
camera assets remain unintegrated; network DNS resolution blocked acquisition.
The local libheif lacks a usable HEVC encoder; required KTX, ASTC, Ultra HDR
and AVIF inspection tools are unavailable. No references or checksums were
fabricated to satisfy the strict inventory.

## Remaining target execution

The strict automated gate now requires unchanged frozen cases and pinned
sources, expanded native pixel comparisons, every installed selection rendered
through the mapped public widget, bounded real-camera decoding, maximum-size
HDR and concurrent HDR consumer peak RSS, and exact evidence inventories.
The actual compiler, GIR/typelib, GTK, sandbox and full codec SDKs are unavailable
locally. The new Vala scenarios have not been compiled or run. No end-to-end
HDR peak measurement, complete real-camera compatibility or physical display
result is claimed. Binary Debian build, installed API and autopkgtest still
require the target. Physical HDR/SDR feedback and instrument measurements and
physical input/scale behavior remain separate requirements. Windows HDR enabled
does not qualify WSLg HDR. The project license and maintainer decisions remain
with the owner. See [testing](TESTING.md) for exact execution instructions.

---

# Priority 13 packaging and ABI qualification closure — 0.1.37

The four outstanding audit findings are addressed without changing the viewer,
its public members, native decoder, worker protocol or resource policy.
`python3-tifffile` is declared in Debian Build-Depends and the documented
build/test installation command, not in any binary package dependency list.
The development package consumes `${gir:Depends}` and `${gir:Provides}` from
`dh_girepository`, consistent with the Debian introspection mini-policy
(https://sources.debian.org/src/gobject-introspection/1.84.0-1/debian/policy.txt).
The existing runtime, development and typelib package split is unchanged.

The ELF export map lists all 40 allowed symbols explicitly: 38 required public
symbols and two optional compiler-support symbols. A synthetic shared library
built with the real map demonstrates that public-prefix lookalike symbols and
native helpers are hidden. The installed gate requires the existing public
constructor, exact method and getter inventory, corresponding C identifiers,
readable/non-writable properties, and the expected public type identities. It
rejects duplicate or extra callables and properties, private constructors,
non-introspectable methods and unexpected enum declarations. The installed GI
consumer additionally checks actual readable and non-writable GObject flags.
The GIR continues to be generated by Vala; no alternate declaration or wrapper
library is introduced. The compiler's actual generated metadata and ELF
exports remain subject to target execution.

| Verification | Actual local result |
| --- | --- |
| Documentation checker regressions | 8/8 passed |
| Qualification and runner regressions | 14/14 passed (four added) |
| Fixture catalog regressions | 22/22 passed |
| Total Python regressions | 44/44 passed |
| Declaration documentation | 1063/1063 documented |
| Fixture integrity | 100 original encoded assets and numerical references verified; 37 families |
| Actual export map with synthetic ELF library | 40/40 allowed symbols; four private probes hidden |
| GIR rejection and normalization tests | Passed on synthetic metadata |
| Debian dependency metadata regression | Passed |
| Standalone tone mapping | Passed normally and under UBSan |
| Malformed-worker C helper | Compiled with warnings as errors |
| Debian 0.1.37 source package generation and extraction | Passed |
| Full native/installed qualification | Attempted; stopped at missing Meson |
| Debian binary package build | Attempted; stopped at unmet build dependencies |
| Actual GIR/typelib, runtime bindings and autopkgtest | Not executed |

No native decoder changes were made; earlier 457 decoder regression results
remain historical rather than freshly reproduced. Source-package generation
is not proof of binary package construction. The target must build the actual
library and validate generated GIR/typelib, ELF exports, public C/Vala/GI
consumers, Debian dependency substitutions, binary packages and autopkgtest.
The local environment lacks the required Meson/Vala/GTK/introspection and
codec development toolchain. Local SDK packages must be supplied as described
in packaging.md. No license or maintainer identity was invented; the existing
private-build placeholders remain pending owner approval before publication.
Priority 13's identified source corrections are closed, not certified runtime
completion. Priority 14 remains full format and hardware qualification.

---

# Priority 13 public API integration and Debian packaging — 0.1.36

The installed interface retains the Vala namespace, GType, C constructor,
header, pkg-config identity and SONAME 0. Vala generates GIR metadata for
`MajorisImage-0.1`; a narrowly scoped build step corrects the Vala 0.56
private-setter property flags to match the existing read-only GObject flags.
The typelib is compiled from that corrected GIR. The library uses hidden
internal symbols and an export map; the qualification gate requires the
existing public methods and rejects unexpected symbols. No decoder, resource
limit, viewing behavior, or public Vala member has been added or changed.

The installed-consumer defect in the Priority 12 gate is corrected. Independent
C, Vala and PyGObject consumers exercise only the installed API, including
actual async loads, metadata, selection and cancellation. The installed gate
sets an intentionally invalid test-worker override; the production library
must ignore it. The original instrumented numerical and lifecycle suite stays
in the build tree. Strict HEVC checks retain the private numerical GTK tests
and also exercise installed loading. Debian recipes split the runtime,
development and introspection files; the installed-only release runner is
reused by an autopkgtest against actual installed packages.

| Verification | Actual local result |
| --- | --- |
| Python documentation, qualification and fixture regressions | 40/40 passed (3 new GIR/export gate tests) |
| Declaration documentation | 1059/1059 documented |
| Fixture hashes and original numerical references | Verified; 100 original images, 37 families |
| Standalone tone mapping, GCC warnings-as-errors | Passed |
| Standalone tone mapping, UBSan | Passed |
| Malformed-worker C helper compilation | Passed |
| ELF export-map probe with representative synthetic C symbols | Passed; private sample symbols hidden |
| GIR normalization and ABI gate tests | Passed on synthetic test inputs, not a generated library GIR |
| Debian changelog parsing and native source-package generation (`dpkg-source -b`) | Passed |
| Debian binary-package build | Attempted; stopped at unmet build dependencies |
| Complete native Meson and installed C/Vala/GI qualification | Attempted; stopped at missing Meson |
| Actual compiler-generated GIR and typelib | Not generated or executed locally |
| Installed Debian autopkgtest | Not executed |

The target environment lacks Meson, Vala, GTK4 development files, GObject
Introspection tooling, debhelper, PyGObject, bubblewrap and other codec SDKs.
A package-manager update also failed due to repository DNS resolution.
No binary `.deb` files, generated public bindings or successful real-library
ABI qualification are claimed. Earlier native codec results remain historical;
all native decoder source files and frozen fixtures are unchanged. The three
new Python tests exercise synthetic metadata and symbol sets, not the real
compiled library. The actual target must run the mandatory build-tree,
installed-interface and Debian package checks. Local codec SDK packages and
their dependency metadata must be supplied as described in packaging.md.
The project license and real maintainer identity remain unapproved; the private
Debian recipes intentionally use a placeholder address and do not authorize
public distribution. Priority 14 remains the full format/hardware qualification.

---

# Priority 12 qualification closure — 0.1.35

This focused release closes the identified source-level test and documentation
items from the 0.1.34 audit. The existing malformed-worker integration test
now emits a 1024 x 1024 float HDR image and checks concurrent admission through
actual fallback work: two workers complete their first tone-mapped strip and
wait at a cancellable, test-build-only checkpoint; a third load remains queued.
Canceling one admitted load must release its slot after cleanup so that the
waiting load can reach the checkpoint. The other load stays admitted. Releasing
the checkpoint must yield two READY HDR images and no outstanding slots. The
prior stalled-worker admission/cancellation test remains unchanged. Only the
non-installed loading-test executable compiles the checkpoint; installed
behavior, public API, worker protocol, dependencies and resource limits are
unchanged. Sandbox verification additionally requires `statvfs("/")` to report
`ST_RDONLY` instead of relying on a failed write alone. Meson owns test-level
deadlines; the private-home wrapper no longer overrides them at 60 seconds.
README and Meson milestone metadata identify Priority 12.

| Verification | Actual local result |
| --- | --- |
| Documentation checker regression | 8/8 passed |
| Qualification and isolated-runner regressions | 7/7 passed (2 added) |
| Fixture catalog regression | 22/22 passed |
| Declaration documentation | 1036/1036 documented |
| Original encoded fixtures and pixel references | 100 verified; 37/37 families |
| Standalone tone mapping | Fresh GCC warnings-as-errors build passed |
| Standalone tone mapping under UBSan | Passed |
| Malformed-worker C helper | Fresh warnings-as-errors build passed |
| Concurrent multi-strip HDR admission and slot handoff | Implemented; not executed |
| Direct read-only sandbox mount assertion | Implemented; not executed |
| Full Meson/Vala/GTK and sandbox qualification | Blocked: Meson unavailable |

The full qualification runner was attempted and stopped at `meson setup`.
Vala, GTK4 development dependencies, bubblewrap and the complete codec
build toolchain are unavailable locally. The previous release's native codec
and resource measurements below are historical results, not newly reproduced
worker results. No new runtime performance claim is made. The 0.1.34 HDR
allocation bounds remain analytical, not end-to-end RSS measurements. Actual
GTK fallback fidelity, admission/cancellation, sandbox execution, full-codec
performance, maximum-size HDR and aggregate memory measurements, real camera
files and physical display qualification remain outstanding. This is focused
source-level closure, not unconditional runtime qualification. No further
architecture or feature expansion is required by the identified closure items.

---

# Priority 12 bounded preparation closure — 0.1.34

This release addresses the remaining avoidable HDR scratch allocation and
concurrent preparation pressure from 0.1.33. It preserves public API, private
worker protocol, decoder algorithms and resource ceilings. The existing GDK
color conversion and tone map now operate on bounded strips with one image-wide
peak. The explicit conversion payload is at most 1 MiB per strip, rather than
up to 256 MiB for a full maximum-size linear download. Source pixels are shared
by immutable GBytes slices; final source and SDR textures are retained. At the
16 Mi-pixel float limit the source, SDR output and explicit linear scratch
sum to at most 385 MiB instead of a possible 640 MiB for an independent full
linear download. GDK padding, internal allocations and other live textures are
not included. This is an analytical allocation bound, not an RSS measurement.
The two-pass approach may increase conversion time; measure actual GTK latency
and peak RSS on the target before declaring end-to-end qualification.

A private process-local cap of two admitted preparations covers worker cleanup,
response allocation, texture building and asynchronous fallback for every
presentation path. Waiting reuses the existing cancellation-aware deadline
wait with a 25 ms interval. Canceled work releases its slot after cleanup, not
at cancellation notification. No worker service, cache, new dependencies or
public API is introduced. Encoded data, ready textures and already prepared
animation frames waiting for display are not subject to an aggregate memory cap.
The selected two-slot policy limits concurrent transient work; it is not a
fairness or total process memory guarantee.

## Actual local verification

| Test | Result |
| --- | --- |
| Native indexed / inherited raster, legacy, texture, additional, color, vector | 69 / 71 / 51 / 101 / 86 / 58 / 21 passed (457 total) |
| Indexed suite under UBSan | 69/69 passed |
| Resource suite | Passed normally and under UBSan: both synthetic RAW sizes, resource limits, 3 exact APNG frames and 148 malformed/mutation probes |
| Large synthetic RAW native timing | 24 MP: 1.53 s; 30.72 MP: 1.17 s under existing AS/CPU caps |
| Standalone tone mapping | Passed normally and under UBSan, including strip equality, global peak, hidden RGB, padded rows and cancellation |
| Independent previous-version numerical comparison | Two deterministic 1024 x 513 linear HDR inputs (same pixels, distinct peak hints); split output byte-identical to original 0.1.33 tone mapper |
| Python regression tests | 35/35 passed |
| Declaration documentation | 1023/1023 documented |
| Original fixtures and pixel references | 100 encoded fixtures and all references verified, 37/37 families retained |
| Malformed-worker C helper | Compiled with warnings as errors |
| Mapped multi-strip HDR and concurrent preparation tests | Added; not executed |
| Full qualification runner | Blocked at meson setup: executable unavailable |

Native builds use the actual available codec libraries with temporary external
ABI declarations and missing-codec stubs, none of which are distributed. The
new GTK bridge and Vala source have not been compiled locally. Passing native
math tests does not verify GDK strip conversion, admission under GTK, real
sandbox execution, full-library peak memory or physical HDR. The full target
qualification, real RAW files, remaining upstream codec adapters and actual
aggregate memory/latency measurements remain mandatory. No unrestricted worker
fallback is introduced. Source changes address the identified implementation
concerns; unconditional Priority 12 runtime completion is not certified.

---

# Priority 12 performance, security and lifecycle — 0.1.33

This milestone makes measured, bounded improvements without adding viewing
features or production dependencies. The worker has a separate RAW allowance
(64 MiB encoded, 32 Mi-pixels, unchanged 8192 side limit); ordinary formats and
SVGZ inflation retain their original limits. RGBA16 RAW still fits the existing
256 MiB response ceiling. The AS budget is 768 MiB, CPU remains five seconds,
and the cooperative preparation deadline remains 20 seconds. LibRaw releases
its processing context before allocation of the final RGBA16 output. The host
validates a fixed header before fallible exact payload allocation and validates
float samples in cancellable 1 MiB chunks; no geometric response buffer growth
or trailing-data drain is necessary. The existing sandbox remains mandatory.
The widget prepares at most one next animation frame near its deadline, without
presenting it early, and APNG skips irrelevant history at independent SOURCE
frames while continuing to validate all container controls and CRCs.

## Actual local measurements

Native subset, GCC `-O2 -Wall -Wextra -Werror`, LibRaw 0.21.4, single-thread
OpenMP/Rayon policy, Linux `prlimit`. Synthetic uncompressed Bayer DNGs, indexed
RGBA16 output. `/usr/bin/time` includes native process and file transfer; RSS
is peak resident memory, not virtual address space. The new AS cap is tested,
not inferred from RSS. These are controlled native results, not full sandbox
or real-camera measurements.

| Workload | 0.1.32 | 0.1.33 |
| --- | --- | --- |
| 6000 x 4000, 48,000,464 bytes | Limit rejection | Success, 1.58 s elapsed, 421.4 MiB peak RSS, 192,000,076 response bytes |
| 6400 x 4800, 61,440,464 bytes | Limit rejection | Success, 1.27 s elapsed, 536.8 MiB peak RSS, 245,760,076 response bytes |

APNG benchmark: generated 24-frame 640 x 480 full SOURCE sequence, 40 ms
per frame, five runs per selected index, median native subprocess time with
output redirected to `/dev/null` (no GTK or bubblewrap). Exact pixels checked
separately by the reproducible resource test. Times vary by machine and data.

| Selected frame | 0.1.32 median | 0.1.33 median |
| --- | --- | --- |
| 0 | 27.0 ms | 24.5 ms |
| 12 | 78.3 ms | 22.1 ms |
| 23 | 132.3 ms | 20.3 ms |

The last-frame benchmark is approximately 6.5 times faster. Dependent partial
frames still replay the needed canvas history. Native GIF measurements on the
same dimensions and frame count were approximately 71–81 ms; no speculative
GIF decoder rewrite is included. The presentation timing change is source-only
until GTK tests execute. There is no realtime guarantee or unbounded cache.

## Verification

| Test | Actual local result |
| --- | --- |
| Indexed native regression groups | 69/69 passed (six added) |
| Indexed groups under UndefinedBehaviorSanitizer | 69/69 passed |
| Resource tests, including 24 and 30.72 MP RAW | Passed normally and under UBSan |
| Deterministic malformed/mutation probes | 148 across 37 families, passed normally and under UBSan |
| Fixed APNG performance workload | Three selected frames, exact pixels; timings reported normally and under UBSan |
| Ordinary encoded/pixel, absolute input and RAW side limits | Passed |
| Inherited raster / legacy / texture / additional / color / vector | 71 / 51 / 101 / 86 / 58 / 21 passed (388 total) |
| Standalone tone mapping | Passed |
| Python regressions | 35/35 passed |
| Declaration documentation | 1006/1006 documented |
| Fixture integrity | 100 original encoded fixtures and references verified |
| Malformed-worker C helper compilation | Passed |
| GUI transport, cross-chunk float, partial-response cancellation and timing tests | Implemented; not executed |
| Sandbox environment, network, root and kernel limit tests | Implemented; not executed |
| Full Meson/Vala/GTK and sandbox qualification | Not run; Meson missing |

The native subset uses actual available LibRaw, JXL, AVIF, HEIF and other
previously exercised libraries. Temporary ABI declarations and missing-codec
stubs are not included. The 37-family malformed probes include unqualified
upstream codecs: rejection by a stub does not qualify that real codec. Neither
UBSan nor these deterministic probes constitute an exhaustive security audit.
The actual target must run all mandatory tests; full-codec resource usage,
real-camera files, physical input/HDR, aggregate memory across multiple widgets
and real sandbox lifecycle remain outstanding. The largest HDR fallback can
still require a full linear download and SDR texture; the host transport
improvement does not prove its end-to-end peak. No global concurrency or
persistent decoder framework is introduced. Source closure is delivered for
this bounded implementation; runtime qualification is not certified.

---

# Priority 11 scoped correctness closure — 0.1.32

This release retains the viewing-only format and dependency boundary from
0.1.31. APNG OVER uses linear intensity as specified by PNG Third Edition
(https://www.w3.org/TR/png-3/). SDR returns to its original sample precision;
ICC already produces linear float; PQ and HLG use the existing HDR transform
and retain extended linear BT.2020. The synthetic SDR OVER oracle now checks
linear-light rather than encoded-space blending. All frozen images and
references are unchanged. Late image-wide color chunks are rejected.
Animation repetition accounting commits a wrap only after its frame is ready.
A canceled wrap cannot prematurely exhaust the play budget. The existing GTK
suite checks that remapping resumes the remaining plays, and that a worker
startup failure preserves the last good presentation. The existing upstream
ETC1S/UASTC test additionally checks selected layers and mip levels with
independent solid-color source images; those checks require target libktx and
toktx. No new dependency, production API, or frame cache is introduced.

| Verification | Actual local result |
| --- | --- |
| Indexed native regression groups | 63/63 passed (8 additional groups) |
| Indexed groups under UndefinedBehaviorSanitizer | 63/63 passed |
| Frozen selected presentation references | 26/26 passed within original tolerances |
| Independently generated lossless JPEG XL frames | 3/3 exact; timing and plays verified |
| Inherited standard raster groups | 71/71 passed |
| Inherited legacy bitmap groups | 51/51 passed |
| Available texture/icon groups | 101/101 passed |
| Inherited additional format groups | 86/86 passed |
| Available source color/gain map groups | 58/58 passed |
| Vector resolution groups | 21/21 passed |
| Available modern frozen comparisons | 13/16 passed; three not executed |
| Standalone tone mapping | Passed |
| Python regressions | 35/35 passed |
| Declaration documentation | 988/988 documented |
| Fixture integrity | 100 encoded files and original references verified |
| GTK wrap cancellation and failed selection tests | Implemented; not executed |
| ETC1S/UASTC indexed mip/layer tests | Implemented; not executed |
| Full Meson/Vala/GTK and sandbox tests | Not run; missing toolchain |

The local subset was freshly compiled with GCC -Wall -Wextra -Werror and
uses real libjxl, libavif, libheif, libpng, libjpeg, libtiff, libwebp, giflib
and the previously available native libraries. Temporary ABI declarations
and unavailable-codec stubs are not distributed. EXR, Ultra HDR and external
texture adapters (including Basis) remain unqualified locally. The full
qualification runner stopped at the missing Meson executable. No Vala/GTK
compilation or sandbox execution is claimed. Target-generated external fixtures,
real-camera, and hardware qualification remain outstanding. Timed HEIF tracks
are outside the pinned still-image API; no movie decoding stack is added.
Per-request decoding latency can extend display duration; measured performance
and broader resource/lifecycle qualification remain Priority 12. This is
scoped source closure, not unconditional runtime completion.

---

# Priority 11 indexed viewing — 0.1.31

Indexed selection and playback source is delivered for APNG, GIF, WebP, AVIF
and JPEG XL animations; TIFF pages; HEIF top-level still items; ICO/ICNS
representations; Netpbm streams; and DDS/KTX/KTX2 mip/layer/face/slice selection.
The worker response adds a bounded count, index, duration and total plays.
Existing color, sandbox and per-request resource policies remain unchanged.
Timed HEIF tracks are not implemented by the pinned libheif item API. Basis
subresource adapter changes require actual libktx compilation and execution.
No new runtime dependency or production encoding API is introduced.

| Verification | Actual local result |
| --- | --- |
| Indexed native regression groups | 55/55 passed |
| Indexed groups under UndefinedBehaviorSanitizer | 55/55 passed |
| Frozen selected presentation references | 26/26 passed within original tolerances |
| Independently generated lossless JPEG XL frames | 3/3 exact; timing and plays verified |
| Inherited standard raster groups | 71/71 passed |
| Inherited legacy bitmap groups | 51/51 passed |
| Available texture/icon groups | 101/101 passed |
| Inherited additional format groups | 86/86 passed |
| Available source color/gain map groups | 58/58 passed |
| Vector resolution groups | 21/21 passed |
| Available modern frozen comparisons | 13/16 passed; three not executed |
| Standalone tone mapping | Passed |
| Python regressions | 35/35 passed |
| Declaration documentation | 983/983 documented |
| Fixture integrity | 100 encoded files and all original references verified |
| Full Meson/Vala/GTK and sandbox tests | Not run; missing toolchain |

The locally compiled native subset uses real libjxl 0.11.1, libavif, libheif,
libpng, libjpeg, libtiff, libwebp, giflib and the previously available codecs.
Temporary ABI declarations and unavailable-codec stubs are not distributed.
EXR, Ultra HDR JPEG and external texture adapters (including Basis) remain
unqualified locally. The independent test-only JPEG XL encoder produced a
three-frame lossless animation with two total plays; all selected pixels,
delays and loop metadata match. Native test coverage also includes APNG
partial rectangles, source/over, restore/background disposal, separate default
image, texture offsets and supercompression, mixed Netpbm and malformed
indices. The full target-generated fixture suite is not locally qualified.
HDR/profiled APNG compositing and real-world animation performance remain
qualification requirements. The implementation decodes on demand and does
not guarantee realtime playback or predecode all later compressed frames.

The mandatory mapped interaction test now includes manual TIFF selection,
view transform preservation, finite GIF playback, out-of-range retention and
active selection cancellation. Five malformed indexed-response cases were
added to the existing isolated response test. Those GTK tests are registered
but have not been compiled or executed. The qualification runner was attempted
and stopped at the unavailable Meson executable. Source delivery is not a
claim of unconditional runtime completion.

---

# Priority 10 interaction correctness closure — 0.1.30

The two audited interaction defects have been corrected without changing the
installed public API, worker protocol, codec dependencies, or rendering
architecture. GTK scroll units distinguish wheel detents and smooth surface
pixels. Forty logical surface pixels are equivalent to one wheel detent; the
existing 1.2 scale factor and eight-step event clamp are retained. A shared
zoom-bound calculation now applies immediately after allocation or rotation
changes, preserving manual magnification if it remains within the new range.
These choices prevent zoom-in from reducing an out-of-range magnification.

The existing mandatory mapped integration test adds smooth-scroll and pinch
geometry assertions through test-only resolved-unit/center hooks, cumulative
pinch scale reversal and reset, min/max zoom, nonfinite inputs, tiny-image
resize and rotation bounds, vector worker-start failure and recovery, clear
cancellation, and normal unparent/dispose after an active refresh. GTK requires
unparenting before explicit disposal; the latter tests that sequence rather than
calling dispose on a parented widget. Fault injection uses the existing private
worker-path validation, with a test-only in-process override; installed code
cannot select an alternate worker through that hook. Physical input delivery
remains separate from these assertions.

| Verification | Actual local result |
| --- | --- |
| Native SVG/SVGZ resolution and rejection groups | 21/21 passed |
| Same groups under UndefinedBehaviorSanitizer | 21/21 passed |
| Inherited additional-format groups | 86/86 passed |
| Inherited raster groups | 71/71 passed |
| Inherited legacy groups | 51/51 passed |
| Inherited texture/icon native subset | 101/101 passed |
| Inherited color/HDR native subset | 58/58 passed |
| Python documentation, qualification and fixture regressions | 35/35 passed |
| Standalone SDR tone map | Passed |
| Native subset GCC -O2 -Wall -Wextra -Werror | Passed |
| Declaration documentation | 930/930 documented |
| Frozen fixture corpus and engineering standards | Byte-for-byte preserved |
| Full qualification | Blocked at meson setup: executable unavailable |
| Vala compilation and mapped GTK tests | Not run |
| Physical input, device scale and actual sandbox execution | Not run |

The native subset was freshly compiled using the available real codec runtime
libraries and temporary external ABI declarations and stubs for inherited
unavailable codecs; those temporary files are not distributed. The new GTK
source uses the scroll-unit API present in the Vala 0.56.18 GTK4 binding.
This signature check is not a compilation result. Meson, valac, GTK4
headers and bubblewrap are unavailable locally. Do not certify Priority 10
runtime completion until the mandatory target build and mapped interaction
suite pass. The real-camera corpus, inherited codec adapters and physical HDR
qualification remain outstanding. The source milestone does not expand into
Priority 11 sequence viewing or Priority 12 resource policy.

---

# Priority 10 viewing interactions — 0.1.29

This milestone adds fit and actual-size viewing, bounded zoom, panning and
view-only quarter-turn rotation to ImageView. Standard GTK controllers route
wheel, pinch, drag and focused keyboard actions into the same view geometry.
GTK snapshot transforms apply to both the original HDR texture and the cached
SDR fallback. No image pixels are modified by the viewing transforms. The host
owns UI controls. Manual zoom is measured in logical pixels per intrinsic image
pixel, and rotation recenters the view. No editing, export, thumbnail, animation,
subresource navigation, additional decoder family or renderer is added.

SVG/SVGZ rerasterization retains the ready image's encoded bytes, uses the
existing isolated worker with bounded private resolution arguments and preserves
the intrinsic CSS viewport and source metadata. Requests debounce, cancel when
superseded or unmapped, and replace only the current valid texture. Refresh
failure retains READY and the last good texture. Existing resource budgets and
60-byte response header are unchanged.

| Verification | Actual local result |
| --- | --- |
| Native SVG/SVGZ resolution and rejection groups | 21/21 passed |
| Same groups under UndefinedBehaviorSanitizer | 21/21 passed |
| Inherited additional-format groups | 86/86 passed |
| Inherited raster groups | 71/71 passed |
| Inherited legacy groups | 51/51 passed |
| Inherited texture/icon native subset | 101/101 passed |
| Inherited color/HDR native subset | 58/58 passed |
| Python documentation, qualification and fixture regressions | 35/35 passed |
| Standalone SDR tone map | Passed |
| Native subset GCC -O2 -Wall -Wextra -Werror | Passed |
| Declaration documentation | 917/917 documented |
| Frozen fixture corpus and engineering standards | Byte-for-byte preserved |
| Python, JSON and TOML syntax | Passed |
| Full native/GTK qualification | Blocked: Meson, Vala and GTK4 development tools unavailable |
| Mapped GUI interaction test | Implemented and registered; not compiled or run locally |
| Physical input and device-scale qualification | Pending |
| Actual sandbox execution | Not run |

The direct native tests use the real installed librsvg/Cairo, OpenJPEG, LibRaw
and other available codec runtime libraries, with temporary ABI declarations
and stubs only for inherited unavailable codecs. Those temporary files are not
part of the release. The native subset results do not qualify the missing C++
codec adapters. An attempted package index refresh failed DNS resolution;
the qualification runner stopped at `meson setup`. The Vala implementation and
its mapped test have been reviewed against GTK/Vala API signatures, but this
is not a substitute for compilation and execution. The two new Meson tests are
mandatory in the existing exact-name release gate. The GUI test uses mapped
allocations, controller signals and rendered pixel assertions, active vector
cancellation, resize, reparenting and HDR/SDR transform parity. Actual input
backend delivery, physical pinch gestures, and high-DPI behavior require target
execution. The real-camera corpus and inherited codec qualification remain
outstanding; RAW resource policy is unchanged. Do not certify Priority 10 runtime
completion until the mandatory target build and mapped tests pass.

---

# Priority 9 correctness closure — 0.1.28

The three audited viewing defects are corrected without new public methods,
production dependencies, modules, or changes to the worker protocol or resource
budgets. SVG/SVGZ resolve absolute pixel and physical lengths (in, cm, mm, pt,
pc) at 96 DPI when the opposite dimension is relative, retaining the existing
viewBox fallback. XML dispatch checks the first markup character instead of
mistaking a TGA's 60-byte image-ID length for XML. Photoshop marked merged RGB
and gray composites are unblended from conventional white matte before ICC
conversion; integer values are bounded, float HDR values retain extended range,
and fully transparent pixels use zero color. Nonfinite input and float overflow
are rejected. Opaque, indexed and extra-channel behavior is retained.

The Photoshop negative layer count identifies merged transparency but does not
reliably identify the producer's matte convention. Conventional white-matted
RGB/gray composites are the supported default (consistent with ImageMagick's
PSD alpha-unblend policy). Nonstandard straight-alpha composites with identical
metadata remain ambiguous. No guessed per-pixel or producer-specific recovery,
layer rendering, or editing API is introduced. The supplemental synthetic
merged-alpha probes now represent conventional white-matted storage; the frozen
reference corpus is unchanged.

References for the interpretation and sizing policy:

- https://gnome.pages.gitlab.gnome.org/librsvg/Rsvg-2.0/recommendations.html
- https://sources.debian.org/data/main/i/imagemagick/8%3A6.9.10.23%2Bdfsg-2.1%2Bdeb10u1/www/formats.html

| Verification | Actual local result |
| --- | --- |
| Priority 9 regression groups | 86/86 passed |
| Priority 9 groups under UBSan | 86/86 passed |
| Frozen Priority 9 comparisons | 9/9 passed; RAW at frozen reference precision |
| Inherited raster/legacy/texture/color groups | 71/51/101/58 passed |
| Python regressions | 35/35 passed |
| Declaration documentation | 858/858 documented |
| Fixture and reference integrity | Passed; original 100 images and 119 references unchanged |
| Full Meson/Vala/GTK/sandbox | Not run; Meson unavailable |
| External camera RAW | Not qualified; 12 pinned assets unavailable |

The native subset uses actual OpenJPEG, librsvg, Cairo and LibRaw runtime
libraries and temporary external ABI declarations with inherited unavailable
codec stubs; none of these temporary files are distributed. The full inherited
codec/GTK qualification remains outstanding. No real camera-model support is
certified. The 32 MiB encoded-input limit, 8192-pixel dimension limit,
16,777,216-pixel image limit, 512 MiB worker address-space limit and 5-second CPU
budget remain unchanged. Ordinary contemporary RAW files can exceed them;
measured RAW resource qualification is mandatory at Priorities 12 and 14.
Zoom-dependent vector rerasterization remains Priority 10; multi-image viewing
remains Priority 11. No additional specialist feature expansion is needed for
the audited Priority 9 source scope.

---

# Priority 9 additional formats, vector and camera RAW — 0.1.27

The seven additional still-image families are integrated into the existing
isolated worker: JPEG 2000, J2K, PSD, PSB, SVG, SVGZ and camera RAW. OpenJPEG
is reused for standalone JPEG 2000; Photoshop reads the stored composite
without rendering layers; librsvg and Cairo rasterize the intrinsic viewport;
LibRaw develops recognized sensor data with fixed viewing defaults. No public
editing, encoding, RAW adjustment or vector authoring interface is introduced.
The existing worker protocol and resource limits are unchanged. The only public
API additions are format identifiers.

| Verification | Actual local result |
| --- | --- |
| Priority 9 regression groups | 52/52 passed |
| Priority 9 groups under UBSan | 52/52 passed |
| Frozen Priority 9 comparisons | 9/9 passed; eight exact, RAW at frozen reference precision |
| Inherited raster/legacy/texture/color groups | 71/51/101/58 passed |
| Python regressions | 35/35 passed |
| Declaration documentation | 857/857 documented |
| Inherited modern baseline subset | 11/16 passed; five not run |
| Standalone tone mapping | Passed |
| Fixture and reference integrity | Passed; 100 images and 119 references unchanged |
| External camera RAW qualification | 0/12; all pinned assets unavailable locally |
| Full Meson/Vala/GTK/sandbox | Not run; target tools unavailable |

The local C subset was compiled with `-O2 -Wall -Wextra -Werror` and with
UndefinedBehaviorSanitizer. Priority 9 used the actual OpenJPEG, librsvg,
Cairo and LibRaw runtime libraries (LibRaw 0.21.4). Temporary external ABI
headers and stubs for unavailable inherited codecs are not distributed.
The synthetic DNG and rotated DNG were developed at 16-bit precision; the
original DNG matches a direct LibRaw reference and its frozen 8-bit oracle
at the original precision. This tests the viewing policy, not independent
validation of LibRaw's demosaicing algorithm. A pinned external camera file
download failed; no physical camera file is claimed qualified. The strict
external RAW test requires all 12 checksum-pinned assets and fails if they
are missing or rejected by the existing resource limits.

The new tests cover JPEG 2000 precision, alpha and profiles; Photoshop
stored composites with raw, PackBits, ZIP and ZIP prediction, indexed and
CMYK fallback, ICC and float HDR; SVG transparency, intrinsic sizing,
embedded images, blocked external file references and bounded gzip decoding;
and synthetic RAW development and orientation. Seven mapped-widget cases
and malformed-response tests were added but not executed locally. The sandbox
system-font mounts and fixed worker thread environment also require target
verification. Inherited ASTC, BC, ETC/EAC, Basis, JPEG XL, OpenEXR and Ultra HDR
qualification remains outstanding.

Scope boundaries: Photoshop layer rendering, missing stored composites,
Lab/duotone/multichannel data and producer-specific matte recovery are not
implemented; vector rasterization is at the intrinsic viewport and zoom-time
rerasterization is deferred to Priority 10. RAW output is fixed SDR viewing
with 16-bit developed samples, not sensor bit depth or HDR mastering. Camera
files exceeding the existing input, dimension, pixel or worker limits are
not qualified. No new generalized codec framework is introduced. Full target
qualification remains necessary before unconditional runtime completion.

---

# Priority 8 descriptor validation closure — 0.1.26

The final focused correction resolves the residual KTX2 descriptor defects
identified in the 0.1.25 audit. Explicit sRGB storage now requires its declared
sRGB transfer, including rejection of unspecified transfer. The existing
bounded storage validator checks datatype qualifiers and reference bounds for
qualified normalized and floating-point layouts and compressed storage; the
uncompressed sRGB alpha qualifier is checked as well. Packed unsigned float
R11G11B10 and shared-exponent RGB9E5 validate their fixed sample descriptions.
The RGB9E5 synthetic regression now uses the reference bounds generated by
the pinned Khronos SDK; frozen source fixtures and pixel oracles are unchanged.
HDR values beyond reference white are not clipped by reference-range checks.
Basis universal descriptors remain owned by libktx. This is a storage-specific
consistency check, not a general-purpose DFD interpreter or new format family.

Reference: KTX 2.0 specification, section 3.10.1:
https://registry.khronos.org/KTX/specs/2.0/ktxspec.v2.html
and the pinned SDK's descriptor construction rules:
https://github.com/KhronosGroup/KTX-Software/blob/v4.4.2/external/dfdutils/createdfd.c.

| Verification | Actual local result |
| --- | --- |
| Native texture/icon groups | 101/101 passed (previously 84) |
| Native texture/icon groups under UBSan | 101/101 passed |
| Four residual malformed-descriptor probes | All rejected as required |
| Frozen texture/icon comparisons | 13/15 passed; two ASTC not run |
| Inherited raster/legacy/color groups | 71/51/58 passed |
| Python regressions | 35/35 passed |
| Declaration documentation | 810/810 documented |
| Inherited modern baseline subset | 11/16 passed; five not run |
| Standalone tone mapping | Passed |
| Fixture and reference integrity | Passed; original 100 images and 119 references unchanged |
| Full Meson/Vala/GTK/sandbox | Attempted; Meson unavailable |

The native C subset was built with `-O2 -Wall -Wextra -Werror` and with
UndefinedBehaviorSanitizer. Temporary external Little CMS declarations and
unavailable-codec stubs are not distributed. Four additional target-only
positive checks cover KTX2 signed BC4, unsigned/signed BC6H and explicit HDR
ASTC descriptors; they require the actual upstream libraries and were not
executed locally. Existing upstream BC, ETC/EAC, ASTC and Basis qualification
remains pending. No new production module, dependency, API, worker protocol
or presentation change is introduced. Existing BC1–BC5 is retained until
upstream equivalence is established on the target.

The audited source corrections are delivered. Nonlinear PQ/HLG float KTX2,
UASTC HDR 6x6 intermediate and specialist GPU data layouts remain outside
qualified representations. Subresource selection remains Priority 11. No
further feature expansion is recommended before Priority 9; unconditional
runtime completion requires the target codec/GTK/sandbox qualification.

---

# Priority 8 correctness closure — 0.1.25

The final focused correction addresses the ordinary DDS luminance and packed
RGB cases, equivalent KTX1 luminance and packed RGBA layouts, KTX1 linear ASTC
HDR inference and inconsistent KTX2 descriptors identified in the 0.1.24 audit.
Luminance replication shares the existing surface unpacker; independent alpha,
precision and byte order are preserved. The KTX2 validator reuses the existing
surface and block layout mapping, checking model, geometry, planes and sample
bounds, plus ordinary component and normalized packed channel positions. It is
not a general-purpose DFD interpreter. The descriptor rules are based on the
KTX specification and Khronos data-format model identifiers:
https://github.khronos.org/KTX-Specification/ktxspec.v2.html and
https://github.com/KhronosGroup/DataFormat/blob/main/headers/khr_df.h.

KTX1 linear ASTC infers HDR blocks using the existing inspector, retaining linear
LDR decoding when no HDR blocks are present. Explicit sRGB KTX1 and LDR KTX2
retain their stricter profile contract. Five temporary dispatch-only probes
confirmed raw ASTC, linear/sRGB KTX1 and LDR/HDR KTX2 profile arguments. Those
probes use an unavailable-codec stub and establish dispatch, not decoded pixels.
Three mandatory target ASTC profile regression groups were added; not run locally.

| Verification | Actual local result |
| --- | --- |
| Native texture/icon groups | 84/84 passed (previously 62) |
| Native texture/icon groups under UBSan | 84/84 passed |
| Previously failing DDS/KTX descriptor probes | All ten addressed and passed |
| Frozen texture/icon comparisons | 13/15 passed; two ASTC not run |
| Inherited raster/legacy/color groups | 71/51/58 passed |
| Python regressions | 35/35 passed |
| Declaration documentation | 808/808 documented |
| Inherited modern baseline subset | 11/16 passed; five not run |
| Standalone tone mapping | Passed |
| Fixture and reference integrity | Passed; original 100 images and 119 references unchanged |
| Full Meson/Vala/GTK/sandbox | Attempted; Meson unavailable |

Native C subset builds used GCC with `-O2 -Wall -Wextra -Werror`, and a separate
UndefinedBehaviorSanitizer build. Temporary external Little CMS declarations
and unavailable-codec stubs are not distributed. The C++ adapter modifications
require compilation against the actual installed astcenc, bcdec, detex and
libktx SDKs. The existing BC1–BC5 unsigned decoder was reviewed and retained:
without the actual bcdec header, numerical equivalence and legacy BC1 alpha
behavior cannot be established. Consolidating its shared block sizing avoids
one duplication without replacing verified decoding. No new dependency,
production file, public API, worker wire field or rendering architecture was
introduced.

The scoped ordinary viewing corrections are delivered. HDR 6x6 intermediate
Basis, proprietary/specialized GPU layouts and authoring remain outside this
milestone; interactive subresource selection remains Priority 11. No further
specialist format expansion is recommended. Full upstream codec, GTK and
sandbox execution remain required for target qualification before claiming
unconditional Priority 8 completion.

---

# Priority 8 packed HDR and indexed icon closure — 0.1.24

The six scoped readers retain the same public API and private worker header.
Packed unsigned HDR R11G11B10 and RGB9E5 now share existing DDS/KTX/KTX2
surface handling, with float32 output and source component precision. Classic
ICNS one-, four- and eight-bit images use the fixed Macintosh palettes and
matching masks, including rectangular mini icons. The mask lookup is shared
with classic RGB. No new production dependency or source file is introduced.
Palette values follow the classic system CLUT documented by the Macintosh
16-color reference (https://lospec.com/palette-list/macintosh-default-16-color)
and the eight-bit cube/ramp arrangement documented by the ICNS format
reference (https://old-file-viewer.bobpritchett.com/docs/palettes-and-colour-models/).

ASTC profile inspection is HDR-capable; LDR reconstruction selects the actual
linear or sRGB decoding profile. Raw LDR ASTC assumes sRGB. UASTC HDR 4x4
uses the same ASTC block decoder (see the Basis technical details at
https://subquantumtech.com/basisu_wiki/KTX2-File-Format-Support-Technical-Details.html),
validates the native block descriptor and rejects nonopaque output. The
positive UASTC block test requires astcenc; inconsistent descriptor tests run
locally. UASTC HDR 6x6 intermediate requires a different transcoding API and
remains explicitly unsupported with the pinned stable KTX SDK. This does not
justify introducing a second Basis implementation or a prerelease dependency.

| Verification | Actual local result |
| --- | --- |
| Native texture/icon groups | 62/62 passed (previously 48) |
| Native texture/icon groups under UBSan | 62/62 passed |
| Frozen texture/icon references | 13/15; two ASTC not run |
| Inherited raster/legacy/color checks | 71/51/58 passed |
| Python regressions | 35/35 passed |
| Detected declaration documentation | 798/798 documented |
| Frozen fixture/reference integrity | Passed; original 100 images and 119 references preserved |
| Full Meson/Vala/GTK/sandbox | Attempted; Meson unavailable |

The native C subset was compiled with GCC `-O2 -Wall -Wextra -Werror`,
and separately with UndefinedBehaviorSanitizer, using external temporary
Little CMS declarations and stubs for unavailable codec libraries. These
are not distributed. The modified native C readers and their positive
numerical tests were executed; the C++ texture adapters, their ASTC profile
changes, BC signed/BC6H/BC7, ETC/EAC, LDR Basis and positive UASTC HDR tests
require the actual target libraries and tools. Full GTK validation of the
packed HDR source-depth contract remains pending. The existing frozen ASTC
fixtures and mandatory upstream tests have not been marked passed.

The scoped ordinary default-view implementation is delivered. Unsupported
specialist storage formats, theme variants, the distinct HDR 6x6 intermediate
transcoder, and interactive subresource selection are not claimed as supported.
Selection remains Priority 11; performance and hardware qualification remain
Priorities 12 and 14. Full Priority 8 runtime completion cannot be established
until the target dependencies and integration tests pass.

---

# Priority 8 default texture and icon representation closure — 0.1.23

The release expands the existing readers, without introducing a selection API,
texture editor, volume renderer or new public format identifiers. DDS, KTX1
and KTX2 select the first stored base-level layer, face or slice and validate
complete declared subresource extents. Packed normalized RGB/RGBA layouts
retain native precision; KTX2 handles qualified PQ/HLG metadata without
changing stored integer samples. ICNS tagged ARGB shares the classic run
reader. The new detex CPU adapter covers ETC1-compatible ETC2 RGB, ETC2
punchthrough/RGBA and unsigned/signed EAC, preserving eleven-bit normalized
channels in sixteen-bit storage. No vendored upstream source is included.

| Verification | Actual local result |
| --- | --- |
| Native texture/icon check groups | 48/48 passed |
| Same native subset under UBSan | 48/48 passed |
| Frozen texture/icon references | 13/15; two ASTC not run |
| Existing raster/legacy/color suites | 71/51/58 passed |
| Python regressions | 35/35 passed |
| Declaration documentation | 787/787 detected declarations |
| Full Meson/GTK/sandbox build | Not run; Meson unavailable |

The native C subset was compiled against available codec libraries using
external temporary Little CMS declarations and unavailable-codec stubs for
uninstalled libraries, including the upstream texture adapters. These are
not distributed. ETC/EAC numerical endpoint tests are registered in the
mandatory target suite; the actual detex build and adapter execution are not
verified locally. Signed BC4/5, BC6H/BC7, ASTC, Basis and full GTK qualification
remain outstanding. The tests cover synthetic uncompressed arrays, cubemaps
and volumes, DDS BC1 subresources, packed color and malformed extents, PQ/HLG
metadata, and ICNS ARGB run bounds. The inherited 100 encoded fixtures and
119 numerical references are unchanged.

The pinned stable KTX-Software SDK supports LDR Basis transcoding, not HDR
Basis. HDR Basis remains explicitly unsupported rather than risking SDR
quantization or adding a prerelease dependency. Unqualified storage/color
encodings, specialized icon representations (including older indexed ICNS),
and selectable subresources are not added. The first stored 2D view is not
interactive 3D/volume inspection. The source is substantially closer to the
Priority 8 viewing milestone, but complete codec qualification and remaining
ordinary representation coverage are not claimed.

---

# Priority 8 texture and icon source delivery — 0.1.22

This release builds on the audited 0.1.21 viewing-only scope. Six new static
reader entry points use the existing isolated worker, native RGBA transport
and GTK presentation. No writing, editing, GPU renderer or selection API is
introduced. Selectable mip levels and alternate icon representations remain
Priority 11. OpenJPEG is used only for embedded ICNS JP2 at this milestone.

| Verification | Actual local result |
| --- | --- |
| Texture and icon numerical/rejection groups | 27/27 available subset passed |
| Frozen texture/icon references | 13/15 passed (11 exact, 2 BC within tolerance); 2 ASTC not run |
| Texture and icon suite under UBSan | 27/27 available subset passed |
| Existing raster checks | 71/71 passed |
| Existing legacy checks | 51/51 passed |
| Existing color and gain-map checks | 58/58 passed |
| Python regressions | 35/35 passed |
| Baseline modern comparisons | 11/16 passed; five unavailable |
| Full Meson build and GTK/sandbox qualification | Attempted; Meson unavailable |

The C native subset compiles with `-O2 -Wall -Wextra -Werror` using the
actual libzstd/OpenJPEG libraries and available inherited libraries. The local
build uses temporary Little CMS declarations and unavailable-codec stubs
outside the source tree. Signed BC4/5, BC6H/BC7, ASTC and Basis require the
upstream bcdec, astcenc and libktx adapter build; neither compilation against
those dependencies nor their runtime checks has been performed locally.
The mandatory Meson texture test runs all fifteen frozen cases and the
additional external codec cases without the local subset option.
The new mapped-widget tests are source only until the target GTK build runs.

Supported source representations are documented in README and architecture.
The current readers are limited to ordinary 2D textures with a default base
mip or largest supported icon. Arrays, cubemaps, volumes, unqualified GPU
storage (including ETC/EAC), HDR Basis and other specialist icon encodings
remain unsupported; there is no claim of complete Priority 8 qualification.
Standalone JPEG 2000 and J2K remain Priority 9. Full physical HDR qualification
remains Priority 14. Existing fixture images and numerical oracles are preserved.

---

# Priority 7 legacy palette correctness — 0.1.21

All nine legacy families in the original roadmap have bounded static readers:
PBM, PGM, PPM, PAM, PCX, XBM, XPM, WBMP and Farbfeld. Existing source format
identifiers are unchanged; nine values are appended to the public ImageFormat
and private worker enums. There are no new methods, widgets, wire fields,
production dependencies, image authoring capabilities or custom renderers.
The existing asynchronous, isolated worker and GTK memory texture path is
retained. Original fixtures and engineering standards are unchanged.

The final Priority 7 correction preserves explicit monochrome palette entries,
including identical nonblack or black entries, while retaining historical
version 0/3 defaults. Indexed PCX now decodes all bounded scanlines before
looking for an exact 769-byte palette trailer. The existing RGBA output holds
indices temporarily; the final palette is applied in place without another
image-sized allocation. This fixes grayscale raster bytes mistaken for a
palette marker and accepts valid appended palettes on low-bit indexed images.
Malformed, truncated and unexpected trailers remain rejected. No other format
coverage or decoding policy is changed.

| Verification | Actual local outcome |
| --- | --- |
| Priority 7 legacy check groups | 51/51 passed (18 original fixtures + 33 supplemental/rejection groups) |
| Original 18 legacy numerical oracles | Exact pixels and metadata |
| Inherited standard raster checks | 71/71 passed |
| Inherited color and gain-map checks | 58/58 passed |
| Modern baseline subset | 11/16 passed; five not run |
| Supplemental HEIF alpha, PFM, TIFF and Radiance checks | Passed |
| Python documentation, qualification and fixture regressions | 35/35 passed |
| Detected declaration documentation | 682/682 |
| Standalone SDR tone map and selection/cancellation checks | Passed |
| UndefinedBehaviorSanitizer legacy suite | 51/51 passed |
| Deterministic legacy truncation/mutation probes | 288 inputs passed in 0.1.20; not rerun as a separate mutation campaign in 0.1.21 |
| Frozen fixture and numerical reference integrity | Passed (100 images, 119 references) |
| New mapped-widget and invalid-response tests | Implemented, not executed locally |
| Full Meson/Vala/GTK, sandbox and installed consumers | Attempted; Meson unavailable |

The available native subset was compiled with `-O2 -Wall -Wextra -Werror`.
As in 0.1.19, external temporary Little CMS ABI declarations and stubs for
unavailable JPEG XL, OpenEXR and Ultra HDR were used only for subset linkage.
None are distributed. All nine legacy readers use their actual implementations and the legacy
suite does not use the unavailable-codec stubs. The new mandatory Meson legacy
suite is part of the release gate, and one mapped-widget test per family plus
four malformed legacy response cases exercise the existing GTK contract on the
target system. Full inherited codec and hardware qualification remains pending.

The scope boundary is ordinary static viewing: P1–P7 visual tuples, qualified
PCX packed and planar layouts, X10/X11 bitmap arrays, XPM2/XPM3 visual data,
type-zero WBMP and straight Farbfeld RGBA16. Untagged Netpbm uses the original
fixture sRGB policy. XBM uses the reference corpus's one-is-white convention.
Unsupported specialist layouts, undefined visual tuples, other WBMP types,
XPM1 or arbitrary source-language constructs and multi-image sequences are
not silently decoded. The latter belong to Priority 11 where applicable.
No new external color database is required: X11 names use a frozen data-only
lookup with attribution. Weak-signature collisions favor exact WBMP raster
length over a plausible footerless TGA header.

References: https://netpbm.sourceforge.net/doc/pgm.html,
https://netpbm.sourceforge.net/doc/pam.html,
https://techheap.packetizer.com/compression/graphics/pcxfmt.html,
https://xorg.freedesktop.org/releases/current/doc/libX11/libX11/libX11.html.

## Previous Priority 6 qualification evidence

# Priority 6 correctness and consolidation — 0.1.19

The final focused source correction removes the parallel intermediate-PQ
AVIF/HEIF gain path and identity-YUV repacking. The existing floating-point
reconstruction is the single numerical contract for AVIF and ISO HEIF;
legacy Apple and Ultra HDR JPEG retain their representation-specific adapters.
Embedded HDR ICC profiles share one resolver with ordinary decoding, retain
absolute HDR transfer interpretation where explicitly defined, and reject
conflicting or ambiguous HDR metadata. Existing SDR ICC transforms remain
unchanged. The former restricted multi-container HEIF fallback is removed;
recognized ISO and legacy Apple maps are decoded natively. Unknown auxiliary
representations continue to fail rather than flatten to SDR.

Positive target luminance headroom qualifies explicit PQ, HLG and extended-
linear surface preferences. The theoretical encoding peak alone is insufficient.
Immutable memory-texture SDR download and tone mapping now run on a GIO task;
request cancellation is checked before download and between rows, and stale
results cannot commit. GTK retains renderer ownership. No public API, wire
header, production dependency, custom renderer or out-of-scope editing feature
has been added. The private wire validator accepts ordinary qualified float
HDR ICC output without requiring gain-map headroom.

| Verification | Actual result |
| --- | --- |
| Native color and gain-map checks | 58/58 locally runnable passed |
| Native raster checks | 71/71 passed |
| Baseline HDR/modern checks | 11/16 passed; five not run |
| Supplemental linear and HEIF rendition/alpha checks | Passed |
| Standalone tone mapping, cancellation and destination policy | Passed |
| Python regressions | 35/35 passed |
| Declaration documentation | 602/602 detected declarations documented |
| Frozen images and numerical references | Integrity passed; unchanged |
| Complete native codec, Vala/GTK and sandbox qualification | Not run locally; Meson unavailable |
| GTK asynchronous fallback and destination-switch regression | Implemented; not run |
| Real HEVC ISO/Apple and physical display qualification | Outstanding |

The eight-stop synthetic sRGB case retains about 147.86 linear units in all
profiled/unprofiled AVIF and HEIF variants, exceeding the former 49.26-unit
PQ ceiling. Non-unit gamma, nonzero offsets and HDR-base preservation pass
independent numerical oracles, as do ordinary PQ/HLG ICC sources and conflict
rejection. The 58 local checks include the inherited synthetic AV1 and native
uncompressed 16-bit HEIF cases, not real HEVC gain-map photographs.

The available native subset was compiled with `-O2 -Wall -Wextra -Werror`
using external temporary Little CMS ABI declarations and unavailable-codec
stubs for JPEG XL, OpenEXR and libultrahdr. Neither is distributed. The full
qualification runner stopped because Meson was unavailable. GTK/Vala build,
actual compositor feedback and native HDR/SDR presentation must still be
verified on the target system. WSLg HDR output remains unverified. Resource
and performance measurement belongs to Priority 12; physical hardware and
complete format qualification belongs to Priority 14.

Priority 6's focused ordinary-viewing source corrections are delivered. Do
not expand into unspecified absolute ICC encodings, undefined CLUT axes,
custom-axis HLG, unknown metadata versions or independent derived-item
transformation graphs. These deliberately unsupported specialist cases are
not new feature milestones. Full target qualification is not claimed.

---

# Priority 6 extended gain-map closure — 0.1.18

The existing AVIF/ISO HEIF reconstruction now supports qualified custom RGB
matrix-shaper base and alternate ICC axes, CICP-qualified RGB CLUT profiles,
explicit HDR ICC encodings and native gain planes through 16 bits. The float
path avoids ICC-to-integer repacking. Named unprofiled cases retain the
existing codec reconstruction. Matching apertures are checked before gain
interpolation; encoded HEIF NCLX overrides default decoded RGB color tags.
No public API, worker protocol, renderer or production dependency changes.

| Verification | Actual result |
| --- | --- |
| Native color and gain-map checks | 51/51 locally runnable passed |
| Native raster checks | 71/71 passed |
| Baseline HDR/modern checks | 11/16 passed; five not run |
| Standalone tone mapping and destination policy | Passed |
| Python regressions | 35/35 passed |
| Declaration documentation | 591/591 detected declarations documented |
| Frozen images and numerical references | Integrity passed |
| Complete native codec, Vala/GTK and sandbox qualification | Not run locally |
| Full HEVC ISO gain-map and physical display qualification | Outstanding |

Local native subset compilation used external Little CMS ABI declarations
and unavailable-codec stubs for JPEG XL, OpenEXR and Ultra HDR, not included
in the package. The new native HEIF tests use libheif and libavif directly,
including uncompressed 16-bit gain samples; they are not HEVC qualification.
Qualified custom matrix-shaper axes and explicitly CICP-qualified profiles
are supported, not arbitrary CLUT axes without an equivalent declared space.
Custom-axis HLG, absolute ICC encodings without a qualified equivalent,
unknown metadata versions, independent derived tone-map transforms and
ambiguous independent crops remain rejected. Actual Apple HEVC images,
complete target builds and physical HDR/SDR switching remain unqualified;
WSLg HDR output has not been verified. Ordinary viewing is the scope, not
arbitrary color authoring, exhaustive container processing or specialist
profile manipulation.

---

# Priority 6 native HEIF gain-map closure — 0.1.17

Version-zero ISO HEIF tone-map items now use libheif native-precision input
and the same libavif reconstruction used for AVIF. The reader validates item
references and bounded gain metadata, resolves qualified base and alternate
color profiles, restores straight alpha at native precision, and transforms
complete reconstructed pixels. The focused alternate color-property lookup
exists because libheif 1.19 does not expose the derived item's known color
property through its item API. No public API, wire format, production dependency
or display architecture changes are introduced.

| Verification | Actual result |
| --- | --- |
| Native color and gain-map checks | 38/38 locally runnable passed |
| Native standard raster checks | 71/71 passed |
| Native ISO HEIF synthetic AV1 cases | Precision, ICC, associated/straight alpha, rotation, varying gain and alternate color passed |
| Common-denominator metadata and invalid metadata rejection | Passed |
| Baseline HDR/modern comparisons | 11/16 passed; five not run |
| Standalone tone mapping and destination policy | Passed |
| Python regressions | 35/35 passed |
| Original frozen images and references | Preserved |
| Full HEVC ISO gain-map generation and decoding | Mandatory target test; not run |
| Full Meson/Vala/GTK, sandbox and installed consumers | Attempted; Meson unavailable |

The synthetic HEIF inputs are AV1-coded, not real HEVC photographs. Local
native builds used temporary external Little CMS declarations and stubs for
unavailable JPEG XL, OpenEXR and libultrahdr; these are not distributed.
Native ISO HEIF reconstruction does not use those stubs. The compound
12-bit profiled and rotated-alpha fixture is included in the GTK tests but
that integration has not run locally. Actual Apple HEVC images, HEVC ISO,
full codec builds and physical HDR/SDR switching remain unqualified.

Qualified gain-map ICC conversion is restricted to matched matrix-shaper
sRGB, BT.2020 and Display P3 axes. Arbitrary axes, CLUT profiles, absolute-HDR
ICC base profiles, independently transformed tone-map items, unqualified
crop geometry, gain-map precision above 12 bits and unknown metadata versions
remain explicitly unsupported. Other recognized multi-container inputs retain
the restricted libultrahdr fallback. This is a focused source improvement,
not a claim of exhaustive Priority 6 or native HDR qualification. WSLg HDR
output remains unverified.

---

# Priority 6 profiled and transparent gain maps — 0.1.16

The existing public API, worker protocol, presentation selection and production
dependency set are unchanged. AVIF gain-map reconstruction uses libavif's RGB
entry point after resolving actual embedded matrix-shaper profile axes through
Little CMS. Base ICC transfer is linearized in the matched RGB space before
per-channel gain application; alternate ICC axes are resolved independently.
The existing geometry path is applied to the reconstructed straight-alpha
image. Three named axes are qualified; unmatched axes, CLUT profiles and
absolute-HDR ICC bases are not silently approximated.

ISO HEIF reconstruction remains delegated to the mandatory HEIF-enabled
libultrahdr 2.0.1. Native alpha is restored with libheif after validating
geometry, depth and the straight-alpha contract. The installed upstream
adapter forces eight-bit base decoding and does not interpret embedded base
ICC, so higher precision and base ICC are rejected. A local synthetic rotated
HEIF probe revealed a mismatch between primary geometry and alpha sampling;
transformed-alpha ISO HEIF is explicitly rejected rather than presenting
incorrect transparency. Associated-alpha ISO HEIF is also rejected. The
native alpha-plane restoration probe passed all eight untransformed samples
without changing HDR RGB; full ISO reconstruction requires the target codec.
The test-only generated transparent ISO fixture and transformed-alpha rejection
are mandatory in the target color suite, along with the existing HEVC case.

| Verification | Actual result |
| --- | --- |
| Python regression tests | 35/35 passed |
| Detected declaration documentation | 548/548 |
| Frozen fixture and reference integrity | Passed; 100 images and 119 references |
| Native raster checks | 71/71 passed |
| Native color and gain-map checks | 28/28 locally runnable passed |
| Profiled AVIF base and alternate axes, per-channel gain, alpha and rotation | Passed |
| Native HEIF alpha plane restoration probe | Exact eight alpha samples; RGB unchanged |
| Baseline HDR/modern checks | 11/16 passed; five not run |
| Supplemental HEIF alpha and linear/rendition probes | Passed |
| Standalone tone mapping and HDR selection policy | Passed |
| ISO HEVC and transparent ISO HEIF end-to-end reconstruction | Implemented tests; not run |
| Full Meson/Vala/GTK, sandbox and installed consumers | Attempted; Meson unavailable |

The available native subset was compiled with `-O2 -Wall -Wextra -Werror`,
using external temporary Little CMS declarations and unavailable-codec stubs
for JPEG XL, OpenEXR and libultrahdr. They are not distributed. The target
custom EXR/JXL color tests, actual Apple HEVC images, complete ISO HEIF
reconstruction and native HDR/SDR surface switching still require execution.
Native HDR through WSLg is not established. Priority 6 remains incomplete for
the unsupported profile, precision and alpha/geometry combinations above;
these are not merely dependency availability issues.

---

# Priority 6 HDR fidelity closure — 0.1.15

This release preserves the public API and existing 60-byte worker protocol.
Recognized legacy Apple gain maps use libheif auxiliary decoding, bounded
Exif/MakerNote and XMP checks, and Apple's documented headroom formula.
Tests exercise varied gain samples, rotation and malformed metadata using a
synthetic AV1-coded HEIF auxiliary. Real Apple HEVC photographs have not yet
been qualified. The implementation is deliberately restricted to the known
legacy metadata and qualified geometry; unknown variants fail explicitly.

Wayland feedback now requires reported target luminance headroom rather than
the theoretical PQ encoding peak. Parametric feedback is requested where
advertised, and manager removal invalidates the preference. Generic linear,
ICC-only, absent and SDR descriptions remain conservative SDR fallbacks.
The existing SDR shoulder now compresses out-of-gamut RGB toward equal-
luminance neutral. Test-only destination switching exercises the cached SDR and
original HDR textures without reloading, with SDR sources remaining unchanged.
The actual GTK integration and compositor feedback tests are not run locally.

| Verification | Actual result |
| --- | --- |
| Python regressions | 35/35 passed |
| Detected declaration documentation | 540/540 |
| Frozen fixture/reference integrity | Passed; 100 images, 119 references |
| Native raster check groups | 71/71 passed |
| Source color and gain-map checks | 22/22 locally runnable passed |
| Native HDR/modern baseline | 11/16 passed; five not run |
| Supplemental HEIF alpha and linear/rendition probes | Passed |
| Standalone tone mapping and HDR selection policy | Passed |
| Target custom EXR chromaticities and JPEG XL profile regression | Implemented; not run |
| Target ISO HEIF and profiled AVIF gain-map regression | Implemented; not run |
| Full Meson/Vala/GTK, sandbox and installed consumers | Attempted; Meson unavailable |

Native subset testing uses external temporary Little CMS ABI declarations and
unavailable-codec stubs for JPEG XL, OpenEXR and Ultra HDR; none are distributed.
The target tests use Pillow and system Ghostscript reference profiles, plus
`cjxl`, solely for regression testing. Full codec and display qualification
remains necessary. ISO HEIF gain maps with alpha, ICC-bearing AVIF gain maps
with alpha or container transformations, and unqualified legacy variants are
still rejected. These are coverage limitations, not tests reported as passing.
The conservative surface policy does not prove HDR scanout or recognize every
possible HDR destination description. Physical display and WSLg qualification
remain outstanding. Large-image fallback latency should be measured at
Priority 12 rather than introducing speculative asynchronous processing.

References: [Apple legacy HDR gain map reconstruction](https://developer.apple.com/documentation/appkit/applying-apple-hdr-effect-to-your-photos),
[Wayland color management protocol](https://wayland.app/protocols/color-management-v1),
[libultrahdr](https://github.com/google/libultrahdr).

## Previous Priority 6 correction evidence

# Priority 6 color and HDR presentation corrections — 0.1.14

This release extends 0.1.13 without changing the public API or 60-byte wire
header. Calibrated BMP and TIFF, embedded BMP ICC and TGA correction tables
now use the existing color path. Linked profiles remain rejected. Gain-map
headroom and frame-average metadata contribute to the SDR peak hint; minimum
luminance is validated rather than treated as the output black level.

Read-only Wayland surface feedback replaces the display-wide protocol check.
An explicit PQ/HLG description with positive reported headroom selects the
original tagged texture. Unknown, SDR, ICC-only and generic linear descriptions
select the cached SDR rendition. Feedback changes queue a redraw without image
reloading. GTK still owns the surface, renderer and output negotiation. The
source does not establish physical HDR scanout, nor cover every HDR compositor
preference representation. WSLg HDR remains unverified.

ISO HEIF and qualified ICC-bearing AVIF gain maps route through mandatory
libultrahdr 2.0.1+ multi-container decoding. The two generated target regression
cases must pass the regular Meson suite; a build without the necessary HEIF
support must fail that qualification. These paths were not compiled or executed
locally. Legacy Apple gain maps, gain-map alpha/geometry combinations and
arbitrary ICC combinations remain unqualified or rejected. This release does
not claim complete Priority 6 coverage.

| Verification | Actual result |
| --- | --- |
| Python regressions | 35/35 passed |
| Detected declaration documentation | 518/518 |
| Frozen fixture/reference integrity | Passed; 100 images, 119 references |
| Native raster check groups | 71/71 passed |
| Dedicated color checks | 12/12 locally runnable passed; two target-generated cases not run |
| Native HDR/modern baseline | 11/16 passed; five not run |
| Supplemental HEIF alpha and linear/rendition probes | Passed |
| Standalone tone mapping and HDR selection policy | Passed |
| Frozen AVIF gain-map regeneration | Byte-for-byte identical |
| Complete worker, Meson/Vala/GTK and sandbox | Not run; Meson unavailable |

The available native subset uses the same external temporary Little CMS ABI
shim and unavailable-codec stubs described below. They are not distributed.
Remaining work: qualify the complete codec and GTK build, the two generated
ISO gain-map cases, Wayland feedback and actual destination switching; extend
qualified gain-map/profile representations where necessary; add direct numerical
regressions for gray/CMYK profiles, modern embedded ICC, custom EXR chromaticities
and additional wide-gamut presentation. Physical output is Priority 14. The
cached SDR texture is currently built synchronously once per HDR load; measure
large-image latency before introducing additional asynchronous processing.

## Previous Priority 6 implementation evidence

# Priority 6 color management and HDR presentation — 0.1.13

This is a partial implementation of Priority 6, not a completed HDR display
qualification. Existing reader, isolation and widget architecture is retained.
Little CMS transforms supported embedded profiles to extended linear RGB;
AVIF gain maps reconstruct at full headroom using libavif 1.2. The linear output
of its gain-map API clips above one, so reconstruction uses 16-bit PQ followed
by an inverse PQ conversion to float. The private 60-byte header transports
bounded luminance hints. A small GDK bridge uses native GTK color negotiation
on managed Wayland and a cached SDR highlight shoulder on known unmanaged
paths. Neither a Wayland protocol global nor Windows host HDR is proof of
native HDR output to a particular monitor.

| Verification | Local outcome |
|---|---|
| Python regressions | 34 passed |
| Declaration documentation | 463/463 detected declarations |
| Frozen fixture integrity | 100 encoded images and 119 numerical payloads |
| Standard raster worker | 71 check groups passed; four ICC cases now have a dedicated suite |
| Available HDR/modern baseline | 11/16 passed; five not run |
| Additional HEIF alpha and linear/rendition probes | Passed |
| Four ICC PNG profiles, PNG content-light and AVIF gain-map | 6/6 passed |
| Standalone SDR fallback test | Passed |
| Meson/Vala/GTK/isolated integration | Not run; Meson unavailable |

The native subset was compiled against available codec headers and the installed
Little CMS runtime using a temporary ABI declaration shim for the unavailable
Little CMS development header. Temporary unavailable-codec stubs for JPEG XL,
OpenEXR and Ultra HDR were used for subset linkage only. Neither shim nor stubs
are distributed. The complete mandatory worker has not been compiled.

Remaining Priority 6 work: reconstruct HEIF ISO/other qualified gain maps;
handle ICC-bearing AVIF gain maps; complete BMP ICC, calibrated TIFF transfer
and chromaticity and TGA correction representations; finish source luminance
metadata interpretation (including minimum luminance and Ultra HDR headroom);
reliably distinguish SDR and HDR destinations on color-managed Wayland. GTK
4.18 exposes no stable public per-surface destination color-state query; the
current fallback does not establish automatic SDR tone mapping for all managed
Wayland outputs or native HDR scanout. Full ICC/modern codec and mapped widget
qualification also remains mandatory. Physical monitor qualification is still
Priority 14. No public editing, color grading, authoring or display-control API
has been added.

# Priority 5 HDR and modern format closure — 0.1.12

The 36-byte protocol and public API are unchanged. The host now verifies
native-endian floating-point samples independently of the isolated worker.
HEIF detection uses libheif item IDs/types and auxiliary-image filters; ISO
`tmap` and non-alpha/depth auxiliaries are rejected. AVIF/HEIF gain-map
reconstruction and display-dependent luminance metadata remain Priority 6.
The strict release gate additionally loads the generated HEVC cases through
the installed ImageView. Seven new compact regression assets are required by
the existing native and GTK tests; no optional codec switches are introduced.

| Local verification | Result |
| --- | --- |
| Available native subset, GCC `-O2 -Wall -Wextra -Werror` | Passed; temporary unavailable-codec stubs outside archive |
| Standard raster worker checks | 75 passed |
| Baseline HDR/modern worker comparisons | 11/16 passed; five unavailable-codec cases not run |
| Supplemental HEIF alpha worker comparison | Exact match |
| HEIF auxiliary and ISO tone-map negative probes | Rejected as expected |
| PFM/RGBE and half-float TIFF supplementary checks | Passed |
| Four new JXL fixtures | FFmpeg decoded pixels exact; source precision and transfer verified by ffprobe; production JXL adapter not run |
| New tiled EXR | OpenCV independently recovered exact raw Y/A samples; display-window placement oracle is analytic; production EXR adapter not run |
| New oriented Ultra HDR | Structural EXIF/MPF verification; HDR reconstruction not run |
| Malformed float helper | Six selected payloads emitted and checked in an empty chroot; host Vala rejection not run |
| Python regressions | 34/34 passed |
| Declaration documentation | 429/429 detected declarations |
| Baseline fixture integrity | 100 images and 119 numerical references preserved |
| Supplemental regeneration | Seven images, seven oracles and catalog reproduced locally |
| Complete production codec build | Not run; libjxl, OpenEXR, libultrahdr development headers unavailable |
| Native Vala/GTK, sandbox, installed consumers and HEVC | Not run; Meson and target development tools unavailable |

The JXL decoder uses libjxl's default codestream orientation behavior; the new
regressions cover lossy XYB, 16-bit alpha, PQ and HLG, not an additional oriented
JXL codestream. Source metadata and native HDR display adaptation are assigned
to Priority 6; physical HDR verification remains Priority 14. The standalone
fixture probes do not establish production decoding for unavailable codecs or
full GTK/sandbox qualification. Run the complete release gate on the target.

## Previous Priority 5 implementation evidence

# Priority 5 HDR and modern formats — 0.1.11

The full source contains mandatory libavif, libheif, libjxl, OpenEXR and
libultrahdr adapters, HDR PNG/TIFF and PFM/RGBE readers. No production
fallback or per-codec build switches exist. For local verification only, the
available subset was linked with temporary unavailable-codec stubs outside the
source archive. This is not a complete production build.

| Local verification | Result |
| --- | --- |
| Native available subset, GCC `-O2 -Wall -Wextra -Werror` | Passed |
| Standard raster checks | 75 passed; four prior HDR rejection checks superseded by decoding tests |
| Frozen Priority 5 comparisons | 11/16 passed; JXL (2), EXR (2), Ultra HDR (1) not executed |
| PFM grayscale scale/signed samples and invalid data | Passed |
| RGBE alternate orientation, planar RLE and truncation | Passed |
| Half-float TIFF associated alpha and signed samples | Passed |
| Deferred AVIF animation and HEIF collection | Rejected as expected |
| Python regression tests | 34/34 passed |
| Declaration documentation | 417/417 detected declarations documented |
| Frozen fixture integrity | All 100 cases and 119 references verified |
| HEVC-generated still images | Not generated or executed here |
| Complete native codec build | Not run; libjxl, OpenEXR and libultrahdr development headers unavailable |
| Vala, GTK, sandbox, installed consumers | Not run; target development tools unavailable |
| Physical HDR output and explicit SDR tone mapping | Priorities 6 and 14; not qualified |

Run the complete `meson test -C build --print-errorlogs` on the target toolchain.
Strict release qualification also requires the full generated HEVC cases and
existing external reference corpus. Scene-linear samples retain the documented
reference-white assumption; no physical HDR scanout is claimed.

## Previous milestone evidence

# Priority 4 raster fidelity closure — 0.1.10

The eight static SDR readers retain the existing isolated worker and GTK
loading pipeline. The private response separates source depth from RGBA storage
precision. TIFF palettes and BMP bitfields above eight bits retain distinct
samples; TGA premultiplied alpha is normalized; QOI channel declarations do not
restrict encoded alpha. No new production dependencies or public APIs are added.
ICC, HDR, animation and multipage qualification remain later milestones.
The original 100 encoded images, 119 numerical references and Engineering
Standards v1.8 remain unchanged.

| Check | Actual result |
| --- | --- |
| Native raster worker and malformed-response helper, GCC GNU11 with `-O2 -Wall -Wextra -Werror` | Passed |
| Frozen raster comparisons | 31 passed; eight families |
| Supplemental raster comparisons | 18 passed, including TIFF palette/associated alpha, BMP 10-bit, QOI header compatibility, TGA premultiplied alpha, WebP orientation and GIF interlace |
| Decoded lossy comparisons | Seven passed; all exact locally (JPEG permits max 2, WebP max 1; mean 0.5) |
| Complete native test output | 79 passing check groups, including malformed, deferred and resource-limit inputs |
| Python regression suites | 34 passed (7 documentation, 5 qualification, 22 fixtures) |
| Declaration documentation | 339/339 detected; not semantic proof |
| Frozen fixture integrity | 100 images, 119 numerical references passed |
| Supplemental raster regeneration | All 17 generated files reproduced byte-for-byte |
| GTK integration source | 25 representative snapshot cases; source texture precision checks and 14 malformed responses |
| Meson/Vala/GTK, installed consumer and actual bubblewrap execution | Not run: development tools unavailable locally |
| Full external fixture qualification | Still outstanding from Priority 2 |

The decoded lossy oracles are produced by Pillow separately from the worker;
Pillow may use the same underlying codec libraries. Source-pattern comparisons
remain in place. The new GTK tests assert the source texture format and samples,
not only eight-bit rendered screenshots. These integration tests are implemented
but unexecuted. Use `python3 -B tests/release/check_qualification.py --foundation-only`
in the target graphical environment to qualify the native build and installed
library. The default command additionally requires the strict external fixture
gate. The project license remains an owner decision.

## Retained Priority 3 qualification history

### Priority 3 qualification — 0.1.8

Priority 3 retains the Vala loading, metadata and GTK presentation source and
isolated private libpng pilot worker. Version 0.1.8 closes the lifecycle and
rendering audit with no new codecs or public API. The original 100 encoded fixtures and
119 numerical reference datasets and Engineering Standards v1.8 remain
unchanged. The seven full-toolchain fixture and twelve RAW acquisitions are
still Priority 2 execution obligations. The project license remains unselected.

| Check | Result in this environment |
| --- | --- |
| C pilot worker, GCC GNU11 with `-Wall -Wextra -Werror` | Passed |
| Controlled worker pixel and metadata oracles | Three exact frozen matches and explicit sRGB-tagged RGB match |
| Unsupported representation rejection | Seven cases passed |
| Truncation, trailing bytes, CRC, dimensions and encoded-byte limit | Passed |
| Expanded malformed-response helper, GCC with `-Wall -Wextra -Werror` | Passed |
| Eight malformed-response layouts in an empty chroot | Passed; helper only, not GTK or bubblewrap qualification |
| Python regression suites | 33 passed (6 documentation, 5 qualification, 22 fixtures) |
| Frozen fixture integrity | 100 cases and all 119 oracles passed |
| Declaration documentation | 254/254 detected, not semantic proof |
| Python/JSON/TOML syntax, local documentation links and archive integrity | Passed |
| Meson/Vala/GTK build | Not run: Meson, valac and GTK development tooling unavailable |
| Actual sandbox/GTK, active cancellation, deadline and installed-consumer execution | Not run: bubblewrap and native toolchain unavailable |
| Strict external fixture qualification | Not passed; existing missing assets and tools |
| HDR output | Not implemented; later priorities |

The new integration assertions cover RGB/RGBA/one-pixel rendering, fit and
centering, transparency, clear/failure, active caller and stream cancellation,
detachment, disposal, eight malformed responses and the real 20-second
worker deadline. The installed consumer intentionally receives an invalid
test-worker override, which must not affect production loading. The test
runner compiles the override only into its non-installed executable. GLib
2.82 is the minimum to guarantee documented subprocess SIGPIPE behavior.

The native worker test runs directly only on controlled test data. It does not
establish sandbox security or GTK rendering. No runtime fallback is permitted.
The native release gate registers the new tests and repeats the loading/rendering
scenario against a private installed library and worker. Run on Debian with the
required dependencies and namespace support before claiming full qualification:

```sh
python3 -B tests/release/check_qualification.py --foundation-only
```

This historical option includes all native tests, including Priority 3, and
skips the strict full-corpus external fixture gate. The retained independent
fixture validation report belongs to 0.1.6; it is not fresh production evidence.

---

# Retained Priority 2 qualification history — 0.1.6

Production ImageView and the shared engineering standard are unchanged. The
fixture infrastructure is ready for representative viewing coverage, not an
exhaustive conformance corpus for every encoding variant. Additional cases
belong with their corresponding readers. The project license remains pending
owner selection; the PngSuite images carry their own redistribution notice.

| Check | Result |
| --- | --- |
| Required format inventory | 37/37 baseline families |
| Frozen asset verification | 100 images, 116 selection oracles, three color-conversion oracles |
| Baseline regeneration | Not rerun for this contract-only release; 97 generated images in 0.1.5 |
| Independent selection comparisons | 104 passed; 12 blocked by unavailable external tools |
| Independent PngSuite references | Three bundled cases; Go oracles verified with Pillow |
| Extended generation | Not rerun; unchanged generator and existing 0.1.5 coverage |
| Documentation regression | Six passed |
| Foundation gate regression | Five passed |
| Fixture infrastructure regression | Twenty-two passed |
| Declaration documentation | 176/176 detected declarations; not semantic proof |
| Reference acquisition and merge | Bundled offline cache and both merge paths passed |
| External RAW acquisition | Twelve existing pinned assets; acquisition not run in this release |
| Full generation | Not run; HEVC, Khronos, libjxl CLI and ASTC tools required |
| Native configuration, compilation, GTK and installed consumers | Not run |
| Production decode, display and HDR | Not implemented; priorities 3 onward |

The JSON report at [fixture-validation.json](fixture-validation.json) records
fresh actual selection comparisons. Nine blocked selections require KTX,
ASTC or Ultra HDR tools; three AVIF selections require `avifdec` for the new
loop-count check. A separate local probe in 0.1.5 linked against libavif confirmed the
AVIF fixture has three frames, eight-bit depth and infinite repetition. Its
three pixel comparisons also passed separately; the packaged CLI check was
not executed. The Linux-compatible DDS binary16 reader passed exactly and
retained values above 1.0. Incorrect JPEG orientation, indexed PNG depth,
PNG alpha and AVIF transfer expectations were rejected by the actual
metadata validators. No available numerical comparison failed. The strict gate remains failing until seven target-generated
fixtures and twelve pinned RAW assets are integrated and every selection passes
fresh independent validation. It does not rely on descriptive pending labels
or the checked-in report as evidence of success.

## 0.1.5 corrective closure (retained history)

The 100 frozen encoded images and all 119 numerical reference files are
unchanged. The indexed PNG catalog now specifies its actual two-bit index
precision; AVIF and JPEG XL animation cases record infinite looping. The
mandatory-variant mapping checks intended format and essential characteristics,
including HEVC configuration for the new full-toolchain HEIF cases. The
reference validator verifies encoded identity and essential source metadata
where independently observable; it is not a general metadata parser.
Extended generation accepts `--catalog` for imported or generated collections.

## 0.1.6 final contract corrections

The five required encoded representations are checked directly against the
fixture bytes and their observations are required in the independent report.
Ordinary PSD/PSB, uncompressed KTX2, BC1 DDS and noninterlaced PNG substitutions
are rejected, including a hash-updated PSD in the strict coverage path.
External RAW source precision and orientation may be unknown; their null
expectations are not asserted against the production observation. Known values
remain strict. Import regression uses a controlled LibRaw result, not an actual
acquired camera sample. The frozen images, reference pixels, production widget,
format inventory and engineering standard are unchanged. No new dependency,
production metadata field or general-purpose reader was introduced.

## Scope decisions

The initial external requirement is representative real-camera RAW data plus
independently sourced PNG conformance files. Generated source-pattern oracles
are sufficient for the other baseline formats; separate external photographs
or conformance files for every codec are not required to design the viewer core.
Additional compression profiles, image-sequence variants, multipart images and
color metadata fixtures are qualified with the readers that implement them.
This is not a reduction of the supported-format or HDR presentation requirements.
See [testing](TESTING.md) for the exact acquisition and qualification workflow.
