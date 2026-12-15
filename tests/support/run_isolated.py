"""Run a test in a private home and XDG environment without hiding its display."""

import os
import subprocess
import sys
import tempfile
from pathlib import Path


def isolated_environment(root: Path) -> dict[str, str]:
    """Create private writable directories while retaining display/session access."""
    environment = os.environ.copy()
    # Xlib normally locates this file relative to HOME; keep the original cookie.
    if environment.get("DISPLAY") and not environment.get("XAUTHORITY"):
        authority = Path.home() / ".Xauthority"
        if authority.is_file():
            environment["XAUTHORITY"] = str(authority)
    for key in ("HOME", "XDG_CONFIG_HOME", "XDG_CACHE_HOME", "XDG_DATA_HOME",
                "XDG_STATE_HOME", "TMPDIR"):
        directory = root / key.lower()
        directory.mkdir(mode=0o700)
        environment[key] = str(directory)
    environment["PYTHONDONTWRITEBYTECODE"] = "1"
    return environment


def main() -> int:
    """Forward child status and clean private files; Meson owns test deadlines."""
    if len(sys.argv) < 2:
        print("Expected a test command", file=sys.stderr)
        return 2
    try:
        with tempfile.TemporaryDirectory(prefix="majoris-test-") as directory:
            result = subprocess.run(
                sys.argv[1:], env=isolated_environment(Path(directory)),
                check=False,
            )
            return result.returncode if result.returncode >= 0 else 1
    except OSError as error:
        print(f"Test execution failed: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
