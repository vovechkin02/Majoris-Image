"""Create explicit test ICC profiles and numerical color-conversion oracles."""

import ctypes
import ctypes.util
import io
from pathlib import Path


class Chromaticity(ctypes.Structure):
    """Represent a Little CMS xyY chromaticity."""

    _fields_ = [("x", ctypes.c_double), ("y", ctypes.c_double), ("Y", ctypes.c_double)]


class Primaries(ctypes.Structure):
    """Represent the red, green and blue xyY primaries."""

    _fields_ = [("Red", Chromaticity), ("Green", Chromaticity), ("Blue", Chromaticity)]


PROFILES = {
    "display-p3": ((0.3127, 0.3290), ((0.68, 0.32), (0.265, 0.69), (0.15, 0.06)),
                   "srgb"),
    "adobe-rgb": ((0.3127, 0.3290), ((0.64, 0.33), (0.21, 0.71), (0.15, 0.06)),
                  563 / 256),
    "prophoto": ((0.3457, 0.3585), ((0.7347, 0.2653), (0.1596, 0.8404),
                                    (0.0366, 0.0001)), "prophoto"),
}


def make_profile(name: str) -> bytes:
    """Build a genuine RGB ICC profile with specified primaries and transfer curve."""
    white, colors, curve = PROFILES[name]
    library = ctypes.CDLL(ctypes.util.find_library("lcms2") or "liblcms2.so.2")
    pointer = ctypes.c_void_p
    library.cmsBuildGamma.argtypes = [pointer, ctypes.c_double]
    library.cmsBuildGamma.restype = pointer
    library.cmsBuildParametricToneCurve.argtypes = [pointer, ctypes.c_int,
                                                    ctypes.POINTER(ctypes.c_double)]
    library.cmsBuildParametricToneCurve.restype = pointer
    library.cmsFreeToneCurve.argtypes = [pointer]
    library.cmsFreeToneCurve.restype = None
    library.cmsCreateRGBProfile.argtypes = [ctypes.POINTER(Chromaticity),
                                           ctypes.POINTER(Primaries),
                                           ctypes.POINTER(pointer)]
    library.cmsCreateRGBProfile.restype = pointer
    library.cmsCloseProfile.argtypes = [pointer]
    library.cmsCloseProfile.restype = ctypes.c_int
    library.cmsSaveProfileToMem.argtypes = [pointer, pointer,
                                           ctypes.POINTER(ctypes.c_uint32)]
    library.cmsSaveProfileToMem.restype = ctypes.c_int
    if curve == "srgb":
        parameters = (ctypes.c_double * 5)(2.4, 1 / 1.055, 0.055 / 1.055,
                                           1 / 12.92, 0.04045)
        tone = library.cmsBuildParametricToneCurve(None, 4, parameters)
    elif curve == "prophoto":
        parameters = (ctypes.c_double * 5)(1.8, 1, 0, 1 / 16, 16 / 512)
        tone = library.cmsBuildParametricToneCurve(None, 4, parameters)
    else:
        tone = library.cmsBuildGamma(None, curve)
    if not tone:
        raise ValueError("Little CMS failed to construct a tone curve")
    try:
        white_point = Chromaticity(*white, 1)
        primaries = Primaries(*(Chromaticity(*color, 1) for color in colors))
        profile = library.cmsCreateRGBProfile(ctypes.byref(white_point),
                                             ctypes.byref(primaries),
                                             (pointer * 3)(tone, tone, tone))
        if not profile:
            raise ValueError("Little CMS failed to construct a profile")
        try:
            size = ctypes.c_uint32()
            if not library.cmsSaveProfileToMem(profile, None, ctypes.byref(size)):
                raise ValueError("Cannot size ICC profile")
            output = ctypes.create_string_buffer(size.value)
            if not library.cmsSaveProfileToMem(profile, output, ctypes.byref(size)):
                raise ValueError("Cannot serialize ICC profile")
            return output.raw[:size.value]
        finally:
            library.cmsCloseProfile(profile)
    finally:
        library.cmsFreeToneCurve(tone)


def convert_to_srgb(image, profile: bytes):
    """Return a relative-colorimetric sRGB reference through Little CMS via Pillow."""
    from PIL import ImageCms

    return ImageCms.profileToProfile(image.convert("RGB"),
                                     ImageCms.ImageCmsProfile(io.BytesIO(profile)),
                                     ImageCms.createProfile("sRGB"),
                                     renderingIntent=1, outputMode="RGB")


def generate_color(root: Path, catalog: dict) -> None:
    """Generate three wide-gamut profiles with independent transformed references."""
    from PIL import Image
    from make_fixtures import artifact
    from variant_fixtures import add_case, encoded_image, rgba_reference
    from fixture_catalog import digest

    image = Image.new("RGB", (16, 8))
    image.putdata([(48 + x * 11, 64 + y * 18, 192 - x * 8)
                   for y in range(8) for x in range(16)])
    for name in PROFILES:
        profile = make_profile(name)
        identity = "png-" + name
        add_case(root, catalog, identity, "PNG", "png",
                 encoded_image(image, "PNG", icc_profile=profile),
                 [rgba_reference(image)], variant="wide-gamut embedded ICC",
                 color=name, transfer="embedded ICC", generator="Little CMS / Pillow",
                 metadata={"icc_sha256": digest(profile)})
        converted = convert_to_srgb(image, profile).convert("RGBA")
        catalog["cases"][-1]["references"][0]["srgb_reference"] = artifact(
            root, f"pixels/{identity}-srgb.bin", converted.tobytes())
