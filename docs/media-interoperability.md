# Image and Media interoperability

Majoris-Image owns still images and image-native animations. Media owns video
and audio decoding, playback, motion-photo pairing, embedded movie extraction,
and timestamps. ABI 3 removes motion companion discovery and media crop widgets.
Existing image files with embedded motion data may still be opened as stills
when supported by their image decoder.

The handoff is a canonical `PixelBuffer` of straight-alpha float32 linear sRGB
samples plus the producer's `ImageDynamicRange`. Media must perform the correct
source color and transfer interpretation before handing over samples. Use
`ImageConverter.convert_pixels()` to encode a still and then `ImageView` or
`ImageCropView` to view or crop the resulting document. For interactive mutable
pixels, use `MutablePixelBuffer` and `ImageCanvas`. A caller-provided display
texture is not a source document and cannot be exported as original pixels.

Lower-level `MediaFrame` and `MediaFrameSource` raster transport APIs remain
for bounded file-backed pixel exchange; they do not decode media tracks.
Their eventual consolidation into generic raster-source APIs is part of the
next typed processing migration. Actual Media integration and source-color
fidelity require target qualification. See [current API](api-0.1.md).
