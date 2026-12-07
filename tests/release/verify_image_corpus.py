"""Validate licensed real-world image inputs and run isolated public API conversions."""

import argparse
import hashlib
import re
import subprocess
import sys
from pathlib import Path

CATEGORIES = {"camera-sdr", "phone-hdr", "wide-gamut", "transparent", "high-precision"}
DIGEST = re.compile(r"[0-9a-f]{64}\Z")
MAX_SOURCE_BYTES = 1024 * 1024 * 1024
MAX_FIXTURES = 12


def checksum(path: Path) -> str:
    """Hash a regular, bounded image without loading its contents into memory."""
    if path.is_symlink() or not path.is_file() or not 0 < path.stat().st_size <= MAX_SOURCE_BYTES:
        raise ValueError(f"Missing, nonregular or oversized image: {path.name}")
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def verify_manifest(manifest: Path) -> list[tuple[Path, list[str], str]]:
    """Require independent expected image facts, provenance, hashes and category coverage."""
    rows = []
    seen = set()
    categories = set()
    for number, line in enumerate(manifest.read_text(encoding="utf-8").splitlines(), 1):
        if not line.strip() or line.startswith("#"):
            continue
        if len(rows) >= MAX_FIXTURES:
            raise ValueError(f"Corpus exceeds the {MAX_FIXTURES}-fixture release budget")
        fields = line.split("\t")
        if len(fields) != 11:
            raise ValueError(f"Invalid corpus manifest columns at line {number}")
        name, category, mime, width, height, hdr, alpha, bits, digest, license_id, provenance = fields
        if (not name or name in seen or name in (".", "..") or name != Path(name).name
                or "\\" in name or category not in CATEGORIES or not mime.startswith("image/")
                or not 0 < int(width) <= 1000000 or not 0 < int(height) <= 1000000
                or hdr not in ("true", "false") or alpha not in ("true", "false")
                or not 1 <= int(bits) <= 64 or not DIGEST.fullmatch(digest)
                or not license_id.strip() or not provenance.strip()):
            raise ValueError(f"Invalid corpus manifest contract at line {number}")
        if ((category == "phone-hdr" and hdr != "true")
                or (category == "camera-sdr" and hdr != "false")
                or (category == "transparent" and alpha != "true")
                or (category == "high-precision" and int(bits) <= 8)):
            raise ValueError(f"Fixture does not meet category contract at line {number}")
        path = manifest.parent / name
        if checksum(path) != digest:
            raise ValueError(f"Corpus SHA-256 mismatch: {name}")
        seen.add(name)
        categories.add(category)
        rows.append((path, [mime, width, height, hdr, alpha, bits, category], digest))
    if missing := CATEGORIES - categories:
        raise ValueError("Missing real-world corpus categories: " + ", ".join(sorted(missing)))
    return rows


def run_isolated(isolation: Path, runner: Path, path: Path, facts: list[str]) -> None:
    """Allow the isolation wrapper to terminate its owned worker group on timeout."""
    command = [sys.executable, str(isolation), str(runner), str(path), *facts]
    with subprocess.Popen(command) as process:
        try:
            status = process.wait(timeout=120)
        except subprocess.TimeoutExpired:
            process.terminate()
            try:
                process.wait(timeout=10)
            except subprocess.TimeoutExpired:
                process.kill()
                process.wait()
            raise
        if status:
            raise subprocess.CalledProcessError(status, command)


def main() -> int:
    """Run each verified input in a fresh isolated environment and check source integrity."""
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("manifest", type=Path)
    parser.add_argument("runner", type=Path)
    args = parser.parse_args()
    try:
        rows = verify_manifest(args.manifest.absolute())
        runner = args.runner.resolve(strict=True)
        isolation = Path(__file__).resolve().parents[1] / "support/run_isolated.py"
        for path, facts, digest in rows:
            print(f"Qualifying {path.name} ({facts[-1]})", flush=True)
            run_isolated(isolation, runner, path, facts)
            if checksum(path) != digest:
                raise ValueError(f"Corpus source changed during conversion: {path.name}")
    except (OSError, ValueError, subprocess.SubprocessError) as error:
        print(error, file=sys.stderr)
        return 1
    print(f"Verified {len(rows)} real-world image conversions")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
