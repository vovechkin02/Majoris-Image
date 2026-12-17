# Optimization Priority 7 — Animation decoding efficiency

The baseline is `d6ac887ae9a52b5266e6235f13e701bd3882f067` (qualified Priority 6). The candidate is the commit containing this report. Its GIF worker source is Git blob `a713c7558b75c02b85e7d4f1f70e989860974927`. The clean builds and package used this source with checkout line endings.

The supplied overlay was applied to the GIF reader. Its independent four-frame restore oracle was integrated into the existing worker test group alongside Priority 5's JPEG tests. The production change is confined to the GIF reader in the C worker. Version 0.1.39, the qualified fixture catalog and LFS assets, dependency requirements, public interfaces, GTK implementation, transport, and resource limits are preserved.

## GIF behavior

The reader allocates one logical-width scanline after validating the canvas and first frame. Frame geometry limits each row to that width. Both interlace paths and global and local palettes continue through the same per-pixel index check, including frames after the selected image. The shared cleanup frees the scanline and saved rectangle, then closes giflib on success and failure.

Before compositing a restore-to-previous frame that precedes the selection, the reader copies that frame's rectangle into a packed RGBA8 buffer. It restores the previous rectangle at its original canvas offset before compositing the next frame. Validated geometry bounds the stride, offset and length arithmetic and requires left offset zero for a full-width rectangle. A larger rectangle grows the buffer through a temporary realloc result. Smaller rectangles reuse capacity. The selected frame and all later frames bypass the save. Only pixels inside the disposed rectangle are restored. Full-width rectangles use one contiguous copy in each direction, including when the rectangle starts below the top of the canvas.

Successful selected output scans alpha once. An animation derives the flag from the selected composited pixels. A still GIF also preserves the existing transparency-declaration flag, even when every selected pixel is opaque. Transparent RGB bytes remain intact.

The attached extracted-routine evidence was 264 comparisons and 14,580,912 identical bytes. The Debian qualification used complete production workers and independently checked four composited outputs and their animation metadata in the mandatory worker group. The expanded comparison exercised 24 alternate eight-frame sequences, the canonical animation fixtures, singletons, 8192 × 1 and 1 × 8192 bounds, increasing and decreasing saves, and the 4096-frame limit. It includes default and legacy requests, first through last frames, invalid indices, finite and infinite loops, zero and nonzero delays, interlace and palette variants. Invalid indices in the palette, invalid geometry, unsupported disposal, and truncation after the requested frame are rejected. A 4097th frame returns the limit status. Eight independent alpha cases verify unused declarations, full transparency, inherited transparent RGB, background disposal, restore-to-previous, and a selection that becomes fully opaque. Two further independent checks exercise a full-width restore with a nonzero vertical offset. All 389 production comparisons matched, including 312 successful and 77 rejected requests. Successful responses contained 2,573,837,876 identical protocol bytes. The [differential observations](performance-priority7-exact.tsv) record matching response sizes, SHA-256 and status. The differential matrix checked every byte and matched stderr. The independent checks also compared decoded channels and metadata with expected values. Empty responses are expected for errors.

## Measured allocations and copying

| Workload and selected index | GIF scanline calls P6 → P7 | Whole-process allocation calls P6 → P7 | Retained save capacity P6 → P7 | Bytes per copy direction P6 → P7 |
|---|---:|---:|---:|---:|
| 4096 frames, 32 × 32 canvas, 1 × 1 patches, 4095 | 4096 → 1 | 14,783 → 10,683 | 4096 → 4 B | 16,769,024 → 16,376 |
| 4096 × 4096 canvas, 64 × 64 patches, 11 | 12 → 1 | 1167 → 1165 | 64 MiB → 16 KiB | 671,088,640 → 163,840 |
| 4096 × 4096 full-canvas restores, 3 | 4 → 1 | 1138 → 1137 | 64 MiB → 64 MiB | 201,326,592 → 201,326,592 |

The [allocation observations](performance-priority7-allocations.tsv) record each trace. The first row's 4096 → 1 applies to the worker's GIF scanline call site. Heaptrack counts the entire profiled process, including giflib, shared-library initialization, and profiling output. Those totals vary slightly with setup and allocator behavior. The sparse workload's byte and capacity savings are visible even with similar total call counts. Its ten saves and ten restores each move 16 KiB. Peak process RSS includes input, canvas, libraries, and codec state. It should be compared separately from the reserved save capacity.

The theoretical save requirements on a 4096 × 4096 RGBA8 canvas follow. The raw worker observations verify the same required capacities when each run uses one patch size and reaches the last frame.

| Rectangle | Baseline | Candidate |
|---|---:|---:|
| 64 × 64 | 64 MiB | 16 KiB |
| 256 × 256 | 64 MiB | 256 KiB |
| 512 × 512 | 64 MiB | 1 MiB |
| 1024 × 1024 | 64 MiB | 4 MiB |
| 2048 × 2048 | 64 MiB | 16 MiB |
| 4096 × 4096 | 64 MiB | 64 MiB |

On the growing workload, the requested allocations were 256, 6400 and 19,600 bytes. The next smaller rectangles reuse the larger capacity. The first frame of the sparse workload has ordinary disposal so it exercises the rectangle-sized allocation. Selecting index 0 on every large workload produces zero saves. ASan/UBSan and standalone LSan exercised valid GIFs, the growing workload, a later malformed frame, first scanline allocation failure, and failure on the second restore-buffer growth after a successful allocation. The injected allocation errors reported status 4 with an empty response. The malformed frame reported status 3 with an empty response. Clang compiled the candidate decoder.

## Indexed paths inspected

- **GIF.** giflib reads, decompresses and validates the full stream. Only frames through the target composite. The largest removable cost was copying a full canvas for sparse restore rectangles. Canvas initialization, required late-frame decompression and palette checks, and final alpha scanning remain. Repeated indexed requests use fresh workers and reconstruct the dependency prefix.
- **APNG.** The restart scan picks a full-canvas source-blended frame with compatible disposal at or before the target. The validating pass still checks chunks, sequence, CRC, geometry, and frame count. The decoder builds temporary ordinary PNG frames from eligible compressed chunks, computes synthetic CRCs, and composites the decoded rectangles through the selection. Tests and exact comparisons cover the existing restart and indexed behavior.
- **Animated WebP.** The demux supplies metadata and the libwebp animation decoder composites only through the requested index. The worker copies the selected RGBA canvas while the library owns it, then deletes the animation decoder. It checks alpha from the canvas, applies a declared ICC profile via the demux and applies EXIF orientation. The metadata demux and animation decoder each inspect the input. The measured complete decode leaves little time for a meaningful gain from changing those passes.
- **Animated AVIF.** libavif parses once per worker request. The worker uses `avifDecoderNthImage` for dependency handling and converts the selected YUV frame to RGB. Color, ICC, and gain-map handling remain in the existing path.
- **Animated JPEG XL.** libjxl handles coalescing and frame dependency reconstruction. The worker reads the animation stream to establish the full frame count, retaining the selected output and using scratch for other frames as needed. Its precision and color metadata handling remain part of the measured decode.

The timing columns below measure the codec path end to end, including container parsing, reconstruction, compositing, temporary buffers, alpha and codec color conversion where applicable. They also separate worker input, post-decode processing and output in the raw data. The representative canonical animations are small. The results support keeping APNG, WebP, AVIF and JPEG XL as implemented and preserving the existing validation boundary for GIF.

## Reproducing the measurements

Use equivalent Debian 13 release builds of the two revisions with identical dependencies, compiler and optimization options. See the repository's [Priority 6 measurement method](performance-priority6.md) for the isolated GTK environment and qualification setup. This run used GCC 14.2.0 with Meson optimization level 3 on the same Ryzen 7 7700X Debian 13 WSL2 host. The production worker timing ran fresh optimized processes on logical CPU 15 and alternated run order across five pairs. The observation starts before process spawn and ends at exit after the full response is written to `/dev/null`. Run each with `taskset -c 15 majoris-image-decode --image-index N < fixture > /dev/null`. To compare responses, redirect each worker to a distinct regular file, check exit status and stderr, then compare the files with `cmp`.

For isolated timings, add monotonic probes around worker input acquisition, the call dispatching to the decoder, post-decode handling and response writing in disposable builds of both revisions. Start the reconstruction measurement inside that decode interval. Record max RSS with `getrusage(RUSAGE_SELF)`. Count successful scanline allocations and their byte requests at the GIF call sites. Count successful growth operations and retained capacity from the save buffer and increment byte totals at the existing copies. Use `heaptrack` on the probed workers with the same redirected input to measure whole-process allocations. The temporary measurement files and per-run traces are under `build/priority7/` and `build/priority7-*.{c,py,sh}` in the qualification workspace.

The generated GIFs can be reproduced with giflib's EGif API. Use GIF89a, a four-color global table, a full-canvas first frame, and write the per-frame GCE and image descriptor followed by EGifPutLine. The principal 4096 × 4096 cases use one opaque frame for `single`, four full-canvas frames for `full` (all disposal 3) or `plain` (all disposal 1), and twelve frames for each `restore-N` (disposal 1 for the first frame, disposal 3 thereafter with N × N patches). For `many`, use 4096 frames on a 32 × 32 canvas and 1 × 1 patches with the same disposal rule. Use solid nontransparent palette indices cycling through 1, 2, and 3. The global RGB table is `(61,19,117), (241,40,15), (7,229,21), (11,24,210)`. Each third frame uses `(13,31,88), (223,200,4), (35,78,61), (94,5,12)` as its local table. Position each patch at `(18 * frame) % (width - patch_width + 1)`, `(14 * frame) % (height - patch_height + 1)`, with a delay of `(frame + 1) % 7` centiseconds. A `NETSCAPE2.0` extension gives one repeat. Use `apng-frames`, `webp-frames`, `avif-animation`, `jxl-animation`, and `gif-disposal` from the checked-in qualified catalog for the canonical cases. For the two 24-frame APNG workloads, generate the 640 × 480 Pillow frames from `verify_animation_cost` in `tests/unit/test_resource_worker.py`. Write once with SOURCE blend and once with OVER blend, select indices 0, 12 and 23, and verify their decoded RGBA against the generated frames. The independent GIF oracle uses a 4 × 3 canvas in the existing worker test. The capacity-growth GIF uses a 128 × 128 canvas followed by square restore rectangles of side 8, 40, 15, 70 and 5.

For GTK, adapt a disposable copy of `tests/performance/profile-hdr.vala` to call `load_async` and `select_image_async`, or resume playback until the next frame. Use the existing paint signal and RSS probes. Dispatch load and paint waits with blocking `MainContext.iteration(true)` and bounded timeout sources, following the Priority 6 request dispatch method. Record the paint marker before the independent snapshot check. Post-paint settling is outside the timed operation. Run four cycles in each of three alternating process pairs under the same renderer. Indexed cycles alternate the target and preceding frame. Concurrent cycles reload two views and wait for both. Measure from the start of the request to the existing paint marker, plus peak process RSS, settled RSS, and RSS after destroying the views. The observed renderer was `GskGLRenderer` on `GdkWaylandDisplay` at scale 1, with a 640 × 480 viewport. Cold operations include the initial file load and the indexed selection or first playback transition. Warm cycles retain the source within a view. For the cancellation probe, load frame 0 of the full-canvas GIF, pause playback, start selecting frame 3, and cancel with an 80 ms main-context timer. Measure from the call to cancel until the callback reports `IOError.CANCELLED`. Verify that the prior ready frame is still published and a retry selects frame 3.

## Matched worker results

Timing is in milliseconds and RSS is in MiB. Each cell gives the Priority 6 and Priority 7 medians. The [worker observations](performance-priority7-worker.tsv) include the alternating order, input and output timings, post-decode time, allocations and copied bytes.

The row-only overlay reproducibly slowed the late full-canvas selection. Its medians went from 445.54 to 456.56 ms in decode and from 485.23 to 505.47 ms for the complete worker. Contiguous copying for full-width rectangles brought the final candidate to 439.67 ms decode and 481.23 ms complete worker, with matched baseline medians of 448.70 and 487.31 ms. The final complete-worker observations ranged from 482.65 to 489.71 ms on Priority 6 and 478.94 to 483.61 ms on Priority 7. Full-canvas copy bytes and process RSS stayed comparable. The single-frame large GIF had similar median wall times despite occasional startup outliers on both builds.

| GIF workload | Index | Decode ms | Complete worker ms | Worker peak RSS MiB |
|---|---:|---:|---:|---:|
| single | 0 | 130.69 → 129.21 | 173.04 → 172.49 | 146.4 → 146.4 |
| transparent | 0 | 0.05 → 0.05 | 37.91 → 37.67 | 82.3 → 82.4 |
| mixed-17 | 7 | 0.13 → 0.13 | 37.99 → 37.61 | 82.5 → 82.5 |
| full | 0 | 342.70 → 336.90 | 389.57 → 372.40 | 146.3 → 146.4 |
| full | 2 | 419.77 → 416.82 | 458.62 → 455.14 | 210.4 → 210.5 |
| full | 3 | 448.70 → 439.67 | 487.31 → 481.23 | 210.5 → 210.4 |
| plain | 3 | 394.12 → 389.42 | 433.90 → 431.30 | 146.4 → 146.4 |
| background | 59 | 9.36 → 8.85 | 44.87 → 44.40 | 86.4 → 86.4 |
| many | 0 | 2.56 → 2.46 | 39.31 → 37.69 | 82.9 → 82.8 |
| many | 2048 | 2.82 → 2.74 | 39.34 → 38.79 | 83.0 → 83.1 |
| many | 4095 | 2.94 → 2.68 | 38.51 → 38.84 | 83.1 → 83.1 |
| growth | 5 | 0.26 → 0.28 | 35.46 → 35.52 | 82.7 → 82.7 |
| restore-64 | 11 | 249.27 → 127.46 | 288.37 → 166.22 | 210.6 → 146.6 |
| restore-256 | 11 | 254.56 → 130.57 | 290.06 → 172.44 | 210.6 → 146.8 |
| restore-512 | 11 | 268.14 → 143.83 | 306.58 → 187.29 | 210.5 → 147.5 |
| restore-1024 | 11 | 312.87 → 191.38 | 351.82 → 231.11 | 210.5 → 150.5 |
| restore-2048 | 11 | 490.36 → 399.67 | 531.46 → 438.48 | 210.6 → 162.6 |

Sparse 64 × 64 restoration cut the late decode median from 249.27 to 127.46 ms and the complete worker from 288.37 to 166.22 ms. Peak worker RSS moved from 210.6 to 146.6 MiB. With the same GIF, moving the requested index from 0 to 11 added about 114 ms to the baseline decode median. The candidate medians were 127.71 and 127.46 ms. The worker still validates the same compressed frames at both indices, so the index comparison exposes the extra cost of compositing and restoring the selected dependency prefix. The small many-frame GIF reduces a large number of allocation calls with little absolute latency movement because startup and input dominate its approximately 39 ms complete worker time.

The probe measured about 15–16 ms in input acquisition and about 2–3 ms in post-decode handling on the representative workloads. Output to `/dev/null` was on the order of tens of microseconds. The complete worker includes spawn, library initialization and exit in addition to those phases. GTK timings below exercise the normal pipe response, texture creation, presentation and operating-system scheduling.

| Canonical or generated workload | Early, middle, late indices | Decode ms at each index | Complete worker ms at each index |
|---|---|---|---|
| apng-frames | 0, 1, 2 | 0.087 → 0.073 / 0.090 → 0.093 / 0.089 → 0.098 | 36.20 → 35.95 / 36.12 → 36.48 / 37.79 → 37.62 |
| webp-frames | 0, 1, 2 | 0.097 → 0.080 / 0.114 → 0.095 / 0.099 → 0.100 | 36.63 → 36.06 / 36.59 → 35.25 / 35.95 → 35.63 |
| avif-animation | 0, 1, 2 | 0.510 → 0.510 / 0.520 → 0.525 / 0.639 → 0.630 | 36.84 → 37.05 / 36.10 → 35.75 / 39.19 → 39.25 |
| jxl-animation | 0, 1, 2 | 0.925 → 0.886 / 0.855 → 0.770 / 0.774 → 0.753 | 44.08 → 43.73 / 37.55 → 37.76 / 37.12 → 37.53 |
| gif-disposal | 0, 1, 2 | 0.062 → 0.070 / 0.068 → 0.070 / 0.063 → 0.059 | 36.86 → 37.08 / 37.21 → 36.86 / 37.08 → 38.59 |
| apng-source-24 | 0, 12, 23 | 3.398 → 3.417 / 3.673 → 3.529 / 3.257 → 3.367 | 39.49 → 39.82 / 39.64 → 40.32 / 40.66 → 39.79 |
| apng-over-24 | 0, 12, 23 | 4.176 → 4.106 / 36.770 → 36.967 / 67.488 → 67.761 | 39.30 → 38.98 / 73.19 → 73.34 / 104.97 → 104.83 |

The generated APNG cases confirm that the full SOURCE-frame restart keeps decode near 3–4 ms at every index. The late OVER selection took about 68 ms on both revisions as it reconstructed the dependency chain. Those measurements include PNG assembly, CRC, decompression and compositing. The indexed benchmark shows the restart working, with the cost of the dependent path tied to reconstructing its preceding frames. The canonical WebP, AVIF and JPEG XL decode medians stayed below 1 ms in these workloads. Worker startup and input acquisition therefore dominate their complete worker timings. The measurements supplied no reproducible benefit that justified changing these implementations.

## GTK presentation, retained memory, and cancellation

The matched runs used one consumer binary linked against the production-equivalent GTK code, switching only the production worker executable. The [GTK observations](performance-priority7-gtk.tsv) record three alternating process pairs and four cycles per process. Cold timing includes the initial file load and requested frame. Later indexed and playback timings use an already-loaded source. The concurrent case loads two fresh views each cycle and records settled RSS after clearing both. Peak and settled RSS describe the consumer process in MiB. Destroyed RSS is sampled after window and view destruction.

| Workload and scenario | Cold load-to-paint ms | Later load-to-paint ms | Peak RSS MiB | Settled RSS MiB | Destroyed RSS MiB |
|---|---:|---:|---:|---:|---:|
| mixed-17 indexed | 71.5 → 67.2 | 35.5 → 33.5 | 195.8 → 195.7 | 195.8 → 195.7 | 193.2 → 193.1 |
| restore-64 indexed | 763.7 → 723.4 | 543.9 → 422.5 | 899.0 → 898.9 | 686.9 → 686.7 | 407.0 → 406.7 |
| full indexed | 1,173.2 → 1,143.3 | 710.6 → 712.3 | 898.9 → 898.7 | 686.8 → 686.8 | 406.8 → 406.9 |
| many indexed | 82.8 → 73.0 | 38.3 → 35.6 | 196.2 → 195.9 | 196.2 → 195.9 | 193.6 → 193.3 |
| mixed-17 playback | 72.0 → 77.8 | 57.6 → 56.9 | 196.0 → 196.0 | 196.0 → 196.0 | 193.4 → 193.4 |
| mixed-17 concurrent | 95.9 → 94.5 | 85.5 → 84.0 | 196.2 → 196.3 | 196.2 → 196.3 | 193.6 → 193.7 |
| apng-frames indexed | 77.1 → 77.5 | 32.9 → 32.8 | 195.9 → 196.3 | 195.9 → 196.3 | 193.3 → 193.7 |
| webp-frames indexed | 74.3 → 78.3 | 33.4 → 34.6 | 196.2 → 196.3 | 196.2 → 196.3 | 193.6 → 193.7 |
| avif-animation indexed | 76.8 → 71.2 | 33.6 → 33.5 | 195.9 → 195.9 | 195.9 → 195.9 | 193.3 → 193.3 |
| jxl-animation indexed | 76.4 → 78.5 | 33.9 → 34.0 | 195.8 → 196.0 | 195.8 → 196.0 | 193.2 → 193.4 |

The sparse GIF's later indexed operations reached paint at a median of 422.5 ms, down from 543.9 ms. Full-canvas later presentation was 710.6 and 712.3 ms, with similar peak, settled and destroyed-process RSS. Sequential playback measured 57.6 and 56.9 ms after the initial load, including the scheduled frame transition. Two-view concurrent loads measured 85.5 and 84.0 ms on later cycles. Timing movements on the small formats were within a few milliseconds. Consumer memory stayed comparable across the repeated, concurrent and destruction observations. The large sparse restore reduced the worker's temporary storage while the consumer still received and presented a full canvas.

All ten cancellation requests returned the expected cancellation status, preserved the previous ready frame and allowed a successful retry. Cancel-to-callback medians were 426 µs on Priority 6 and 475 µs on Priority 7, with observed ranges of 375–454 µs and 365–551 µs. The existing transport integration tests independently passed and exercised blocked input cancellation, worker termination and reaping, and concurrent admission. [Matched cancellation observations](performance-priority7-cancellation.tsv)

## Release qualification

| Gate | Result |
|---|---|
| Clean Debian 13 debug and release Meson builds | GCC 14.2.0, 22/22 mandatory groups in each build |
| Strict catalog | 119 canonical fixtures, 37/37 format families, no missing pixel references |
| Strict numerical and presentation checks | 138 independent numerical and 138 installed GTK comparisons |
| Compilers and memory checks | GCC debug and release, Clang 19.1.7 C compilation linked with GNU C++, ASan/UBSan and standalone LSan on the worker paths described above |
| Installed integration | C and Vala consumers, GIR, GI typelib and VAPI, HEVC presentation, HDR numerical case |
| ABI and dependencies | Exact exported symbol set, SONAME `libmajoris-image.so.0`, unchanged dynamic library and Debian dependency lists |
| Debian packages | Version 0.1.39 runtime, development and GIR packages built and installed into a disposable Debian root. Its installed catalog passed all 138 presentation comparisons. The package build also passed all 22 tests |
| Debian QEMU autopkgtest | Existing `installed-api` test passed using the rebuilt binary packages |
| Declaration documentation | 1166/1166 documented, zero missing |

Strict qualification exercises security and resource limits, failed worker teardown and reaping, cancellation, concurrent admission, color management, gain maps, and EXIF orientation. The complete protocol comparisons check geometry, pixel precision, alpha, color/HDR, frame count and index, duration and play count. Qualified fixture assets, thresholds and prior Priority 1–6 evidence are preserved. The all-Clang C++ link required an LLVM OpenMP development library absent from the test environment. The mixed Clang C and GNU C++ worker linked and decoded the full-canvas GIF. Physical HDR display qualification was unavailable. The results cover software numerical checks and GTK presentation on the available display environment.

The Majoris Cross-Project Engineering Standards v1.8 review found one production function changed, with one independent verification added to an existing test entry point. Ownership stays local to the worker and the implementation follows its existing C and giflib conventions, while GTK retains its existing Vala and GObject paths. The row, rectangle and alpha changes have measured or required effects. The direct path for full-width rectangles restores the original contiguous copy strategy within the existing function. Additional abstraction or design patterns would add complexity to this local ownership and copy logic.

**Priority 7 complete.** The final candidate passed the applicable software and package qualification gates and preserved the qualified worker and public interface contracts.
