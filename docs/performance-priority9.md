# Optimization Priority 9 — GTK layout and rendering efficiency

The baseline is the qualified Priority 8 commit `e27bcf73d6809ae48d6cee2fc9ab1be4f37a84bd`. The candidate is the commit containing this report. Its ImageView source blob is `a285ffdfa0b410a94062a00b560077a6587a3f0f` and its integrated interaction-test blob is `7155c7dbc3da5501e99fa6535806f9826f41715f`. The supplied archive was verified against the checkout, then applied incrementally. Version 0.1.39, the existing fixtures and LFS assets, and all Priority 1–8 results are preserved.

## Implementation

ImageView now compares the final clamped pan with the previous position before requesting a redraw. Drag input is still incremental, and a reversal moves immediately away from the boundary. Rotation compares oriented intrinsic dimensions before and after the turn. Indexed publication compares the old and new intrinsic sizes, leaving the selection's rotation unchanged. Same-size operations retain the new render and texture updates. Allocation-sensitive rotation and different-sized pages still request layout. The measure contract remains zero minimum, oriented intrinsic natural size, and no baseline.

The existing interaction test now checks both real GTK natural dimensions after rotated selection. The overlay changes one production file. It retains GTK's immutable textures, native precision, texture selection and existing render tree. The snapshot builds one texture node, applies viewport clipping only when there is overflow, and applies a transform only when rotated. Initialization, publication, clear, changed allocation, vector replacement and output-state changes still use the existing invalidation paths.

## Matched profiling method

Both revisions used Debian 13 WSL2, GCC 14.2 and GTK 4.18.6. The release-profiler builds use the same optimization settings and the same qualified production worker binary. Only the ImageView revision changes between paired runs. The test-only instrumentation extends disposable copies of `tests/performance/profile-hdr.vala` and its memory hooks. It counts explicit redraw and resize calls in ImageView, and actual GTK measurement, allocation, snapshot and completed frame-clock paint events. Main-thread CPU and snapshot execution times are sampled separately from elapsed time. GTK can coalesce requests. Numeric tables report the corresponding callback counts independently.

Interaction phases use a nested Gtk.Box inside a resizable window, 12 paced operations per phase, and blocking GLib main-context dispatch with timeout sources. The resize phase lets GTK and the compositor allocate the view. The GTK callback counts exclude the independent verification snapshots. At the end of each deterministic phase, the profiler renders the ImageView render node through the active GSK renderer and hashes the downloaded RGBA8 bytes. It checks the measured natural sizes and the actual viewport alongside each hash. The clip, rotate, fractional pan and zoom, destination, SVG refresh and indexed cases are assessed through real GtkWindow presentation.

The method covers small wide-gamut SDR, 768 × 512 and 4096 × 4096 transparent SDR, square rotation, canonical RGBA16, HLG float presentation, both SVG containers, varied-size TIFF pages, and the GIF, APNG, WebP, AVIF and JPEG XL animation fixtures. Most observations run on the WSLg Wayland GL renderer. The SVGZ 2× control and maximum PQ Cairo comparison use X11 under Xvfb and the software Cairo renderer. The simulated native HDR selection exercises the native-texture branch on the available display. Physical HDR output is qualified separately.

For reproduction, clone the release qualification sources for each revision under a disposable directory. Build `profile-hdr-memory` with `IMAGEVIEW_MEMORY_PROFILE` and `IMAGEVIEW_TEST`. Count ImageView's explicit invalidation calls and GTK callbacks before running the offscreen verification snapshot. Time snapshot and thread CPU with monotonic and `CLOCK_THREAD_CPUTIME_ID` clocks. Use the same production worker via `MAJORIS_IMAGE_TEST_WORKER`, run each pair in alternating order, and pump scheduled work with blocking `MainContext.iteration(true)`. Choose `GDK_BACKEND=wayland GSK_RENDERER=gl` on WSLg or `GDK_BACKEND=x11 GSK_RENDERER=cairo` under Xvfb. Set `GDK_SCALE=2` for the software SVGZ control. Generate a transparent SDR tile from palette values `(i, i*7 % 256, i*13 % 256, i*17 % 256)`, tiled at each target size. For varied pages write RGB TIFF pages at 320 × 180, 215 × 305 and 500 × 200. The maximum PQ and medium HLG fixtures follow the Priority 8 reproduction recipe.

For memory, capture RSS, high-water RSS, PSS, private clean and dirty pages, and glibc arena and mapped allocation totals at each stage. Use `g_object_weak_ref` on the two textures, widget, window, surface and renderer. To observe pixel-buffer ownership directly, wrap the existing take operation in the disposable build with `g_bytes_new_with_free_func`, retaining the same `g_free` destructor and logging each handoff and final release. The fallback bytes use the same tracking. Repeat loading and clearing, replace the HLG and PQ image in a live view, hide/remap or move the view to another host, load two views together, and rebuild the widget and native window four times in one process. Use Heaptrack separately on the maximum-size path to attribute allocation stacks without feeding tracing overhead into timings. Original logs and the disposable adaptations are under `build/priority9/` and `build/priority9-*` in the qualification workspace.

## Layout, redraw, and frame-clock results

Each cell compares Priority 8 → Priority 9. The 12-operation phases are paced identically on both revisions. Playback waits for real frame publication. The main-thread column includes GTK work during the phase, and the snapshot column sums actual snapshot execution. Raw [callback and timing observations](performance-priority9-interactions.tsv) retain the two individual pairs.

| Case | Phase | Resize requests | Redraw requests | Measure callbacks | Allocate callbacks | Snapshots | Painted frames | Vector requests | Main-thread CPU ms | Snapshot time µs |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| medium | pan-zero | 0 → 0 | 12 → 0 | 0 → 0 | 0 → 0 | 12 → 0 | 12 → 0 | 0 → 0 | 1.25 → 0.63 | 38 → 0 |
| medium | pan-clamped | 0 → 0 | 12 → 0 | 0 → 0 | 0 → 0 | 12 → 0 | 12 → 0 | 0 → 0 | 1.49 → 0.38 | 45 → 0 |
| medium | pan-small | 0 → 0 | 12 → 0 | 0 → 0 | 0 → 0 | 12 → 0 | 12 → 0 | 0 → 0 | 1.48 → 0.48 | 37 → 0 |
| medium | pan-reverse | 0 → 0 | 12 → 12 | 0 → 0 | 0 → 0 | 12 → 12 | 12 → 12 | 0 → 0 | 9.53 → 9.92 | 37 → 38 |
| medium | pan-fractional | 0 → 0 | 12 → 12 | 0 → 0 | 0 → 0 | 12 → 12 | 12 → 12 | 0 → 0 | 9.76 → 9.22 | 37 → 35 |
| medium | pan-invalid | 0 → 0 | 0 → 0 | 0 → 0 | 0 → 0 | 0 → 0 | 0 → 0 | 0 → 0 | 0.42 → 0.44 | 0 → 0 |
| medium | fit-again | 0 → 0 | 12 → 12 | 0 → 0 | 0 → 0 | 12 → 12 | 12 → 12 | 0 → 0 | 1.27 → 0.96 | 24 → 17 |
| medium | empty-zoom | 0 → 0 | 12 → 12 | 0 → 0 | 0 → 0 | 12 → 12 | 12 → 12 | 0 → 0 | 1.22 → 1.05 | 26 → 21 |
| medium | rotate-180 | 12 → 0 | 24 → 12 | 24 → 0 | 12 → 0 | 12 → 12 | 12 → 12 | 0 → 0 | 10.84 → 10.11 | 47 → 48 |
| medium | rotate-90 | 12 → 11 | 24 → 23 | 24 → 22 | 12 → 11 | 12 → 12 | 12 → 12 | 0 → 0 | 11.05 → 12.62 | 53 → 50 |
| square | rotate-90 | 12 → 0 | 24 → 12 | 24 → 0 | 12 → 0 | 12 → 12 | 12 → 12 | 0 → 0 | 9.81 → 9.39 | 35 → 41 |
| medium | resize | 0 → 0 | 12 → 12 | 0 → 0 | 12 → 12 | 12 → 12 | 12 → 12 | 0 → 0 | 24.57 → 27.27 | 56 → 62 |
| medium | zoom | 0 → 0 | 12 → 12 | 0 → 0 | 0 → 0 | 12 → 12 | 12 → 12 | 0 → 0 | 9.65 → 10.56 | 52 → 58 |
| hdr | hdr-switch | 0 → 0 | 12 → 12 | 0 → 0 | 0 → 0 | 12 → 12 | 12 → 12 | 0 → 0 | 152.05 → 155.56 | 68 → 62 |
| svg | fit-again | 0 → 0 | 12 → 12 | 0 → 0 | 0 → 0 | 12 → 12 | 12 → 12 | 0 → 0 | 1.24 → 1.54 | 18 → 21 |
| svg | pan-clamped | 0 → 0 | 13 → 1 | 0 → 0 | 0 → 0 | 13 → 1 | 13 → 1 | 0 → 0 | 15.48 → 14.61 | 32 → 3 |
| svg | zoom | 0 → 0 | 13 → 13 | 0 → 0 | 0 → 0 | 13 → 13 | 13 → 13 | 12 → 12 | 24.00 → 22.85 | 46 → 40 |
| svgz-2x | zoom | 0 → 0 | 13 → 13 | 0 → 0 | 0 → 0 | 13 → 13 | 13 → 13 | 12 → 12 | 48.87 → 49.00 | 51 → 48 |
| pages | indexed | 12 → 12 | 24 → 24 | 24 → 24 | 12 → 12 | 12 → 12 | 12 → 12 | 0 → 0 | 141.64 → 163.73 | 22 → 32 |
| gif-frames | indexed | 12 → 0 | 24 → 12 | 24 → 0 | 12 → 0 | 12 → 12 | 16 → 13 | 0 → 0 | 177.90 → 175.26 | 28 → 28 |
| apng-frames | indexed | 12 → 0 | 24 → 12 | 24 → 0 | 12 → 0 | 12 → 12 | 15 → 12 | 0 → 0 | 192.92 → 175.45 | 28 → 36 |
| webp-frames | indexed | 12 → 0 | 24 → 12 | 24 → 0 | 12 → 0 | 12 → 12 | 12 → 12 | 0 → 0 | 170.02 → 177.94 | 28 → 26 |
| avif-animation | indexed | 12 → 0 | 24 → 12 | 24 → 0 | 12 → 0 | 12 → 12 | 12 → 12 | 0 → 0 | 153.75 → 171.07 | 23 → 34 |
| jxl-animation | indexed | 12 → 0 | 24 → 12 | 24 → 0 | 12 → 0 | 12 → 12 | 12 → 12 | 0 → 0 | 134.19 → 136.60 | 24 → 23 |
| gif-frames | playback | 4 → 0 | 8 → 4 | 8 → 0 | 4 → 0 | 4 → 4 | 6 → 12 | 0 → 0 | 70.53 → 77.13 | 15 → 14 |
| apng-frames | playback | 4 → 0 | 8 → 4 | 8 → 0 | 4 → 0 | 4 → 4 | 8 → 4 | 0 → 0 | 73.85 → 59.04 | 12 → 12 |
| webp-frames | playback | 4 → 0 | 8 → 4 | 8 → 0 | 4 → 0 | 4 → 4 | 4 → 4 | 0 → 0 | 57.79 → 58.31 | 12 → 14 |
| avif-animation | playback | 4 → 0 | 8 → 4 | 8 → 0 | 4 → 0 | 4 → 4 | 8 → 4 | 0 → 0 | 60.18 → 61.23 | 12 → 14 |
| jxl-animation | playback | 4 → 0 | 8 → 4 | 8 → 0 | 4 → 0 | 4 → 4 | 4 → 4 | 0 → 0 | 48.19 → 45.19 | 12 → 12 |

The representative JXL indexed sequence made 12 and 0 resize requests, 24 and 0 GTK measurements and 12 and 0 allocations across the two revisions. Rendered frames stayed at 12 in each revision. The variable-page TIFF made 12 and 12 allocations, keeping the natural-size changes. Square quarter-turn requests measured 12 and 0, and nonsquare half-turn allocations measured 12 and 0. Clamped medium-image pan painted 12 and 0 frames. Clamped 4096-square SDR pan used 1.40 and 0.61 ms of main-thread CPU over the 12 calls. Reversal and real fractional movement continue to schedule frames. Host-controlled Wayland resize still runs the allocation callbacks. The initial mixed-page run showed a higher sampled main-thread cost. Five alternating pairs on that case measured 139.0 and 141.9 ms of main-thread CPU, and 678.4 and 684.3 ms elapsed for 12 selections. Both revisions retained 12 allocations and all ten follow-up render checks matched. The larger sample puts the timing difference below 1% of elapsed time. [Mixed-page timing recheck](performance-priority9-pages-recheck.tsv) [Mixed-page render checks](performance-priority9-pages-recheck-pixels.tsv)

### Loading and animation timing

The elapsed column includes the worker, GTK preparation, and the event cadence stated above. Texture creation and snapshot work are timed separately. [Exact rendered RGBA and geometry comparisons](performance-priority9-pixels.tsv) refer to the post-operation verification snapshots.

| Case | Phase | Elapsed ms | Operations | Native texture creation µs | Snapshot work µs |
|---|---|---:|---:|---:|---:|
| small | load | 95.7 → 94.3 | 1 → 1 | 104 → 68 | 7 → 6 |
| medium | load | 64.5 → 66.7 | 1 → 1 | 15 → 15 | 8 → 6 |
| square | load | 60.6 → 61.6 | 1 → 1 | 12 → 14 | 7 → 6 |
| maximum | load | 417.3 → 416.7 | 1 → 1 | 16 → 17 | 6 → 6 |
| rgba16 | load | 59.8 → 58.6 | 1 → 1 | 14 → 12 | 6 → 6 |
| hdr | load | 427.0 → 422.6 | 1 → 1 | 70 → 68 | 6 → 6 |
| svg | load | 58.0 → 57.5 | 1 → 1 | 14 → 17 | 18 → 6 |
| svgz-2x | load | 37.8 → 37.3 | 1 → 1 | 42 → 42 | 8 → 7 |
| pages | load | 63.4 → 63.9 | 1 → 1 | 17 → 14 | 6 → 8 |
| pages | indexed | 679.8 → 718.3 | 12 → 12 | 108 → 110 | 22 → 32 |
| gif-frames | load | 65.3 → 66.5 | 1 → 1 | 18 → 18 | 7 → 7 |
| gif-frames | indexed | 709.9 → 716.1 | 12 → 12 | 132 → 136 | 28 → 28 |
| gif-frames | playback | 705.2 → 708.5 | 4 → 4 | 46 → 46 | 15 → 14 |
| apng-frames | load | 78.0 → 68.0 | 1 → 1 | 15 → 15 | 8 → 8 |
| apng-frames | indexed | 741.1 → 714.4 | 12 → 12 | 145 → 133 | 28 → 36 |
| apng-frames | playback | 710.0 → 711.9 | 4 → 4 | 47 → 44 | 12 → 12 |
| webp-frames | load | 68.0 → 71.7 | 1 → 1 | 14 → 19 | 7 → 26 |
| webp-frames | indexed | 703.6 → 722.8 | 12 → 12 | 129 → 139 | 28 → 26 |
| webp-frames | playback | 709.8 → 710.8 | 4 → 4 | 42 → 40 | 12 → 14 |
| avif-animation | load | 64.2 → 68.3 | 1 → 1 | 18 → 17 | 8 → 6 |
| avif-animation | indexed | 680.8 → 709.0 | 12 → 12 | 118 → 130 | 23 → 34 |
| avif-animation | playback | 708.0 → 707.6 | 4 → 4 | 40 → 42 | 12 → 14 |
| jxl-animation | load | 58.5 → 59.1 | 1 → 1 | 15 → 26 | 6 → 6 |
| jxl-animation | indexed | 651.2 → 652.9 | 12 → 12 | 109 → 116 | 24 → 23 |
| jxl-animation | playback | 707.9 → 705.1 | 4 → 4 | 39 → 36 | 12 → 12 |

All 266 paired render checks matched their viewport, measured natural size and RGBA SHA-256. The selected destinations cover the normal SDR fallback and the simulated native HDR path. The existing independent texture tests also verify precision and fallback sample values before presentation.

The remaining measured interaction work supports keeping the current snapshot implementation. Most warmed snapshots took only a few microseconds each, including clipped and rotated presentations. Redraws during active movement and texture replacement are necessary. The repeated fit and exact-zoom phases still requested draws, with roughly 1–2 ms of total main-thread CPU over the 12 calls in the representative SDR and HDR runs. Explicit zoom can also enter manual mode, and the geometry path retries unresolved vector density. The observed cost did not justify a more general redraw gate.

The vector scheduler keeps intrinsic measurements independent of raster dimensions. It deduplicates equal pending sizes, retains the last valid texture, and replaces the texture after the debounced worker response. SVG and SVGZ pan and repeated fit or zoom produced no additional raster request at the existing density. The continuous zoom phase compares queued requests and the final native texture preparation separately. A draw from an already pending vector replacement remains necessary even when the intervening pan is clamped. The SVGZ control exercises scale factor 2 in the Cairo/X11 environment. The existing integration tests also check real worker raster bounds, failed refresh retention and cancellation during unmap, replacement and clearing.

The production output-feedback setter queues redraw only for a changed effective HDR flag. The test-only probe exercises the actual setter with repeated notifications in both directions and the conservative fallback on X11. The map/unmap and reparent workloads exercise ownership at the widget and native surface boundaries. The C tracking code replaces the mapped widget's feedback record and destroys its outstanding private Wayland objects when unmapping. [Output notification observations](performance-priority9-feedback.tsv)

## HDR first paint and resource lifetime

The raw [memory stages](performance-priority9-memory.tsv) provide RSS, high-water RSS, PSS, private clean/dirty pages and glibc heap counters throughout loading, painting and cleanup. The next table compares the first operation per process except settled RSS and the cleanup stages, which follow the last operation. Live allocator bytes are the sum of glibc's used arena blocks and currently mapped allocation bytes. They do not represent dedicated GPU memory. All values are MiB, with before → after medians per backend.

| Stage | WSLg GL RSS | WSLg peak RSS | WSLg PSS | WSLg private | WSLg live heap | Cairo RSS | Cairo peak RSS | Cairo PSS | Cairo private | Cairo live heap |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| before-gtk-init | 12.1 → 12.0 | 12.1 → 12.0 | 5.3 → 5.3 | 3.5 → 3.5 | 0.1 → 0.1 | 12.0 → 12.0 | 11.9 → 11.9 | 5.3 → 5.3 | 3.5 → 3.5 | 0.1 → 0.1 |
| after-gtk-init | 22.3 → 22.2 | 22.3 → 22.2 | 12.4 → 12.4 | 9.5 → 9.5 | 0.9 → 0.9 | 100.6 → 100.7 | 100.6 → 100.7 | 66.2 → 66.3 | 51.0 → 51.1 | 30.4 → 30.4 |
| mapped | 194.5 → 194.5 | 194.5 → 194.5 | 157.3 → 157.3 | 140.6 → 140.6 | 99.7 → 99.7 | 108.8 → 109.0 | 110.4 → 110.5 | 72.9 → 73.0 | 57.2 → 57.3 | 31.5 → 31.5 |
| cycle-start | 194.5 → 194.5 | 194.5 → 194.5 | 157.3 → 157.3 | 140.6 → 140.6 | 99.7 → 99.7 | 108.8 → 109.0 | 110.4 → 110.5 | 72.9 → 73.0 | 57.2 → 57.3 | 31.5 → 31.5 |
| encoded-ready | 194.5 → 194.5 | 194.5 → 194.5 | 157.3 → 157.3 | 140.6 → 140.6 | 100.7 → 100.7 | 109.5 → 109.7 | 110.4 → 110.5 | 73.6 → 73.7 | 57.9 → 58.0 | 32.5 → 32.5 |
| response-allocated | 194.6 → 194.6 | 194.6 → 194.6 | 156.3 → 156.4 | 139.4 → 139.4 | 356.7 → 356.7 | 109.6 → 109.8 | 110.4 → 110.5 | 73.1 → 73.2 | 57.7 → 57.8 | 288.5 → 288.5 |
| response-ready | 450.6 → 450.6 | 450.6 → 450.6 | 413.3 → 413.3 | 396.6 → 396.6 | 356.7 → 356.7 | 365.6 → 365.8 | 365.6 → 365.8 | 329.6 → 329.7 | 313.9 → 314.0 | 288.5 → 288.5 |
| native-ready | 450.6 → 450.6 | 450.6 → 450.6 | 413.3 → 413.3 | 396.6 → 396.6 | 356.7 → 356.7 | 365.6 → 365.8 | 365.6 → 365.8 | 329.6 → 329.7 | 313.9 → 314.0 | 288.6 → 288.6 |
| fallback-allocated | 452.7 → 452.7 | 452.7 → 452.7 | 415.4 → 415.5 | 398.7 → 398.8 | 485.8 → 485.8 | 367.7 → 367.9 | 367.7 → 367.9 | 331.7 → 331.9 | 316.0 → 316.1 | 417.6 → 417.6 |
| fallback-ready | 579.7 → 579.7 | 579.7 → 579.7 | 542.4 → 542.5 | 525.7 → 525.8 | 484.8 → 484.8 | 495.8 → 495.9 | 495.8 → 495.9 | 459.8 → 459.9 | 444.0 → 444.1 | 416.6 → 416.6 |
| published | 579.7 → 579.7 | 579.7 → 579.7 | 542.4 → 542.5 | 525.7 → 525.8 | 484.8 → 484.8 | 495.8 → 495.9 | 495.8 → 495.9 | 459.8 → 459.9 | 444.0 → 444.1 | 416.6 → 416.6 |
| snapshot-before | 579.7 → 579.7 | 579.7 → 579.7 | 542.4 → 542.5 | 525.7 → 525.8 | 483.8 → 483.8 | 495.8 → 495.9 | 495.8 → 495.9 | 459.8 → 459.9 | 444.0 → 444.1 | 415.6 → 415.6 |
| snapshot-after | 579.7 → 579.7 | 579.7 → 579.7 | 542.4 → 542.5 | 525.7 → 525.8 | 483.8 → 483.8 | 495.8 → 495.9 | 495.8 → 495.9 | 459.8 → 459.9 | 444.0 → 444.1 | 415.6 → 415.6 |
| painted | 1,007.9 → 1,007.9 | 1,007.9 → 1,007.9 | 970.6 → 970.7 | 953.9 → 954.0 | 910.9 → 910.9 | 497.0 → 497.2 | 750.9 → 750.7 | 460.5 → 460.7 | 444.4 → 444.5 | 415.8 → 415.8 |
| subsequent-paint | 1,007.9 → 1,007.9 | 1,007.9 → 1,007.9 | 970.0 → 970.1 | 952.7 → 952.8 | 910.9 → 910.9 | 497.0 → 497.2 | 751.8 → 751.9 | 460.5 → 460.7 | 444.4 → 444.5 | 415.8 → 415.8 |
| cycle-end | 625.8 → 625.7 | 1,307.4 → 1,306.9 | 588.0 → 587.9 | 570.7 → 570.6 | 526.8 → 526.8 | 114.7 → 114.9 | 753.5 → 753.8 | 78.2 → 78.4 | 62.1 → 62.2 | 31.7 → 31.7 |
| cleared | 623.9 → 623.9 | 1,006.6 → 1,006.5 | 586.0 → 586.1 | 568.7 → 568.8 | 526.9 → 526.9 | 113.0 → 113.2 | 751.8 → 751.9 | 76.5 → 76.7 | 60.4 → 60.5 | 31.8 → 31.8 |
| widget-destroyed | 625.8 → 625.7 | 1,307.4 → 1,306.9 | 588.0 → 587.9 | 570.7 → 570.6 | 526.8 → 526.8 | 114.7 → 114.9 | 753.5 → 753.8 | 78.2 → 78.4 | 62.1 → 62.2 | 31.7 → 31.7 |
| window-destroyed | 623.2 → 623.1 | 1,307.4 → 1,306.9 | 586.6 → 586.6 | 570.6 → 570.5 | 526.7 → 526.7 | 114.7 → 114.9 | 753.5 → 753.8 | 78.2 → 78.4 | 62.1 → 62.2 | 31.7 → 31.7 |
| idle-after-cleanup | 623.2 → 623.1 | 1,307.4 → 1,306.9 | 586.6 → 586.6 | 570.6 → 570.5 | 526.6 → 526.6 | 114.7 → 114.9 | 753.5 → 753.8 | 78.2 → 78.4 | 62.1 → 62.2 | 31.7 → 31.7 |

The candidate WSLg GL process reached 450.6 MiB at response-ready and 579.7 MiB after first snapshot. The first completed paint sampled 1007.9 MiB. The 256 MiB worker buffer and 128 MiB fallback explain the application-side preparation delta. Snapshot construction scarcely moved RSS. The remaining jump happened during rendering, including upload and conversion work. The high-water mark also captures transient peaks between sampled stages.

### Workload summary

First paint measures from request launch through the frame-clock paint. Subsequent paint uses the same prepared texture and includes arrival at the next frame-clock completion, with a deliberate draw request to sample steady presentation. RSS is in MiB.

| Workload | Peak RSS | Settled RSS | Idle after cleanup RSS | First paint ms | Subsequent paint ms |
|---|---:|---:|---:|---:|---:|
| pq-max | 1,307.4 → 1,306.9 | 625.8 → 625.7 | 623.2 → 623.1 | 3,729.0 → 3,762.6 | 9.7 → 9.4 |
| pq-max-cairo | 753.5 → 753.8 | 114.7 → 114.9 | 114.7 → 114.9 | 3,474.5 → 3,478.2 | 38.7 → 39.5 |
| pq-max-native | 2,031.8 → 2,031.9 | 1,051.6 → 1,051.7 | 1,049.0 → 1,049.1 | 4,117.6 → 4,030.9 | 11.6 → 11.7 |
| replace | 298.9 → 301.9 | 298.9 → 301.9 | 296.3 → 299.3 | 428.0 → 440.4 | 9.4 → 9.4 |
| concurrent | 354.2 → 348.5 | 354.2 → 348.5 | 351.6 → 345.8 | 479.4 → 479.2 | 35.9 → 35.8 |
| recreate | 269.3 → 269.3 | 269.3 → 269.3 | 266.7 → 266.7 | 401.0 → 406.8 | 9.4 → 9.4 |

Every watched source and fallback texture and both decoded and fallback byte owners were released in the measured runs. Widget, window and renderer weak references also resolved. The GDK wrapper sometimes survived until later display processing. The native surface was already destroyed at every checked teardown. Hide/remap and reparenting preserve the live source while its view remains ready. Post-idle RSS for the maximum SDR presentation was 623.2 and 623.1 MiB under WSLg GL and 114.7 and 114.9 MiB under Cairo. The simulated native selection settled at 1,049.0 and 1,049.1 MiB. These measurements establish a renderer-dependent process cost apart from the directly verified application buffer releases.

### Heaptrack, graphics memory, and repeated windows

Heaptrack runs use separate processes from the timing matrix. Its totals describe the traced heap and its RSS includes tracer overhead. The live-at-exit field is the tool's allocation total still present at exit. Attribution uses call stacks and the independent object and byte-owner release checks. [Heap allocation observations](performance-priority9-heap-allocations.tsv) and [traced memory stages](performance-priority9-heap-stages.tsv)

| Workload | Revision | Allocation calls | Peak traced heap | Peak traced RSS | Heaptrack live at exit |
|---|---|---:|---:|---:|---:|
| pq-max | baseline | 2208737 | 963.15M | 1.10G | 540.91M |
| pq-max | candidate | 2211935 | 963.16M | 1.10G | 540.92M |
| pq-max-native | baseline | 2318633 | 1.41G | 1.55G | 989.94M |
| pq-max-native | candidate | 2317373 | 1.41G | 1.55G | 989.94M |

In the unsuppressed traces, the dominant live allocation stack was in Mesa's `libgallium` on both revisions. It accounted for 538.29 MB of about 540.9 MB live at exit on the WSLg GL SDR presentation, and 987.31 MB of 989.94 MB in the simulated native selection. The peak allocation stacks include GTK's GL renderer calling into Mesa. Every watched ImageView texture and its corresponding decoded or fallback payload was released by cleanup. Together with the Cairo control, the traces identify external graphics-library retention as the main residual cost. The sampled glibc allocation bytes and the live Heaptrack stacks show that allocator arena high-water effects alone would leave most of the plateau unexplained.

The host exposed WSLg graphics devices, but the observed process FD information supplied no per-process DRM graphics-memory counters. The reported GL heap and RSS are CPU-side process observations. Dedicated GPU allocation and physical HDR output are unavailable in this qualification environment. No renderer or allocation policy change is necessary to account for the measured before/after results.

The extended run separates clearing a view in the same window from creating and destroying whole windows. RSS and PSS are sampled after each episode, after the renderer and widget have dropped their monitored references. Native-surface destruction and render resource ownership are checked separately. [Ownership observations](performance-priority9-ownership.tsv) and [native-surface checks](performance-priority9-surfaces.tsv)

| Renderer and workload | Window episode | RSS MiB | PSS MiB |
|---|---:|---:|---:|
| recreate-16-gl | 1 | 202.5 → 202.0 | 165.9 → 165.5 |
| recreate-16-gl | 4 | 261.8 → 270.1 | 225.3 → 233.5 |
| recreate-16-gl | 8 | 318.9 → 307.0 | 282.3 → 270.5 |
| recreate-16-gl | 12 | 339.3 → 328.1 | 302.7 → 291.6 |
| recreate-16-gl | 16 | 374.4 → 357.2 | 337.9 → 320.7 |
| recreate-16-cairo | 1 | 128.4 → 128.4 | 91.9 → 91.9 |
| recreate-16-cairo | 4 | 152.5 → 152.4 | 116.0 → 115.9 |
| recreate-16-cairo | 8 | 152.5 → 152.4 | 116.0 → 115.9 |
| recreate-16-cairo | 12 | 152.5 → 152.4 | 116.0 → 115.9 |
| recreate-16-cairo | 16 | 152.5 → 152.4 | 116.0 → 115.9 |

After the sixteenth medium-image window teardown, WSLg GL used 374.4 and 357.2 MiB and Cairo used 152.5 and 152.4 MiB. Each episode used a fresh widget and native window in the same process. The paired window series keep the early growth visible. [Repeated window observations](performance-priority9-window-cycles.tsv) [Repeated window ownership](performance-priority9-window-ownership.tsv)

The same-window clear cycle settled at a comparable plateau in both revisions. Across 16 separate WSLg GL windows, RSS continued rising in both revisions while sampled live glibc heap stayed near 109 MiB after teardown. The Cairo run settled near 152 MiB after four windows with about 32 MiB of live glibc heap. Every tracked image allocation, texture, view, window and renderer was released in both runs. The GL series establishes external process retention beyond the measured live heap, with the exact split among renderer and driver mappings unavailable. The GL measurements cover a 16-window interval with RSS still rising at its end. The measured releases and the shared baseline behavior support keeping application ownership and renderer policy as implemented.

## Cancellation, release, and scope

| Cancellation point | Median callback µs | Observed range µs |
|---|---:|---:|
| cancel-decode | 486 → 524 | 464–513 → 480–544 |
| cancel-fallback | 11,392 → 13,324 | 10568–12995 → 11649–18117 |
| cancel-index | 440 → 481 | 435–539 → 448–529 |

The direct cancellation probes kept the last published presentation and retried successfully in each attempt. For the fallback probe the trigger waited for fallback preparation to start on the worker thread. The existing view interaction test also cancels actual debounced vector work and checks that the superseded result cannot replace the latest texture. [Cancellation observations](performance-priority9-cancellation.tsv)

### Debian release qualification

| Gate | Result |
|---|---|
| Debian 13 debug and release | Clean builds, 22/22 mandatory groups in each configuration |
| Strict fixture qualification | 119 canonical cases across 37 format families, 138 independent numerical comparisons and 138 installed GTK presentation comparisons |
| Installed public API | C and Vala consumers, GIR, typelib and VAPI, exported symbol inventory, SONAME and dependency lists |
| Debian packages | Runtime, development and GIR packages built and installed in the disposable Debian root. The package build passed all 22 tests, and native installed qualification passed |
| QEMU autopkgtest | The existing `installed-api` test passed with the rebuilt packages |
| Sanitizers | ASan/UBSan interaction and loading consumers passed. Unsuppressed LSan reported the identical 320 bytes in three Fontconfig allocations in each baseline and candidate executable |
| Compiler and engineering checks | GCC clean target builds, Clang consumer compilation and interaction execution, declaration documentation gate and Majoris Engineering Standards v1.8 review |

The existing interaction and rendering tests verify keyboard, pointer-anchored zoom, pinch, finite and bounded pan, fit, source/storage precision, alpha, viewport clipping, fallback, timer and looping behavior, reentrant notifications, and cancellation of outstanding vector and frame requests. Cancellation and concurrent admission also run through the existing transport and sandbox tests. The candidate keeps all resource limits, worker interfaces, fixtures, tolerances and codec behavior.

Physical HDR display qualification was unavailable. The native texture branch was exercised through the existing destination simulation. The production renderer policy stays in place. The software Cairo and WSLg GL results describe their respective host configurations.

The qualification review kept the production edits confined to ImageView. It uses local geometry comparisons and GTK's existing invalidation, layout, texture and rendering interfaces. The implementation adds no persistent rendering state.

**Priority 9 complete for the applicable software, rendering and package qualification gates.**
