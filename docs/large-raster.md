# Large mutable rasters (0.1.18)

The mutable raster and the immutable float32 transport now have different
resource contracts. No codec, sandbox, output publication limit, or wire token
is removed or relaxed.

| Resource | Limit |
| --- | ---: |
| Packed mutable storage | 256 MiB per raster |
| Mutable dimension | 16,384 pixels per edge |
| Mutable total pixels | 67,108,863 (existing staged transport) |
| Immutable canonical snapshot | 16,777,216 pixels, 256 MiB |
| Original-source import region | At most 32 MiB canonical payload; native full-width strips up to 16,384 columns; other routes retain the 4,096 edge policy |
| Current retained canvas texture payload | 64 MiB conservative estimate including margins |
| Mutable export staging strip | At most 512 KiB canonical payload |
| Private file-backed canonical input | 1 GiB including the 12-byte MIF2 header |

`MutablePixelBuffer.supports_storage()` evaluates geometry and packed bytes
without allocation. The limit allows 24 MP RGBA8 and 8K UHD RGBA16F, but not
24 MP RGBA32F. System allocation failures retain the existing GLib allocation
behavior. These are per-object budgets, not a guarantee of available system RAM.
The 0.1.22 canvas selects reduced textures at fit scale; retained texture
payload estimates are limited to 64 MiB. Actual peak texture memory and
throughput require measurement.

`from_document()` and `from_crop()` build a private destination from exact
original-source regions, respecting the existing frame/page selection, crop,
rotation, mirrors, cancellation and source identity. Native raster imports use a single worker job with ordered full-width
strips within the same 32 MiB budget. Quarter-turns and mirrors are applied
as signed packed destination strides. Glycin, vector, custom worker and
separate timed-sequence routes retain the existing bounded region requests,
which may re-decode the source. Format-specific decoder limits still apply. Import copies in short owner-context batches;
no partial buffer is returned. Float
storage retains canonical linear color. Since 0.1.28, native imports also
retain a private bounded snapshot of compatible source ICC and descriptive
metadata, independently of the packed pixels. Integer formats reject unrepresentable colors or
alpha as before. From 0.1.23, the least certain imported `PixelColorProvenance` is retained
across mutable edits, sampling and snapshots. Unverified ICC output cannot be
exported through the mutable or immutable conversion path, even with an
explicit destination profile. Compatible SDR RGB ICC bytes are retained separately for source-aware conversion;
other profile representations continue to use the existing color conversion policy.
See [editable metadata](editable-metadata.md). Exact region rendering above a 4,096 edge remains
subject to the original decoder's exact-crop constraints.

`convert_mutable()` and `convert_mutable_region()` stage a private file using
bounded canonical strips. This does not require a full float32 snapshot in the
application process. The caller must serialize mutable access on one context.
A revision change during asynchronous staging fails with `IOError.BUSY`;
subsequent mutations after staging cannot affect the staged image. The existing
sandbox validates the transport and maps the file for encoding, and the existing
protected publication transaction handles destination files. Some codecs need
full working images in the worker; the output publication and codec budgets
are unchanged. Temporary disk space of up to 1 GiB is required. Staging is
cancellable and owned temporary files are released on success or failure.

The 0.1.18 API is additive (ABI 3, library 3.3.0). New regression tests are
registered for storage boundaries, 24 MP import/export, crop region geometry,
HDR/alpha, cancellation, stale staging, and large-canvas dirty tiles. Source
policy and declaration checks are executable independently; compiled worker,
GTK, installed ABI/GIR and performance qualification must run on the complete
target development stack. Codex 0.1.26 recorded passing compiled checks and
installed-consumer results for its exact source, before the 0.1.27 changes.

## Performance qualification (0.1.21)

Updated for 0.1.22 with four additional phases.

The existing large-raster and canvas regression executables now emit phase
timings in microseconds and process-lifetime Linux `VmHWM` in KiB. The
performance suite repeats each executable three times with a fresh isolated
XDG environment and process. The same regression assertions must pass; there
is no simplified benchmark-only path.

| Phase | Measurement boundary |
| --- | --- |
| `export-24mp` | 6000 × 4000 RGBA8 full PNG export, including staging and worker publication |
| `import-24mp` | Original-resolution import into RGBA8 after opening that PNG |
| `region-export` | 2 × 2 selected region export from the large buffer |
| `canvas-24mp-visible` | Assign 24 MP buffer, request actual-size view, wait for visible center and verify displayed pixels |
| `canvas-24mp-dirty` | Change a visible region, wait for its presentation and verify updated pixels |
| `region-export-4mp` | 2000 × 2000 selected region export and exact corner checks |
| `import-24mp-rotated` | 24 MP original-resolution import with quarter-turn and mirror |
| `canvas-24mp-fit` | Fit the full image, wait for coverage of every source region, verify center color |
| `canvas-24mp-fit-dirty` | Update fitted center pixels and verify the reduced texture |

The high-water mark uses the largest Linux `VmHWM` reading observed at a phase
boundary since the application process launched. It retains earlier observations
if batched RSS accounting produces a lower reading later. It is not incremental RSS, worker
RSS, GPU residency, or a whole-system memory measurement. The canvas timings
include polling and correctness checks. These observations qualify execution
and provide a reproducible candidate record, not a performance threshold or
a matched comparison against a revision that lacked the large-raster API.

The full release gate requires all three observations per phase, positive
timings, and nondecreasing high-water RSS within each process. It binds the
complete benchmark log and the extracted raw measurements to publication
evidence. The historical matched-performance suite and physical GPU checks
remain separate requirements. Installed consumers also compile and execute
the 24 MP regression during both package installation cycles. Actual Files
and Paintbrush workflows still require the application repositories and target
system; the sample consumers do not substitute for them.

## Scale-aware presentation (0.1.22)

A full-resolution tile still covers 256 × 256 source pixels, with a one-sample
margin. Reduced tiles cover up to 512 × 512 source pixels and use a power-of-two
sampling step, selected from physical (not logical) display scale. A conservative
visible-tile inventory charges every texture with its maximum dimensions and
margin, using packed bytes per texel for direct integer working textures and
16 bytes per texel otherwise. It selects a coarser step if the estimate would
exceed 64 MiB. Offscreen tiles are released; an encoding, sampling step or
reduction-filter change invalidates the previous tile set. At an exceptionally
large viewport the budget can require reduced sampling even at actual-size
geometry; `presentation_sample_step` exposes that choice. Original hit testing
and export remain exact and the pixel grid requires full-resolution sampling.

Nearest sampling selects the center of each source block. Smooth reduction
averages premultiplied linear RGB and alpha before restoring straight alpha.
Partial edge blocks are included, and a globally aligned sampling margin
maintains continuity at tile boundaries. Reduced snapshots are immutable and
never modify source storage or tone map the source. The canvas bounds source
work per tile to 512 × 512 plus the sampling margin (one tile in flight).
The 64 MiB estimate is not a cap on GTK/GPU resources, previously queued
render nodes, or transient conversion buffers. Filtered sampling still visits
each source pixel, and sustained painting latency needs target measurements.

## Single-job native raster import (0.1.27)

The bundled native worker evaluates the selected original raster once using
its existing libvips sequential sink, producing numbered, full-width MIF1
strips and a final exact geometry manifest. It does not allocate a full
canonical snapshot in the application. Each strip is at most 32 MiB plus its
12-byte header; the existing 67,108,863-pixel, 16,384-edge limits bound total
payload below 1 GiB (plus strip headers and manifest). Temporary disk space is
required for the complete staged result. The client verifies the source
before and after the job, validates every file through the existing
non-following output reader with its exact byte limit, packs it on the owner
context, and deletes it. Failed or canceled jobs and partially imported
rasters are discarded. The worker's original address-space, CPU and wall-time
limits remain unchanged; the entire native import must fit within one job.
There is no long-lived process, additional IPC server, or shared decoder state.

A 6000 × 4000 native PNG requires one sandbox job instead of 12; the
12 strip payloads are unchanged. JPEG, TIFF, HEIF and other native raster
routes can also use one job; selected decoder-specific formats may still
materialize data inside the worker. Separate sequence, SVG and Glycin paths
continue using their original regional decoding contracts. The native strip
writer is shared with the existing MIF1 preview writer and uses GLib ownership.
The large-raster test and installed consumer check now independently count real
Bubblewrap operation tokens and require exactly two import jobs for the two
24 MP imports. Additional regression coverage compares exact regional source
samples with multi-strip JPEG, TIFF and HEIF imports, including rotation.

Packed RGB8/RGBA8 filtered canvas sampling now uses 256 precomputed values
from the existing sRGB transfer function once per sampled region, without
altering sample order, alpha weighting, edge geometry or output precision.
Tests compare exact bytes with the equivalent float32 reference for several
sampling steps. The texture budget remains 64 MiB. No measured speedup,
worker RSS improvement, GPU residency or matched performance acceptance is
claimed until the modified build is qualified. The filter still visits each
source pixel; persistent cross-request reduced-resolution caching is not added.

## Canvas scheduling and memory diagnostics (0.1.33)

The canvas reconciles the existing tile inventory only when its tile bounds,
encoding or reduction state changes. Missing textures are filled before
refreshing dirty textures, nearest the viewport center first, with stable
row-major tie-breaking. The 64 MiB retained-payload limit and one in-flight
tile remain unchanged. This avoids repeated inventory traversal without
introducing a second cache or altering source pixels. The large-canvas test
requires the first actual-size tile to cover the center of the viewport.
Optional worker profiling now records completed-worker Linux VmHWM separately
from process-tree sampling. See [performance and fidelity](performance-fidelity.md).
