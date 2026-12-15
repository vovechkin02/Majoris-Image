"""Independent Khronos, Arm and Ultra HDR command-line reference decoders."""

import os
import struct
import subprocess
import tempfile
from pathlib import Path


def execute(command: list[str], *, cwd: Path | None = None) -> bytes:
    """Run an independent tool with bounded time and diagnostic output."""
    result = subprocess.run(command, cwd=cwd, capture_output=True, timeout=90,
                            check=False)
    if result.returncode:
        raise ValueError(f"Decoder failed: {command}: {result.stderr.decode(errors='replace')}")
    return result.stdout


def read_float_image(path: Path, reference: dict) -> bytes:
    """Read an EXR result preserving float channels and verifying geometry."""
    os.environ["OPENCV_IO_ENABLE_OPENEXR"] = "1"
    import cv2
    import numpy as np

    image = cv2.imread(str(path), cv2.IMREAD_UNCHANGED)
    channels = 4 if reference["layout"] == "RGBAF32LE" else 3
    if (image is None or image.dtype != np.float32 or image.shape !=
            (reference["height_px"], reference["width_px"], channels)):
        raise ValueError("Unexpected floating-point decoder geometry or layout")
    return image[:, :, [2, 1, 0, 3][:channels]].astype("<f4").tobytes()


def decode_texture(path: Path, case: dict, reference: dict) -> bytes:
    """Decode one KTX or ASTC selection through the independent upstream tool."""
    from PIL import Image
    import numpy as np

    path = path.resolve()
    with tempfile.TemporaryDirectory(prefix="texture-reference-") as directory:
        work = Path(directory)
        floating = reference["layout"] in ("RGBF32LE", "RGBAF32LE")
        output = work / ("decoded.exr" if floating else "decoded.png")
        if case["format"] == "ASTC":
            execute(["astcenc", "-dh" if floating else "-dl", str(path),
                     str(output)], cwd=work)
        else:
            if case["format"] == "KTX":
                converted = work / "converted.ktx2"
                execute(["ktx2ktx2", "-o", str(converted), str(path)], cwd=work)
                path = converted
            execute(["ktx", "validate", str(path)], cwd=work)
            selection = reference.get("texture_selection", {})
            options = [part for key, value in selection.items()
                       for part in ("--" + key, str(value))]
            if floating:
                # Raw extraction avoids color-space transformations by EXR export.
                raw = work / "decoded.raw"
                execute(["ktx", "extract", "--raw", *options, str(path), str(raw)],
                        cwd=work)
                dtype = "<f2" if case["expected"]["bit_depth"] == 16 else "<f4"
                data = np.frombuffer(raw.read_bytes(), dtype=dtype)
                channels = 4 if reference["layout"] == "RGBAF32LE" else 3
                if data.size != reference["width_px"] * reference["height_px"] * channels:
                    raise ValueError("Unexpected extracted texture dimensions")
                return data.astype("<f4").tobytes()
            execute(["ktx", "extract", *options, str(path), str(output)], cwd=work)
        if floating:
            return read_float_image(output, reference)
        with Image.open(output) as image:
            if image.size != (reference["width_px"], reference["height_px"]):
                raise ValueError("Unexpected texture geometry")
            return image.convert("RGBA").tobytes()


def decode_gain_map(path: Path, reference: dict) -> bytes:
    """Reconstruct full-headroom linear HDR through libultrahdr's CLI."""
    import numpy as np

    with tempfile.TemporaryDirectory(prefix="gain-reference-") as directory:
        work = Path(directory)
        output = work / "decoded.raw"
        execute(["ultrahdr_app", "-m", "1", "-j", str(path.resolve()), "-o", "0",
                 "-O", "4", "-z", str(output)], cwd=work)
        data = np.frombuffer(output.read_bytes(), dtype="<f2")
        count = reference["width_px"] * reference["height_px"]
        if data.size != count * 4:
            raise ValueError("Unexpected Ultra HDR half-float output size")
        rgba = data.reshape(-1, 4)
        if not np.all(rgba[:, 3] == 1):
            raise ValueError("Unexpected Ultra HDR alpha")
        return rgba[:, :3].astype("<f4").tobytes()


def decode_dds_half(path: Path, reference: dict) -> bytes:
    """Read only the trusted single-surface DX10 RGBA16F test representation."""
    data = path.read_bytes()
    if len(data) < 148 or data[:4] != b"DDS ":
        raise ValueError("Invalid DDS fixture header")
    size, flags, height, width, pitch, depth, levels = struct.unpack_from("<7I", data, 4)
    pixel_size, pixel_flags, fourcc = struct.unpack_from("<2I4s", data, 76)
    caps, caps2 = struct.unpack_from("<2I", data, 108)
    dxgi, dimension, misc, count, alpha = struct.unpack_from("<5I", data, 128)
    if (size != 124 or flags & 0x100f != 0x100f or depth != 0 or levels != 1 or
            pixel_size != 32 or pixel_flags != 4 or fourcc != b"DX10" or
            caps != 0x1000 or caps2 != 0 or (dxgi, dimension, misc, count, alpha) !=
            (10, 3, 0, 1, 1) or pitch != width * 8 or
            (width, height) != (reference["width_px"], reference["height_px"]) or
            reference["layout"] != "RGBAF32LE" or len(data) != 148 + pitch * height):
        raise ValueError("Unsupported or inconsistent RGBA16F DDS fixture")
    # Python's IEEE binary16 conversion is independent of the NumPy encoder.
    return b"".join(struct.pack("<4f", *pixel)
                    for pixel in struct.iter_unpack("<4e", data[148:]))
