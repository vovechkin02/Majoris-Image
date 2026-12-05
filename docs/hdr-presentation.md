# HDR presentation

ImageKit's working representation is straight-alpha float32 linear sRGB,
with 203 nits represented by a neutral value of 1.0. The GTK adapter can
submit genuine Rec.2100 PQ content without applying the SDR tone mapper.
This is distinct from verified physical HDR display output.

## Configuration and status

The supported HDR submission path requires GTK 4.18 or later, a realized
non-Cairo Wayland renderer, and the Wayland color-management-v1 protocol.
Start the host with color management enabled, for example:

```sh
GDK_BACKEND=wayland GDK_DEBUG=color-mgmt ./your-application
```

The library does not change process environment or GTK configuration. It
conservatively requires the explicit `color-mgmt` flag, even on newer GTK
versions. A disabling flag takes precedence. GTK 4.16, X11, unavailable or
incomplete protocol feedback, incompatible color preferences and Cairo use
the existing color-managed SDR path. Setting an environment flag alone does
not establish HDR support.

| Source and policy | Completed presentation status |
| --- | --- |
| SDR document | `SDR` |
| HDR with explicit SDR policy | `SDR_TONE_MAPPED` |
| HDR with automatic policy and no supported PQ preference | `SDR_TONE_MAPPED` |
| HDR preferred, but PQ submission unavailable | `HDR_UNAVAILABLE` |
| HDR with automatic or HDR-preferred policy and compatible PQ feedback | `HDR_SUBMITTED` |
| Independently verified end-to-end HDR output | `NATIVE_HDR` (reserved) |

A submitted PQ texture is not proof of the display's active HDR mode,
actual luminance, compositor blending precision or scanout. External textures
passed to `set_texture()` keep their original color state and the existing
unverified external-texture status; they are not converted by this path.

## Negotiation and conversion

The GTK adapter shares a read-only registry and color-manager binding per
GDK Wayland connection. Each mapped view observes preferred image descriptions
for its GTK-owned surface. It requires completed parametric feedback with
PQ support and Rec.2020/D65 encoding chromaticities, consistent named primaries
if present, and no ICC-only description. Other preferred encodings (including
HLG or linear HDR preferences) are conservatively rejected. The preferred
encoding is not a measurement of the monitor's target gamut or peak luminance.
No surface color-management object is installed by ImageKit, no surface commit
is issued, and no blocking Wayland round trip is performed. GTK retains ownership
of presentation and connection dispatch.

The native adapter uses the existing HDR transfer implementation to convert
linear sRGB into Rec.2020 and PQ at a 10,000-nit encoding ceiling. A compress
policy maps out-of-gamut or excessive samples instead of mislabeling them.
Straight alpha is preserved. Nonfinite samples, invalid alpha, inconsistent
byte lengths and buffers exceeding the existing 16 Mi-pixel limit are rejected.
Conversion uses immutable input bytes and a cancellable background GTask;
GDK texture construction occurs after conversion on the GTK context.

Document previews, animated frames and high-resolution tiles share this
adapter. Tile cache identity includes both tone mapping and HDR texture state.
On feedback or policy changes, obsolete work is canceled and generation-checked;
old PQ textures are not drawn after loss of the required preference. A bounded
32 MiB same-document SDR still preview can be retained to make downgrade
immediate. Animation prefetch is invalidated when the pixel policy changes.
A failed PQ conversion falls back to SDR when possible, otherwise removes the
stale presentation. Unmapping releases surface subscriptions; display close and
protocol removal invalidate the associated feedback. The library does not use
monitor model names or EDID guesses as evidence of HDR.

## Build and qualification

GTK builds require `gtk4-wayland`, Wayland client 1.23 or later,
wayland-protocols 1.41 or later and `wayland-scanner`. The client header and
private protocol code are generated from the installed standard XML at build
time. Core-only builds do not acquire these GTK-specific dependencies.

Run the existing native presentation policy, texture, tile coverage and view
lifecycle tests in a full Debian 13 toolchain. Enable `-Dwayland_tests=true`
for the existing Wayland lifecycle test; use `IMAGEKIT_REQUIRE_HDR_SUBMISSION=1`
on a compatible HDR compositor session to require the PQ branch. Test monitor
transfers, unmapping, renderer fallback, rapid mode changes, animation and tile
consistency. Measure known luminance patches and inspect the active compositor
and monitor modes independently. The supplied implementation does not claim
hardware qualification or a verified `NATIVE_HDR` state.

References:
- GTK 4.18 release notes: https://gitlab.gnome.org/GNOME/gtk/-/blob/4.18.1/NEWS
- Wayland color management protocol: https://wayland.app/protocols/color-management-v1
- GDK PQ state: https://docs.gtk.org/gdk4/ctor.ColorState.get_rec2100_pq.html
