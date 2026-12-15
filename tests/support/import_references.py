"""Integrate reviewed, pinned references into an ordinary fixture catalog."""

import argparse
import copy
import json
import shutil
from pathlib import Path

from fixture_catalog import CATALOG, read_verified, verify_catalog
from make_fixtures import artifact
from raw_fixture import develop_raw, libraw_version
from reference_images import SOURCES, load_sources, read_pinned


def import_case(root: Path, cache: Path, entry: dict) -> dict:
    """Copy verified bytes and either a reviewed oracle or a defined RAW reference."""
    identity = entry["id"]
    data = read_pinned(cache, entry["artifact"])
    if (root / entry["artifact"]["path"]).exists():
        raise ValueError(f"Imported image would replace an existing artifact: {identity}")
    image = artifact(root, entry["artifact"]["path"], data)
    if entry["format"] == "Camera RAW" and "expected" not in entry:
        width, height, pixels = develop_raw(root / image["path"], depth=8)
        expected = {"width_px": width, "height_px": height, "bit_depth": entry.get("source_bit_depth"),
                    "has_alpha": False, "dynamic_range": "SDR",
                    "color_space": "sRGB after LibRaw development",
                    "transfer": "LibRaw output gamma",
                    "orientation": entry.get("source_orientation"),
                    "frame_count": 1, "image_count": 1, "frame_durations_ms": []}
        refs = [{"artifact": artifact(root, f"pixels/{identity}-0.bin", pixels),
                 "layout": "RGBA8", "width_px": width, "height_px": height,
                 "image_index": 0, "frame_index": 0, "max_error": 0, "mean_error": 0}]
        basis = "LibRaw " + libraw_version() + " bilinear, no auto-brightening, 8-bit sRGB"
    else:
        expected = copy.deepcopy(entry["expected"])
        refs = copy.deepcopy(entry["references"])
        basis = entry["reference_basis"]
        for ref in refs:
            data = read_verified(cache, ref["artifact"])
            if (root / ref["artifact"]["path"]).exists():
                raise ValueError(f"Imported reference would replace an existing artifact: {identity}")
            ref["artifact"] = artifact(root, ref["artifact"]["path"], data)
            if "srgb_reference" in ref:
                data = read_verified(cache, ref["srgb_reference"])
                ref["srgb_reference"] = artifact(root, ref["srgb_reference"]["path"], data)
    provenance = {key: entry[key] for key in ("url", "revision", "license", "attribution",
                                              "license_url", "review_note")}
    for key in ("make", "model", "raw_format", "provenance_url", "checksum_url"):
        if key in entry:
            provenance[key] = entry[key]
    return {"id": identity, "format": entry["format"], "variant": entry.get("raw_format",
            entry.get("variant", "reviewed external reference")), "source": "external",
            "provenance": provenance, "reference_basis": basis, "expected": expected,
            "image": image, "references": refs}


def integrate(catalog_path: Path, sources: Path, cache: Path, output: Path) -> dict:
    """Create a separate merged corpus; remove a partial import on failure."""
    catalog = verify_catalog(catalog_path)
    entries = load_sources(sources)["approved"]
    if not entries:
        raise ValueError("No approved references to integrate")
    if output.resolve().is_relative_to(catalog_path.parent.resolve()):
        raise ValueError("Output must be outside the input corpus")
    output.mkdir(parents=True, exist_ok=False)
    try:
        for case in catalog["cases"]:
            for original in [case["image"], *[ref["artifact"] for ref in case["references"]],
                             *[ref["srgb_reference"] for ref in case["references"]
                               if "srgb_reference" in ref]]:
                artifact(output, original["path"], read_verified(catalog_path.parent, original))
        existing = {case["id"]: case for case in catalog["cases"]}
        for entry in entries:
            case = existing.get(entry["id"])
            if case is not None:
                # The frozen corpus already contains the reviewed PngSuite cases.
                # Accept only an exact match; never overwrite an existing fixture.
                if (not entry.get("bundled") or case["source"] != "external" or
                        case["format"] != entry["format"] or
                        case["image"] != entry["artifact"] or
                        case["expected"] != entry["expected"] or
                        case["references"] != entry["references"] or
                        any(case["provenance"].get(key) != entry[key] for key in
                            ("url", "revision", "license", "attribution", "license_url",
                             "review_note"))):
                    raise ValueError(f"Duplicate imported case: {entry['id']}")
                continue
            catalog["cases"].append(import_case(output, cache, entry))
        path = output / "catalog.json"
        path.write_text(json.dumps(catalog, indent=2) + "\n", encoding="utf-8")
        shutil.copyfile(sources, output / "sources.json")
        return verify_catalog(path)
    except Exception:
        shutil.rmtree(output)
        raise


def main() -> int:
    """Merge explicitly acquired assets into a separate build-tree fixture catalog."""
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("cache", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--catalog", type=Path, default=CATALOG)
    parser.add_argument("--manifest", type=Path, default=SOURCES)
    args = parser.parse_args()
    catalog = integrate(args.catalog, args.manifest, args.cache, args.output)
    print(f"Merged {len(catalog['cases'])} cases")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
