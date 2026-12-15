# Implementation roadmap

This is the clean-slate roadmap. Do not claim later milestones based on the
foundation or work from another image project.

| Priority | Deliverable | Status in 0.1.39 |
| --- | --- | --- |
| 1 | Project foundation, initial widget, Meson, standards, README, build checks | Foundation closure source delivered; native verification pending |
| 2 | Fixture generation, reference management and testing infrastructure | Source delivered; 100 frozen cases across 37 families; strict external and independent qualification pending |
| 3 | Core decoding architecture and basic GTK ImageView presentation | Lifecycle and rendering closure source delivered; native pilot verified, GTK/sandbox qualification pending |
| 4 | Standard raster formats and tests | Static SDR readers and fidelity closure delivered; native pixel tests passed, GTK/sandbox qualification pending |
| 5 | HDR and modern formats and tests | Closure corrections delivered; available native subset tested, full codec and GTK/sandbox qualification pending |
| 6 | Color management and HDR presentation | Focused viewing-scope source closure delivered: unified gain math, ordinary HDR ICC, extended-linear output policy and asynchronous fallback; full codec, GTK and hardware qualification pending |
| 7 | Legacy and bitmap formats and tests | Scoped source closure delivered; PCX palette correctness verified, 18 frozen and 33 supplemental/rejection groups pass; full GTK/sandbox qualification pending |
| 8 | Texture and icon formats and tests | Scoped correctness closure delivered: ordinary luminance and packed colors, descriptor datatype and range consistency, explicit sRGB transfer, KTX1 ASTC HDR inference; 101 native groups passed; upstream codec and GTK qualification outstanding; HDR 6x6 intermediate outside pinned SDK boundary |
| 9 | Additional formats, vector images and camera RAW | Scoped correctness closure delivered; mixed-unit SVG sizing, binary/XML detection and conventional merged Photoshop transparency corrected; 86 native groups passed; real-camera, complete codec, GTK and sandbox qualification pending |
| 10 | Viewing interactions and GUI tests | Scoped interaction correctness closure delivered: smooth-scroll units, resize/rotation zoom bounds, focused GUI regression coverage; native resolution tests passed, GTK compilation and mapped interaction qualification pending |
| 11 | Animation and multi-image viewing | Scoped source closure delivered: linear-light APNG compositing, HDR/ICC fidelity and committed playback loop accounting; 63 native groups passed; timed HEIF tracks unsupported, GTK and full codec qualification pending |
| 12 | Performance, security and lifecycle qualification | Scoped resource/lifecycle source closure: measured RAW and APNG improvements, exact transport, bounded HDR strips, two admitted preparation pipelines, deterministic HDR fallback admission/slot reuse tests, direct read-only mount verification and consistent test deadlines; full target resource, GTK and sandbox qualification pending |
| 13 | Public API integration, GIR and Debian packaging | Scoped packaging/ABI source closure: public-only C/Vala/GI consumers, generated GIR/typelib, finite export map, exact callable/read-only property gates, Debian build and GIR dependency metadata; target compilation, binary package and installed runtime qualification pending |
| 14 | Complete format and hardware qualification | Scoped qualification contract closure delivered: strict frozen-corpus and approved external identity checks, installed-selection gates, target-only fixture completion, resource timing/RSS and actual-surface observation tests; target build, complete corpus, binary packages and physical hardware verification outstanding |

The official package must cover the [required format catalog](formats.md).
Implement and test each format in its owning milestone. The final package
should provide Vala/C development interfaces and a versioned ABI. Debian runtime and development package names are `libmajoris-image-0` and
`libmajoris-image-dev`, with `gir1.2-majorisimage-0.1` for the typelib. SONAME
0 is retained. See [packaging](packaging.md). No earlier API or implementation
is inherited.
