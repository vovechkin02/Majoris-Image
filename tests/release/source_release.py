"""Create a clean, reproducible source archive without requiring a Git checkout."""

import argparse
import gzip
import hashlib
import json
import stat
import tarfile
from pathlib import Path

ROOT_FILES = (
    ".clang-format", ".editorconfig", ".gitattributes", ".gitignore",
    "CONTRIBUTING.md", "LICENSE", "README.md", "meson.build", "meson.options",
    "pyproject.toml",
)
ROOT_DIRECTORIES = (".github", "debian", "docs", "examples", "native", "src", "tests", "vapi")
EXECUTABLES = {
    "debian/rules", "tests/release/installed_consumers.py",
    "tests/release/qualify-debian.sh", "tests/support/ci-dependencies.sh",
}


def source_files(root: Path) -> list[Path]:
    """List source inputs, excluding generated files, bytecode, and Debian staging."""
    paths = [root / name for name in ROOT_FILES]
    for name in ROOT_DIRECTORIES:
        directory = root / name
        if not directory.is_dir() or directory.is_symlink():
            raise ValueError(f"Missing or invalid source directory: {name}")
        for path in directory.rglob("*"):
            relative = path.relative_to(root)
            if any(part in ("__pycache__", ".pytest_cache", ".ruff_cache") for part in relative.parts):
                continue
            if name == "debian":
                top = relative.parts[1]
                if top in (".debhelper", "debhelper-build-stamp", "files", "tmp") or top.endswith(".substvars"):
                    continue
                if len(relative.parts) > 2 and (top.startswith("libmajoris-image") or top in ("majoris-image-worker", "majoris-image-thumbnailer")):
                    continue
            if path.is_symlink():
                raise ValueError(f"Source symlinks are not supported: {relative}")
            if not path.is_dir():
                paths.append(path)
    for path in paths:
        if path.is_symlink() or not path.is_file():
            raise ValueError(f"Missing or nonregular source file: {path.relative_to(root)}")
    return sorted(paths)


def source_mode(root: Path, path: Path) -> int:
    """Retain executable source modes and require the packaging entry points."""
    name = path.relative_to(root).as_posix()
    executable = bool(path.stat().st_mode & stat.S_IXUSR)
    if name in EXECUTABLES and not executable:
        raise ValueError(f"Required executable mode missing: {name}")
    return 0o755 if executable else 0o644


def source_digest(root: Path) -> str:
    """Hash relative paths, normalized modes and contents of all release inputs."""
    digest = hashlib.sha256()
    for path in source_files(root):
        row = (path.relative_to(root).as_posix(), source_mode(root, path),
               hashlib.sha256(path.read_bytes()).hexdigest())
        digest.update(json.dumps(row, separators=(",", ":")).encode("utf-8") + b"\n")
    return digest.hexdigest()


def create_archive(root: Path, destination: Path) -> None:
    """Write a deterministic POSIX tarball from the exact working source."""
    paths = source_files(root)
    if destination.resolve() in paths or any(destination.resolve().is_relative_to(root / name) for name in ROOT_DIRECTORIES):
        raise ValueError("Archive destination must be outside source inputs")
    with destination.open("wb") as stream, gzip.GzipFile(fileobj=stream, filename="", mode="wb", mtime=0) as compressed, tarfile.open(fileobj=compressed, mode="w") as archive:
        for name in ROOT_DIRECTORIES:
            entry = tarfile.TarInfo(name)
            entry.type = tarfile.DIRTYPE
            entry.mode = 0o755
            archive.addfile(entry)
        for path in paths:
            entry = tarfile.TarInfo(path.relative_to(root).as_posix())
            entry.size = path.stat().st_size
            entry.mode = source_mode(root, path)
            with path.open("rb") as content:
                archive.addfile(entry, content)


def main() -> int:
    """Create a clean source archive or print its source fingerprint."""
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", type=Path, default=Path(__file__).resolve().parents[2])
    parser.add_argument("--archive", type=Path)
    args = parser.parse_args()
    root = args.source.resolve()
    before = source_digest(root)
    if args.archive is not None:
        create_archive(root, args.archive)
        if source_digest(root) != before:
            args.archive.unlink(missing_ok=True)
            parser.error("Source changed while creating archive")
    print(before)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
