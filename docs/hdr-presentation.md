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
| Display P3 SDR | Linear Display P3 for SDR source pixels |
| BT.2020 SDR | Bounded linear BT.2020 for SDR source pixels |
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
worker's SDR tone mapper remains the conservative fallback for HDR on SDR
outputs (including wide-gamut SDR output); preserving the larger SDR target
gamut during HDR tone mapping itself is not yet implemented. HLG submission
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

References:
- GTK 4.18 release notes: https://gitlab.gnome.org/GNOME/gtk/-/blob/4.18.1/NEWS
- Wayland protocol: https://wayland.app/protocols/color-management-v1
- GDK color states: https://docs.gtk.org/gdk4/struct.ColorState.html
