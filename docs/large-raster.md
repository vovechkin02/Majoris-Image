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
| Original-source import region | At most 4,096 per edge and 32 MiB canonical payload |
| Mutable export staging strip | At most 512 KiB canonical payload |
| Private file-backed canonical input | 1 GiB including the 12-byte MIF2 header |

`MutablePixelBuffer.supports_storage()` evaluates geometry and packed bytes
without allocation. The limit allows 24 MP RGBA8 and 8K UHD RGBA16F, but not
24 MP RGBA32F. System allocation failures retain the existing GLib allocation
behavior. These are per-object budgets, not a guarantee of available system RAM.
The existing visible-region canvas cache may retain many tiles when fitted to a
large image; actual peak texture memory and throughput require measurement.

`from_document()` and `from_crop()` build a private destination from exact
original-source regions, respecting the existing frame/page selection, crop,
rotation, mirrors, cancellation and source identity. The decoder can re-decode
source data for each region, and format-specific limits still apply. Import
copies in short owner-context batches; no partial buffer is returned. Float
storage retains canonical linear color, not the original encoded ICC profile
or descriptive metadata. Integer formats reject unrepresentable colors or
alpha as before. Unverified fallback interpretation is not evidence of exact
source-profile fidelity. Exact region rendering above a 4,096 edge remains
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
target development stack. The Codex 0.1.16 results do not qualify these changes.

## Performance qualification (0.1.21)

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

The high-water mark covers the application process from its launch, including
prior operations in the same regression. It is not incremental RSS, worker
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
