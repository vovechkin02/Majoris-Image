# Color management

Working pixels are straight-alpha linear sRGB RGBA float32. Extended and negative
RGB values represent wide-gamut colors; HDR uses the documented 203-nit working
reference white. Alpha is finite and linear. Integer editable formats are encoded
sRGB; floating-point formats retain linear working values. Neither storage
conversion nor crop implies tone mapping. Resampling is alpha-aware in linear light.

ICC matrix and supported LUT transformations, including ICC.2 processing,
interpret source color. PQ and HLG are interpreted by the shared HDR pipeline;
existing gain maps reconstruct the source HDR appearance. The same automatic
SDR tone curve is used for presentation and ordinary SDR output. Explicit HDR
conversion of SDR must preserve original luminance rather than invent highlights.
The destination negotiates compatible precision, representation and signaling.
Not all formats can store HDR. Unverified fallback ICC pixels cannot be exported
as verified color; the existing provenance checks must remain effective.

Preserve compatible descriptive tags, validated source ICC and mastering
information automatically. Where positive content-light information existed,
compatible HDR output can measure new MaxCLL/MaxFALL rather than copy stale
values. Imported editable pixels retain bounded immutable metadata context even
if the source disappears. Metadata removal omits optional metadata without
removing required color signaling. Independent timed-frame ICC output and
metadata-track association remain limited. Neither the worker nor native encoder
entry points accept manual mastering primaries, mastering luminance or content-light
values. Source retention and output measurement use internal Boolean flags. The
ICC reader reconstructs registered source mastering metadata privately; numeric
content-light serialization accepts measured values only. Synthetic metadata
construction is confined to regression fixtures.

HDR submission to GTK is not proof of physical HDR scanout. The component's
software tests cannot establish the behavior of a particular monitor, compositor,
GPU or stylus. Verify those on actual consuming systems.
