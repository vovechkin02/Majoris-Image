# ABI 3 scope migration (0.1.10)

## Compatibility

The baseline is Codex's tested 0.1.9 source, restored from its POSIX source
archive. This candidate removes interfaces, so Core and GTK use library
version 3.0.0, SONAME 3 and GI versions `ImageKit-3.0` and `ImageKitGtk-3.0`.
Vala namespace `ImageKit`, C prefix, headers, pkg-config and VAPI names are
unchanged. Debian runtime package names now end in 3; package epoch 1 is
retained. The new worker breaks the old ABI 2 runtime packages to prevent
mixed installations. Rebuild downstream applications before deployment.

## Removed surface and replacement

| Removed interface | Replacement |
| --- | --- |
| ImageFrameSelector, filmstrip, timeline, indexed/range UI capture | ImageView selected_document, seek_frame, set_page; host-owned navigation UI |
| CropEdit, capture_edit, create_recipe | ImageCropView.capture_crop, ImageCrop.render_pixels, ImageCrop.export_to |
| Crop-widget straightening and auto-trim | Rectangular crop and orthogonal orientation only |
| String crop guides | CropGuide and set_guide |
| MediaEdit, load_media_frame/source, capture_media_edit | Canonical PixelBuffer conversion and ordinary image document crop |
| MotionPhoto, MediaClip and motion worker operations | Media owns companion discovery and extraction |
| Independent HDR rendition pair methods | ImageConverter from a single HDR image |
| Neutral-only photographic RenderOptions fields | No editing effects in the image library |

The former native motion pairing/parser implementation was removed; the
bounded canonical pixel validators were retained independently. Decoding of
ordinary still and sequence images and all 34 encoder identities are retained.
Gain-map reconstruction and generation from a single HDR image are retained.
Three retired independent rendition worker tokens remain explicitly rejected;
three removed motion-discovery tokens are unrecognized. Legacy serialized
neutral effect fields are accepted and discarded, while nonneutral and
malformed fields are rejected before deserialization, including worker input.

## Deferred work and verification

The old codec-facing ExportOptions, low-level RenderOptions geometry and HLG
parameters, codec layout policies and file-backed raster transports still
exist. Removing those while retaining every material format path requires
subsequent typed processing consolidation. They are not recommended for new
consumers. Do not claim that ABI 3 has removed every specialist setting.

The ABI 2 symbol baseline is retained for history. The provisional ABI 3
symbol floor is derived from that original floor minus deliberately retired
entries. Installed checks require SONAME 3, the retained floor, and absence of
specified retired symbols/types. A complete binary ABI 3 inventory must be
captured after the first successful compiled qualification; the source-only
floor is not a generated ABI inventory.

No compilation or installed testing is claimed for 0.1.10. The earlier Codex
logs apply only to the 0.1.9 baseline. Run Meson tests, all codec/HDR tests,
installed consumers and Debian package qualification against this candidate.
