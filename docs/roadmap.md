# Implementation roadmap

This is the clean-slate roadmap. Each milestone is assessed against its own
viewing scope, not work from another image project.

## Current status — 0.1.39

The software qualification recorded in
[qualification](qualification.md) covers the native Debian 13 release build,
all 29 mandatory tests, foundation and strict release gates, and all 37
required format families within their documented representation boundaries.
The latest event-driven sequence measurement qualification is recorded at
commit `ac880e77ff3ccf8338e9c976bf1d7d7e544d76b0`. Debian binary packaging,
installed-only qualification and the machine-isolated installed API
autopkgtest passed for the preceding qualified production implementation;
those gates were not rerun for the measurement-only change.

| Priority | Deliverable | Status in 0.1.39 |
| --- | --- | --- |
| 1 | Project foundation, initial widget, Meson, standards, README, build checks | Implemented; native release build, declaration documentation and mandatory tests passed. |
| 2 | Fixture generation, reference management and testing infrastructure | Implemented; 100 frozen cases across 37 families; strict corpus of 119 cases and 138 independent comparisons passed. |
| 3 | Core decoding architecture and basic GTK ImageView presentation | Implemented; native GTK loading, rendering, cancellation, lifecycle and sandbox tests passed. |
| 4 | Standard raster formats and tests | Implemented; native pixel, malformed-input and GTK presentation checks passed within the supported raster representations. |
| 5 | HDR and modern formats and tests | Implemented; native high-precision/HDR, modern codec, HEVC and staged-install presentation checks passed. Physical display output is separate. |
| 6 | Color management and HDR presentation | Implemented; qualified gain-map reconstruction, HDR ICC, extended-linear output policy and asynchronous SDR fallback passed native numerical and GTK tests. Actual HDR scanout remains unverified. |
| 7 | Legacy and bitmap formats and tests | Implemented; frozen and supplemental exact pixel and rejection tests, including PCX palette behavior, passed. |
| 8 | Texture and icon formats and tests | Implemented; native texture tests, including upstream ASTC, Basis and complex block-codec cases, and strict qualification passed. UASTC HDR 6x6 intermediate remains outside the pinned SDK boundary. |
| 9 | Additional formats, vector images and camera RAW | Implemented; native JP2/J2K, stored PSD/PSB, SVG/SVGZ, synthetic DNG and twelve pinned real-camera RAW cases passed. Other RAW models require individual qualification. |
| 10 | Viewing interactions and GUI tests | Implemented; mapped GTK interaction and resolution tests passed. Physical input delivery and target display scaling remain hardware observations. |
| 11 | Animation and multi-image viewing | Implemented; native indexed fidelity, wraparound, cancellation and mapped playback tests passed. Timed HEIF tracks remain unsupported by the pinned item API. |
| 12 | Performance, security and lifecycle qualification | Implemented; resource limits, sandbox, transport, admission, fallback/cancellation and measured sequence/renderer qualification passed. Results are workload- and renderer-specific, not global memory or latency guarantees. |
| 13 | Public API integration, GIR and Debian packaging | Implemented; foundation C/Vala/PyGObject consumers, GIR/typelib, ABI and SONAME passed. The preceding production qualification also passed Debian binary construction, installed-only checks and machine-isolated autopkgtest. |
| 14 | Complete format and hardware qualification | Software gates passed: 119 qualified cases across 37 families, 138 independent comparisons and 138 staged-install presentations, including twelve pinned RAW assets. Physical HDR/SDR output, physical input and target scaling observations remain outstanding. |

The [required format catalog](formats.md) and [architecture](architecture.md)
define the supported viewing boundaries. Passing the software gates does not
qualify every possible format variant, prove physical HDR output or authorize
public distribution. Project license and maintainer metadata remain owner
decisions; see [packaging](packaging.md).

The Vala/C development interfaces and versioned ABI retain SONAME 0. Debian
runtime and development package names are `libmajoris-image-0` and
`libmajoris-image-dev`, with `gir1.2-majorisimage-0.1` for the typelib.
No earlier API or implementation is inherited. Historical evidence remains
in the milestone-specific reports linked from [qualification](qualification.md).
