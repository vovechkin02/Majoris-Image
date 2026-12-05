# Cycle 3, Priority 8 — Native HDR presentation

Input: `Majoris-Image-2.0.1-Cycle3-Priority7-Metadata-ICC-Preservation (1).zip`.
The engineering standard remains byte-identical. Public enum values are
preserved; `HDR_SUBMITTED` is appended. Existing worker protocols, ABI
baselines, test registrations and benchmark sources remain unchanged.

## Changes

- Read-only asynchronous Wayland preferred-color feedback, shared display
  registry, surface lifecycle and topology invalidation.
- Background float RGBA conversion to genuine Rec.2100 PQ texture samples
  using the existing native transfer implementation, preserving straight alpha.
- Shared preview, tile and animation representation policy, cancellation and
  stale-generation protection; bounded SDR still-preview reuse on downgrade.
- GTK-only Wayland build dependencies and generated protocol client bindings.
- Existing presentation, texture, tile, view and installed GI tests extended.

## Verification performed

| Check | Result |
| --- | --- |
| Production HDR conversion C compilation | Passed, C11 with `-Wall -Wextra -Werror` |
| Standalone conversion assertions | 126 passed |
| Standalone BT.2020/D65 coordinate assertions | 9 passed |
| Existing Python release tests | 68 passed |
| Syntax | 29 Python, 4 XML/UI, 2 shell files passed |
| Declaration documentation | Vala 775/775; Python 280/280; native headers 147/147; native definitions 397/397 |
| Full Meson/Vala/GTK/Wayland compilation and protocol execution | Not run |
| Native GTK texture and tile integration, installed ABI/GIR | Not run |
| Real compositor/monitor HDR qualification | Not run |

The 135 standalone assertions exercise actual compiled production conversion
and coordinate-matching functions. They check independent PQ reference
luminance, wide-gamut mapping, exact alpha, malformed samples and geometry,
cancellation, tolerance boundaries, and identical results for a 514-by-514
buffer and selected subregions. They do not execute GTK texture creation,
Wayland events, the asynchronous GTask wrapper or hardware scanout. Existing
Python tests and declaration coverage checks pass. Native integration cases
are added to existing executables, not new registrations or benchmarks.

## Release gates and scope

The local environment lacks the complete Meson/Vala and GTK/Wayland development
packages, scanner and an HDR compositor/display session. Compile and execute
the full target profile, confirm generated protocol bindings and installed
ABI/GIR, and qualify actual output with the existing Wayland lifecycle case
and independent luminance measurements. The new source path is not yet a
qualified native release. The explicit GTK startup opt-in is deliberately
conservative; unsupported encodings, backends and unknown feedback fall back
to SDR. No output-luminance measurement or verified scanout status is claimed.
`NATIVE_HDR` remains reserved. See `docs/hdr-presentation.md` for exact limits,
startup flags, and qualification guidance. Previously documented mandatory
codec/dependency blockers are unchanged.
