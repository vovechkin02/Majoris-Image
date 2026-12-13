"""Check ABI 6 SONAMEs, dependencies and the approved symbol baseline."""

import argparse
import re
import subprocess
from xml.etree import ElementTree as ET
from pathlib import Path

GLYCIN_ONLY = {
    "image_discover_glycin_loaders",
    "image_glycin_pixels_finish",
    "image_glycin_region_pixels_async",
    "image_mime_matches",
}


RETIRED_PREFIXES = (
    "image_glycin_pixels_async",
    "image_glycin_pixels_profile_async",
    "image_glycin_stage_crop_async",
    "image_kit_decoder_backend_",
    "image_kit_decoder_registry_register_backend",
    "image_kit_decoder_registry_installed_codecs",
    "image_kit_image_converter_convert_source",
    "image_kit_image_converter_convert_complete_document",
    "image_kit_image_converter_convert_mutable_region",
    "image_kit_image_crop_export_to",
    "image_kit_image_crop_create_recipe",
    "image_kit_image_crop_create_geometry",
    "image_kit_image_converter_plan",
    "image_kit_image_converter_supported_",
    "image_kit_image_converter_supports_quality",
    "image_kit_conversion_options_supported_",
    "image_kit_conversion_options_supports_",
    "image_kit_decode_options_get_raw_preview_",
    "image_kit_decode_options_set_raw_preview_",
    "image_kit_decode_options_get_tone_mode",
    "image_kit_decode_options_get_tone_policy",
    "image_kit_decode_options_set_tone_policy",
    "image_kit_decode_options_set_tone_mapping",
    "image_kit_decode_options_tone_mapping",
    "image_kit_image_document_tone_mapping",
    "image_kit_tone_mapping_mode_",
    "image_kit_decode_options_set_tone_mode",
    "image_kit_image_document_get_tone_mode",
    "image_kit_export_options_",
    "image_kit_render_options_",
    "image_kit_encoder_registry_",
    "image_kit_encoder_settings_",
    "image_kit_encoder_format_",
    "image_kit_encoder_layouts_",
    "image_kit_decode_settings_",
    "image_kit_worker_request_",
    "image_kit_decoder_registry_render",
    "image_kit_image_document_render_edit",
    "image_kit_image_view_export_still",
    "image_kit_image_view_export_image",
    "image_kit_image_view_set_document",
    "image_kit_image_view_configure_playback",
    "image_kit_image_view_set_playback",
    "image_kit_image_view_get_playback_",
    "image_kit_image_view_get_scroll_zoom_mode",
    "image_kit_image_view_set_scroll_zoom_mode",
    "image_kit_image_view_get_minimum_zoom",
    "image_kit_image_view_set_minimum_zoom",
    "image_kit_image_view_get_maximum_zoom",
    "image_kit_image_view_set_maximum_zoom",
    "image_kit_image_view_get_decoder",
    "image_kit_image_view_get_presentation_diagnostic",
    "image_kit_image_view_rotate_clockwise",
    "image_kit_image_view_rotate_counterclockwise",
    "image_kit_crop_guide_",
    "image_kit_scroll_zoom_mode_",
    "image_kit_playback_loop_mode_",
    "image_kit_image_crop_view_get_crop_guide",
    "image_kit_image_crop_view_set_guide",
    "image_kit_image_crop_view_get_show_guides",
    "image_kit_image_crop_view_set_show_guides",
    "image_kit_image_crop_view_get_crop",
    "image_kit_image_crop_view_set_crop",
    "image_kit_image_crop_view_get_output_size",
    "image_kit_image_canvas_get_show_pixel_grid",
    "image_kit_image_canvas_set_show_pixel_grid",
    "image_kit_image_canvas_refresh",
    "image_kit_pixel_format_has_alpha",
    "image_kit_decode_options_get_icc_",
    "image_kit_decode_options_set_icc_",
    "image_kit_motion_photo_", "image_kit_media_clip_",
    "image_kit_crop_edit_", "image_kit_media_edit_",
    "image_kit_image_frame_selector_", "image_kit_frame_selector_",
    "image_kit_indexed_selection_", "image_kit_sequence_selection_",
    "image_kit_image_crop_view_set_straightening",
    "image_kit_image_crop_view_capture_edit",
    "image_kit_image_crop_view_capture_media_edit",
)

# These types are implementation contracts, not part of the installed facade.
PRIVATE_TYPES = frozenset({
    "ExportOptions", "RenderOptions", "EncoderRegistry", "EncoderSettings",
    "EncoderFormat", "EncoderLayouts", "DecodeSettings", "WorkerRequest", "ToneMappingMode", "DecoderBackend",
    "CropGuide", "PlaybackLoopMode", "ScrollZoomMode",
})


def check_public_bindings(prefix: Path) -> None:
    """Reject private type declarations and retired entry points in installed bindings."""
    for stem, namespace, required in (
        ("majoris-image-1", "ImageKit", {"ConversionOptions", "ImageConverter", "DecodeOptions"}),
        ("majoris-image-gtk4-1", "ImageKitGtk", {"ImageView", "ImageCropView", "ImageCanvas"}),
    ):
        gir = prefix / "share/gir-1.0" / f"{namespace}-6.0.gir"
        vapi = prefix / "share/vala/vapi" / f"{stem}.vapi"
        header = prefix / "include" / stem / f"{stem.removesuffix('-1')}.h"
        root = ET.parse(gir).getroot()
        ns = root.find("{http://www.gtk.org/introspection/core/1.0}namespace")
        if ns is None or ns.get("name") != namespace or ns.get("version") != "6.0":
            raise ValueError(f"Incorrect installed GIR namespace: {gir}")
        names = {node.get("name") for node in ns}
        if not required <= names or names & PRIVATE_TYPES:
            raise ValueError(f"Unexpected public type inventory: {gir}")
        for node in ns.iter():
            symbol = node.get("{http://www.gtk.org/introspection/c/1.0}identifier", "")
            if symbol.startswith(RETIRED_PREFIXES):
                raise ValueError(f"Retired GIR identifier: {symbol}")
        declarations = vapi.read_text()
        types = set(re.findall(r"\b(?:class|struct|interface|enum)\s+(\w+)", declarations))
        if not required <= types or types & PRIVATE_TYPES:
            raise ValueError(f"Unexpected public type inventory: {vapi}")
        if re.search(
            r"\b(?:convert_source|convert_complete_document|convert_mutable_region|export_to|create_geometry)\s*\(",
            declarations,
        ):
            raise ValueError(f"Retired conversion method in public VAPI: {vapi}")
        identifiers = set(re.findall(r"\bimage_kit_[a-zA-Z0-9_]+\b", header.read_text()))
        if any(name.startswith(RETIRED_PREFIXES) for name in identifiers):
            raise ValueError(f"Retired public C identifier: {header}")
        header_types = set(re.findall(r"\bImageKit(?:Gtk)?([A-Z]\w*)\b", header.read_text()))
        if header_types & PRIVATE_TYPES:
            raise ValueError(f"Private type in public C header: {header}")
    print("Installed ABI 6 GIR, VAPI and C header scope verified")


def command(*args: str | Path) -> str:
    """Executes a symbol inspection command and returns its captured output."""
    return subprocess.check_output(args, text=True, timeout=15)


def check(
    library: Path,
    soname: str,
    baseline: Path,
    optional: set[str] | frozenset[str] = frozenset(),
) -> set[str]:
    """Compares an installed library symbol inventory against its versioned ABI
    baseline.
    """
    dynamic = command("readelf", "-d", library)
    if re.findall(r"\(SONAME\).*\[(.*?)\]", dynamic) != [soname]:
        raise SystemExit(f"{library}: expected SONAME {soname}")
    actual = {
        line.split()[-1]
        for line in command("nm", "-D", "--defined-only", library).splitlines()
    }
    expected = set(baseline.read_text().splitlines()) - optional
    if not expected:
        raise SystemExit(f"Empty ABI baseline: {baseline}")
    if missing := expected - actual:
        raise SystemExit(
            f"{library}: missing ABI 6 exports: {', '.join(sorted(missing))}"
        )
    if unexpected := {name for name in actual if name.startswith(RETIRED_PREFIXES)}:
        raise SystemExit(f"{library}: retired exports present: {', '.join(sorted(unexpected))}")
    needed = set(re.findall(r"\(NEEDED\).*\[(.*?)\]", dynamic))
    print(f"{soname}: verified {len(expected)} baseline exports")
    return needed


def main() -> int:
    """Parses library arguments and reports ABI compatibility failures."""
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("core", type=Path)
    parser.add_argument("gtk", type=Path, nargs="?")
    parser.add_argument("--without-glycin", action="store_true")
    parser.add_argument("--bindings-prefix", type=Path)
    args = parser.parse_args()
    tests = Path(__file__).resolve().parent
    core_soname = "libmajoris-image.so.6"
    optional = GLYCIN_ONLY if args.without_glycin else frozenset()
    dependencies = check(args.core, core_soname, tests / "abi6-core.symbols", optional)
    if args.without_glycin and any(
        name.startswith("libglycin") for name in dependencies
    ):
        raise SystemExit("The core unexpectedly links Glycin")
    if any(name.startswith(("libgtk", "libgdk-")) for name in dependencies):
        raise SystemExit("GTK or GDK leaked into the headless library")
    if args.gtk:
        needed = check(
            args.gtk, "libmajoris-image-gtk4.so.6", tests / "abi6-gtk.symbols"
        )
        if core_soname not in needed:
            raise SystemExit("The GTK4 library does not link ABI 6 of the core")
    if args.bindings_prefix is not None:
        check_public_bindings(args.bindings_prefix)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
