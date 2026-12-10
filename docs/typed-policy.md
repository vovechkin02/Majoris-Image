# Typed policy boundary

Majoris-Image 0.1.12 consolidates closed export choices in private Vala enums.
`ConversionOptions` remains the ordinary public conversion entry point. The
legacy `ExportOptions` string properties retain their GObject names, defaults,
setter and getter signatures, and worker JSON tokens. Internal accessors map
these properties to closed enums, preserving invalid-token rejection. The
accessors intentionally do not introduce parallel GObject properties or cached
state: a legacy caller or JSON deserializer can update the original property
without invalidating a second representation.

| Policy | Internal type |
| --- | --- |
| Export range | `ExportRangeMode` |
| Alpha | `ExportAlphaMode` |
| Output color profile | `EncoderColorProfile` |
| Metadata | `ExportMetadataMode` |
| HDR encoding representation | `HdrRepresentation` |
| HDR gamut handling | `HdrGamutMode` |
| Source mastering display identity | `MasteringDisplay` |
| Sequence timing | `SequenceTiming` |
| Worker export selection | `ExportSelection` |
| Tone mapping | `ToneMappingMode` |

Core capability validation, profile lists, sequence staging, HDR representation
selection, worker dispatch and GTK presentation consume typed choices. Public
catalog JSON and C codec interfaces retain the existing tokens. The public
`DecodeOptions.set_tone_mapping()` method validates enum inputs and
`ImageDocument.tone_mapping()` exposes the effective decode policy. Unknown
legacy decode tone strings still fall back to automatic; export validation
still rejects unknown tone strings.

The migration is additive to ABI 3 (library version 3.1.0). No wire version is
changed. Existing format identifiers, aliases, metadata semantics, native codec
contracts, and resource limits are retained. Arbitrary ICC data, MIME types,
codec-specific compression/layout grammar, external profile identifiers and
JSON member names remain strings. The compatibility properties are still stored
as strings, and some complex format-specific decisions still operate on tokens;
this is not a complete retirement of the legacy export or render API.

The existing worker protocol regression test includes typed-token round trips,
invalid-token checks, and a selected frame with typed tone mapping. Full native
and Vala compilation, installed ABI comparison, and conversion regression
qualification are required before release; no new runtime qualification is
claimed for this revision.
