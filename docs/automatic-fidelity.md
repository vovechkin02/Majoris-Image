# Automatic color and metadata fidelity (0.1.37)

## Scope and invariants

The component displays and converts supported images, not specialist metadata
or color mastering. No public types, parameters, dependencies, or worker wire
fields are added in this release. Existing decoder and encoder identities,
source pinning, protected publication, and resource bounds remain unchanged.

## Selected timed-image color

The HEIF/AVIF sequence reader retains the selected codec-reported ICC profile
rather than discarding a valid HDR profile when conventional primaries are
signaled. Matching HDR ICC declarations are validated through the existing
bounded ICC inspection and LUT contract. The actual LUT flag and ICC bytes
reach the existing working-color transformation. Explicit conflicting HDR
ICC and container declarations, malformed profiles, and profiles exceeding
4 MiB fail instead of becoming assumed sRGB. Absent ICC and unspecified SDR
color retain the existing fallback policy. No profile is attached to unknown
Glycin output or taken from another frame.

The native source metadata reader supports shared sample descriptions,
multiple chunk runs, and 32-bit or 64-bit offset tables for bounded image
tracks without presentation-order remapping. It validates counts, run spans,
description indices, complete sample coverage, and the full description list.
It reads only the movie header and never dereferences media offsets. The
existing independent-description verification remains in place for encoded
outputs, and remains available to the decoder for the previously supported
canonical layout. Unsupported or ambiguous source layouts rely on the codec's
selected-frame attributes, not unrelated primary-item properties. Color codes
from a validated sample description must agree with explicit codec codes.

## Automatic static HDR metadata

For ordinary selected direct HDR PNG, TIFF, HEIF, and AVIF exports with the
compatible metadata policy, existing validated mastering-display payloads
continue to be retained where the destination can represent them. When the
selected raster has both valid positive content-light measurements, the
worker measures the export-ready, quantized samples with the existing native
measurement routine rather than copying stale MaxCLL/MaxFALL. Zero or absent
source measurements do not fabricate a new source metadata claim. In 0.1.37, explicit
metadata removal, SDR output, and staged sequence frames did not activate this
automatic measurement. These changes use existing encoder settings internally;
no authoring control is exposed.

## Descriptive metadata selection

Selected export and editable capture share the bounded selected-source
reader. Animated WebP and JPEG XL use their global metadata reader, independent
HEIF/AVIF still items use their existing item reader, and TIFF retains its
existing page-local behavior. Timed HEIF/AVIF must not inherit EXIF/XMP from
an unrelated primary still. Compatible requests omit unattested tags; strict
privacy requests fail. Inspection also avoids presenting global primary-item
EXIF as belonging to an independent HEIF/AVIF page or timed frame.

## Verification and remaining limits

The existing native HEIF sample-table test includes shared descriptions,
ordinary and extended offsets, invalid mappings, and independent sample
metadata. The existing Core regression includes ordinary public PNG conversion
with automatic HDR light measurement and a metadata-removal round trip. The
standalone native sample-table test was executed using the installed GLib
runtime and a temporary three-function allocator declaration header because
the GLib development headers are unavailable. This does not qualify native
sequence decoding or Vala integration. Full Meson, installed ABI, and candidate
qualification remain required.

Full per-frame ICC preservation in destination sequences is still unavailable:
selected frame ICC transforms are used, but output sequence writers negotiate a
common profile. General timed HEIF/AVIF descriptive metadata track association,
fragmented tracks, arbitrary edit lists, and unverified Glycin ICC conversion
remain unsupported for independent retention. Complete-sequence and editable HDR regeneration are extended in 0.1.42
as described below. Do not infer or fabricate missing metadata. The
remaining physical authoring retirement from Priority 1 is unchanged.

## Complete sequences and editable context (0.1.42)

For compatible direct HDR sequences, each staged frame carries validated
source mastering metadata and a regenerated content-light payload only when
source light information is valid and positive. APNG retains a common mastering
payload only when every frame agrees, and measures the sequence maximum and
maximum frame-average luminance when source light information is present.
HEIF and AVIF use independently associated sample descriptions for compatible
optional static metadata; the existing AVIF static HDR feature gate remains
required. The sequence-wide negotiated color representation is unchanged.
Absent optional metadata is not fabricated. Explicit metadata removal bypasses
optional HDR retention without removing required HDR color signaling.

Editable native HDR imports retain the validated 24-byte mastering payload and
a boolean indicating valid source light information in the bounded immutable
metadata envelope. Export restores only compatible mastering information and
measures the edited raster instead of restoring stale numeric light values.
The sidecar is not a public authoring interface. Metadata removal does not
mutate the retained context. Unattested fallback HDR metadata, general timed
HEIF/AVIF descriptive metadata association, and independent output-frame ICC
profiles remain unsupported. Fragmented tracks and arbitrary edit-list
mapping remain limited by the existing source reader.

Native sequence and public editable conversion regressions are extended;
complete native execution and installed qualification remain required.
