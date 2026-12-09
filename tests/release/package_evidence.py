"""Record and verify the installed Debian packages from a fresh qualification run."""

import argparse
import hashlib
import json
import re
import subprocess
import tempfile
from email.utils import parseaddr
from pathlib import Path

from source_release import source_digest

PACKAGES = {
    "libmajoris-image2", "libmajoris-image-gtk4-2", "libmajoris-image-dev",
    "majoris-image-worker", "majoris-image-thumbnailer",
}


def maintainer(root: Path) -> str:
    """Validate the release contact and the current Debian changelog signer."""
    control = (root / "debian/control").read_text(encoding="utf-8")
    changelog = (root / "debian/changelog").read_text(encoding="utf-8")
    field = re.search(r"^Maintainer: (.+)$", control, re.MULTILINE)
    signer = re.search(r"^ -- (.+?)  .+$", changelog, re.MULTILINE)
    if field is None or signer is None:
        raise ValueError("Missing Debian maintainer or changelog signer")
    name, address = parseaddr(field.group(1))
    domain = address.rpartition("@")[2].lower()
    if (
        not name
        or not re.fullmatch(r"[^\s@<>]+@[^\s@<>]+\.[^\s@<>]+", address)
        or domain in {"example.com", "example.org", "example.net"}
        or domain.endswith((".invalid", ".example", ".test", ".localhost"))
    ):
        raise ValueError("Supply a monitored, authorized Debian maintainer address before qualification")
    if parseaddr(signer.group(1)) != (name, address):
        raise ValueError("Current Debian changelog signer must match the authorized maintainer")
    return field.group(1)


def command(*args: str) -> str:
    """Read package-manager output, failing on command errors."""
    return subprocess.check_output(args, text=True, timeout=60).strip()


def installed_identity(name: str) -> dict[str, str]:
    """Capture installed version, architecture and the package payload checksum inventory."""
    status, version, architecture = command(
        "dpkg-query", "-W", "-f=${db:Status-Status}\t${Version}\t${Architecture}", name
    ).split("\t")
    if status != "installed":
        raise ValueError(f"Package not installed: {name}")
    # dpkg-query -L is not enough: different builds may share the same version.
    checksum_path = Path(command("dpkg-query", "--control-path", name, "md5sums"))
    if output := command("dpkg", "--verify", name):
        raise ValueError(f"Installed payload verification failed for {name}: {output}")
    return {
        "version": version, "architecture": architecture,
        "payload_inventory_sha256": hashlib.sha256(checksum_path.read_bytes()).hexdigest(),
    }


def record(root: Path, digest: str, archives: list[Path]) -> dict:
    """Bind the tested installed payloads to the exact package inputs and source."""
    if source_digest(root) != digest:
        raise ValueError("Source changed during package qualification")
    packages = {}
    for archive in archives:
        name = command("dpkg-deb", "-f", str(archive), "Package")
        if name not in PACKAGES or name in packages:
            raise ValueError(f"Unexpected or duplicate package: {name}")
        identity = installed_identity(name)
        for field in ("version", "architecture"):
            if identity[field] != command("dpkg-deb", "-f", str(archive), field.capitalize()):
                raise ValueError(f"Installed {field} differs from archive: {name}")
        # Compare the installed checksum inventory with that of the exact .deb.
        with tempfile.TemporaryDirectory() as temp:
            command("dpkg-deb", "-e", str(archive), temp)
            expected = hashlib.sha256((Path(temp) / "md5sums").read_bytes()).hexdigest()
        if identity["payload_inventory_sha256"] != expected:
            raise ValueError(f"Installed payload differs from archive: {name}")
        packages[name] = dict(identity, archive_sha256=hashlib.sha256(archive.read_bytes()).hexdigest())
    if set(packages) != PACKAGES:
        raise ValueError("Incomplete package inventory")
    return {"source_sha256": digest, "packages": packages,
            "installation_cycles": 2, "status": "installed_consumers_passed"}


def verify(root: Path, evidence: dict) -> None:
    """Reject stale source, incomplete cycle evidence, or substituted installed packages."""
    if (not isinstance(evidence, dict) or evidence.get("source_sha256") != source_digest(root)
            or evidence.get("installation_cycles") != 2
            or evidence.get("status") != "installed_consumers_passed"):
        raise ValueError("Missing or stale Debian installation qualification")
    packages = evidence.get("packages")
    if not isinstance(packages, dict) or set(packages) != PACKAGES:
        raise ValueError("Incomplete package evidence")
    for name in sorted(PACKAGES):
        expected = packages[name]
        if not isinstance(expected, dict):
            raise ValueError(f"Invalid package evidence: {name}")
        digest = expected.get("archive_sha256")
        if not isinstance(digest, str) or len(digest) != 64 or any(c not in "0123456789abcdef" for c in digest):
            raise ValueError(f"Invalid archive digest: {name}")
        if installed_identity(name) != {key: value for key, value in expected.items() if key != "archive_sha256"}:
            raise ValueError(f"Installed package changed: {name}")


def main() -> int:
    """Write installation evidence after the package runner completes both cycles."""
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("source_sha256")
    parser.add_argument("archives", nargs="+", type=Path)
    args = parser.parse_args()
    args.output.unlink(missing_ok=True)
    result = record(Path(__file__).resolve().parents[2], args.source_sha256, args.archives)
    args.output.write_text(json.dumps(result, indent=2) + "\n", encoding="utf-8")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
