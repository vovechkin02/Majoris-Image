# HDR and wide-gamut presentation

ImageKit stores straight-alpha float32 linear sRGB, with 203 nits represented
by neutral 1.0 for HDR. GTK presentation converts retained working samples to
a matching GDK color state, independently of image export and crop coordinates.

## Configuration and status

The supported color-aware submission path requires GTK 4.18 or later, a
realized non-Cairo Wayland renderer and color-management-v1. Start the host
with color management explicitly enabled:

```sh
GDK_BACKEND=wayland GDK_DEBUG=color-mgmt ./your-application
```

ImageKit does not mutate the host environment. A disabling flag wins. GTK
4.16, X11, Cairo, incomplete feedback and unsupported descriptions use the
existing color-managed SDR fallback. A flag alone does not establish HDR.

| Source and policy | Completed status |
| --- | --- |
| SDR source, including wide-gamut SDR | `SDR` |
| HDR with explicit SDR policy | `SDR_TONE_MAPPED` |
| HDR automatic, no supported HDR preference | `SDR_TONE_MAPPED` |
| HDR preferred, but submission unavailable | `HDR_UNAVAILABLE` |
| HDR automatic or preferred, compatible HDR feedback | `HDR_SUBMITTED` |
| Independently verified physical HDR output | `NATIVE_HDR` (reserved) |

`HDR_SUBMITTED` is not a claim about scanout, actual luminance, physical
monitor gamut or compositor blending. External textures retain their own
color states. No independent display verification is inferred from a
monitor model, EDID or protocol luminance hints.

## Negotiation and conversion

A read-only shared connection registry and per-surface subscription observe
parametric preferred descriptions asynchronously. ImageKit never creates a
surface color-management object, changes GTK's preferred rendering intent,
commits a surface or performs a blocking Wayland roundtrip. GTK owns rendering
and connection dispatch. Required manager capabilities, supported transfer,
encoding primaries, named/coordinate consistency and luminance declarations
are checked before an encoding is selected.

| Preferred description | Prepared texture |
| --- | --- |
| BT.2020 PQ with fixed 203-nit reference and 10,000-nit transfer range | Rec.2100 PQ |
| BT.2020 extended-linear, reference-relative and advertised target headroom | Rec.2100 linear |
| BT.2020 HLG with fixed 203-nit white and 1,000-nit reference display | Rec.2100 HLG |
| Display P3 SDR | Linear Display P3; HDR sources tone-mapped directly in P3 |
| BT.2020 SDR | Bounded linear BT.2020; HDR sources tone-mapped directly in BT.2020 |
| Unsupported, ICC-only or inconsistent description | Working-space SDR fallback |

The native converter reuses the shared primary conversion and HDR transfer
functions. PQ uses its absolute transfer; HLG inverts the reference-display
OOTF before OETF encoding. Extended-linear values retain reference-white
units. SDR wide-gamut colors are converted before range/gamut compression;
SDR carried on HLG remains bounded at reference white. Straight alpha is
unchanged. Nonfinite samples, invalid alpha, byte lengths and buffers beyond
the existing 16 Mi-pixel budget are rejected. Cancellable GTask conversion
uses immutable bytes; GDK texture construction occurs on the GTK context.

Reference luminance hints are not measured output. GTK's public color-state
interface cannot represent arbitrary custom output luminances; unsupported
custom encodings fall back rather than relabeling samples. The compositor
owns monitor-specific final color-volume mapping and white adaptation; there
is no second monitor peak-luminance tone mapper in ImageKit. The existing
worker's SDR tone mapper remains the conservative fallback when no supported
wide-gamut preference is known. For P3 or BT.2020 SDR, the GTK background
converter receives original bounded preview samples, converts into the target
primaries, applies the same Reinhard luminance placement as the worker and
compresses chroma around the mapped luminance to fit that target gamut. This
avoids irreversibly compressing into sRGB first. Explicit SDR policy on a PQ
or extended-linear preference uses bounded linear BT.2020; on HLG it maps into
BT.2020 and then applies the HLG transfer. The retained document tone mode
(`automatic`, `highlights`, or `bright`) applies to all document preview and
tile paths. Media previews use the default placement. Texture identity
includes whether target-gamut tone mapping is required, preventing reuse of
unmapped or twice-mapped samples. Export continues to use the existing
independent source and destination processing paths. HLG submission
requires successful construction of its GDK CICP state; the compositor/GTK
HLG rendering path must be qualified separately.

## Source lifetime and transitions

Document previews, animated frames, high-resolution tiles and bounded media
crop previews share the presentation Strategy. Tile identity includes tone
mapping and the exact texture encoding. Changed preference, monitor, policy
or mapping invalidates incompatible textures, cancels pending work and checks
its generation before publication. Stale encoded previews are not drawn;
a bounded 32 MiB same-document SDR still preview can make downgrade immediate.
Animation prefetch is invalidated and resumes under the new policy. Media
preview conversion uses the original memory or file-backed transport; crop
coordinates, timing and HDR still export remain independent of the display
texture. Unmapping and display close release/invalidate subscriptions.

## Build and qualification

GTK builds require the existing GTK Wayland, Wayland client 1.23+,
wayland-protocols 1.41+ and wayland-scanner dependencies. Core-only builds do
not acquire new dependencies. Run native presentation references, policy,
GDK texture readback, tile and viewer lifecycle tests in the normal toolchain.
Use `-Dwayland_tests=true` and `IMAGEKIT_REQUIRE_HDR_SUBMISSION=1` with a
compatible compositor. Exercise PQ, HLG and linear preferences separately,
SDR and HDR monitor changes, rapid mode switches, crop, animation and tiles.
For physical qualification measure neutral patches (203, 400 and 1,000 nits
where supported), color patches, alpha blending and SDR white on each target;
verify active compositor and monitor modes independently. The supplied
implementation does not claim physical qualification.

### Physical display procedure

Generate independently tagged 16-bit PNG reference patches (six PQ/HLG neutral
patches and twelve SDR primary/white patches) without downloading fixtures:

```sh
python3 tests/support/make_display_patches.py /tmp/imagekit-display-patches
GDK_BACKEND=wayland GDK_DEBUG=color-mgmt build/examples/majoris-image-demo
```

Open the generated files individually; the demo reports the actual presentation
diagnostic and updates it on monitor/policy changes. Keep window size, image
scale, patch area and ambient conditions fixed. The 512×512 files have a
256×256 central patch and black surround. `reference.json` records the input
CICP and 16-bit codes, not observed monitor output. Run the platform suite on
each supported compositor configuration with `IMAGEKIT_REQUIRE_HDR_SUBMISSION=1`
when testing HDR-capable configurations. A successful submission does not
establish physical accuracy.

Record the source revision, GTK version, compositor/version, renderer, GPU
and driver, monitor and firmware, display mode, HDR setting, calibration
state, ambient conditions, patch size, measurement instrument and its
calibration. Record the presentation diagnostic, measured luminance and
chromaticity for each reference patch under automatic and SDR policies.
Compare against the supported display's independently established color and
luminance targets (including compositor tone mapping and peak limits); do not
assume the physical display reaches every input reference luminance. Test
moving an open image between SDR and HDR monitors, changing output mode,
repeated policy switches, animations, tile/preview agreement and crop display.
Report any blocked configuration or deviation; retain measured evidence
separately from generated references. A screenshot, EDID claim or GDK texture
readback cannot substitute for a calibrated physical measurement.

For a source-bound measurement worksheet and target-record validation, see
[target-system qualification](target-qualification.md). It does not substitute
for actual instrument measurements or human review.

References:
- GTK 4.18 release notes: https://gitlab.gnome.org/GNOME/gtk/-/blob/4.18.1/NEWS
- Wayland protocol: https://wayland.app/protocols/color-management-v1
- GDK color states: https://docs.gtk.org/gdk4/struct.ColorState.html
