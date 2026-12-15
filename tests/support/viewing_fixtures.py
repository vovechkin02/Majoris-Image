"""Add representative image-viewing cases without specialist authoring tests."""

import struct
import tempfile
import zlib
from pathlib import Path

from make_fixtures import ktx2, run
from variant_fixtures import add_case, encoded_image, rgba_reference


def generate_collections(root: Path, catalog: dict, work: Path, *, full: bool, target_only: bool = False) -> None:
    """Exercise actual animation, image collections, and flattened layered documents."""
    from PIL import Image, ImageDraw

    existing = {case["id"] for case in catalog["cases"]}
    frames = [Image.new("RGB", (32, 24), color) for color in
              ((224, 32, 32), (32, 224, 32), (32, 32, 224))]
    timing = [100, 200, 300]
    references = [rgba_reference(frame) for frame in frames]
    if not target_only:
        add_case(root, catalog, "avif-animation", "AVIF", "avif",
                 encoded_image(frames[0], "AVIF", save_all=True, append_images=frames[1:],
                               duration=timing, quality=100, subsampling="4:4:4"),
                 references, timing=timing, loop_count=0, variant="three timed AVIF frames",
                 max_error=3, mean_error=1, generator="Pillow AVIF")
    files = []
    for index, frame in enumerate(frames):
        path = work / f"frame-{index}.png"
        frame.save(path)
        files.append(str(path))
    if not target_only:
        output = work / "collection.heic"
        run(["heif-enc", "-U", *files[:2], "-o", str(output)])
        add_case(root, catalog, "heif-collection", "HEIF", "heic", output.read_bytes(),
                 references[:2], variant="two independent uncompressed image items",
                 generator="libheif")
    if full and "heif-hevc-collection" not in existing:
        output = work / "collection-hevc.heic"
        run(["heif-enc", "-L", "--no-alpha", *files[:2], "-o", str(output)])
        add_case(root, catalog, "heif-hevc-collection", "HEIF", "heic",
                 output.read_bytes(), references[:2], variant="two HEVC image items",
                 max_error=2, mean_error=0.5, generator="libheif HEVC",
                 metadata={"codec": "HEVC"})
    if full and "jxl-animation" not in existing:
        source = work / "sequence.png"
        frames[0].save(source, save_all=True, append_images=frames[1:],
                       duration=timing, loop=0)
        output = work / "sequence.jxl"
        run(["cjxl", str(source), str(output), "-d", "0"])
        add_case(root, catalog, "jxl-animation", "JPEG XL", "jxl", output.read_bytes(),
                 references, timing=timing, loop_count=0, variant="three lossless timed frames",
                 generator="libjxl cjxl")
    if target_only:
        return
    # The first image is the composite, followed by two separately stored layers.
    background = frames[0].convert("RGBA")
    overlay = Image.new("RGBA", background.size)
    ImageDraw.Draw(overlay).rectangle((5, 4, 19, 15), fill=(32, 224, 32, 255))
    composite = Image.alpha_composite(background, overlay)
    paths = []
    for name, image in (("composite", composite), ("background", background),
                        ("overlay", overlay)):
        path = work / f"{name}.png"
        image.save(path)
        paths.append(str(path))
    for family in ("PSD", "PSB"):
        output = work / ("layered." + family.lower())
        run(["magick", *paths, str(output)])
        add_case(root, catalog, family.lower() + "-layered", family, family.lower(),
                 output.read_bytes(), [rgba_reference(composite)],
                 variant="composite with two stored layers", generator="ImageMagick")


def generate_textures(root: Path, catalog: dict, work: Path, *, full: bool, target_only: bool = False) -> None:
    """Add alpha-compressed DDS, mipmapped KTX, and lossless KTX2 supercompression."""
    from PIL import Image

    if not target_only:
        image = Image.new("RGBA", (32, 32), (224, 32, 64, 128))
        add_case(root, catalog, "dds-bc3-alpha", "DDS", "dds",
                 encoded_image(image, "DDS", pixel_format="DXT5"), [rgba_reference(image)],
                 variant="BC3 alpha compression", alpha=True, max_error=8, mean_error=3,
                 generator="Pillow DDS")
        small = Image.new("RGBA", (16, 16), (32, 64, 224, 255))
        key = b"KTXorientation\0S=r,T=d\0"
        kv = struct.pack("<I", len(key)) + key + b"\0" * (-len(key) % 4)
        header = struct.pack("<13I", 0x04030201, 0x1401, 1, 0x1908, 0x8c43, 0x1908,
                             32, 32, 0, 0, 1, 2, len(kv))
        levels = b"".join(struct.pack("<I", len(data)) + data for data in
                          (image.tobytes(), small.tobytes()))
        add_case(root, catalog, "ktx-mipmaps", "KTX", "ktx",
                 b"\xabKTX 11\xbb\r\n\x1a\n" + header + kv + levels,
                 [rgba_reference(image), rgba_reference(small)],
                 variant="two selectable mip levels", alpha=True, generator="Python KTX1")
        for index, ref in enumerate(catalog["cases"][-1]["references"]):
            ref["texture_selection"] = {"level": index}
        # KTX2 scheme 3 is zlib. Preserve the existing DFD and level offset.
        source = bytearray(ktx2(image.tobytes()))
        offset, length, _ = struct.unpack_from("<3Q", source, 80)
        compressed = zlib.compress(source[offset:offset + length])
        struct.pack_into("<I", source, 44, 3)
        struct.pack_into("<Q", source, 88, len(compressed))
        add_case(root, catalog, "ktx2-zlib", "KTX2", "ktx2",
                 bytes(source[:offset]) + compressed, [rgba_reference(image)],
                 variant="RGBA8 zlib supercompression", alpha=True, generator="Python KTX2")
    if full and not any(case["id"] == "astc-odd" for case in catalog["cases"]):
        source_path = work / "astc-source.png"
        image = Image.new("RGBA", (17, 13))
        image.putdata([(32 + x * 8, 32 + y * 12, 64, 255)
                       for y in range(13) for x in range(17)])
        image.save(source_path)
        output = work / "astc-odd.astc"
        run(["astcenc", "-cl", str(source_path), str(output), "6x6", "-thorough"])
        add_case(root, catalog, "astc-odd", "ASTC", "astc", output.read_bytes(),
                 [rgba_reference(image)], variant="nonconstant 6x6 blocks at odd edges",
                 alpha=True, max_error=24, mean_error=6, generator="Arm astcenc")


def generate_viewing(root: Path, catalog: dict, *, full: bool = False, target_only: bool = False) -> None:
    """Generate representative viewable variants into the existing fixture corpus."""
    from PIL import Image

    with tempfile.TemporaryDirectory(prefix="viewing-fixtures-") as directory:
        work = Path(directory)
        generate_collections(root, catalog, work, full=full, target_only=target_only)
        generate_textures(root, catalog, work, full=full, target_only=target_only)
        if target_only:
            return
        image = Image.new("RGB", (17, 13))
        image.putdata([(x * 12, y * 16, 128) for y in range(13) for x in range(17)])
        source = work / "plain.png"
        image.save(source)
        output = work / "interlaced.png"
        run(["magick", str(source), "-define", "png:color-type=2", "-interlace", "PNG",
             str(output)])
        add_case(root, catalog, "png-interlaced", "PNG", "png", output.read_bytes(),
                 [rgba_reference(image)], variant="Adam7 interlaced odd geometry",
                 generator="ImageMagick")
