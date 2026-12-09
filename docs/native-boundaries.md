# Native ownership and migration record

This record applies to Majoris-Image 0.1.8, Priority 9. It distinguishes
completed source migration from runtime qualification and the remaining native
ownership contracts. The public Core and GTK ABI 2 symbols, all image format
identities and the versioned worker protocol remain unchanged by design.

## Vala-owned policy

| Responsibility | Decision |
| --- | --- |
| Desktop MIME registration | Vala `ThumbnailRegistration`; typed `RegistrationMode`; use the Core `DecoderCatalog` and `InputFormatInfo` source in the standalone command. |
| Worker operation routing | Vala `WorkerOperation`; decode the external token once, share classification and fixed capability predicates. |
| Worker executable location | Remove the unused private codec alias; retain the exported Core `image_worker_path` and trusted configured installation path. |
| Format/export options, pixel ownership, GTK interactions | Retain the existing Vala implementations. |

Desktop registration uses the same reader validation and flags as Core. It
still links native discovery in its own executable so that generating the
package descriptor does not need an installed library or a running worker.
The reproducible baseline is independent of installed optional loader plugins.
The explicit native, Glycin and system modes retain the HEIF/AVIF plugin
availability checks. Neither registration nor ordinary desktop thumbnailing
introduces a new private cache or reads untrusted images in the main process.

## Allocator contracts

Use GLib allocation and cleanup in new project-owned C. Choose `g_try_malloc`,
`g_try_malloc0_n` and `g_try_realloc` for recoverable allocation failures, not
fatal allocation functions. Preserve checked extents, aggregate limits and
allocator-specific ownership. `g_try_malloc0_n` preserves multiplication
checks of the prior zero-initialized allocation. Do not replace a third-party
allocator's release function with `g_free` without establishing its contract.

The following complete ownership families were migrated, including paired
release operations and direct standalone test/probe dependencies:

- ICC decoder budget callback pair (alignment and charged byte count unchanged).
- Portable sample, TIFF layout and legacy raster encoder scratch rows.
- Motion-container metadata scratch buffers (no media-track decoding).
- HEIF sequence writer objects and bounded sample-description construction.
- Descriptive EXIF/XMP payload ownership in the metadata carrier and HEIF adapter.
- ICNS container scratch storage and the private JPEG 2000 icon output contract.
- JPEG XL gain-box expansion buffer and all project callers of its owned output.

The private headers document changed ownership contracts; unit callers and
native callers release these results using `g_free`. Public ABI 2 functions
are not renamed. The remaining direct C allocation families below require a
coordinated migration with their producers, consumers and fixture tests, or
an upstream allocator contract. They are not represented as fully migrated:

| Family | Remaining boundary |
| --- | --- |
| Texture and advanced texture modules; KTX Basis; raster and icon collection adapters | Shared packed/raster output ownership and legacy fixture interfaces. |
| APNG reader, sequence and collection writers, HEIF collection, JXL sequence, profiles | Shared frame/collection visitors and staging buffers, including C++ consumers. |
| HDR ICC PCS, transform, pair, MPE, multiplex, material TIFF | Native profile and LUT buffers across C/C++ validation and fixture interfaces. |
| PNG gain-map | Raster/gain-map buffers shared with the native reference tests. |
| JPEG XL gain-map | Retain the library-specific release contract for compressed ICC data. |

Where a remaining family mixes private scratch storage and shared legacy
buffers, migrate the whole ownership contract in one reviewable change rather
than changing allocation spelling without tracing callers. This is bounded
technical debt, not permission to introduce new libc allocations. The GLib
migration is source-level and requires the full codec regression suite to
verify allocation failure behavior and numerical equivalence.

## Retained native implementation

- External libvips, Glycin, libheif, libjxl, LibRaw, Little CMS, iccDEV,
  OpenEXR, TurboJPEG, OpenJPEG, libktx, astcenc, libpng, libtiff and other
  codec APIs: native adapters avoid unsafe binding duplication. C++ remains
  where upstream libraries require C++.
- Bounded binary parsing, color transforms, compression, sample transport and
  high-throughput pixel kernels: retain existing tested native code pending
  matched correctness and performance evidence for any replacement.
- Linux descriptor pinning, no-follow worker output reads, export publication,
  metadata preservation and filesystem race checks: keep the existing POSIX
  primitives and GLib/GIO async/error boundary rather than substituting weaker
  pathname-based operations.
- Glycin loader discovery and its MIME alias matching are already GLib-only
  native functions used by Core and desktop registration. Core's existing ABI
  exports those functions in Glycin builds; retain them until a compatible
  migration is qualified.
- ABI 2 legacy specialist symbols and worker rejection tokens remain during
  consumer migration. No new editor, mastering or authoring capability is added.

## Priority 10 follow-up (0.1.9)

The private ICC pair curve tables and material TIFF raster, profile and scratch
storage now use recoverable GLib allocation and their existing paired clear
functions. The standalone ICC pair and material TIFF test targets explicitly
link GIO for GLib access. The remaining inter-module allocation families in the
table above still require coordinated migration; third-party release contracts
remain unchanged. The source changes require compiled codec regression tests.

## Verification boundary

The mandatory typed worker operation test and desktop registration integration
check the new Vala paths. Existing codec, security, ABI, installed-package and
performance gates remain mandatory. Full Meson, valac and codec-dependent
qualification must run on a provisioned target; source checks are not proof of
compilation or runtime equivalence.
