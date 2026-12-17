# Optimization Priority 8 — ICC and gain-map processing

The baseline is `dafdd5705508415b85c645b1b8bb860df322414a`, the qualified Priority 7 commit. The candidate is the commit containing this report. Its color and Apple worker blobs are `67dbca4123a6445e1e5df9397a92bdccd88dde3a` and `33961de5d7ea8cc8bfc1f4b012313b60b8e346f7`. The supplied overlay was checked against the baseline and applied incrementally. Version 0.1.39, the fixture catalog, LFS assets, numerical tolerances, and Priority 1–7 evidence were preserved.

## Implementation and numerical contracts

- **Named transfers.** For nonlinear RGBA8 workloads that need more than 256 RGB evaluations, the 256-entry float table uses the original `index / 255.0f` normalization and final cast. RGBA8 and RGBA16 linear transfer use direct normalization. At 85 pixels or less, the scalar path avoids building a nonlinear table. Nonlinear RGBA16 and all RGBA32F transfers use the original scalar function. HLG applies its coupled OOTF after the inverse OETF, with the original BT.709, BT.2020 and Display P3 luminance coefficients, system gamma 1.2, reference display 1000 nits and reference white 203 nits. Alpha bypasses transfer and luminance calculations.
- **Apple HEIF gain maps.** The 256-entry double table uses `index / 255.0` and retains the product in double until casting to float. Tiny images take the scalar path. The existing gain-plane transfer, bilinear interpolation at pixel centers, edge extension and headroom equations are preserved. One gain factor is shared across the three channels. Existing geometry, profile, MakerNote and gain-map version validation stays on the same code paths.
- **Float ownership.** The named and Apple paths reuse owned writable RGBA32F storage. Named transfer reads each original sample before writing it and completes the inverse OETF across the buffer before the coupled HLG pass. Apple reconstructs each independent channel from its original sample and the shared gain factor. Integer input still requires a float allocation. The caller releases failed conversions, and an in-place failure cannot publish a worker response.

The update preserves public interfaces, transform flags, rendering intent, HDR interpretation, rendering paths, the sandbox and resource limits. Production edits remain in the two worker translation units. The existing ICC and ISO codec paths retain their library interfaces and color management. Little CMS still uses relative colorimetric intent, `cmsFLAGS_NOOPTIMIZE`, `cmsFLAGS_NOCACHE` and the existing 256-pixel batches.

## Exactness and fault qualification

The retained [supplied checker](../tests/performance/check-priority8.py) passed 90 comparisons and 7,031,520 matching output bytes at each of GCC O0, O2 and O3. It exercises the extracted arithmetic, including all source depths, seven named transfer identifiers and three primary sets.

Target qualification compared complete compiled production workers on the 138 qualified selections, additional ICC and gain-map workloads, and the existing source-color regression oracles. The same run compared status and stderr. Success comparisons include geometry, source/storage precision, straight alpha, color and HDR fields, EXIF orientation, frame selection, duration and loop metadata. Rejections include conflicting HDR/CICP data, invalid ICC profiles, malformed gain metadata and unsupported or missing version declarations. The existing independent HDR and gain-map oracles were evaluated against the matched production responses.

The production run matched 259 responses, including 246 successful and 13 rejected requests. Successful responses contained 2,988,145,700 identical protocol bytes.

A separate native probe linked the complete production `color-profile.c` and `apple-gain-map.c` with real Little CMS and the production geometry function. It covered every 8-bit and 16-bit sample value in the three RGB channels, signed and extended-range float inputs, transfer thresholds, alpha endpoints and fractional alpha, and the 85/86-pixel dispatch boundary. Apple probes used equal, reduced, single-row and single-column planes, padded stride, varying and constant maps, and zero, fractional and maximum headroom. Invalid geometry, stride, transfer and headroom results matched. AddressSanitizer, UndefinedBehaviorSanitizer and standalone LeakSanitizer exercised the actual modified C functions and checked that integer allocation failure returned the resource-limit status while already-owned float storage remained available. The fault injector failed the requested destination allocation without changing production code. The complete production worker also passed ASan/UBSan and standalone LSan on real RGB, gray and CMYK ICC, PQ, HLG, Apple, ISO AVIF and ISO HEIF inputs and an incompatible profile declaration. All 173 native comparisons matched, including 148 successful and 25 rejected calls, with 92,356,928 identical output and metadata bytes.

The [worker comparisons](performance-priority8-exact.tsv) and [native comparisons](performance-priority8-native-exact.tsv) retain exact sizes and output hashes. The worker comparisons use both legacy and indexed protocol responses, as exercised by the existing tests.

## Measurement method

Both worker revisions used Debian 13, GCC 14.2.0 and Meson release optimization level 3 on the same Ryzen 7 7700X workstation. Isolated arithmetic uses three alternating process pairs and complete worker timing uses five. Both pin to logical CPU 15. Complete worker timings include launch, input acquisition, decoding, response preparation and exit, with the full response written to `/dev/null`. A separate matched build measures input, decoder, response checks and write steps plus ISO preparation, reconstruction, final conversion and codec-specific stages. GTK uses production workers with the normal bounded pipes and measures through paint rather than using headless timings as a proxy.

The native probe links the complete worker color and Apple sources. Wrappers measure Little CMS profile opening, RGB profile construction, transform creation, batched execution, and direct worker allocation calls. The timing remainder includes tuple preparation, output copying, finite checks, alpha handling, and wrapper/setup gaps. Separate call-count builds increment counters at the scalar transfer functions, which keeps the counter out of the timed arithmetic. Heaptrack measures whole-process allocations separately. Peak RSS is sampled with `getrusage` and includes file data, codec/library state and runtime pages. The float buffer size estimates describe allocation requests.

Temporary probe sources and full qualification logs are under `build/priority8/` and `build/priority8-*` in the qualification workspace. To reproduce the principal allocations and counters, compile each revision's two color worker sources at `-O3` with `-ffunction-sections -fdata-sections`, link with `--gc-sections -llcms2 -lheif -lm` and the production `check_dimensions`, and provide an owned straight RGBA `Image`. Call `prepare_gain_linear` with the same named source and application axes, or `apply_apple_gain` with a stride of width plus 3 and a reduced plane. Sample RGB values as `(pixel * 197 + channel * 39 + 31) & 65535`, truncate to bytes for RGBA8, and use the same input for both workers. At 4096 × 4096 an RGBA8 base has 50,331,648 RGB samples. Count entries to `gain_linear_sample` or `linear_sample`, subtracting one Apple evaluation per pixel for the independently decoded gain plane. Compare scalar and table output byte-for-byte and verify alpha separately. Use Heaptrack or equivalent allocation tracing on each float path, and observe RSS in fresh matched processes.

To reproduce the full-worker inputs, use the qualified ICC PNGs and `ultra-hdr-gain-map` catalog case, Ghostscript's `default_gray.icc` and `default_cmyk.icc`, and the existing `make-avif-gainmap` and `make-heif-gainmap` generators. The generated PQ and HLG PNGs attach the test CICP/TRC profiles from `tests/unit/test_color_worker.py` to an RGBA tile covering all 256 byte values and repeat it at 1024 and 4096 pixels. The medium gain cases use a 1024 × 1024 base with the ordinary 2 × 1 ISO map or the Apple auxiliary. The linear ISO workload encodes a 12-bit base and converts from RGBA16 in the worker; the existing numerical oracles use the original support generators. Decode using `majoris-image-decode --image-index 0 < input > response`, compare each response with `cmp`, and alternate order for timing.

For GTK, use a disposable copy of `tests/performance/profile-hdr.vala` and switch the worker through the existing profiling override. With the same consumer binary and renderer, pump the GLib load and paint waits via blocking `MainContext.iteration(true)` and bounded timeout sources, as in the corrected Priority 6 request method. Read the paint marker after the real frame-clock paint and before the independent snapshot check. Repeat three cycles in each of two alternating process pairs. The repeat scenario clears between loads, replacement alternates HLG and PQ sources in the same view, and concurrent loads start together in two views. The cancellation probe interrupts a maximum-size HDR request with an 80 ms GLib timer and checks the callback, absence of a published image, and successful retry.

## Transfer and allocation measurements

The original overlay slowed isolated 4096 × 4096 named linear RGBA8 from 128.5 to 158.1 ms. The first direct path fixed that workload and exposed a separate linear RGBA16 cost, from 8.8 to 11.1 ms at 1024 × 1024. The final direct integer-linear branch preserves normalization while avoiding both costs. The 85-pixel scalar cutoff also removes the eager initialization measured on small nonlinear inputs. The original one-pixel Apple sRGB probe took about 7.4 µs before and 14.1 µs with an eager table. The production response and worker startup measurements below show the relative scale of small-input work.

Each timing and RSS cell gives the Priority 7 and Priority 8 medians. Transfer counts are from separate counter builds. The Apple count includes one gain-plane transfer per output pixel. The [arithmetic observations](performance-priority8-arithmetic.tsv) and [scalar counts](performance-priority8-counts.tsv) record the isolated runs.

| Workload | Arithmetic ms | Lookup initialization µs | Transfer evaluations | Peak RSS MiB |
|---|---:|---:|---:|---:|
| named-13-1-8 | 0.043 → 0.040 | 0.00 → 0.00 | 3 → 3 | 17.5 → 17.5 |
| named-8-1-8 | 0.049 → 0.041 | 0.00 → 0.00 | 3 → 0 | 17.5 → 17.5 |
| apple-13-1-8 | 0.007 → 0.010 | 0.00 → 0.00 | 4 → 4 | 17.5 → 17.5 |
| named-13-16-8 | 0.048 → 0.043 | 0.00 → 4.67 | 768 → 256 | 17.5 → 17.5 |
| named-8-1024-8 | 8.263 → 7.998 | 0.00 → 0.00 | 3,145,728 → 0 | 25.1 → 25.0 |
| named-8-1024-16 | 7.909 → 7.786 | 0.00 → 0.00 | 3,145,728 → 0 | 29.0 → 29.0 |
| named-8-4096-8 | 125.381 → 129.324 | 0.00 → 0.00 | 50,331,648 → 0 | 325.0 → 325.0 |
| named-13-1024-8 | 40.405 → 7.890 | 0.00 → 4.73 | 3,145,728 → 256 | 25.0 → 25.0 |
| named-13-4096-8 | 647.171 → 143.984 | 0.00 → 6.40 | 50,331,648 → 256 | 325.0 → 325.0 |
| named-16-4096-8 | 1,318.268 → 139.893 | 0.00 → 11.30 | 50,331,648 → 256 | 325.0 → 325.0 |
| named-18-4096-8 | 424.542 → 310.747 | 0.00 → 2.92 | 50,331,648 → 256 | 325.1 → 325.0 |
| named-13-1024-16 | 40.297 → 39.121 | 0.00 → 0.00 | 3,145,728 → 3,145,728 | 29.1 → 29.1 |
| apple-8-1024-16 | 28.855 → 30.350 | 0.00 → 0.00 | 4,194,304 → 4,194,304 | 28.7 → 28.7 |
| apple-8-4096-8 | 479.805 → 464.945 | 0.00 → 0.23 | 67,108,864 → 16,777,472 | 324.7 → 324.7 |
| apple-13-1024-8 | 58.890 → 29.579 | 0.00 → 8.78 | 4,194,304 → 1,048,832 | 24.7 → 24.7 |
| apple-13-4096-8 | 939.231 → 461.484 | 0.00 → 12.03 | 67,108,864 → 16,777,472 | 324.7 → 324.7 |
| apple-equal | 58.674 → 27.856 | 0.00 → 8.75 | 4,194,304 → 1,048,832 | 25.6 → 25.6 |

The final maximum RGBA8 linear medians were 125.38 and 129.32 ms, with ranges of 123.64–125.74 and 123.57–131.73 ms. Linear RGBA16 measured 7.91 and 7.79 ms. One-pixel Apple sRGB took 7.04 and 10.38 µs in the final probe and performed no table initialization. The 1024 × 1024 Apple linear RGBA16 probe moved from 28.86 to 30.35 ms. The 1.49 ms movement was small beside the complete worker and presentation stages. The before/after whole-worker values below give the effect on real small image loads. The HLG count describes inverse-OETF calls. The coupled display OOTF still runs once per pixel.

The table reduces named nonlinear RGBA8 evaluations from 50,331,648 to 256 at 4096 × 4096, using 1024 bytes of stack storage. Apple's double table uses 2048 bytes and reduces the same base-transfer count while leaving 16,777,216 gain-plane evaluations. The identity path normalizes integer input directly. The operation counts are distinct from execution times.

The next table reports actual RGBA32F destination allocation requests and process RSS. The theoretical size of one packed RGBA32F buffer is 16, 64, 126.56 and 256 MiB for the four dimensions. Each timed variant receives the same geometry and input samples. The final candidate retains the original allocation. Heaptrack traced whole-process allocation counts separately from direct worker allocations. [Allocation observations](performance-priority8-allocations.tsv)

| Path and dimensions | Largest destination allocation MiB | Peak RSS MiB | Arithmetic ms |
|---|---:|---:|---:|
| named-13-1024-32 | 16.00 → 0.00 | 37.0 → 21.0 | 26.54 → 20.14 |
| named-13-2048x2048-32 | 64.00 → 0.00 | 132.9 → 68.9 | 108.56 → 80.76 |
| named-13-3840x2160-32 | 126.56 → 0.00 | 258.0 → 131.6 | 208.21 → 159.57 |
| named-13-4096-32 | 256.00 → 0.00 | 517.0 → 261.0 | 433.10 → 319.85 |
| apple-13-1024-32 | 16.00 → 0.00 | 36.7 → 20.7 | 45.84 → 41.69 |
| apple-13-2048x2048-32 | 64.00 → 0.00 | 132.6 → 68.6 | 186.93 → 164.36 |
| apple-13-3840x2160-32 | 126.56 → 0.00 | 257.7 → 131.2 | 367.78 → 322.77 |
| apple-13-4096-32 | 256.00 → 0.00 | 516.7 → 260.7 | 743.23 → 650.76 |

The maximum named float case measured peak RSS of 517.0 and 261.0 MiB. The maximum Apple float case measured 516.7 and 260.7 MiB. Heaptrack counted 155 to 154 whole-process allocations on the maximum float named case and 84 to 83 on Apple. The destination allocation is distinct from peak RSS, and the consumer still receives the full float response.

## Little CMS, ISO gain maps, and Ultra HDR

The native C probe opens real matrix-shaper and CLUT profiles and executes the existing relative colorimetric transform. It also covers grayscale expansion, CMYK normalization, calibrated RGB, custom gain axes, and PQ and HLG profiles with CICP. The RGB-profile column includes source and destination construction where both are used. Each cell gives Priority 7 → Priority 8 in milliseconds.

| Workload | Profile opening | RGB profile construction | Transform creation | Little CMS execution | Whole color operation |
|---|---:|---:|---:|---:|---:|
| icc-rgb-1-8 | 0.030 → 0.024 | 0.006 → 0.006 | 0.300 → 0.254 | 0.001 → 0.001 | 0.349 → 0.299 |
| icc-rgb-4096-8 | 0.060 → 0.066 | 0.008 → 0.009 | 0.266 → 0.269 | 1,705.636 → 1,705.800 | 1,848.567 → 1,849.324 |
| icc-gray-1024-16 | 0.029 → 0.031 | 0.010 → 0.011 | 0.211 → 0.218 | 81.485 → 81.298 | 90.402 → 90.144 |
| icc-expanded-gray-1024-16 | 0.037 → 0.034 | 0.009 → 0.007 | 0.260 → 0.267 | 111.583 → 110.551 | 121.531 → 120.256 |
| icc-cmyk-clut-1024-16 | 0.107 → 0.102 | 0.008 → 0.008 | 0.345 → 0.344 | 182.604 → 183.197 | 192.983 → 193.639 |
| icc-cmyk-clut-1024-32 | 0.105 → 0.102 | 0.008 → 0.008 | 0.353 → 0.360 | 181.193 → 177.641 | 184.872 → 181.091 |
| icc-custom-axes-1024-32 | 0.047 → 0.046 | 0.006 → 0.005 | 0.448 → 0.447 | 200.170 → 200.019 | 205.182 → 205.426 |
| icc-calibrated-1024-16 | 0.000 → 0.000 | 0.057 → 0.056 | 0.202 → 0.202 | 99.498 → 99.888 | 109.270 → 109.501 |
| icc-pq-1024-16 | 0.033 → 0.040 | 0.012 → 0.012 | 0.203 → 0.203 | 111.157 → 111.449 | 196.218 → 196.245 |
| icc-hlg-1024-16 | 0.034 → 0.035 | 0.011 → 0.012 | 0.201 → 0.199 | 111.441 → 111.807 | 141.508 → 141.836 |

On the maximum RGB ICC workload Little CMS execution accounted for 92% and 92% of the measured color operation. Opening a profile, constructing the linear destination, and creating the transform matter most for tiny images. At scale, the time after subtracting those stages and Little CMS execution bounds the normalization, tuple preparation, finite checks and copies. The 256-pixel batches keep those temporaries bounded. The real grayscale, expanded grayscale, CMYK CLUT and calibrated RGB comparisons support retaining this path and its existing transform configuration.

The whole-worker comparisons include parsing, codec work, color management, post-decode finite checks, response writing and process lifetime. The [worker observations](performance-priority8-worker.tsv) retain each alternating measurement and all phase timings.

| Workload | Decoder ms | Complete worker ms | Worker peak RSS MiB |
|---|---:|---:|---:|
| icc-1.png | 0.49 → 0.41 | 35.60 → 35.12 | 83.1 → 83.2 |
| icc-256.png | 7.93 → 8.00 | 43.21 → 43.07 | 84.4 → 84.6 |
| icc-4096.png | 1,895.10 → 1,893.39 | 1,985.27 → 1,975.49 | 403.3 → 403.3 |
| gray.png | 94.59 → 94.42 | 136.17 → 134.68 | 103.3 → 103.2 |
| cmyk.jpg | 196.71 → 195.91 | 236.04 → 238.69 | 104.5 → 104.4 |
| pq-16.png | 0.43 → 0.44 | 35.14 → 34.86 | 83.1 → 83.2 |
| pq-4096.png | 3,182.15 → 2,011.28 | 3,258.08 → 2,090.72 | 403.2 → 403.2 |
| hlg-4096.png | 2,296.18 → 2,190.55 | 2,385.28 → 2,275.38 | 403.2 → 403.3 |
| apple-medium.heif | 80.79 → 48.53 | 120.28 → 87.88 | 110.9 → 111.0 |
| avif-medium-srgb.avif | 220.12 → 218.88 | 257.43 → 258.24 | 112.1 → 112.1 |
| avif-medium-linear16.avif | 208.85 → 206.79 | 247.13 → 244.77 | 115.2 → 115.2 |
| avif-medium-custom.avif | 329.08 → 332.81 | 368.52 → 369.03 | 112.1 → 112.1 |
| avif-medium-curve.avif | 219.78 → 218.41 | 256.52 → 256.57 | 112.1 → 112.0 |
| avif-medium-pq.avif | 259.46 → 263.01 | 301.83 → 300.88 | 112.0 → 111.9 |
| avif-medium-pq.heif | 264.57 → 266.93 | 306.73 → 310.69 | 115.3 → 115.4 |
| iso-hevc.heif | 1.75 → 1.70 | 36.75 → 36.51 | 84.6 → 84.6 |
| ultra-hdr-gain-map | 0.38 → 0.38 | 34.96 → 35.14 | 83.7 → 83.8 |

The complete maximum PQ worker measured 3,258.08 and 2,090.72 ms. The difference from the isolated transfer timing includes PNG decoding, conversion into the application gamut, finite-value checks and the rest of the process. Opaque and transparent samples, their RGB values and metadata were checked through the exact response comparison.

The gain-stage breakdown uses separate probe binaries from the same source. HEIF codec timing includes base and gain-image decoding through libheif. The Apple auxiliary decode is reported separately. AVIF decoding uses libavif with the selected image and gain content. ISO preparation resolves the base encoding and the named or custom application axes. Reconstruction performs pixel-center interpolation and the required per-channel exponent, reconstruction and finite checks. Final conversion returns extended linear BT.2020 when needed. Ultra HDR delegates JPEG decoding and gain reconstruction to libultrahdr and expands the returned half-floats for the worker response.

| Workload | Measured phase | Median ms |
|---|---|---:|
| apple-medium.heif | heif codec | 10.744 → 10.770 |
| apple-medium.heif | apple aux codec | 1.478 → 1.376 |
| apple-medium.heif | apple gain | 61.440 → 29.014 |
| avif-medium-custom.avif | avif codec | 6.045 → 6.227 |
| avif-medium-custom.avif | iso prepare | 153.929 → 153.778 |
| avif-medium-custom.avif | iso gain | 48.510 → 49.065 |
| avif-medium-custom.avif | iso finish | 112.464 → 112.931 |
| avif-medium-curve.avif | avif codec | 5.989 → 6.006 |
| avif-medium-curve.avif | iso prepare | 41.254 → 41.752 |
| avif-medium-curve.avif | iso gain | 50.146 → 49.902 |
| avif-medium-curve.avif | iso finish | 113.481 → 112.918 |
| avif-medium-pq.heif | heif codec | 10.929 → 10.751 |
| avif-medium-pq.heif | iso prepare | 81.290 → 83.020 |
| avif-medium-pq.heif | iso gain | 51.223 → 51.099 |
| avif-medium-pq.heif | iso finish | 112.712 → 112.855 |
| iso-hevc.heif | heif codec | 0.222 → 0.198 |
| iso-hevc.heif | iso prepare | 0.479 → 0.459 |
| iso-hevc.heif | iso gain | 0.033 → 0.032 |
| iso-hevc.heif | iso finish | 0.279 → 0.281 |
| ultra-hdr-gain-map | ultrahdr codec | 0.142 → 0.158 |
| ultra-hdr-gain-map | decode | 0.378 → 0.380 |

The medium Apple case spent 61.44 and 29.01 ms in Majoris reconstruction, and 120.28 and 87.88 ms in the complete worker. The medium ISO cases distinguish the real codec and profile costs from the loop over the gain plane. The nonlinear curve case exercises varying gains and the custom case reconstructs on alternate ICC axes. The per-channel constants are already computed before the loop. The remaining reconstruction depends on the interpolated samples and the validated metadata. ISO custom preparation and final conversion took about 154 and 113 ms on each revision, while reconstruction took about 49 ms. ISO AVIF promotes its base to RGBA16 before gain preparation, even for an 8-bit encoded image. Its pipeline performance reflects that 16-bit preparation and the subsequent color conversion. The existing ICC and gain wrapper stages preserve library ownership and fidelity, including HDR-base and alternate-rendition rules. The small canonical Ultra HDR decode took 0.38 ms overall on each revision, with about 0.15 ms in libultrahdr decode. The measured phase costs support retaining the ISO and Ultra HDR implementations.

## GTK presentation, replacement, concurrency and cancellation

The same GTK consumer binary switched only the production worker and ran on the same Wayland GL renderer. The [GTK observations](performance-priority8-gtk.tsv) report load-to-paint, peak RSS, settled RSS and RSS after the views and window were destroyed. Cold is the first request per process. Later requests are the second and third cycles. In the replace scenario a ready image is replaced by the alternate HDR source. The concurrent scenario loads two views in each cycle and settles after both views have cleared.

| Workload | Scenario | Cold paint ms | Later paint ms | Peak RSS MiB | Settled RSS MiB | Destroyed RSS MiB |
|---|---|---:|---:|---:|---:|---:|
| pq-1024 | repeat | 459.9 → 391.7 | 343.3 → 274.6 | 274.9 → 274.9 | 248.2 → 248.2 | 272.2 → 272.3 |
| pq-4096 | repeat | 4,965.9 → 3,738.7 | 4,938.6 → 3,700.2 | 1,307.4 → 1,307.0 | 625.0 → 624.9 | 623.4 → 623.3 |
| hlg-1024 | replace | 416.6 → 414.6 | 334.5 → 297.0 | 274.9 → 274.8 | 248.2 → 248.2 | 272.3 → 272.2 |
| hlg-1024 | concurrent | 481.9 → 494.9 | 365.3 → 359.1 | 344.9 → 340.5 | 299.9 → 299.1 | 342.2 → 319.2 |
| avif-curve | repeat | 490.7 → 500.2 | 387.1 → 384.6 | 270.2 → 274.6 | 248.1 → 247.9 | 262.8 → 272.0 |
| avif-custom | repeat | 614.9 → 616.4 | 496.3 → 497.8 | 274.8 → 275.5 | 248.1 → 248.8 | 272.1 → 272.8 |
| heif-iso | repeat | 65.8 → 65.8 | 46.4 → 44.7 | 195.8 → 196.1 | 195.8 → 196.1 | 193.2 → 193.5 |
| ultra-hdr | repeat | 63.8 → 65.5 | 43.3 → 44.3 | 195.8 → 195.8 | 195.8 → 195.8 | 193.2 → 193.1 |

The renderer reported GskGLRenderer (GdkWaylandDisplay, scale 1, 640x480). The later 4096-pixel PQ loads measured 4,938.6 and 3,700.2 ms to paint. The two-view HLG sessions measured peak consumer RSS of 344.9 and 340.5 MiB. The concurrent and replacement results include the normal consumer pipe and texture construction. The cancellation requests published no incomplete image, and all retries succeeded. Median cancel-to-callback time was 525 and 658 µs, with observed ranges of 482–633 and 540–681 µs. The mandatory integration tests separately verified cancellation, admission limits, worker termination and reaping. [Cancellation observations](performance-priority8-cancellation.tsv)

## Debian, ABI and scope qualification

| Gate | Result |
|---|---|
| Clean Debian 13 Debug and Release | 22/22 mandatory Meson groups in each build, including Priorities 1–7 |
| Strict release qualification | 119 canonical fixtures, 37/37 format families, 138 independent numerical comparisons and 138 installed GTK presentations |
| Worker safety and lifecycle | Existing malformed-input, resource, sandbox, cancellation, concurrent admission, disposal and reaping tests passed |
| Compiler and memory checks | GCC 14.2.0, Clang 19.1.7 for C with GNU C++ for linking, ASan/UBSan and LSan on the complete worker and focused allocation-failure probes |
| Installed interfaces | C and Vala consumers, GIR, typelib, VAPI, exported symbol inventory and `libmajoris-image.so.0` |
| Debian packages | Version 0.1.39 runtime, development and GIR packages built. The package test suite passed 22/22 and the installed disposable Debian root passed 138 presentations |
| QEMU | The existing Debian `installed-api` autopkgtest passed with the rebuilt packages |
| Engineering documentation | 1169/1169 declarations documented |

Physical HDR display qualification was unavailable. The host lacked LLVM's OpenMP development library for an all-Clang link. The complete worker built using Clang for C and GNU C++ for linking, then decoded an actual PQ ICC workload. The generated legacy Apple AV1-in-HEIF inputs decoded identically in both production workers when invoked directly. The existing isolated GTK path rejected both sizes on both revisions. Apple timing therefore covers the reconstruction and complete headless worker, while the existing sandbox remains in place. The numerical Apple oracles and the installed canonical GTK suite passed.

The Majoris Cross-Project Engineering Standards v1.8 review found changes confined to the two existing color worker files, with the supplied checker retained as an opt-in tool. Scope is limited to arithmetic, small-input dispatch, and existing buffer ownership. The two tables retain their distinct required precisions. The implementation uses local storage and existing production dependencies. Priority 8 passed the applicable software and package gates.
