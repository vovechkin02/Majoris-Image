"""Verify the installed GI bindings and exported thumbnail."""

import argparse

import gi


def check_builder() -> None:
    """Creates a GtkBuilder image widget through installed GObject Introspection."""
    gi.require_version("Gtk", "4.0")
    gi.require_version("ImageKit", "6.0")
    gi.require_version("ImageKitGtk", "6.0")
    from gi.repository import Gio, Gtk, ImageKit, ImageKitGtk

    Gtk.init()
    assert ImageKit.DecoderRegistry()
    decode = ImageKit.DecodeOptions()
    assert not hasattr(ImageKit, "ToneMappingMode")
    assert not hasattr(decode.props, "tone_policy")
    assert not hasattr(decode.props, "raw_preview_first")
    assert not hasattr(decode.props, "raw_preview_only")
    decode.props.page = 2
    copied_decode = decode.copy()
    decode.props.page = 0
    assert copied_decode.props.page == 2
    assert int(ImageKit.CropRotation.CLOCKWISE_270) == 3
    conversion = ImageKit.ConversionOptions.for_destination(Gio.File.new_for_path("photo.TIF"))
    assert conversion.props.format == ImageKit.ImageFormat.TIFF
    assert conversion.props.dynamic_range == ImageKit.DynamicRangePolicy.AUTOMATIC
    for retired in ("ExportOptions", "EncoderRegistry", "RenderOptions"):
        assert not hasattr(ImageKit, retired)
    assert not hasattr(ImageKit.ImageDocument, "render_edit")
    assert not hasattr(ImageKit.DecoderRegistry, "render_media_frame")
    assert not hasattr(ImageKit.DecoderRegistry, "render_media_source")
    assert not hasattr(ImageKit.ImageConverter, "convert_media_source")
    for retired in ("PreloadManager", "ThumbnailService", "MediaFrame", "MediaFrameSource"):
        assert not hasattr(ImageKit, retired), retired
    assert not hasattr(ImageKit.DecoderRegistry, "render")
    assert not hasattr(decode.props, "icc_environment")
    assert not hasattr(decode.props, "icc_visualization_profile")
    assert not hasattr(decode.props, "tone_mode")
    assert conversion.props.compression_method == ImageKit.CompressionMethod.AUTOMATIC
    png = ImageKit.ConversionOptions.for_destination(Gio.File.new_for_path("photo.png"))
    assert png.props.compression_level == -1
    png.props.compression_level = 3
    assert png.props.compression_level == 3
    png.validate()
    png.props.dynamic_range = ImageKit.DynamicRangePolicy.HDR
    png.validate()
    assert not hasattr(ImageKit.ConversionColorSpace, "ADOBE_RGB")
    for method in ("supports_still", "supports_animation", "supports_multipage",
                   "supports_quality", "supports_compression_level", "supported_sample_depths",
                   "supported_compression_methods", "supported_compression_policies"):
        assert callable(getattr(ImageKit.OutputFormatInfo, method))
    for method in ("supported_sample_depths", "supported_compression_methods",
                   "supported_compression_policies", "supported_color_spaces", "supports_quality"):
        assert callable(getattr(ImageKit.FormatRegistry, method))
        assert not hasattr(ImageKit.ImageConverter, method)
        assert not hasattr(ImageKit.ConversionOptions, method)
    assert callable(ImageKitGtk.ImageView.capture_image)
    for retired in ("export_image", "set_document", "configure_playback", "set_playback",
                    "rotate_clockwise", "rotate_counterclockwise"):
        assert not hasattr(ImageKitGtk.ImageView, retired), retired
    assert not hasattr(ImageKit.PixelFormat, "RGB8")
    assert not hasattr(ImageKit.PixelFormat, "RGB16")
    assert not hasattr(ImageKitGtk.ImageView, "export_still")
    assert callable(ImageKit.ImageDocument.read_frame_durations)
    assert callable(ImageKit.ImageDocument.read_frame_durations_finish)
    assert callable(ImageKit.ImageDocument.open_preview_index)
    assert not hasattr(ImageKit, "MotionPhoto")
    assert not hasattr(ImageKit, "MediaClip")
    ImageKitGtk.ImageView.register_type()
    builder = Gtk.Builder.new_from_string(
        "<interface><object class='ImageKitView' id='view'>"
        "<property name='nearest-neighbor'>true</property>"
        "<property name='accessible-description'>Selected image</property>"
        "</object></interface>",
        -1,
    )
    view = builder.get_object("view")
    assert isinstance(view, ImageKitGtk.ImageView)
    for retired in ("scroll_zoom_mode", "playback_rate", "playback_loop_mode",
                    "minimum_zoom", "maximum_zoom", "decoder", "presentation_diagnostic"):
        assert not hasattr(view.props, retired), retired
    assert not hasattr(ImageKitGtk.FitMode, "COVER")
    assert not hasattr(ImageKitGtk.PresentationPolicy, "HDR_PREFERRED")
    assert view.props.nearest_neighbor
    assert view.props.accessible_description == "Selected image"
    assert view.get_accessible_role() == Gtk.AccessibleRole.IMG
    assert int(ImageKitGtk.PresentationStatus.EXTERNAL_UNVERIFIED) == 5
    assert int(ImageKitGtk.PresentationStatus.HDR_SUBMITTED) == 6
    assert view.props.selected_document is None
    ImageKitGtk.ImageCropView.register_type()
    crop = Gtk.Builder.new_from_string(
        "<interface><object class='ImageKitCropView' id='crop'/>"
        "</interface>", -1
    ).get_object("crop")
    assert isinstance(crop, ImageKitGtk.ImageCropView)
    assert not hasattr(crop, "set_guide")
    assert not hasattr(crop, "get_crop")
    assert not hasattr(crop, "set_crop")
    assert not hasattr(crop, "get_output_size")
    for retired in (
        "ImageFrameSelector", "CropEdit", "MediaEdit",
        "IndexedSelection", "SequenceSelection", "CropGuide",
        "PlaybackLoopMode", "ScrollZoomMode",
    ):
        assert not hasattr(ImageKitGtk, retired)
    ImageKitGtk.ImageCanvas.register_type()
    canvas = Gtk.Builder.new_from_string(
        "<interface><object class='ImageKitCanvas' id='canvas'/>"
        "</interface>", -1
    ).get_object("canvas")
    assert isinstance(canvas, ImageKitGtk.ImageCanvas)
    assert not hasattr(canvas.props, "show_pixel_grid")
    assert not hasattr(canvas, "refresh")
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
    for method in ("convert", "convert_document", "convert_crop", "convert_mutable", "convert_pixels"):
        assert callable(getattr(ImageKit.ImageConverter, method))
        assert callable(getattr(ImageKit.ImageConverter, method + "_finish"))
    for retired in ("convert_source", "convert_complete_document", "convert_mutable_region"):
        assert not hasattr(ImageKit.ImageConverter, retired), retired
        assert not hasattr(ImageKit.ImageConverter, retired + "_finish"), retired
    assert not hasattr(ImageKit.ImageCrop, "export_to")
    assert not hasattr(ImageKit.ImageCrop, "export_to_finish")
    assert not hasattr(ImageKit.ImageCrop, "create_geometry")
    assert callable(ImageKitGtk.ImageCropView.capture_crop)
    assert int(ImageKit.PixelFormat.RGBA8) == 0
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
