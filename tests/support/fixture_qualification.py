"""Require explicit fixture coverage and freshly executed independent comparisons."""

import math
from pathlib import Path

from encoded_identity import REQUIRED_ENCODED_PROPERTIES, verify_required_variant
from fixture_catalog import (
    digest, is_unknown_raw_metadata, load_catalog, verify_catalog,
)
from reference_images import SOURCES, load_sources

# Required variants are independent of mutable progress descriptions in the catalog.
REQUIRED_CONTRACTS = {
    "jpeg-orientation-odd": ("JPEG", {"orientation": 6}),
    "png-sdr16": ("PNG", {"bit_depth": 16, "dynamic_range": "SDR"}),
    "png-pq16": ("PNG", {"bit_depth": 16, "dynamic_range": "HDR", "transfer": "PQ"}),
    "png-hlg16": ("PNG", {"bit_depth": 16, "dynamic_range": "HDR", "transfer": "HLG"}),
    "png-alpha16": ("PNG", {"bit_depth": 16, "has_alpha": True}),
    "avif-pq": ("AVIF", {"bit_depth": 10, "dynamic_range": "HDR", "transfer": "PQ",
                        "cicp": [9, 16, 9, 1]}),
    "avif-hlg": ("AVIF", {"bit_depth": 10, "dynamic_range": "HDR", "transfer": "HLG",
                         "cicp": [9, 18, 9, 1]}),
    "heif-hevc": ("HEIF", {"codec": "HEVC", "dynamic_range": "SDR"}),
    "heif-pq": ("HEIF", {"codec": "HEVC", "bit_depth": 10,
                          "dynamic_range": "HDR", "transfer": "PQ",
                          "cicp": [9, 16, 0, 1]}),
    "heif-hlg": ("HEIF", {"codec": "HEVC", "bit_depth": 10,
                           "dynamic_range": "HDR", "transfer": "HLG",
                           "cicp": [9, 18, 0, 1]}),
    "jxl-hdr": ("JPEG XL", {"dynamic_range": "HDR", "transfer": "linear"}),
    "exr-half": ("OpenEXR", {"bit_depth": 16, "dynamic_range": "HDR"}),
    "dds-float": ("DDS", {"bit_depth": 16, "dynamic_range": "HDR"}),
    "ktx-float": ("KTX", {"bit_depth": 16, "dynamic_range": "HDR"}),
    "ktx2-float": ("KTX2", {"bit_depth": 16, "dynamic_range": "HDR"}),
    "ultra-hdr-gain-map": ("Ultra HDR JPEG", {"dynamic_range": "HDR"}),
    "astc-hdr": ("ASTC", {"dynamic_range": "HDR"}),
    "astc-ldr": ("ASTC", {"dynamic_range": "SDR"}),
    "tiff-pages": ("TIFF", {"image_count": 3}),
    "raw-synthetic-dng": ("Camera RAW", {"bit_depth": 16}),
    "png-display-p3": ("PNG", {"color_space": "display-p3", "transfer": "embedded ICC"}),
    "png-adobe-rgb": ("PNG", {"color_space": "adobe-rgb", "transfer": "embedded ICC"}),
    "png-prophoto": ("PNG", {"color_space": "prophoto", "transfer": "embedded ICC"}),
    "gif-disposal": ("GIF", {"frame_count": 3, "loop_count": 2}),
    "ico-multiple": ("ICO", {"image_count": 2}),
    "icns-multiple": ("ICNS", {"image_count": 2}),
    "pbm-odd": ("PBM", {"width_px": 17, "height_px": 13}),
    "pgm-16": ("PGM", {"bit_depth": 16}),
    "ppm-16": ("PPM", {"bit_depth": 16}),
    "avif-animation": ("AVIF", {"frame_count": 3, "loop_count": 0}),
    "heif-collection": ("HEIF", {"image_count": 2}),
    "heif-hevc-collection": ("HEIF", {"codec": "HEVC", "image_count": 2}),
    "jxl-animation": ("JPEG XL", {"frame_count": 3, "loop_count": 0}),
    "psd-layered": ("PSD", {}), "psb-layered": ("PSB", {}),
    "dds-bc3-alpha": ("DDS", {"has_alpha": True}),
    "ktx-mipmaps": ("KTX", {"image_count": 2}),
    "ktx2-zlib": ("KTX2", {}),
    "astc-odd": ("ASTC", {"width_px": 17, "height_px": 13}),
    "png-interlaced": ("PNG", {"width_px": 17, "height_px": 13}),
}
REQUIRED_CASES = set(REQUIRED_CONTRACTS)
FLOAT_CASES = {"jxl-hdr", "exr-half", "dds-float", "ktx-float", "ktx2-float",
               "ultra-hdr-gain-map", "astc-hdr"}

# Generated source-pattern oracles cover the other categories at this milestone.
# Real camera data cannot be replaced by a synthetic DNG; an independent PNG
# corpus also exercises the reference import contract. Reader-specific external
# samples remain welcome but are not prerequisites to designing the viewer core.
REQUIRED_EXTERNAL = {"camera-raw", "png-conformance"}


def check_required_contract(case: dict) -> None:
    """Require the named viewing variant to carry its intended format and properties."""
    if case["id"] not in REQUIRED_CONTRACTS:
        return
    family, fields = REQUIRED_CONTRACTS[case["id"]]
    if case["format"] != family or any(case["expected"].get(key) != value
                                       for key, value in fields.items()):
        raise ValueError(f"Mandatory fixture contract differs: {case['id']}")
    if case["id"] in FLOAT_CASES and any(ref["layout"] not in {"RGBF32LE", "RGBAF32LE"}
                                        for ref in case["references"]):
        raise ValueError(f"Mandatory floating-point fixture differs: {case['id']}")
    if fields.get("transfer") == "embedded ICC" and not case["expected"].get("icc_sha256"):
        raise ValueError(f"Mandatory ICC profile missing: {case['id']}")


def require_coverage(path: Path, sources: Path = SOURCES) -> None:
    """Require actual cases and approved external coverage, not descriptive flags."""
    catalog = verify_catalog(path)
    ids = {case["id"] for case in catalog["cases"]}
    missing = REQUIRED_CASES - ids
    approved = {item["id"]: item for item in load_sources(sources)["approved"]}
    categories = set()
    raw_types = set()
    integrated = set()
    for case in catalog["cases"]:
        check_required_contract(case)
        verify_required_variant(path.parent / case["image"]["path"], case)
        item = approved.get(case["id"])
        if case["source"] != "external":
            if item is not None:
                raise ValueError(f"Approved asset must be external: {case['id']}")
            continue
        if item is None or item["format"] != case["format"]:
            raise ValueError(f"External case lacks a matching approval: {case['id']}")
        # verify_catalog has already checked the bytes against the catalog record.
        # Bind that verified record to the approved location, hash and size policy.
        artifact = item["artifact"]
        image = case["image"]
        if (image["path"] != artifact["path"] or image["sha256"] != artifact["sha256"] or
                ("size" in artifact and image["size"] != artifact["size"]) or
                ("max_size" in artifact and image["size"] > artifact["max_size"])):
            raise ValueError(f"Approved image differs: {case['id']}")
        for key in ("url", "revision", "license", "attribution", "license_url",
                    "review_note"):
            if case["provenance"].get(key) != item[key]:
                raise ValueError(f"External provenance differs: {case['id']}: {key}")
        for key in ("provenance_url", "checksum_url"):
            if key in item and case["provenance"].get(key) != item[key]:
                raise ValueError(f"External provenance differs: {case['id']}: {key}")
        if "references" in item and (case["expected"] != item["expected"] or
                                     case["references"] != item["references"]):
            raise ValueError(f"Approved pixel contract differs: {case['id']}")
        category_formats = {"camera-raw": {"Camera RAW"},
                            "hdr-photo": {"AVIF", "HEIF", "JPEG XL", "OpenEXR", "TIFF",
                                          "Ultra HDR JPEG", "Radiance HDR", "PNG"},
                            "ultra-hdr-phone": {"Ultra HDR JPEG"}, "hevc-photo": {"HEIF"},
                            "png-conformance": {"PNG"}, "jxl-conformance": {"JPEG XL"},
                            "exr-reference": {"OpenEXR"},
                            "texture-reference": {"DDS", "KTX", "KTX2", "ASTC"},
                            "layered-psd": {"PSD"}, "layered-psb": {"PSB"}}
        for category in item.get("coverage", []):
            if category not in category_formats or case["format"] not in category_formats[category]:
                raise ValueError(f"Incorrect external coverage category: {case['id']}: {category}")
            if category == "hdr-photo" and case["expected"]["dynamic_range"] != "HDR":
                raise ValueError(f"External HDR coverage is not HDR: {case['id']}")
            categories.add(category)
        if case["format"] == "Camera RAW":
            for key in ("make", "model", "raw_format"):
                if not item.get(key) or case["provenance"].get(key) != item[key]:
                    raise ValueError(f"Missing or inconsistent camera provenance: {case['id']}")
            raw_types.add(item["raw_format"])
        integrated.add(case["id"])
    missing_approved = set(approved) - integrated
    missing_categories = REQUIRED_EXTERNAL - categories
    missing_raw = {"CR2", "CR3", "NEF", "ARW", "RAF", "RW2", "ORF", "DNG"} - raw_types
    if (missing or missing_categories or missing_raw or missing_approved or
            catalog["missing_baselines"]):
        raise ValueError(f"Missing cases={sorted(missing)}; "
                         f"external categories={sorted(missing_categories)}; "
                         f"RAW families={sorted(missing_raw)}; "
                         f"approved assets not integrated={sorted(missing_approved)}; "
                         f"baselines={catalog['missing_baselines']}")


def verify_report(path: Path, report: dict) -> None:
    """Match all selection results, byte identities and tolerances to the catalog."""
    catalog = load_catalog(path)
    if report.get("version") != 1 or report.get("catalog_sha256") != digest(path.read_bytes()):
        raise ValueError("Validation report does not match the catalog")
    expected = {(case["id"], ref["image_index"], ref["frame_index"]): (case, ref)
                for case in catalog["cases"] for ref in case["references"]}
    seen = set()
    for result in report["results"]:
        key = (result["id"], result["image_index"], result["frame_index"])
        if key not in expected or key in seen:
            raise ValueError(f"Unexpected or duplicate comparison: {key}")
        seen.add(key)
        case, ref = expected[key]
        if (result.get("status") != "passed" or
                result.get("image_sha256") != case["image"]["sha256"] or
                result.get("reference_sha256") != ref["artifact"]["sha256"] or
                result.get("layout") != ref["layout"] or
                not result.get("decoder", {}).get("name") or
                not result.get("decoder", {}).get("version")):
            raise ValueError(f"Missing or invalid comparison evidence: {key}")
        if not isinstance(result.get("actual_sha256"), str) or len(result["actual_sha256"]) != 64:
            raise ValueError(f"Missing decoded byte identity: {key}")
        if ref["max_error"] == 0 and result["actual_sha256"] != ref["artifact"]["sha256"]:
            raise ValueError(f"Exact comparison bytes differ: {key}")
        metadata = result.get("metadata", {})
        if metadata.get("format") != case["format"]:
            raise ValueError(f"Missing encoded format evidence: {key}")
        for field, value in REQUIRED_ENCODED_PROPERTIES.get(case["id"], {}).items():
            if metadata.get(field) != value:
                raise ValueError(f"Missing encoded variant evidence: {key}: {field}")
        mandatory = {"cicp", "icc_sha256", "codec", "loop_count"}
        if case["format"] in {"PNG", "JPEG", "TIFF", "AVIF", "HEIF"}:
            mandatory.add("bit_depth")
        if case["format"] in {"PNG", "JPEG", "TIFF", "AVIF"}:
            mandatory.add("orientation")
        if case["format"] in {"PNG", "JPEG", "TIFF", "AVIF", "WebP", "GIF", "QOI",
                              "TGA", "ICO", "ICNS", "BMP", "PCX", "XPM", "XBM", "HEIF"}:
            mandatory.add("has_alpha")
        if case["format"] in {"TIFF", "HEIF"}:
            mandatory.add("image_count")
        if case["expected"]["transfer"] in {"PQ", "HLG"} and case["format"] in {
                "PNG", "AVIF", "HEIF"}:
            mandatory.update(("transfer", "dynamic_range"))
        if case["id"] == "dds-float":
            mandatory.update(("bit_depth", "has_alpha"))
        for field in mandatory:
            if (field in case["expected"] and
                    not is_unknown_raw_metadata(
                        case, field, case["expected"][field]) and
                    metadata.get(field) != case["expected"][field]):
                raise ValueError(f"Missing encoded metadata evidence: {key}: {field}")
        if "srgb_reference" in ref and metadata.get("srgb_comparison", {}).get(
                "reference_sha256") != ref["srgb_reference"]["sha256"]:
            raise ValueError(f"Missing color conversion evidence: {key}")
        for field in ("max_error", "mean_error"):
            value = result.get(field)
            if (type(value) not in (float, int) or not math.isfinite(value) or
                    not 0 <= value <= ref[field]):
                raise ValueError(f"Invalid comparison error: {key}: {field}")
    if seen != expected.keys():
        raise ValueError(f"Missing comparison results: {sorted(expected.keys() - seen)}")
