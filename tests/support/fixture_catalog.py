"""Load the fixture contract and verify bounded, immutable test artifacts."""

import hashlib
import json
import math
import re
import struct
from pathlib import Path

CATALOG = Path(__file__).resolve().parents[1] / "fixtures" / "catalog.json"
MAX_FIXTURE_BYTES = 128 * 1024 * 1024
PIXEL_LAYOUTS = {"RGBA8": ("B", 4), "RGBA16LE": ("H", 8), "RGBF32LE": ("f", 12),
                 "RGBAF32LE": ("f", 16)}
FORMATS = (
    "JPEG", "PNG", "TIFF", "WebP", "GIF", "BMP", "QOI", "TGA", "ICO", "ICNS",
    "Ultra HDR JPEG", "AVIF", "HEIF", "JPEG XL", "OpenEXR", "Radiance HDR", "PFM",
    "DDS", "KTX", "KTX2", "ASTC", "PBM", "PGM", "PPM", "PAM", "PCX", "XBM",
    "XPM", "WBMP", "Farbfeld", "JPEG 2000", "J2K", "PSD", "PSB", "SVG", "SVGZ",
    "Camera RAW",
)


def safe_path(root: Path, name: str) -> Path:
    """Reject absolute, escaping, symlinked and noncanonical fixture paths."""
    if not isinstance(name, str) or not name or "\\" in name:
        raise ValueError(f"Invalid fixture path: {name!r}")
    root = root.absolute()
    relative = Path(name)
    if relative.is_absolute() or any(part in ("", ".",
        "..") for part in name.split("/")):
        raise ValueError(f"Unsafe fixture path: {name}")
    path = root / relative
    if not path.resolve().is_relative_to(root.resolve()):
        raise ValueError(f"Fixture escapes root: {name}")
    for part in [path, *path.parents]:
        if part == root:
            break
        if part.is_symlink():
            raise ValueError(f"Symlink fixture path: {name}")
    return path


def digest(data: bytes) -> str:
    """Return the portable SHA-256 identity of fixture content."""
    return hashlib.sha256(data).hexdigest()


def read_verified(root: Path, artifact: dict) -> bytes:
    """Read a bounded fixture only when its exact size and digest match."""
    path = safe_path(root, artifact["path"])
    size = artifact["size"]
    if type(size) is not int or not 0 < size <= MAX_FIXTURE_BYTES:
        raise ValueError(f"Invalid artifact size: {path}")
    if not re.fullmatch(r"[0-9a-f]{64}", artifact["sha256"]):
        raise ValueError(f"Invalid artifact checksum: {path}")
    with path.open("rb") as stream:
        data = stream.read(size + 1)
    if len(data) != size or digest(data) != artifact["sha256"]:
        raise ValueError(f"Fixture content differs: {path}")
    return data


def is_unknown_raw_metadata(case: dict, field: str, value: object) -> bool:
    """Allow unknown source precision or orientation only for external RAW data."""
    return (value is None and field in {"bit_depth", "orientation"} and
            case["source"] == "external" and case["format"] == "Camera RAW")


def load_catalog(path: Path = CATALOG) -> dict:
    """Validate the catalog shape, unique IDs and explicit format coverage gaps."""
    catalog = json.loads(path.read_text(encoding="utf-8"))
    if catalog["version"] != 1 or catalog["formats"] != list(FORMATS):
        raise ValueError("Unexpected format inventory or schema version")
    ids = set()
    paths = set()
    covered = set()
    for case in catalog["cases"]:
        identity = case["id"]
        if not re.fullmatch(r"[a-z0-9]+(?:-[a-z0-9]+)*", identity) or identity in ids:
            raise ValueError(f"Invalid or duplicate fixture ID: {identity}")
        ids.add(identity)
        if case["format"] not in FORMATS or not case["variant"]:
            raise ValueError(f"Invalid format or variant: {identity}")
        covered.add(case["format"])
        image = case["image"]
        if image["path"] in paths:
            raise ValueError(f"Duplicate image path: {identity}")
        paths.add(image["path"])
        safe_path(path.parent, image["path"])
        expected = case["expected"]
        for field in ("width_px", "height_px", "bit_depth", "frame_count", "image_count"):
            if is_unknown_raw_metadata(case, field, expected[field]):
                continue
            if type(expected[field]) is not int or expected[field] <= 0:
                raise ValueError(f"Invalid {field}: {identity}")
        orientation = expected["orientation"]
        if (not is_unknown_raw_metadata(case, "orientation", orientation) and
                (type(orientation) is not int or not 1 <= orientation <= 8)):
            raise ValueError(f"Invalid orientation: {identity}")
        if type(expected["has_alpha"]) is not bool:
            raise ValueError(f"Invalid alpha contract: {identity}")
        if expected["dynamic_range"] not in ("SDR", "HDR"):
            raise ValueError(f"Invalid dynamic range: {identity}")
        if not expected["color_space"] or not expected["transfer"]:
            raise ValueError(f"Missing color interpretation: {identity}")
        if case["source"] == "generated":
            if not case["generator"]:
                raise ValueError(f"Missing generator provenance: {identity}")
        elif case["source"] == "external":
            for field in ("url", "revision", "license", "attribution", "license_url",
                          "review_note"):
                if not case["provenance"].get(field):
                    raise ValueError(
                        f"Missing external provenance: {identity}: {field}")
        else:
            raise ValueError(f"Unknown fixture source: {identity}")
        if "loop_count" in expected and (type(expected["loop_count"]) is not int or
                                         expected["loop_count"] < 0):
            raise ValueError(f"Invalid loop count: {identity}")
        if expected["image_count"] * expected["frame_count"] > 10000:
            raise ValueError(f"Fixture selection inventory exceeds test limit: {identity}")
        selections = set()
        for reference in case["references"]:
            selection = (reference["image_index"], reference["frame_index"])
            if selection in selections or not all(type(value) is int
                for value in selection):
                raise ValueError(f"Invalid duplicate selection: {identity}")
            selections.add(selection)
            if not (0 <= selection[0] < expected["image_count"] and
                    0 <= selection[1] < expected["frame_count"]):
                raise ValueError(f"Reference selection out of bounds: {identity}")
            if reference["layout"] not in PIXEL_LAYOUTS:
                raise ValueError(f"Unknown pixel layout: {identity}")
            stride = PIXEL_LAYOUTS[reference["layout"]][1]
            if reference["artifact"]["size"] != (
                reference["width_px"] * reference["height_px"] * stride
            ) or min(reference["width_px"], reference["height_px"]) <= 0:
                raise ValueError(f"Reference size mismatch: {identity}")
            for key in ("artifact", "srgb_reference"):
                if key not in reference:
                    continue
                name = reference[key]["path"]
                safe_path(path.parent, name)
                if name in paths:
                    raise ValueError(f"Duplicate artifact path: {name}")
                paths.add(name)
            if "srgb_reference" in reference and reference["srgb_reference"]["size"] != (
                    reference["width_px"] * reference["height_px"] * 4):
                raise ValueError(f"Incorrect transformed oracle size: {identity}")
            for field in ("max_error", "mean_error"):
                value = reference[field]
                if type(value) not in (int,
                    float) or not math.isfinite(value) or value < 0:
                    raise ValueError(f"Invalid tolerance: {identity}")
        counts = expected.get("frames_per_image", [expected["frame_count"]] *
                              expected["image_count"])
        if (len(counts) != expected["image_count"] or
                any(type(count) is not int or not 0 < count <= expected["frame_count"]
                    for count in counts) or max(counts) != expected["frame_count"]):
            raise ValueError(f"Invalid image/frame inventory: {identity}")
        required_selections = {(image, frame) for image, count in enumerate(counts)
                               for frame in range(count)}
        if selections != required_selections:
            raise ValueError(f"Missing pixel references for selections: {identity}")
        if expected["frame_count"] > 1:
            durations = expected["frame_durations_ms"]
            if len(durations) != expected["frame_count"] or any(
                type(value) is not int or value <= 0 for value in durations
            ):
                raise ValueError(f"Invalid frame timing: {identity}")
    gaps = catalog["missing_baselines"]
    if set(gaps) != set(FORMATS) - covered or not all(gaps.values()):
        raise ValueError("Format coverage gaps must be explicit and exact")
    pending = catalog["pending_requirements"]
    if not isinstance(pending, dict) or any(not key or not value
                                            for key, value in pending.items()):
        raise ValueError("Invalid pending requirement inventory")
    return catalog


def compare_pixels(actual: bytes, expected: bytes, layout: str,
                   max_error: float, mean_error: float, *,
                   channel_max_errors: list[float] | None = None) -> tuple[float, float]:
    """Compare canonical top-down pixels, rejecting clipping, NaNs and size changes."""
    code, stride = PIXEL_LAYOUTS[layout]
    if not actual or len(actual) != len(expected) or len(actual) % stride:
        raise ValueError("Pixel payload lengths do not match the canonical layout")
    if not all(math.isfinite(value) and value >= 0 for value in (max_error,
        mean_error)):
        raise ValueError("Invalid comparison tolerance")
    channels = stride // struct.calcsize(code)
    if channel_max_errors is not None and (len(channel_max_errors) != channels or
            any(type(value) not in (int, float) or not math.isfinite(value) or value < 0
                for value in channel_max_errors)):
        raise ValueError("Invalid channel comparison tolerances")
    # Large integer reference assets need not visit every equal sample.
    if code != "f" and actual == expected:
        return 0.0, 0.0
    largest = total = 0.0
    count = 0
    worst_index = 0
    for (left,), (right,) in zip(struct.iter_unpack("<" + code, actual),
                                struct.iter_unpack("<" + code, expected), strict=True):
        if not math.isfinite(left) or not math.isfinite(right):
            raise ValueError("Nonfinite reference or decoded sample")
        error = abs(left - right)
        if channel_max_errors is not None and error > channel_max_errors[count % channels]:
            raise ValueError(f"Pixel index {count // channels}, channel {count % channels}: "
                             f"error {error} exceeds {channel_max_errors[count % channels]}")
        if error > largest:
            largest = error
            worst_index = count
        total += error
        count += 1
    mean = total / count
    if largest > max_error or mean > mean_error:
        raise ValueError(f"Pixel difference max={largest:.6g}, mean={mean:.6g}; "
                         f"limits={max_error}, {mean_error}; "
                         f"pixel index={worst_index // channels}, "
                         f"channel={worst_index % channels}")
    return largest, mean


def verify_catalog(path: Path = CATALOG, *, require_all: bool = False) -> dict:
    """Verify all assets and optionally require complete coverage."""
    catalog = load_catalog(path)
    for case in catalog["cases"]:
        read_verified(path.parent, case["image"])
        for reference in case["references"]:
            data = read_verified(path.parent, reference["artifact"])
            compare_pixels(data, data, reference["layout"], 0, 0)
            if "srgb_reference" in reference:
                read_verified(path.parent, reference["srgb_reference"])
    if require_all:
        from fixture_qualification import require_coverage, verify_report
        from validate_encodings import validate

        try:
            sibling = path.parent / "sources.json"
            if sibling.is_file():
                require_coverage(path, sibling)
            else:
                require_coverage(path)
            verify_report(path, validate(path))
        except (OSError, ValueError, KeyError) as error:
            raise ValueError(f"Incomplete fixture coverage: {error}") from error
    return catalog


def verify_observation(root: Path, case: dict, metadata: dict, pixels: bytes,
                       image_index: int = 0, frame_index: int = 0, *, layout: str) -> None:
    """Check actual consumer metadata and one selected canonical pixel payload."""
    if metadata.get("format") != case["format"]:
        raise ValueError(f"{case['id']}: incorrect or missing detected format")
    matches = [reference for reference in case["references"]
               if (reference["image_index"], reference["frame_index"]) ==
               (image_index, frame_index)]
    if len(matches) != 1:
        raise ValueError(f"{case['id']}: no unique selected pixel oracle")
    reference = matches[0]
    contract = {**case["expected"], "width_px": reference["width_px"],
                "height_px": reference["height_px"], **reference.get("metadata", {})}
    for name, expected in contract.items():
        if is_unknown_raw_metadata(case, name, expected):
            continue
        if name not in metadata or metadata[name] != expected:
            raise ValueError(
                f"{case['id']}: {name}: {metadata.get(name)!r} != {expected!r}")
    if layout != reference["layout"]:
        raise ValueError(f"{case['id']}: incorrect observed pixel layout")
    compare_pixels(pixels, read_verified(root, reference["artifact"]),
        reference["layout"],
                   reference["max_error"], reference["mean_error"],
                   channel_max_errors=reference.get("channel_max_errors"))


def malformed_variants(data: bytes) -> dict[str, bytes]:
    """Produce bounded negative-input candidates without modifying frozen fixtures.

    Truncation at a file midpoint is not universally invalid (some formats
    tolerate partial input); later reader tests must define the expected result.
    """
    if not data:
        raise ValueError("Expected a valid source fixture")
    return {"empty": b"", "header-only": data[:min(4, len(data))],
            "truncated-middle": data[:len(data) // 2],
            "invalid-signature": b"\0" * min(16, len(data)) + data[16:]}
