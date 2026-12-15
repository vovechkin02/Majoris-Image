"""Acquire explicitly approved reference assets without implicit network access."""

import argparse
import json
import os
import re
import tempfile
import urllib.request
from pathlib import Path
from urllib.parse import urlsplit

from fixture_catalog import FORMATS, MAX_FIXTURE_BYTES, digest, read_verified, safe_path

SOURCES = Path(__file__).resolve().parents[1] / "fixtures" / "sources.json"


def load_sources(path: Path) -> dict:
    """Require exact identity and reviewed provenance before acquiring an asset."""
    manifest = json.loads(path.read_text(encoding="utf-8"))
    if manifest["version"] != 1:
        raise ValueError("Unsupported source manifest version")
    paths = set()
    ids = set()
    for entry in manifest["approved"]:
        for key in ("id", "format", "url", "revision", "license", "attribution",
                    "license_url", "review_note"):
            if not isinstance(entry[key], str) or not entry[key].strip():
                raise ValueError(f"Missing provenance field: {key}")
        if (entry["format"] not in FORMATS or entry["id"] in ids or
                not re.fullmatch(r"[a-z0-9]+(?:-[a-z0-9]+)*", entry["id"])):
            raise ValueError(f"Invalid or duplicated source: {entry['id']}")
        ids.add(entry["id"])
        for key in ("url", "license_url"):
            url = urlsplit(entry[key])
            if (url.scheme != "https" or not url.hostname
                    or url.username or url.password):
                raise ValueError(f"HTTPS source required: {entry[key]}")
        if type(entry.get("bundled", False)) is not bool:
            raise ValueError(f"Invalid bundled status: {entry['id']}")
        artifact = entry["artifact"]
        name = artifact["path"]
        safe_path(path.parent, name)
        if name in paths:
            raise ValueError(f"Duplicate reference destination: {name}")
        paths.add(name)
        size = artifact.get("size", artifact.get("max_size"))
        checksum = artifact["sha256"]
        if type(size) is not int or not 0 < size <= MAX_FIXTURE_BYTES:
            raise ValueError(f"Invalid expected size: {name}")
        if (not isinstance(checksum, str) or len(checksum) != 64 or
                any(char not in "0123456789abcdef" for char in checksum)):
            raise ValueError(f"Invalid expected SHA-256: {name}")
    return manifest


class HttpsRedirect(urllib.request.HTTPRedirectHandler):
    """Prevent an approved HTTPS transfer from being redirected to another scheme."""

    def redirect_request(self, request, fp, code, msg, headers, newurl):
        """Reject insecure or credential-bearing redirect targets before following."""
        url = urlsplit(newurl)
        if url.scheme != "https" or not url.hostname or url.username or url.password:
            raise ValueError(f"Unsafe redirect: {newurl}")
        return super().redirect_request(request, fp, code, msg, headers, newurl)


def read_pinned(root: Path, artifact: dict) -> bytes:
    """Verify a published hash and exact size or reviewed upper size bound."""
    if "size" in artifact:
        return read_verified(root, artifact)
    target = safe_path(root, artifact["path"])
    with target.open("rb") as stream:
        data = stream.read(artifact["max_size"] + 1)
    if not 0 < len(data) <= artifact["max_size"] or digest(data) != artifact["sha256"]:
        raise ValueError(f"Reference bytes differ from the published identity: {target}")
    return data


def transfer(entry: dict, destination: Path, local: Path | None) -> None:
    """Stage a bounded source, verify its content, and publish only exact bytes."""
    artifact = entry["artifact"]
    target = safe_path(destination, artifact["path"])
    if target.exists():
        read_pinned(destination, artifact)
        return
    target.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="reference-", dir=destination) as temp:
        root = Path(temp)
        staged = safe_path(root, artifact["path"])
        staged.parent.mkdir(parents=True, exist_ok=True)
        if local is not None:
            data = read_pinned(local, artifact)
        else:
            opener = urllib.request.build_opener(HttpsRedirect())
            request = urllib.request.Request(entry["url"],
                headers={"User-Agent": "Fixture-fetch/1"})
            with opener.open(request, timeout=30) as response:
                data = response.read(artifact.get("size", artifact.get("max_size")) + 1)
        staged.write_bytes(data)
        read_pinned(root, artifact)
        # A verified existing file is never overwritten by a different source.
        try:
            os.link(staged, target)
        except FileExistsError:
            read_pinned(destination, artifact)


def manage(manifest: Path, cache: Path, *, fetch: bool = False,
           local: Path | None = None) -> int:
    """Verify cached assets or explicitly import/fetch each pinned source."""
    data = load_sources(manifest)
    if not data["approved"]:
        raise ValueError("No approved external reference assets are pinned yet")
    if fetch:
        cache.mkdir(parents=True, exist_ok=True)
    for entry in data["approved"]:
        bundled = entry.get("bundled", False)
        source = manifest.parent if bundled else local
        if fetch:
            transfer(entry, cache, source)
        read_pinned(cache, entry["artifact"])
        # Non-RAW numerical oracles are reviewed artifacts, not freshly decoded
        # from the file under test. Bundled oracles can seed a new offline cache.
        for ref in entry.get("references", []):
            for key in ("artifact", "srgb_reference"):
                if key not in ref:
                    continue
                if fetch and source is not None:
                    transfer({"artifact": ref[key]}, cache, source)
                read_verified(cache, ref[key])
    return len(data["approved"])


def main() -> int:
    """Run offline verification by default; network access requires an explicit flag."""
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("cache", type=Path)
    parser.add_argument("--manifest", type=Path, default=SOURCES)
    actions = parser.add_mutually_exclusive_group()
    actions.add_argument("--fetch", action="store_true")
    actions.add_argument("--import-from", type=Path)
    args = parser.parse_args()
    try:
        count = manage(args.manifest, args.cache,
                       fetch=args.fetch or args.import_from is not None,
                       local=args.import_from)
    except (OSError, ValueError, KeyError) as error:
        parser.exit(1, f"Reference acquisition failed: {error}\n")
    print(f"Verified {count} pinned external assets")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
