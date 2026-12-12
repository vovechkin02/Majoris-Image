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
    "libmajoris-image5", "libmajoris-image-gtk4-5", "libmajoris-image-dev",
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
    version = command("dpkg-parsechangelog", "-l", str(root / "debian/changelog"), "-S", "Version")
    packages = {}
    for archive in archives:
        name = command("dpkg-deb", "-f", str(archive), "Package")
        if name not in PACKAGES or name in packages:
            raise ValueError(f"Unexpected or duplicate package: {name}")
        identity = installed_identity(name)
        if identity["version"] != version:
            raise ValueError(f"Installed version differs from source: {name}")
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
    return {"source_sha256": digest, "packages": packages}


def cycle_log_hash(log: Path) -> str:
    """Hash a nonempty successful-cycle log retained by the package runner."""
    if not log.is_file() or log.is_symlink() or log.stat().st_size == 0:
        raise ValueError(f"Missing installation cycle log: {log}")
    return hashlib.sha256(log.read_bytes()).hexdigest()


def combine_cycles(first: dict, second: dict) -> dict:
    """Require identical package and source identities from both installation cycles."""
    if first.get("cycle") != 1 or second.get("cycle") != 2:
        raise ValueError("Expected ordered installation cycle records")
    for field in ("source_sha256", "packages"):
        if first.get(field) != second.get(field) or not second.get(field):
            raise ValueError(f"Installation cycles disagree: {field}")
    hashes = {str(row["cycle"]): row.get("log_sha256") for row in (first, second)}
    if not all(valid_digest(value) for value in hashes.values()):
        raise ValueError("Invalid installation cycle log digests")
    return {
        "source_sha256": second["source_sha256"],
        "packages": second["packages"],
        "installation_cycles": 2,
        "cycle_log_sha256": hashes,
        "status": "installed_consumers_passed",
    }


def valid_digest(value: object) -> bool:
    """Recognize an exact lowercase SHA-256 hexadecimal digest."""
    return isinstance(value, str) and re.fullmatch(r"[0-9a-f]{64}", value) is not None


def verify_cycle_logs(directory: Path, evidence: dict) -> None:
    """Reject missing or modified logs from either successful installation cycle."""
    hashes = evidence.get("cycle_log_sha256")
    if not isinstance(hashes, dict) or set(hashes) != {"1", "2"}:
        raise ValueError("Missing installation cycle log evidence")
    for cycle, expected in hashes.items():
        if not valid_digest(expected) or cycle_log_hash(
            directory / f"installed-cycle-{cycle}.log"
        ) != expected:
            raise ValueError(f"Installation cycle log changed: {cycle}")


def verify(root: Path, evidence: dict) -> None:
    """Reject stale source, incomplete cycle evidence, or substituted installed packages."""
    if (not isinstance(evidence, dict) or evidence.get("source_sha256") != source_digest(root)
            or evidence.get("installation_cycles") != 2
            or evidence.get("status") != "installed_consumers_passed"):
        raise ValueError("Missing or stale Debian installation qualification")
    hashes = evidence.get("cycle_log_sha256")
    if (
        not isinstance(hashes, dict)
        or set(hashes) != {"1", "2"}
        or not all(valid_digest(value) for value in hashes.values())
    ):
        raise ValueError("Missing or invalid installation cycle log digests")
    packages = evidence.get("packages")
    if not isinstance(packages, dict) or set(packages) != PACKAGES:
        raise ValueError("Incomplete package evidence")
    for name in sorted(PACKAGES):
        expected = packages[name]
        if not isinstance(expected, dict):
            raise ValueError(f"Invalid package evidence: {name}")
        digest = expected.get("archive_sha256")
        if not valid_digest(digest):
            raise ValueError(f"Invalid archive digest: {name}")
        if installed_identity(name) != {key: value for key, value in expected.items() if key != "archive_sha256"}:
            raise ValueError(f"Installed package changed: {name}")


def main() -> int:
    """Write one cycle record, or combine both after the second successful cycle."""
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("source_sha256")
    parser.add_argument("archives", nargs="+", type=Path)
    parser.add_argument("--cycle", required=True, type=int, choices=(1, 2))
    parser.add_argument("--first-cycle", type=Path)
    args = parser.parse_args()
    args.output.unlink(missing_ok=True)
    if (args.cycle == 2) != (args.first_cycle is not None):
        parser.error("The second cycle requires --first-cycle; the first does not")
    try:
        result = record(Path(__file__).resolve().parents[2], args.source_sha256, args.archives)
        result["cycle"] = args.cycle
        result["log_sha256"] = cycle_log_hash(
            args.output.parent / f"installed-cycle-{args.cycle}.log"
        )
        if args.first_cycle is not None:
            first = json.loads(args.first_cycle.read_text(encoding="utf-8"))
            result = combine_cycles(first, result)
            verify_cycle_logs(args.output.parent, result)
        with tempfile.TemporaryDirectory(dir=args.output.parent) as temporary:
            staged = Path(temporary) / args.output.name
            staged.write_text(json.dumps(result, indent=2) + "\n", encoding="utf-8")
            staged.replace(args.output)
    except (OSError, ValueError, KeyError, TypeError, subprocess.SubprocessError) as error:
        parser.error(str(error))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
