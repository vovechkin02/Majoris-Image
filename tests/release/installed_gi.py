"""Verify the installed GI bindings and exported thumbnail."""

import argparse

import gi


def check_builder() -> None:
    """Creates a GtkBuilder image widget through installed GObject Introspection."""
    gi.require_version("Gtk", "4.0")
    gi.require_version("ImageKit", "2.0")
    gi.require_version("ImageKitGtk", "2.0")
    from gi.repository import Gio, Gtk, ImageKit, ImageKitGtk

    Gtk.init()
    assert ImageKit.DecoderRegistry()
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
    assert callable(ImageKitGtk.ImageView.export_still)
    assert callable(ImageKitGtk.ImageView.export_still_finish)
    assert callable(ImageKitGtk.CropEdit.export_still)
    assert callable(ImageKitGtk.CropEdit.export_still_finish)
    assert callable(ImageKit.ImageDocument.read_frame_durations)
    assert callable(ImageKit.ImageDocument.read_frame_durations_finish)
    assert callable(ImageKit.ImageDocument.open_preview_index)
    assert callable(ImageKit.EncoderRegistry.encode_document)
    assert callable(ImageKitGtk.CropEdit.create_recipe)
    assert callable(ImageKitGtk.MediaEdit.export_still)
    assert callable(ImageKitGtk.IndexedSelection.export_stills)
    assert callable(ImageKit.MotionPhoto.read_still_identifier)
    assert callable(ImageKit.MotionPhoto.pair_live_photo)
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
    ImageKitGtk.ImageFrameSelector.register_type()
    selector_builder = Gtk.Builder.new_from_string(
        "<interface><object class='ImageKitFrameSelector' id='selector'/></interface>",
        -1,
    )
    selector = selector_builder.get_object("selector")
    assert isinstance(selector, ImageKitGtk.ImageFrameSelector)
    assert isinstance(selector.props.image_view, ImageKitGtk.ImageView)
    assert selector.get_accessible_role() == Gtk.AccessibleRole.GROUP
    assert selector.props.selected_document is None
    assert not selector.request_save()
    assert not selector.request_range_save()
    assert not selector.props.timeline_ready
    assert selector.props.total_duration_us == -1
    assert selector.props.range_first == -1
    view.configure_playback(2.0, "repeat")
    assert view.props.playback_rate == 2.0
    assert view.props.playback_loop == "repeat"
    assert ImageKitGtk.SequenceSelection
    assert ImageKitGtk.IndexedSelection
    assert ImageKitGtk.MediaEdit
    assert selector.props.indexed_frame_count == 0
    assert selector.props.indexed_duration_us == 0
    assert selector.props.selected_index_count == 0
    assert selector.props.thumbnail_index == -1
    assert not selector.request_indices_save()
    ImageKitGtk.ImageCropView.register_type()
    crop = Gtk.Builder.new_from_string(
        "<interface><object class='ImageKitCropView' id='crop'/>"
        "</interface>", -1
    ).get_object("crop")
    assert isinstance(crop, ImageKitGtk.ImageCropView)
    crop.set_guide_mode("center")
    crop.set_auto_trim(True)
    assert crop.props.guide_mode == "center" and crop.props.auto_trim
    recipe = ImageKit.RenderOptions()
    recipe.props.version = 3
    recipe.props.straighten_crop = True
    assert recipe.copy().props.straighten_crop
    ImageKitGtk.ImageCanvas.register_type()
    canvas = Gtk.Builder.new_from_string(
        "<interface><object class='ImageKitCanvas' id='canvas'/>"
        "</interface>", -1
    ).get_object("canvas")
    assert isinstance(canvas, ImageKitGtk.ImageCanvas)
    assert canvas.props.buffer is None and canvas.props.show_transparency
    assert canvas.get_accessible_role() == Gtk.AccessibleRole.IMG
    assert callable(ImageKit.MutablePixelBuffer.snapshot)
    assert callable(ImageKit.ImageConverter.convert_pixels)
    assert callable(ImageKit.ImageConverter.convert_pixels_finish)
    assert callable(ImageKitGtk.ImageCropView.capture_crop)
    assert callable(ImageKit.ThumbnailGenerator.generate_desktop)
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
