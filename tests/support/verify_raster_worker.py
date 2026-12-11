"""Run the large raster regression and verify one real sandbox launch per native import."""

import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path


def main() -> int:
    """Wrap Bubblewrap only to record operation tokens, then execute the real sandbox."""
    if len(sys.argv) != 2:
        raise SystemExit("usage: verify_raster_worker.py TEST_EXECUTABLE")
    bwrap = shutil.which("bwrap")
    if bwrap is None:
        raise SystemExit("Bubblewrap is required")
    executable = Path(sys.argv[1]).resolve()
    with tempfile.TemporaryDirectory(prefix="imagekit-raster-worker-") as temporary:
        root = Path(temporary)
        log = root / "operations"
        wrapper = root / "bwrap"
        wrapper.write_text(
            "#!/usr/bin/python3\nimport os,sys\n"
            "with open(os.environ['RASTER_WORKER_LOG'], 'a') as log:\n"
            "    log.write(sys.argv[-5] + '\\n')\n"
            f"os.execv({bwrap!r}, [{bwrap!r}] + sys.argv[1:])\n"
        )
        wrapper.chmod(0o700)
        env = dict(os.environ, RASTER_WORKER_LOG=str(log),
                   PATH=f"{root}:{os.environ['PATH']}")
        status = subprocess.run([str(executable)], env=env, check=False).returncode
        if status != 0:
            return status
        operations = log.read_text().splitlines()
        if operations.count("import-raster") != 2:
            raise SystemExit(f"Expected two single-job native imports: {operations}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
