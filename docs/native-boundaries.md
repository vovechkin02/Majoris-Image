# Native ownership and migration record

This record applies to Majoris-Image 0.1.11, stabilization Priority 2. It
supersedes the allocator inventory from 0.1.8 and 0.1.9. The ABI 3 symbol
baseline, installed package names, image format identities, and versioned
worker protocol are unchanged. The earlier ABI 2 scope migration remains
recorded in [abi3-migration.md](abi3-migration.md).

## Vala-owned policy

| Responsibility | Decision |
| --- | --- |
| Desktop MIME registration | Vala `ThumbnailRegistration` uses the Core decoder catalog and typed registration mode. |
| Glycin discovery and MIME equivalence | Shared `GlycinDiscovery` reads GLib key files, applies data-root precedence, verifies executable paths, and sorts the result bytewise. |
| Glycin native ABI | `glycin-discovery.c` adapts the counted Vala array to the existing owned, NULL-terminated C string vector and delegates MIME comparisons. Both existing symbols remain in the ABI 3 baseline. |
| Worker operations | Vala `WorkerOperation` converts wire tokens once and shares capability predicates. |
| Format/export policies, pixel ownership, GTK interaction | Remain in Vala. Further internal option consolidation is a separate priority. |

The registration program compiles the same discovery source as Core without
requiring the installed shared library. It retains the existing baseline,
native, Glycin, and system modes. System data roots are read from lowest to
highest precedence, followed by the user root. A valid `Exec` key replaces the
earlier declaration even if its executable is unavailable. A missing or invalid
key does not replace the earlier declaration. Discovery never executes loaders.
The compatibility shim preserves `g_strfreev()` ownership and nullable MIME
comparison semantics. No additional public Vala API is introduced.

## Allocator contracts

Project-owned C storage uses `g_try_malloc`, `g_try_malloc0_n`, `g_try_realloc`,
`g_try_malloc_n`, or existing GLib collection and object APIs, with matching
`g_free` and other GLib release functions. Preserve nonfatal allocation failures,
checked dimensions, byte budgets, and external library ownership. The old C
allocator calls have been migrated as complete producer/consumer families:

| Family | Current ownership |
| --- | --- |
| DDS, KTX, KTX2, ASTC, Basis and advanced texture staging | GLib-owned selected surface, sample, compressed-block and scratch buffers. |
| Collection and sequence writers, JXL sequence, HEIF and ICNS collections | GLib-owned collection payloads, normalized rasters, frame pixels and ICC buffers; matching C++ `unique_ptr` deleters and native consumers. |
| APNG compositing | GLib-owned canvas and rectangles; transfer ownership of the independently allocated libvips conversion rather than copying it. Borrowed visitor frames remain borrowed. |
| ICC PCS, MPE, multiplex, transform, pair and LUT storage | GLib-owned profile and transform state, including C++ ICC.2 interoperability and fixture callers. |
| PNG gain-map samples, ICC payloads and raster storage | GLib-owned decoded data and scratch buffers. Use the result clear function or explicitly transfer pixels to the Vips image's GLib destroy callback. |
| Material TIFF | GLib-owned raster and profile, including the Vips image destroy callback. |
| Previously migrated ICC budget, raster, metadata and HEIF adapters | Existing GLib ownership preserved. |
| Test and benchmark scratch buffers | Use the same GLib ownership as production; external allocator outputs retain their original release. |

The BC supercompression packer writes into a checked, fixed-capacity GLib
buffer using `fmemopen`, with a separate terminator byte and an exact-length
check before publication. Unlike `open_memstream`, it cannot grow the payload
beyond the calculated surface length. It returns a GLib-owned buffer directly.

### External allocator exceptions

Only the following direct libc releases remain in production C:

- `native/png-gain-map.c`: `free(map_bytes)` for the POSIX `open_memstream`
  result, whose bytes are consumed locally before release.
- `native/jxl-gain-map.c`: `free(compressed_icc)` for
  `JxlICCProfileEncode(NULL, ...)`, which uses libjxl's default memory manager.

The equivalent independent fixture paths retain the same allocator contracts.
Do not substitute `g_free` for those releases without changing the producer's
allocator contract. GLib-owned memory is never passed to those external release
functions. The source-policy test keeps an explicit inventory of the exceptions
and guards against reintroducing raw libc allocation or deleter calls.

## Retained native implementation

- External libvips, Glycin, libheif, libjxl, LibRaw, Little CMS, iccDEV,
  OpenEXR, TurboJPEG, OpenJPEG, libktx, astcenc, libpng, libtiff and other
  codec APIs: native adapters avoid unsafe binding duplication. C++ remains
  where upstream libraries require C++.
- Bounded binary parsing, color transforms, compression, sample transport and
  high-throughput pixel kernels: retain native code pending matched correctness
  and performance evidence for any replacement. These responsibilities do not
  require additional public Vala interfaces or generic codec abstractions.
- Linux descriptor pinning, no-follow worker output reads, export publication,
  metadata preservation and filesystem race checks: preserve existing POSIX
  primitives and GLib/GIO error and async boundaries. Do not substitute weaker
  pathname-based operations to eliminate C.
- C stdio streams used by external codec APIs and bounded binary formats retain
  the native interface. Standard arithmetic types and library-specific handles
  are appropriate where the external API requires them.

## Verification boundary

The source-policy suite and declaration-documentation check have been executed
for this source version. The mandatory Glycin loader discovery and precedence
unit test compiles the Vala implementation and native ABI adapter together.
Existing codec and sequence fixture tests now use the same ownership contract;
no numerical tolerance, fixture, or required codec has been removed. The full
Meson and Vala build, native regression and sanitizer runs, actual binary ABI
verification, and matched performance tests must run on the provisioned target.
Source-level closure of allocator ownership is not proof of runtime correctness.
