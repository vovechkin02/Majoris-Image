"""Compare frozen fixtures using independent development-time image decoders."""

import argparse
import importlib.metadata
import io
import json
import os
import platform
import re
import struct
import subprocess
import tempfile
import zlib
from pathlib import Path

from encoded_identity import verify_format, verify_required_variant
from fixture_catalog import (
    CATALOG, compare_pixels, digest, is_unknown_raw_metadata, read_verified,
    verify_catalog,
)
from raw_fixture import develop_dng
from texture_references import decode_dds_half, decode_gain_map, decode_texture

MAGICK = {"PSD", "PSB", "PAM", "WBMP", "SVG", "SVGZ", "Farbfeld"}
FLOAT_FORMATS = {"OpenEXR", "Radiance HDR", "PFM"}


def execute(command: list[str]) -> bytes:
    """Return bounded trusted-fixture decoder output and reject tool failure."""
    result = subprocess.run(command, capture_output=True, timeout=45, check=False)
    if result.returncode:
        raise ValueError(
            f"Decoder failed: {command}: {result.stderr.decode(errors='replace')}")
    return result.stdout


def check_gain_map(path: Path) -> None:
    """Validate the two JPEGs, MPF offsets and XMP without claiming HDR decoding."""
    from PIL import Image

    data = path.read_bytes()
    with Image.open(path) as base:
        index = base._getmp()  # Pillow's parsed MPF index, not an application decoder.
        entries = index[0xb002]
        offset = base.info["mpoffset"] + entries[1]["DataOffset"]
        if (len(entries) != 2 or offset != entries[0]["Size"] or
                offset + entries[1]["Size"] != len(data) or base.size != (32, 32) or
                base.getpixel((0, 0)) != (192, 192, 192) or
                b'Item:Semantic="GainMap"' not in base.info["xmp"]):
            raise ValueError("Invalid primary Ultra HDR fixture or MPF offsets")
        with Image.open(io.BytesIO(data[offset:])) as gain:
            if (gain.size != (8, 8) or gain.getextrema() != (255, 255) or
                    b'hdrgm:GainMapMax="2"' not in gain.info["xmp"]):
                raise ValueError("Invalid secondary gain map")


def pillow_pixels(path: Path, case: dict, reference: dict) -> bytes:
    """Decode a selected frame/page and verify applicable dimensions and timing."""
    from PIL import Image, ImageOps

    with Image.open(path) as image:
        expected = case["expected"]
        if case["format"] in {"ICO", "ICNS"} and expected["image_count"] > 1:
            size = (reference["width_px"], reference["height_px"])
            if case["format"] == "ICO":
                if len(image.ico.sizes()) != expected["image_count"]:
                    raise ValueError("Unexpected ICO representation count")
                return image.ico.getimage(size).convert("RGBA").tobytes()
            sizes = image.info["sizes"]
            if len(sizes) != expected["image_count"]:
                raise ValueError("Unexpected ICNS representation count")
            matches = [item for item in sizes if item[:2] == size and item[2] == 1]
            if len(matches) != 1:
                raise ValueError("ICNS representation not found")
            return image.icns.getimage(matches[0]).convert("RGBA").tobytes()
        if getattr(image, "n_frames", 1) != max(expected["image_count"],
                                                expected["frame_count"]):
            raise ValueError("Unexpected frame or image count")
        image.seek(max(reference["frame_index"], reference["image_index"]))
        converted = ImageOps.exif_transpose(image).convert("RGBA")
        if converted.size != (reference["width_px"], reference["height_px"]):
            raise ValueError("Unexpected decoded dimensions")
        if ("loop_count" in expected and case["format"] != "AVIF" and
                image.info.get("loop") != expected["loop_count"]):
            raise ValueError("Unexpected animation loop count")
        if expected["frame_count"] > 1:
            duration = expected["frame_durations_ms"][reference["frame_index"]]
            if image.info.get("duration") != duration:
                raise ValueError(
                    f"Unexpected frame duration: {image.info.get('duration')}")
        return converted.tobytes()


def decode_reference(path: Path, case: dict, reference: dict) -> bytes:
    """Select an independent decoder suited to the fixture's canonical layout."""
    fmt = case["format"]
    if fmt in {"KTX", "KTX2", "ASTC"}:
        return decode_texture(path, case, reference)
    if fmt == "Ultra HDR JPEG":
        return decode_gain_map(path, reference)
    if fmt in FLOAT_FORMATS or (fmt in {"PNG", "PGM", "PPM"} and
                               reference["layout"] == "RGBA16LE"):
        os.environ["OPENCV_IO_ENABLE_OPENEXR"] = "1"
        import cv2
        import numpy as np

        image = cv2.imread(str(path), cv2.IMREAD_UNCHANGED)
        if image is None or image.shape[:2] != (reference["height_px"],
                                               reference["width_px"]):
            raise ValueError("Unexpected OpenCV output geometry")
        if image.ndim == 2:
            image = np.repeat(image[:, :, None], 3, axis=2)
        rgb = image[:, :, [2, 1, 0]]
        if reference["layout"] == "RGBA16LE":
            if image.dtype != np.uint16:
                raise ValueError("High-precision source was reduced")
            alpha = (image[:, :, 3:4] if image.shape[2] == 4 else
                     np.full((*rgb.shape[:2], 1), 65535, dtype=np.uint16))
            return np.concatenate((rgb, alpha), axis=2).astype("<u2").tobytes()
        if image.dtype != np.float32:
            raise ValueError("HDR source was reduced")
        return rgb.astype("<f4").tobytes()
    if fmt == "TIFF" and reference["layout"] != "RGBA8":
        import tifffile

        image = tifffile.imread(path)
        channels = 3 if reference["layout"] == "RGBF32LE" else 4
        dtype = "<f4" if reference["layout"] == "RGBF32LE" else "<u2"
        if (image.shape != (reference["height_px"], reference["width_px"], channels)
                or image.dtype.kind != dtype[1] or image.dtype.itemsize != int(dtype[2])):
            raise ValueError("Unexpected TIFF geometry or precision")
        return image.astype(dtype).tobytes()
    if fmt == "DDS" and reference["layout"] == "RGBAF32LE":
        return decode_dds_half(path, reference)
    if fmt == "AVIF" and reference["layout"] == "RGBA16LE":
        import numpy as np

        raw = execute(["ffmpeg", "-v", "error", "-i", str(path), "-frames:v", "1",
                       "-vf", "scale=in_range=full:out_range=full", "-f", "rawvideo",
                       "-pix_fmt", "rgba64le", "-"])
        values = np.frombuffer(raw, dtype="<u2").reshape(-1, 4)
        # swscale expands full-range 10-bit codes by bit shifting, not replication.
        values = values.copy()
        rgb = values[:, :3].astype(np.uint32)
        values[:, :3] = np.minimum(65535, np.rint(rgb * 65535 / 65472)).astype("<u2")
        return values.tobytes()
    if fmt in MAGICK:
        depth = "16" if reference["layout"] == "RGBA16LE" else "8"
        return execute(["magick", str(path) + "[0]", "-endian", "LSB", "-depth", depth,
                        "rgba:-"])
    if fmt == "JPEG XL" and case["expected"]["frame_count"] > 1:
        with tempfile.TemporaryDirectory(prefix="jxl-animation-") as directory:
            output = Path(directory) / "decoded.apng"
            execute(["djxl", str(path), str(output)])
            return pillow_pixels(output, case, reference)
    if fmt == "JPEG XL":
        layout = {"RGBA8": "rgba", "RGBA16LE": "rgba64le", "RGBF32LE": "rgbf32le",
                  "RGBAF32LE": "rgbaf32le"}[reference["layout"]]
        return execute(["ffmpeg", "-v", "error", "-i", str(path), "-f", "rawvideo",
                        "-pix_fmt", layout, "-frames:v", "1", "-"])
    if fmt == "HEIF":
        from PIL import Image

        with tempfile.TemporaryDirectory(prefix="heif-reference-") as directory:
            output = Path(directory) / "decoded.png"
            execute(["heif-dec", str(path), str(output)])
            count = case["expected"]["image_count"]
            if count > 1:
                outputs = sorted(Path(directory).glob("decoded-*.png"))
                if len(outputs) != count:
                    raise ValueError("Unexpected HEIF image count")
                output = Path(directory) / f"decoded-{reference['image_index'] + 1}.png"
            if reference["layout"] == "RGBA16LE":
                import cv2
                import numpy as np

                image = cv2.imread(str(output), cv2.IMREAD_UNCHANGED)
                if (image is None or image.dtype != np.uint16 or image.shape[:2] !=
                        (reference["height_px"], reference["width_px"])):
                    raise ValueError("HEIF reference lost precision or geometry")
                rgb = image[:, :, [2, 1, 0]]
                alpha = (image[:, :, 3:4] if image.shape[2] == 4 else
                         np.full((*rgb.shape[:2], 1), 65535, dtype=np.uint16))
                return np.concatenate((rgb, alpha), axis=2).astype("<u2").tobytes()
            with Image.open(output) as image:
                if image.size != (reference["width_px"], reference["height_px"]):
                    raise ValueError("Unexpected HEIF geometry")
                return image.convert("RGBA").tobytes()
    if fmt == "Camera RAW":
        depth = 16 if reference["layout"] == "RGBA16LE" else 8
        return develop_dng(path, size=(reference["width_px"], reference["height_px"]),
                           depth=depth)
    return pillow_pixels(path, case, reference)


def png_metadata(path: Path) -> dict:
    """Inspect bounded PNG chunk metadata independently of the fixture generator."""
    data = path.read_bytes()
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        raise ValueError("Invalid PNG signature")
    position = 8
    observed = {}
    while position + 12 <= len(data):
        size, kind = struct.unpack_from(">I4s", data, position)
        end = position + 12 + size
        if end > len(data):
            raise ValueError("Truncated PNG chunk")
        payload = data[position + 8:end - 4]
        if zlib.crc32(kind + payload) != struct.unpack_from(">I", data, end - 4)[0]:
            raise ValueError("Incorrect PNG chunk CRC")
        if kind == b"IHDR":
            width, height, depth, color = struct.unpack_from(">2I2B", payload)
            observed.update(width_px=width, height_px=height, bit_depth=depth,
                            color_type=color)
        elif kind == b"tRNS":
            observed["transparency"] = True
        elif kind == b"cICP":
            if len(payload) != 4:
                raise ValueError("Invalid PNG cICP length")
            observed["cicp"] = list(payload)
        elif kind == b"sRGB":
            observed["srgb"] = True
        elif kind == b"gAMA":
            if len(payload) != 4:
                raise ValueError("Invalid PNG gamma length")
            observed["gamma"] = struct.unpack(">I", payload)[0]
        if kind == b"IEND":
            if end != len(data):
                raise ValueError("Unexpected bytes following IEND")
            return observed
        position = end
    raise ValueError("Missing PNG IEND")


def verify_encoded_metadata(path: Path, case: dict, reference: dict, root: Path) -> dict:
    """Verify essential encoded metadata and transformed numerical oracles when present."""
    expected = case["expected"]
    result = {"format": verify_format(path, case["format"])}
    result.update(verify_required_variant(path, case))
    fmt = case["format"]
    if fmt == "PNG":
        observed = png_metadata(path)
        for field in ("width_px", "height_px"):
            if observed[field] != expected[field]:
                raise ValueError(f"PNG {field} differs")
        if observed["bit_depth"] != expected["bit_depth"]:
            raise ValueError("PNG bit depth differs")
        result["bit_depth"] = observed["bit_depth"]
        result["has_alpha"] = observed["color_type"] in (4, 6) or observed.get(
            "transparency", False)
        if observed.get("cicp", [0, 0])[1] in (16, 18):
            result["transfer"] = "PQ" if observed["cicp"][1] == 16 else "HLG"
            result["dynamic_range"] = "HDR"
        if observed.get("gamma") == 100000 and not observed.get("srgb"):
            result["transfer"] = "linear"
        if expected["transfer"] == "linear" and result.get("transfer") != "linear":
            raise ValueError("PNG linear transfer metadata differs")
        if expected["transfer"] in {"PQ", "HLG"}:
            required = [9, 16 if expected["transfer"] == "PQ" else 18, 0, 1]
            if observed.get("cicp") != required:
                raise ValueError("PNG HDR color metadata differs")
            result["cicp"] = required
        if case["id"] == "png-sdr16" and (not observed.get("srgb") or "cicp" in observed):
            raise ValueError("SDR high-precision classification metadata differs")
    if fmt in {"JPEG", "PNG", "WebP", "GIF", "QOI", "TGA", "AVIF", "ICO",
               "ICNS", "BMP", "PCX", "XPM", "XBM"}:
        from PIL import Image

        with Image.open(path) as image:
            result["orientation"] = image.getexif().get(274, 1)
            if fmt in {"JPEG", "WebP", "GIF", "QOI", "TGA", "AVIF", "ICO", "ICNS",
                       "BMP", "PCX", "XPM", "XBM"}:
                result["has_alpha"] = image.has_transparency_data
            if fmt == "JPEG":
                result["bit_depth"] = image.bits
            if expected["frame_count"] > 1:
                result["frame_count"] = image.n_frames
            if "loop_count" in expected and fmt != "AVIF":
                result["loop_count"] = image.info.get("loop")
    if fmt == "TIFF":
        import tifffile

        with tifffile.TiffFile(path) as image:
            page = image.pages[reference["image_index"]]
            result["orientation"] = int(page.tags[274].value) if 274 in page.tags else 1
            result["bit_depth"] = page.bitspersample
            result["has_alpha"] = any(value in (1, 2) for value in page.extrasamples)
            result["image_count"] = len(image.pages)
    if fmt == "AVIF":
        # The current fixtures have uniform channel precision in their pixi property.
        data = path.read_bytes()
        offset = data.find(b"pixi")
        if offset < 4 or offset + 9 > len(data):
            raise ValueError("Missing pixel information property")
        size = struct.unpack_from(">I", data, offset - 4)[0]
        count = data[offset + 8]
        depths = data[offset + 9:offset + 9 + count]
        if size != 13 + count or not depths or len(depths) != count or len(set(depths)) != 1:
            raise ValueError("Unexpected pixel information property")
        result["bit_depth"] = depths[0]
    if fmt == "HEIF":
        # Use the existing libheif inspection tool for selectable image metadata.
        info = execute(["heif-info", str(path)]).decode(errors="replace")
        images = re.split(r"(?m)^image: ", info)[1:]
        if len(images) != expected["image_count"]:
            raise ValueError("Unexpected HEIF image count")
        primary = images[reference["image_index"]]
        size_match = re.match(r"(\d+)x(\d+)", primary)
        depth_match = re.search(r"bit depth:\s*(\d+)", primary)
        alpha_match = re.search(r"alpha channel:\s*(yes|no)", primary)
        if not size_match or not depth_match or not alpha_match:
            raise ValueError("HEIF image metadata unavailable")
        if tuple(map(int, size_match.groups())) != (reference["width_px"],
                                                   reference["height_px"]):
            raise ValueError("Unexpected HEIF source dimensions")
        result.update(image_count=len(images), bit_depth=int(depth_match[1]),
                      has_alpha=alpha_match[1] == "yes")
    if fmt == "HEIF" and "codec" in expected:
        data = path.read_bytes()
        # HEVC configuration must be present in the actual encoded item properties.
        offset = data.find(b"hvcC")
        if offset < 4 or offset + 5 > len(data) or data[offset + 4] != 1:
            raise ValueError("Missing HEVC decoder configuration")
        result["codec"] = "HEVC"
    if fmt == "AVIF" and "loop_count" in expected:
        # Pillow does not expose AVIF repetition metadata. Use libavif's CLI.
        info = execute(["avifdec", "--info", str(path)]).decode(errors="replace")
        match = re.search(r"Repeat Count\s*:\s*(Infinite|[0-9]+)", info)
        if not match:
            raise ValueError("AVIF repetition count unavailable")
        result["loop_count"] = 0 if match[1] == "Infinite" else int(match[1]) + 1
    if fmt == "JPEG XL" and "loop_count" in expected:
        from PIL import Image

        with tempfile.TemporaryDirectory(prefix="jxl-metadata-") as directory:
            output = Path(directory) / "decoded.apng"
            execute(["djxl", str(path), str(output)])
            with Image.open(output) as image:
                result["loop_count"] = image.info.get("loop")
                result["frame_count"] = image.n_frames
    if fmt == "DDS" and reference["layout"] == "RGBAF32LE":
        # The strict fixture reader verifies the exact DXGI representation.
        decode_dds_half(path, reference)
        result.update(bit_depth=16, has_alpha=True)
    if case["format"] in {"AVIF", "HEIF"} and "cicp" in expected:
        # The trusted fixture uses one primary nclx profile. Parse its exact values.
        data = path.read_bytes()
        needle = b"colrnclx"
        offset = data.find(needle)
        if offset < 0 or offset + 15 > len(data):
            raise ValueError("Missing nclx color property")
        primaries, transfer, matrix, flags = struct.unpack_from(">3HB", data, offset + 8)
        result["cicp"] = [primaries, transfer, matrix, flags >> 7]
        if transfer in (16, 18):
            result["transfer"] = "PQ" if transfer == 16 else "HLG"
            result["dynamic_range"] = "HDR"
        if result["cicp"] != expected["cicp"]:
            raise ValueError("Container CICP differs")
    if case["format"] == "JPEG XL" and expected["dynamic_range"] == "HDR":
        streams = json.loads(execute(["ffprobe", "-v", "error", "-show_streams", "-of",
                                      "json", str(path)]))["streams"]
        if streams[0].get("color_transfer") != "linear" or not streams[0].get(
                "pix_fmt", "").endswith("f32le"):
            raise ValueError("JPEG XL linear HDR metadata or precision differs")
        result["transfer"] = "linear"
    if "icc_sha256" in expected or "srgb_reference" in reference:
        from PIL import Image
        from color_fixtures import convert_to_srgb

        with Image.open(path) as image:
            profile = image.info.get("icc_profile")
            if not profile or digest(profile) != expected["icc_sha256"]:
                raise ValueError("Embedded ICC profile differs")
            result["icc_sha256"] = digest(profile)
            if "srgb_reference" in reference:
                converted = convert_to_srgb(image, profile).convert("RGBA").tobytes()
                oracle = read_verified(root, reference["srgb_reference"])
                maximum, mean = compare_pixels(converted, oracle, "RGBA8", 1, 0.25)
                result["srgb_comparison"] = {"max_error": maximum, "mean_error": mean,
                                             "reference_sha256": digest(oracle)}
    for field in ("orientation", "bit_depth", "has_alpha", "image_count", "frame_count",
                  "loop_count", "transfer", "dynamic_range"):
        if (field in result and
                not is_unknown_raw_metadata(case, field, expected[field]) and
                result[field] != expected[field]):
            raise ValueError(f"{fmt} {field}: {result[field]!r} != {expected[field]!r}")
    return result


def tool_identity(case: dict, reference: dict) -> dict:
    """Identify the actual external decoder route and available package version."""
    fmt = case["format"]
    if fmt == "JPEG XL" and case["expected"]["frame_count"] > 1:
        tool = "djxl"
    elif fmt == "DDS" and reference["layout"] == "RGBAF32LE":
        return {"name": "Python struct (RGBA16F fixture)", "version": platform.python_version()}
    elif fmt in {"KTX", "KTX2", "ASTC", "Ultra HDR JPEG", "JPEG XL", "HEIF"} or (
            fmt == "AVIF" and reference["layout"] == "RGBA16LE"):
        tool = {"KTX": "ktx", "KTX2": "ktx", "ASTC": "astcenc",
                "Ultra HDR JPEG": "ultrahdr_app", "JPEG XL": "ffmpeg",
                "HEIF": "heif-dec", "AVIF": "ffmpeg"}[fmt]
    elif fmt in MAGICK:
        tool = "magick"
    elif fmt in FLOAT_FORMATS or (fmt in {"PNG", "PGM", "PPM"} and
                                reference["layout"] == "RGBA16LE"):
        import cv2
        return {"name": "OpenCV", "version": cv2.__version__}
    elif fmt == "TIFF" and reference["layout"] != "RGBA8":
        import tifffile
        return {"name": "tifffile", "version": tifffile.__version__}
    elif fmt == "Camera RAW":
        from raw_fixture import libraw_version
        return {"name": "LibRaw", "version": libraw_version()}
    else:
        return {"name": "Pillow", "version": importlib.metadata.version("Pillow")}
    try:
        flag = "-version" if tool == "ffmpeg" else "--version"
        result = subprocess.run([tool, flag], capture_output=True,
                                timeout=10, check=False)
        lines = (result.stdout + result.stderr).decode(errors="replace").splitlines()
        version = lines[0][:200] if lines and result.returncode == 0 else "not reported"
    except (OSError, subprocess.TimeoutExpired):
        version = "not reported"
    return {"name": tool, "version": version}


def validate(path: Path) -> dict:
    """Run every selection; report actual comparison results without bypasses."""
    path = path.resolve()
    catalog = verify_catalog(path)
    results = []
    for case in catalog["cases"]:
        image_path = path.parent / case["image"]["path"]
        for reference in case["references"]:
            entry = {"id": case["id"], "image_sha256": case["image"]["sha256"],
                     "reference_sha256": reference["artifact"]["sha256"],
                     "image_index": reference["image_index"],
                     "frame_index": reference["frame_index"], "status": "failed"}
            try:
                entry["decoder"] = tool_identity(case, reference)
                verify_format(image_path, case["format"])
                actual = decode_reference(image_path, case, reference)
                expected = read_verified(path.parent, reference["artifact"])
                maximum, mean = compare_pixels(actual, expected, reference["layout"],
                                               reference["max_error"], reference["mean_error"],
                                               channel_max_errors=reference.get(
                                                   "channel_max_errors"))
                entry["metadata"] = verify_encoded_metadata(image_path, case, reference,
                                                           path.parent)
                entry.update(status="passed", max_error=maximum, mean_error=mean,
                             layout=reference["layout"], actual_sha256=digest(actual))
            except (OSError, ValueError, ImportError, KeyError, struct.error,
                    subprocess.TimeoutExpired) as error:
                entry["error"] = str(error)
            results.append(entry)
            print(f"{entry['status'].upper()}: {case['id']} "
                  f"[{entry['image_index']},{entry['frame_index']}] "
                  f"{entry.get('error', '')}", flush=True)
    return {"version": 1, "catalog_sha256": digest(path.read_bytes()),
            "platform": platform.platform(), "results": results}


def main() -> int:
    """Write a fresh machine-readable report and reject incomplete comparisons."""
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--catalog", type=Path, default=CATALOG)
    parser.add_argument("--report", type=Path)
    from reference_images import SOURCES
    parser.add_argument("--manifest", type=Path, default=None,
                        help="Approved source manifest (defaults to catalog sibling or project)")
    parser.add_argument("--require-all", action="store_true")
    args = parser.parse_args()
    args.manifest = args.manifest or (args.catalog.parent / "sources.json"
                                     if (args.catalog.parent / "sources.json").is_file()
                                     else SOURCES)
    report = validate(args.catalog)
    if args.report:
        args.report.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    failed = sum(entry["status"] != "passed" for entry in report["results"])
    print(f"Independent selection comparisons: {len(report['results']) - failed} passed, "
          f"{failed} failed")
    if args.require_all and not failed:
        from fixture_qualification import require_coverage, verify_report
        try:
            require_coverage(args.catalog, args.manifest)
            verify_report(args.catalog, report)
        except (OSError, ValueError, KeyError) as error:
            print(f"Incomplete fixture coverage: {error}")
            return 1
    return int(bool(failed))


if __name__ == "__main__":
    raise SystemExit(main())
