# Required HDR build dependencies

The shipping Majoris build requires libuhdr >= 2.0.2, compiled with
`UHDR_ENABLE_HEIF=ON`, plus compatible libheif and the HEVC/AV1 decoder and
encoder plugins. PNG direct HDR uses libpng and zlib; there is no new Core
codec dependency. The normal Debian package requires `libuhdr-dev` and
links the matching runtime through the generated shlibs dependencies.

Debian's package index currently lists libuhdr 2.0.2 in testing/unstable,
not Debian 13 stable. The Majoris package repository must provide a Trixie
backport with the upstream HEIF/AVIF container option enabled. Obtain the
upstream or Debian source package from a trusted source, build it against
Trixie dependencies in an isolated build environment, publish the resulting
matching development/runtime packages, and configure the Majoris build
repository. Do not install testing/unstable binary packages on Trixie just
to satisfy this dependency. No backport package or ISO integration is
included in this archive.

References:
- https://packages.debian.org/search?keywords=libuhdr-dev
- https://github.com/google/libultrahdr/blob/main/docs/building.md
- https://github.com/google/libultrahdr/releases

Build with `meson setup build -Dultrahdr=enabled -Dglycin=enabled` or the
normal `dpkg-buildpackage -us -uc -b`. Meson fails configuration if required
libuhdr headers lack HEIF/AVIF container identifiers. The worker checks
runtime output-format availability. The mandatory native round-trip and
encoder-catalog tests must pass before shipping; enum availability alone
is not proof that a codec was built with container support.

The existing reduced diagnostic builds may explicitly choose
`-Dultrahdr=disabled` or `-Ppkg.majoris-image.nogainmap` for stock-Debian CI.
They are not the supported full release, and `qualify.py` release mode
requires actual gain-map container build flags and passing tests. The
protected release runner must be provisioned with the full backport.


### JPEG XL gain-map dependency qualification

The native build links a probe for `JxlGainMapGetBundleSize`,
`JxlGainMapReadBundle`, `JxlGainMapWriteBundle`, `JxlICCProfileEncode`, and
`JxlICCProfileDecode`. A codec without these
symbols is rejected by the full (`-Dultrahdr=enabled`) build. Reduced profiles
without these symbols do not advertise JPEG XL gain-map export; detected
gain-map input fails explicitly instead of silently decoding the base. Use a matching
libjxl development and runtime package with all five symbols, run the
`JPEG XL gain-map raster round trip` test (including all six authoring
profiles, HLG intensity target, and original base/alternate transfer checks), and verify independent
decoder interoperability before treating the feature as production-qualified.
Profile capabilities must not be inferred from older worker catalogs;
protocol 14 is required for the PQ/RGB additions and protocol 15 plus the
`jxl-gain-map-hlg` capability for the HLG additions.

The JPEG XL container reader requires `libbrotli-dev` (decoder and test encoder
interfaces). The standalone compressed-box test does not require the libjxl
bundle API and must not be mistaken for a complete gain-map round trip.

The alternate ICC decoder uses the libjxl memory-manager contract with a 64 MiB
live allocation budget, including allocation bookkeeping. Profile input and
expanded output are each limited to 16 MiB. The unit suite includes matrix
inversion, budget exhaustion and an actual compressed alternate ICC fixture
when the five-symbol link probe succeeds. This fixture does not replace
independent interoperability qualification.

### AVIF timed-sequence content-light qualification

The local libavif 1.2.1 build crashes in `avifEncoderFinish()` when encoding
our two-frame HDR sequence with nonzero content-light metadata, while the same
sequence without that metadata encodes and decodes correctly. Accordingly,
`-Davif_sequence_static_hdr=false` (default) does not advertise this capability
and rejects the new operation before writing. Do not enable it in a production
build until a matching libavif build passes the native PQ and HLG sequence
metadata round-trip test with `-Davif_sequence_static_hdr=true`. This option
is an explicit dependency qualification gate, not a claim that a particular
newer version is fixed. Ordinary AVIF sequence authoring remains available.

The JPEG XL native round-trip suite also includes independent SDR/HDR inputs
with sRGB, PQ and HLG bases. Run it with the matching five-symbol dependency
and qualify the additive Core API through the installed ABI/GIR checks.
