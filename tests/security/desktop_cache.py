"""Exercise standard desktop thumbnail interoperability and concurrent publication."""

import argparse
import hashlib
import os
import shutil
import struct
import subprocess
import tempfile
import time
import zlib
from pathlib import Path


SIZES = {128: "normal", 256: "large", 512: "x-large", 1024: "xx-large"}


def chunk(kind: bytes, payload: bytes) -> bytes:
    """Construct one checksummed PNG chunk for an independent cache fixture."""
    return (struct.pack(">I", len(payload)) + kind + payload +
            struct.pack(">I", zlib.crc32(kind + payload)))


def external_png(uri: str, mtime: int, size: int | None = None,
                 duplicate: bool = False) -> bytes:
    """Create a small PNG with standard metadata but no Majoris-specific stamp."""
    png = b"\x89PNG\r\n\x1a\n" + chunk(
        b"IHDR", struct.pack(">IIBBBBB", 1, 1, 8, 6, 0, 0, 0))
    png += chunk(b"tEXt", b"Thumb::URI\0" + uri.encode())
    png += chunk(b"tEXt", b"Thumb::MTime\0" + str(mtime).encode())
    if size is not None:
        png += chunk(b"tEXt", b"Thumb::Size\0" + str(size).encode())
    if duplicate:
        png += chunk(b"tEXt", b"Thumb::URI\0" + uri.encode())
    return (png + chunk(b"IDAT", zlib.compress(b"\0\xff\x00\x00\xff")) +
            chunk(b"IEND", b""))


def main() -> int:
    """Validate cache hits, misses, invalidation and cancellation across processes."""
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("client", type=Path)
    parser.add_argument("fixture", type=Path)
    args = parser.parse_args()
    real_bwrap = shutil.which("bwrap")
    if real_bwrap is None:
        parser.error("Bubblewrap is required")
    with tempfile.TemporaryDirectory(prefix="majoris-desktop-cache-") as temporary:
        root = Path(temporary)
        source = root / "image with spaces.png"
        shutil.copyfile(args.fixture, source)
        timestamp = int(time.time()) - 10
        os.utime(source, ns=(timestamp * 10**9, timestamp * 10**9))
        uri = source.as_uri()
        name = hashlib.md5(uri.encode(), usedforsecurity=False).hexdigest() + ".png"
        desktop = root / "cache" / "thumbnails"
        log = root / "starts"
        wrapper = root / "bwrap"
        wrapper.write_text(
            "#!/usr/bin/python3\nimport os,sys,time\n"
            "with open(os.environ['CACHE_TEST_LOG'], 'a') as log: log.write('start\\n')\n"
            "time.sleep(float(os.environ.get('CACHE_TEST_DELAY', '0')))\n"
            f"os.execv({real_bwrap!r}, [{real_bwrap!r}] + sys.argv[1:])\n"
        )
        wrapper.chmod(0o700)
        env = dict(os.environ, XDG_CACHE_HOME=str(root / "cache"),
                   CACHE_TEST_LOG=str(log), PATH=f"{root}:{os.environ['PATH']}")

        def count() -> int:
            """Count sandbox worker starts independently of cache output."""
            return len(log.read_text().splitlines()) if log.exists() else 0

        def command(output: str, edge: int, mode: str) -> list[str]:
            """Build the typed desktop-cache fixture invocation."""
            return [str(args.client.resolve()), uri, str(root / output), str(edge), mode]

        def run(output: str, edge: int = 128, mode: str = "get", status: int = 0) -> bytes:
            """Run a bounded cache request and verify its exit status."""
            result = subprocess.run(command(output, edge, mode), env=env,
                                    capture_output=True, timeout=15)
            assert result.returncode == status, result.stderr.decode(errors="replace")
            return (root / output).read_bytes() if status == 0 else b""

        assert run("absent", mode="lookup", status=3) == b""
        assert count() == 0 and not desktop.exists()
        run("invalid", edge=64, status=1)
        desktop.mkdir(mode=0o700, parents=True)
        for directory in SIZES.values():
            (desktop / directory).mkdir(mode=0o700)
        normal = desktop / "normal" / name
        original = external_png(uri, timestamp)
        normal.write_bytes(original)
        normal.chmod(0o600)
        assert run("external", mode="lookup") == original
        assert run("external-get") == original and count() == 0
        for invalid in (external_png(uri + "-wrong", timestamp),
                        external_png(uri, timestamp - 1),
                        external_png(uri, timestamp, source.stat().st_size + 1),
                        external_png(uri, timestamp, duplicate=True), b"invalid"):
            normal.write_bytes(invalid)
            run("miss", mode="lookup", status=3)
        assert count() == 0

        for edge, directory in SIZES.items():
            generated = run(f"generated-{edge}", edge=edge)
            entry = desktop / directory / name
            assert entry.read_bytes() == generated
            assert entry.stat().st_mode & 0o777 == 0o600
            assert b"Thumb::Size\0" in generated and b"Majoris::SourceStamp\0" in generated
            assert run(f"cached-{edge}", edge=edge, mode="lookup") == generated
        assert count() == 4
        assert not (root / "cache" / "majoris-image" / "thumbnails-v2").exists()

        # A same-second modification invalidates Majoris entries via their stronger stamp.
        os.utime(source, ns=(timestamp * 10**9, timestamp * 10**9 + 123456789))
        run("same-second-miss", mode="lookup", status=3)
        start_count = count()
        commands = [subprocess.Popen(command(f"parallel-{index}", 128, "get"),
                                     env=dict(env, CACHE_TEST_DELAY="0.4"),
                                     stdout=subprocess.PIPE, stderr=subprocess.PIPE)
                    for index in range(4)]
        try:
            for process in commands:
                _, error = process.communicate(timeout=15)
                assert process.returncode == 0, error.decode(errors="replace")
        finally:
            for process in commands:
                if process.poll() is None:
                    process.kill()
                    process.communicate(timeout=5)
        assert count() == start_count + 1
        assert all((root / f"parallel-{index}").read_bytes() == normal.read_bytes()
                   for index in range(4))

        # A final-component symlink is not read or overwritten through its target.
        target = root / "target.png"
        target.write_bytes(normal.read_bytes())
        normal.unlink()
        normal.symlink_to(target)
        run("symlink-miss", mode="lookup", status=3)
        run("symlink-repair")
        assert not normal.is_symlink() and target.read_bytes() != b""
        assert target.read_bytes() == (root / "parallel-0").read_bytes()

        # An unsafe directory is a cache miss; generation still succeeds uncached.
        large = desktop / "large"
        large.chmod(0o755)
        previous = (large / name).read_bytes()
        run("unsafe-miss", 256, "lookup", 3)
        run("unsafe-generate", 256)
        assert (large / name).read_bytes() == previous
        large.chmod(0o700)

        # Cancellation of a waiting consumer must not publish output or stop the producer.
        normal.unlink()
        start_count = count()
        producer = subprocess.Popen(command("producer", 128, "get"),
                                    env=dict(env, CACHE_TEST_DELAY="1"))
        waiter = None
        try:
            deadline = time.monotonic() + 5
            while count() == start_count and time.monotonic() < deadline:
                time.sleep(0.02)
            assert count() == start_count + 1
            waiter = subprocess.Popen(command("canceled", 128, "get"), env=env)
            time.sleep(0.2)
            waiter.terminate()
            assert waiter.wait(timeout=10) != 0
            assert producer.wait(timeout=15) == 0
            assert not (root / "canceled").exists() and count() == start_count + 1
        finally:
            for process in (producer, waiter):
                if process is not None and process.poll() is None:
                    process.kill()
                    process.wait(timeout=5)
        # A change during decoding must not publish or return a stale thumbnail.
        normal.unlink()
        start_count = count()
        changing = subprocess.Popen(command("changed", 128, "get"),
                                    env=dict(env, CACHE_TEST_DELAY="0.8"))
        try:
            deadline = time.monotonic() + 5
            while count() == start_count and time.monotonic() < deadline:
                time.sleep(0.02)
            assert count() == start_count + 1
            os.utime(source, ns=((timestamp + 1) * 10**9, (timestamp + 1) * 10**9))
            assert changing.wait(timeout=15) != 0
            assert not normal.exists() and not (root / "changed").exists()
        finally:
            if changing.poll() is None:
                changing.kill()
                changing.wait(timeout=5)
        assert not list(desktop.rglob("*.pending"))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
