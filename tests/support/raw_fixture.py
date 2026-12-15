"""Generate synthetic DNG sensor samples and an independent LibRaw reference."""

import ctypes
import ctypes.util
import os
from pathlib import Path

RAW_SIZE = 128


class ProcessedImage(ctypes.Structure):
    """Represent the public libraw_processed_image_t layout used by the C API."""

    _fields_ = [("type", ctypes.c_int), ("height", ctypes.c_ushort),
                ("width", ctypes.c_ushort), ("colors", ctypes.c_ushort),
                ("bits", ctypes.c_ushort), ("data_size", ctypes.c_uint),
                ("data", ctypes.c_ubyte * 1)]


def make_dng(path: Path, width: int = RAW_SIZE, height: int = RAW_SIZE) -> None:
    """Write a deterministic Bayer CFA with DNG sensor and calibration tags."""
    import numpy as np
    import tifffile

    sensor = np.full((height, width), 1024, np.uint16)
    sensor[:, width // 2:] = 3000
    sensor[::2, ::2] += 200
    sensor[1::2, 1::2] -= 100
    # DNG 1.4, Bayer RGGB, identity camera color matrix and neutral white balance.
    tags = [
        (50706, "B", 4, (1, 4, 0, 0), False),
        (50707, "B", 4, (1, 1, 0, 0), False),
        (50708, "s", 0, "Synthetic CFA reference", False),
        (33421, "H", 2, (2, 2), False),
        (33422, "B", 4, (0, 1, 1, 2), False),
        (50710, "B", 3, (0, 1, 2), False),
        (50711, "H", 1, 1, False),
        (50714, "H", 1, 0, False),
        (50717, "I", 1, 4095, False),
        (50721, "2i", 9, (1, 1, 0, 1, 0, 1, 0, 1, 1, 1, 0, 1, 0, 1, 0, 1, 1, 1), False),
        (50728, "2I", 3, (1, 1, 1, 1, 1, 1), False),
        (50778, "H", 1, 21, False),
    ]
    tifffile.imwrite(path, sensor, photometric=32803, metadata=None, extratags=tags)


def load_libraw():
    """Load the configured external LibRaw C library."""
    name = (os.environ.get("LIBRAW_LIBRARY") or ctypes.util.find_library("raw")
            or "libraw.so.23")
    return ctypes.CDLL(name)


def libraw_version() -> str:
    """Return the actual linked LibRaw version for qualification evidence."""
    library = load_libraw()
    library.libraw_version.restype = ctypes.c_char_p
    return library.libraw_version().decode()


def develop_raw(path: Path, *, depth: int = 8) -> tuple[int, int, bytes]:
    """Develop sensor data using the external LibRaw C API, not Majoris Image.

    Fixed bilinear demosaicing, no auto-brightening and 8-bit sRGB output define
    the reference policy. The frozen result is a test oracle for that policy,
    not a claim that all valid RAW development algorithms match it exactly.
    """
    if depth not in (8, 16):
        raise ValueError("RAW output depth must be 8 or 16 bits")
    library = load_libraw()
    context_type = ctypes.c_void_p
    image_type = ctypes.POINTER(ProcessedImage)
    library.libraw_init.argtypes = [ctypes.c_uint]
    library.libraw_init.restype = context_type
    library.libraw_close.argtypes = [context_type]
    library.libraw_close.restype = None
    library.libraw_dcraw_clear_mem.argtypes = [image_type]
    library.libraw_dcraw_clear_mem.restype = None
    library.libraw_dcraw_make_mem_image.argtypes = [context_type,
        ctypes.POINTER(ctypes.c_int)]
    library.libraw_dcraw_make_mem_image.restype = image_type
    context = library.libraw_init(0)
    if not context:
        raise ValueError("LibRaw initialization failed")
    try:
        for name, value in (("demosaic", 0), ("no_auto_bright", 1),
                            ("output_bps", depth), ("output_color", 1)):
            setter = getattr(library, "libraw_set_" + name)
            setter.argtypes = [context_type, ctypes.c_int]
            setter.restype = None
            setter(context, value)
        for name, arguments, types in (
            ("open_file", [str(path).encode()], [ctypes.c_char_p]),
            ("unpack", [], []), ("dcraw_process", [], []),
        ):
            operation = getattr(library, "libraw_" + name)
            operation.argtypes = [context_type, *types]
            operation.restype = ctypes.c_int
            status = operation(context, *arguments)
            if status:
                raise ValueError(f"LibRaw {name} failed: {status}")
        error = ctypes.c_int()
        result = library.libraw_dcraw_make_mem_image(context, ctypes.byref(error))
        if not result:
            raise ValueError(f"LibRaw output failed: {error.value}")
        try:
            image = result.contents
            width, height = image.width, image.height
            stride = depth // 8
            if (image.type != 2 or image.colors != 3 or image.bits != depth or
                    min(width, height) <= 0 or image.data_size != width * height * 3 * stride
                    or image.data_size > 192 * 1024 * 1024):
                raise ValueError("Unexpected developed RAW geometry or layout")
            rgb = ctypes.string_at(ctypes.addressof(image) + ProcessedImage.data.offset,
                                   image.data_size)
            import numpy as np

            dtype = np.uint8 if depth == 8 else np.uint16
            values = np.frombuffer(rgb, dtype=dtype).reshape(height, width, 3)
            rgba = np.empty((height, width, 4), dtype=dtype)
            rgba[:, :, :3] = values
            rgba[:, :, 3] = (1 << depth) - 1
            rgba = rgba.astype("<u2" if depth == 16 else "u1", copy=False).tobytes()
            return width, height, rgba
        finally:
            library.libraw_dcraw_clear_mem(result)
    finally:
        library.libraw_close(context)


def develop_dng(path: Path, *, size: tuple[int, int] = (RAW_SIZE, RAW_SIZE),
                depth: int = 8) -> bytes:
    """Develop any supported RAW and compare its geometry with the declared oracle."""
    width, height, pixels = develop_raw(path, depth=depth)
    if (width, height) != size:
        raise ValueError(f"RAW geometry {(width, height)} differs from {size}")
    return pixels
