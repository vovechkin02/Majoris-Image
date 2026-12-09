"""Validate final publication inputs without publishing or inventing qualification evidence."""

import argparse
import json
import re
import subprocess
import tarfile
import tempfile
from email.utils import parseaddr
from pathlib import Path

from package_evidence import PACKAGES, command
from qualify import CORE_TESTS, GTK_TESTS, RELEASE_TESTS, read_test_results
from source_release import ROOT_DIRECTORIES, source_digest, source_files, source_mode
from target_qualification import read_json, require, sha256, text, validate


def maintainer(root: Path) -> str:
    """Require an authorized contact to be supplied consistently before qualification."""
    control = (root / "debian/control").read_text(encoding="utf-8")
    changelog = (root / "debian/changelog").read_text(encoding="utf-8")
    field = re.search(r"^Maintainer: (.+)$", control, re.MULTILINE)
    signer = re.search(r"^ -- (.+?)  .+$", changelog, re.MULTILINE)
    require(field is not None and signer is not None, "Missing Debian maintainer or changelog signer")
    name, address = parseaddr(field.group(1))
    domain = address.rpartition("@")[2].lower()
    require(bool(name and re.fullmatch(r"[^\s@<>]+@[^\s@<>]+\.[^\s@<>]+", address))
            and domain not in {"example.com", "example.org", "example.net"}
            and not domain.endswith((".invalid", ".example", ".test", ".localhost")),
            "Supply a monitored, authorized Debian maintainer address before qualification")
    require(parseaddr(signer.group(1)) == (name, address),
            "Current Debian changelog signer must match the authorized maintainer")
    return field.group(1)


def verify_source_archive(root: Path, path: Path) -> None:
    """Compare exact archived source files and executable modes without extracting them."""
    expected = {source.relative_to(root).as_posix(): source for source in source_files(root)}
    seen = set()
    with tarfile.open(path, "r:gz") as archive:
        for entry in archive:
            require(entry.name not in seen, f"Duplicate source archive entry: {entry.name}")
            seen.add(entry.name)
            if entry.isdir():
                require(entry.name in ROOT_DIRECTORIES and entry.mode == 0o755,
                        f"Unexpected source archive directory: {entry.name}")
                continue
            source = expected.pop(entry.name, None)
            require(source is not None and entry.isfile(),
                    f"Unexpected source archive entry: {entry.name}")
            require(entry.mode == source_mode(root, source) and entry.size == source.stat().st_size,
                    f"Source archive mode or size differs: {entry.name}")
            with archive.extractfile(entry) as stream:
                require(stream.read() == source.read_bytes(),
                        f"Source archive content differs: {entry.name}")
    require(not expected and set(ROOT_DIRECTORIES) <= seen, "Incomplete source archive")


def verify_packages(artifacts: Path, software: dict) -> dict[str, str]:
    """Require the five exact tested production packages and no substituted archives."""
    packages = software.get("packages")
    require(isinstance(packages, dict) and set(packages) == PACKAGES, "Incomplete package evidence")
    result = {}
    seen = set()
    for archive in sorted(artifacts.glob("*.deb")):
        require(archive.is_file() and not archive.is_symlink(), f"Invalid package: {archive.name}")
        name = command("dpkg-deb", "-f", str(archive), "Package")
        require(name in PACKAGES and name not in seen, f"Unexpected or duplicate package: {name}")
        digest = sha256(archive)
        require(digest == packages[name].get("archive_sha256"), f"Package changed: {name}")
        seen.add(name)
        result[archive.name] = digest
    require(seen == PACKAGES, "Missing tested production package archives")
    return result


def verify_log(log: Path, software: dict) -> None:
    """Check the exact fresh software test log and all mandatory test results."""
    require(sha256(log) == software.get("qualification_log_sha256"),
            "Software qualification log changed or is not recorded")
    mandatory = CORE_TESTS | GTK_TESTS | RELEASE_TESTS
    results = read_test_results(log)
    require(software.get("required_tests_passed") == len(mandatory)
            and all(results.get(name) == "OK" for name in mandatory),
            "Mandatory software qualification is incomplete")
    require(all(result in {"OK", "SKIP"} for result in results.values()),
            "Unexpected unsuccessful software test result")


def review(root: Path, artifacts: Path, logs: Path, target: Path, reviewer: str) -> dict:
    """Bind the complete current-source software and reviewed target evidence to artifacts."""
    contact = maintainer(root)
    require(text(reviewer), "A responsible release reviewer is required")
    digest = source_digest(root)
    software_path = logs / "release-evidence.json"
    software = read_json(software_path)
    require(software.get("status") == "software_qualified"
            and software.get("source_sha256") == digest, "Missing or stale software qualification")
    require(sha256(software_path) == sha256(target / "software-evidence.json"),
            "Target uses different software qualification")
    candidates = [path for path in (logs / "qualification.json", logs / "testlog-qualification.json")
                  if path.is_file()]
    require(len(candidates) == 1, "Expected one fresh software qualification log")
    verify_log(candidates[0], software)
    current = validate(root, target)
    require(current == read_json(target / "target-evidence.json"),
            "Target evidence changed; rerun target qualification and review")
    archive = artifacts / "source.tar.gz"
    require(archive.is_file() and not archive.is_symlink(), "Missing tested source archive")
    verify_source_archive(root, archive)
    packages = verify_packages(artifacts, software)
    require(source_digest(root) == digest, "Source changed during publication review")
    return {
        "status": "publication_checks_passed", "source_sha256": digest,
        "maintainer": contact, "reviewer": reviewer,
        "software_sha256": sha256(software_path),
        "qualification_log_sha256": sha256(candidates[0]),
        "target_sha256": sha256(target / "target-evidence.json"),
        "source_archive_sha256": sha256(archive), "packages": packages,
        "publication_performed": False,
    }


def main() -> int:
    """Record reviewed publication evidence on the qualified target system."""
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build", type=Path)
    parser.add_argument("target", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--reviewer", required=True, help="Responsible reviewer of original observations")
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[2]
    output = args.output.resolve()
    if output.is_relative_to(root) or output.name != "publication-evidence.json":
        parser.error("Use publication-evidence.json outside the source tree")
    try:
        output.unlink(missing_ok=True)
        build = args.build.resolve()
        result = review(root, build / "release-artifacts", build / "meson-logs",
                        args.target.resolve(), args.reviewer)
        with tempfile.TemporaryDirectory(dir=output.parent) as temporary:
            staged = Path(temporary) / output.name
            staged.write_text(json.dumps(result, indent=2) + "\n", encoding="utf-8")
            staged.replace(output)
    except (OSError, ValueError, KeyError, TypeError, tarfile.TarError,
            subprocess.SubprocessError) as error:
        parser.error(str(error))
    print("Publication evidence recorded; no artifacts were published.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
