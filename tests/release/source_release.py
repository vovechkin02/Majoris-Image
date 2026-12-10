"""Create a clean, reproducible source archive without requiring a Git checkout."""

import argparse
import gzip
import hashlib
import json
import stat
import tarfile
import tempfile
import zipfile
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


def check_destination(root: Path, destination: Path, paths: list[Path]) -> None:
    """Reject archive destinations that could overwrite or become source inputs."""
    if destination.resolve() in paths or any(
        destination.resolve().is_relative_to(root / name) for name in ROOT_DIRECTORIES
    ):
        raise ValueError("Archive destination must be outside source inputs")


def create_archive(root: Path, destination: Path) -> None:
    """Write a deterministic POSIX tarball from the exact working source."""
    paths = source_files(root)
    check_destination(root, destination, paths)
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


def create_zip(root: Path, destination: Path) -> None:
    """Write a deterministic ZIP with POSIX regular-file and directory modes."""
    paths = source_files(root)
    check_destination(root, destination, paths)
    with zipfile.ZipFile(destination, "w", compression=zipfile.ZIP_DEFLATED,
                         compresslevel=9) as archive:
        for name in ROOT_DIRECTORIES:
            entry = zipfile.ZipInfo(name + "/")
            entry.create_system = 3
            entry.external_attr = ((stat.S_IFDIR | 0o755) << 16) | 0x10
            archive.writestr(entry, b"")
        for path in paths:
            entry = zipfile.ZipInfo(path.relative_to(root).as_posix())
            entry.create_system = 3
            entry.external_attr = (stat.S_IFREG | source_mode(root, path)) << 16
            archive.writestr(entry, path.read_bytes(), compress_type=zipfile.ZIP_DEFLATED,
                             compresslevel=9)


def verify_zip(root: Path, path: Path) -> None:
    """Check exact source contents, unique entries and normalized POSIX ZIP modes."""
    expected = {source.relative_to(root).as_posix(): source for source in source_files(root)}
    directories = {name + "/" for name in ROOT_DIRECTORIES}
    seen = set()
    with zipfile.ZipFile(path) as archive:
        for entry in archive.infolist():
            name = entry.filename
            if name in seen or entry.create_system != 3:
                raise ValueError(f"Duplicate or non-POSIX ZIP entry: {name}")
            seen.add(name)
            mode = entry.external_attr >> 16
            if entry.is_dir():
                if name not in directories or mode != (stat.S_IFDIR | 0o755):
                    raise ValueError(f"Unexpected ZIP directory: {name}")
                continue
            source = expected.pop(name, None)
            if source is None or mode != (stat.S_IFREG | source_mode(root, source)):
                raise ValueError(f"Unexpected ZIP source entry or mode: {name}")
            if entry.file_size != source.stat().st_size or archive.read(entry) != source.read_bytes():
                raise ValueError(f"ZIP source content differs: {name}")
    if expected or not directories <= seen:
        raise ValueError("Incomplete source ZIP")


def publish_archive(root: Path, destination: Path, digest: str, *, zipped: bool) -> None:
    """Publish a complete archive only if the source identity remains unchanged."""
    check_destination(root, destination, source_files(root))
    with tempfile.TemporaryDirectory(dir=destination.parent) as temporary:
        staged = Path(temporary) / "source-archive"
        writer = create_zip if zipped else create_archive
        writer(root, staged)
        if zipped:
            verify_zip(root, staged)
        if source_digest(root) != digest:
            raise ValueError("Source changed while creating archive")
        staged.replace(destination)


def main() -> int:
    """Create a clean source archive or print its source fingerprint."""
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", type=Path, default=Path(__file__).resolve().parents[2])
    output = parser.add_mutually_exclusive_group()
    output.add_argument("--archive", type=Path, help="Create a POSIX tar.gz archive")
    output.add_argument("--zip", type=Path, help="Create a ZIP retaining Unix modes")
    args = parser.parse_args()
    root = args.source.resolve()
    before = source_digest(root)
    destination = args.archive or args.zip
    if destination is not None:
        try:
            publish_archive(root, destination.resolve(), before, zipped=args.zip is not None)
        except (OSError, ValueError) as error:
            parser.error(str(error))
    print(before)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
