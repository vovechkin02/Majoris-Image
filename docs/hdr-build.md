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

The previous libavif 1.2.1 dependency crashed during nonzero content-light
sequence authoring. `debian/dependencies/libavif` supplies a targeted upstream
source patch and packaging instructions. The enabled sequence profile now
requires an actual native two-frame content-light encode/decode configuration
probe by default. Release qualification requires `avif_sequence_static_hdr=true`
and the registered PQ/HLG 10/12-bit round trips. Cross builds must pass the
same tests on the target. Do not bypass the probe or weaken the tests.

### ICC.2 colorimetric dependency

The required shared iccDEV IccProfLib2 dependency uses the explicit Majoris
`iccproflib` pkg-config contract (2.3.1 or newer with applicable security fixes).
See `debian/dependencies/iccdev` for packaging and qualification requirements.
The CMM is mandatory, with a configure-time C++ API link check and a separate
native transform regression test. LittleCMS remains the ICC.1 backend.

The JPEG XL native round-trip suite also includes independent SDR/HDR inputs
with sRGB, PQ and HLG bases. Run it with the matching five-symbol dependency
and qualify the additive Core API through the installed ABI/GIR checks.

### HEIF sequence sample descriptions

The full sequence profile requires a libheif implementation that interprets
`mdcv` and `clli` in the visual sample description selected for each sample
(libheif 1.23.7 or later, including a backport packaged with that version
contract). The 1.23.6 Codex revision compiled but failed both HEIF integration
tests. Meson now requires the newer dependency and runs the production
writer/reopening path on two independently tagged samples at configuration.
Cross builds must run the same verification on the target. The
mandatory HDR sequence regression must verify distinct per-frame mastering
values and explicit content-light metadata after reopening the generated
file. A dependency that ignores per-description metadata cannot qualify.


The application-bound ICC.2 environment uses a private rewritten MPE and
must pass the additional CMM execution target. It does not require a new
iccDEV environment callback API or a process-environment exception. Installed
ABI/GIR qualification must include the additive `DecodeOptions.icc_environment`
property and `EncoderRegistry.encode_gain_map_pair_with_primaries` method.
Worker protocol versions 1–15 and the original pair method remain intact;
new explicitly selected policies require envelopes 16 or 17.

### Original multi-ink TIFF transport

The native material TIFF reader requires libtiff 4.5 or newer for its bounded
open options. Debian 13 provides a compatible version. It validates original
ink and alpha declarations and retains native device samples until the
validated ICC.2 material visualization is applied. The standalone material
regression exercises actual libtiff raster reads; the mandatory material CMM
regression additionally requires iccDEV and libvips.
