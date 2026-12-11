"""Verify the installed GI bindings and exported thumbnail."""

import argparse

import gi


def check_builder() -> None:
    """Creates a GtkBuilder image widget through installed GObject Introspection."""
    gi.require_version("Gtk", "4.0")
    gi.require_version("ImageKit", "3.0")
    gi.require_version("ImageKitGtk", "3.0")
    from gi.repository import Gio, Gtk, ImageKit, ImageKitGtk

    Gtk.init()
    assert ImageKit.DecoderRegistry()
    decode = ImageKit.DecodeOptions()
    assert decode.props.tone_mode == "automatic"
    assert decode.tone_mapping() == ImageKit.ToneMappingMode.AUTOMATIC
    decode.set_tone_mapping(ImageKit.ToneMappingMode.BRIGHT)
    assert decode.props.tone_mode == "bright"
    copied_decode = decode.copy()
    decode.props.tone_mode = "unknown"
    assert decode.tone_mapping() == ImageKit.ToneMappingMode.AUTOMATIC
    assert copied_decode.tone_mapping() == ImageKit.ToneMappingMode.BRIGHT
    assert int(ImageKit.CropRotation.CLOCKWISE_270) == 3
    conversion = ImageKit.ExportOptions.for_conversion("PNG")
    assert conversion.props.format == "png"
    assert conversion.props.dynamic_range == "fidelity"
    assert conversion.props.bit_depth == 0
    inferred = ImageKit.ExportOptions.for_destination(
        Gio.File.new_for_path("photo.TIF"), False
    )
    assert inferred.props.format == "tiff" and inferred.props.lossless
    inferred.set_composite_background(0.25, 0.5, 1.0)
    assert inferred.props.alpha_mode == "composite" and inferred.props.background_green == 0.5
    assert callable(ImageKit.EncoderRegistry.plan_conversion)
    assert callable(ImageKit.EncoderRegistry.plan_complete_document)
    assert callable(ImageKit.EncoderRegistry.encode_complete_document)
    assert callable(ImageKit.EncoderRegistry.encode_complete_document_finish)
    assert callable(ImageKitGtk.ImageView.export_image)
    assert callable(ImageKitGtk.ImageView.export_image_finish)
    assert callable(ImageKitGtk.ImageView.export_still)
    assert callable(ImageKitGtk.ImageView.export_still_finish)
    assert callable(ImageKit.ImageDocument.read_frame_durations)
    assert callable(ImageKit.ImageDocument.read_frame_durations_finish)
    assert callable(ImageKit.ImageDocument.open_preview_index)
    assert callable(ImageKit.EncoderRegistry.encode_document)
    assert not hasattr(ImageKit, "MotionPhoto")
    assert not hasattr(ImageKit, "MediaClip")
    assert not hasattr(ImageKit.EncoderRegistry, "encode_gain_map_pair")
    ImageKitGtk.ImageView.register_type()
    builder = Gtk.Builder.new_from_string(
        "<interface><object class='ImageKitView' id='view'>"
        "<property name='scroll-zoom-mode'>control</property>"
        "<property name='nearest-neighbor'>true</property>"
        "<property name='accessible-description'>Selected image</property>"
        "</object></interface>",
        -1,
    )
    view = builder.get_object("view")
    assert isinstance(view, ImageKitGtk.ImageView)
    assert view.props.scroll_zoom_mode == ImageKitGtk.ScrollZoomMode.CONTROL
    assert view.props.nearest_neighbor
    assert view.props.accessible_description == "Selected image"
    assert view.get_accessible_role() == Gtk.AccessibleRole.IMG
    assert ImageKitGtk.PresentationStatus.EXTERNAL_UNVERIFIED
    assert int(ImageKitGtk.PresentationStatus.HDR_SUBMITTED) == 6
    assert view.props.selected_document is None
    ImageKitGtk.ImageCropView.register_type()
    crop = Gtk.Builder.new_from_string(
        "<interface><object class='ImageKitCropView' id='crop'/>"
        "</interface>", -1
    ).get_object("crop")
    assert isinstance(crop, ImageKitGtk.ImageCropView)
    crop.set_guide(ImageKitGtk.CropGuide.CENTER)
    assert crop.props.crop_guide == ImageKitGtk.CropGuide.CENTER
    for retired in (
        "ImageFrameSelector", "CropEdit", "MediaEdit",
        "IndexedSelection", "SequenceSelection",
    ):
        assert not hasattr(ImageKitGtk, retired)
    ImageKitGtk.ImageCanvas.register_type()
    canvas = Gtk.Builder.new_from_string(
        "<interface><object class='ImageKitCanvas' id='canvas'/>"
        "</interface>", -1
    ).get_object("canvas")
    assert isinstance(canvas, ImageKitGtk.ImageCanvas)
    assert canvas.props.buffer is None and canvas.props.show_transparency
    assert canvas.get_accessible_role() == Gtk.AccessibleRole.IMG
    assert callable(ImageKit.MutablePixelBuffer.snapshot)
    assert callable(ImageKit.MutablePixelBuffer.sample_region)
    assert canvas.props.presentation_sample_step == 1
    assert ImageKit.PixelColorProvenance.UNVERIFIED_ICC
    assert hasattr(ImageKit.PixelBuffer.props, "color_provenance")
    assert hasattr(ImageKit.MutablePixelBuffer.props, "color_provenance")
    assert ImageKit.MutablePixelBuffer.supports_storage(6000, 4000, ImageKit.PixelFormat.RGBA8)
    assert callable(ImageKit.MutablePixelBuffer.from_document)
    assert callable(ImageKit.MutablePixelBuffer.from_crop)
    assert callable(ImageKit.ImageCrop.render_region)
    assert callable(ImageKit.ImageConverter.convert_mutable)
    assert callable(ImageKit.ImageConverter.convert_mutable_finish)
    assert callable(ImageKit.ImageConverter.convert_mutable_region)
    assert callable(ImageKit.ImageConverter.convert_mutable_region_finish)
    assert callable(ImageKit.ImageConverter.convert_pixels)
    assert callable(ImageKit.ImageConverter.convert_pixels_finish)
    assert callable(ImageKitGtk.ImageCropView.capture_crop)
    assert callable(ImageKit.ThumbnailGenerator.generate_desktop)
    assert callable(ImageKit.ThumbnailGenerator.get_desktop)
    assert callable(ImageKit.ThumbnailGenerator.get_desktop_finish)
    assert callable(ImageKit.ThumbnailGenerator.lookup_desktop)
    assert callable(ImageKit.ThumbnailGenerator.lookup_desktop_finish)
    assert ImageKit.PixelFormat.RGBA8
    assert len(ImageKit.FormatRegistry().output_formats()) == 34


def check_thumbnail() -> None:
    """Calls the installed thumbnail API through the GI typelib."""
    gi.require_version("GdkPixbuf", "2.0")
    from gi.repository import GdkPixbuf

    thumbnail = GdkPixbuf.Pixbuf.new_from_file("thumbnail.png")
    assert (thumbnail.get_width(), thumbnail.get_height()) == (24, 16)
    assert thumbnail.get_option("tEXt::Thumb::URI").endswith("/rgb16.png")
    assert thumbnail.get_option("tEXt::Thumb::MTime").isdecimal()
    pixels = thumbnail.get_pixels()
    offset = (thumbnail.get_height() - 1) * thumbnail.get_rowstride()
    assert len(pixels) >= offset + thumbnail.get_width() * thumbnail.get_n_channels()
    assert pixels[:3] != pixels[offset : offset + 3], (
        "The gradient thumbnail became a flat image"
    )


def main() -> int:
    """Runs the installed GI consumer cases and reports a failure exit status."""
    checks = {"builder": check_builder, "thumbnail": check_thumbnail}
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("check", choices=checks)
    checks[parser.parse_args().check]()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
