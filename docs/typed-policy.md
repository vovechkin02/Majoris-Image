# Typed policy boundary

Since Majoris-Image 0.1.19, the encoder pipeline separates ordinary conversion settings from the ABI 3
compatibility object. `ConversionOptions` constructs a private `EncoderSettings`
request directly. The encoder registry captures independent settings before
asynchronous processing; its legacy public overloads convert `ExportOptions`
once at entry. `ImageView.export_image()` and `ImageCrop.export_to()` use the
ordinary typed API. In 0.1.20, `encoder-policies.vala` and
`encoder-settings.vala` own the private contract; `export-options.vala` contains
only the ABI compatibility object. All three are compiled from one shared
encoder contract source list.

| Policy | Processing representation |
| --- | --- |
| Destination format | `EncoderFormat` descriptor with `ImageFormat` identity |
| Export range | `ExportRangeMode` |
| Alpha | `ExportAlphaMode` |
| Output color profile | `EncoderColorProfile` |
| Metadata | `ExportMetadataMode` |
| HDR encoding representation | `HdrRepresentation` |
| HDR gamut handling | `HdrGamutMode` |
| Mastering display identity | `MasteringDisplay` |
| Sequence timing | `SequenceTiming` |
| Export tone mapping | `ToneMappingMode` |

The typed request stores closed choices as enums, not strings. Core planning,
layout validation, sequence processing, native encoder dispatch, and worker
validation use these choices. The worker client serializes through the existing
`ExportOptions` GObject schema; the worker parses the object once into an
independent processing request. External field names, protocol versions,
legacy aliases, native codec tokens and GObject property defaults remain
unchanged. Invalid closed choices remain invalid and are rejected by validation.
Compression and layout grammar, MIME identifiers, filename extensions and
external ICC data retain their existing representations.

## Decoder and orthogonal geometry boundaries (0.1.24)

`DecodeOptions` retains its installed GObject defaults and property types. The
worker validates the original wire object and then captures `DecodeSettings`;
retained `ImageDocument` instances also capture that private typed snapshot.
The effective curve is stored as `ToneMappingMode`, and only an unrecognized
legacy token needs string storage in the private snapshot. A later decode
request reconstructs the existing adapter, preserving all decoder fields and
internal hints. Unknown legacy decode tokens still select the automatic curve;
invalid explicit typed choices still fail. No worker schema or public symbol is
removed. The public legacy adapter continues to store its wire token, as does
Core request assembly; this is not a physical removal of that property.

`RenderOptions` remains the compatibility recipe. Its signed integer turn
counts are normalized once through `rotation()` into the existing `CropRotation`
enum at the geometry boundary. Native image transforms, fallback dispatch and
coefficient-domain JPEG exports consume that typed identity. The original signed
value remains available for legacy recipe serialization. Arbitrary-angle and
version-four HLG interpretation remain supported only for compatibility callers;
the ordinary `ImageCrop` interface cannot express those controls. The Photos
example now requests SDR, sRGB and sixteen-bit output via `ConversionOptions`.

## Compatibility and retirement

The public ABI 3 `ExportOptions` properties and `EncoderRegistry` entry points
remain available for existing consumers, but are no longer the ordinary
processing representation. `RenderOptions`, legacy decode tone strings, and
specialist codec properties remain available where required by existing ABI
or codec semantics. This release does not physically remove these properties.

| Legacy interface | Preferred ordinary API |
| --- | --- |
| `ExportOptions` and direct registry export | `ConversionOptions`, `ImageConverter` |
| `ImageView.export_still()` | `ImageView.export_image()` |
| Crop and orientation recipes | `ImageCrop` and `ImageCropView` |
| Manual HDR mastering and gamut settings | Automatic fidelity-first conversion |
| Sequence timing authoring | Preserve original timing with `ConversionScope.COMPLETE` |
| Decode tone strings | `DecodeOptions.set_tone_mapping()` |

Physical removal requires a deliberate ABI transition and migration of
installed consumers. Source interpretation, codec-specific metadata retention
and existing container decoding must not be removed with authoring interfaces.
No new specialist public configuration is introduced.

## Verification

The protocol regression covers typed-token round trips, independent snapshots,
legacy default serialization, format aliases, invalid requests and worker-side
separation. The installed workflow also compares typed and legacy selected
image export. Decode snapshot tests verify default-equivalent JSON, all decode fields,
unknown tokens, internal hints and independence from later adapter mutations.
Recipe tests check signed rotations including integer extrema and unchanged
serialization. Installed introspection tests check the original property and
typed methods. Full compilation, ABI comparison and conversion regression
qualification must be repeated; these source changes are not yet qualified.
