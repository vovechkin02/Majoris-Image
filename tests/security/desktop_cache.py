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
                 duplicate: bool = False, width: int = 1, height: int = 1) -> bytes:
    """Create a bounded RGBA PNG with standard metadata but no Majoris stamp."""
    png = b"\x89PNG\r\n\x1a\n" + chunk(
        b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0))
    png += chunk(b"tEXt", b"Thumb::URI\0" + uri.encode())
    png += chunk(b"tEXt", b"Thumb::MTime\0" + str(mtime).encode())
    if size is not None:
        png += chunk(b"tEXt", b"Thumb::Size\0" + str(size).encode())
    if duplicate:
        png += chunk(b"tEXt", b"Thumb::URI\0" + uri.encode())
    row = b"\0" + b"\xff\x00\x00\xff" * width
    return png + chunk(b"IDAT", zlib.compress(row * height)) + chunk(b"IEND", b"")


def main() -> int:
    """Validate cache hits, misses, invalidation and cancellation across processes."""
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("client", type=Path)
    parser.add_argument("fixture", type=Path)
    parser.add_argument("--benchmark", action="store_true",
                        help="Measure four validated desktop cache paths")
    args = parser.parse_args()
    real_bwrap = shutil.which("bwrap")
    if real_bwrap is None:
        parser.error("Bubblewrap is required")
    with tempfile.TemporaryDirectory(prefix="majoris-desktop-cache-") as temporary:
        root = Path(temporary)
        source = root / ("image with spaces" + args.fixture.suffix)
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
                                    capture_output=True, timeout=60 if args.benchmark else 15)
            assert result.returncode == status, result.stderr.decode(errors="replace")
            return (root / output).read_bytes() if status == 0 else b""

        if args.benchmark:
            normal = desktop / "normal" / name
            larger = desktop / "large" / name

            def measure(phase: str, workers: int) -> bytes:
                """Measure a fresh client invocation and verify its cache publication."""
                previous = count()
                started = time.perf_counter_ns()
                png = run(phase)
                elapsed = (time.perf_counter_ns() - started) // 1000
                actual = count() - previous
                assert elapsed > 0 and actual == workers
                assert normal.read_bytes() == png
                assert b"Thumb::URI\0" + uri.encode() in png
                assert b"Majoris::SourceStamp\0" in png
                width, height = struct.unpack_from(">II", png, 16)
                assert 0 < width <= 128 and 0 < height <= 128
                print(f"Thumbnail-phase {phase} elapsed_us={elapsed} worker_starts={actual}")
                return png

            cold = measure("thumbnail-cold", 1)
            assert struct.unpack_from(">II", cold, 16) == (128, 96)
            assert measure("thumbnail-exact-hit", 0) == cold
            donor = run("prepare-larger", edge=256)
            assert struct.unpack_from(">II", donor, 16) == (256, 192)
            normal.unlink()
            reduced = measure("thumbnail-larger-reduce", 1)
            assert struct.unpack_from(">II", reduced, 16) == (128, 96)
            assert larger.read_bytes() == donor
            # A valid already-fitting donor is possible in any larger tier.
            # Reuse the generated identity and bytes, without fabricating a stamp.
            larger.write_bytes(reduced)
            normal.unlink()
            assert measure("thumbnail-larger-fit", 0) == reduced
            assert larger.read_bytes() == reduced
            assert not list(desktop.rglob("*.pending"))
            return 0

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
        # Exact lookup remains decode-free; get prefers the nearest valid larger tier.
        for directory in SIZES.values():
            (desktop / directory / name).unlink(missing_ok=True)
        timestamp = int(source.stat().st_mtime)
        larger = desktop / "large" / name
        extra = desktop / "x-large" / name
        largest = desktop / "xx-large" / name
        fitting = external_png(uri, timestamp, width=32, height=16)
        larger.write_bytes(fitting)
        extra.write_bytes(external_png(uri, timestamp, width=384, height=192))
        start_count = count()
        run("larger-lookup-miss", mode="lookup", status=3)
        assert not normal.exists() and count() == start_count
        assert run("larger-fit") == fitting and normal.read_bytes() == fitting
        assert count() == start_count and larger.read_bytes() == fitting

        # Skip a stale nearest tier and resize a larger external PNG in the sandbox.
        normal.unlink()
        larger.write_bytes(external_png(uri, timestamp - 1, width=256, height=128))
        larger_image = external_png(uri, timestamp, source.stat().st_size,
                                    width=384, height=192)
        extra.write_bytes(larger_image)
        largest.write_bytes(external_png(uri, timestamp, width=1024, height=1024))
        start_count = count()
        reduced = run("larger-reduced")
        assert struct.unpack_from(">II", reduced, 16) == (128, 64)
        assert count() == start_count + 1 and extra.read_bytes() == larger_image
        assert normal.read_bytes() == reduced
        assert b"Thumb::URI\0" + uri.encode() in reduced
        assert b"Thumb::Size\0" + str(source.stat().st_size).encode() in reduced
        assert b"Majoris::SourceStamp\0" not in reduced
        assert run("larger-reduced-hit", mode="lookup") == reduced
        assert count() == start_count + 1

        # Reuse must not promote a weak donor or accidentally read a symlink.
        normal.unlink()
        extra.unlink()
        extra.symlink_to(largest)
        largest.write_bytes(external_png(uri, timestamp - 1, width=1024, height=512))
        larger.unlink()
        start_count = count()
        fresh = run("larger-invalid-fallback")
        assert count() == start_count + 1 and b"Majoris::SourceStamp\0" in fresh
        assert extra.is_symlink()
        extra.unlink()
        largest.write_bytes(fresh)
        normal.unlink()
        start_count = count()
        assert run("larger-strong-fit") == fresh
        assert count() == start_count

        # A source change while the cached PNG is being reduced must not publish it.
        normal.unlink()
        largest.unlink()
        extra.write_bytes(external_png(uri, timestamp, width=384, height=192))
        start_count = count()
        changing = subprocess.Popen(command("larger-changed", 128, "get"),
                                    env=dict(env, CACHE_TEST_DELAY="0.8"))
        try:
            deadline = time.monotonic() + 5
            while count() == start_count and time.monotonic() < deadline:
                time.sleep(0.02)
            assert count() == start_count + 1
            os.utime(source, ns=((timestamp + 1) * 10**9, (timestamp + 1) * 10**9))
            assert changing.wait(timeout=15) != 0
            assert not normal.exists() and not (root / "larger-changed").exists()
        finally:
            if changing.poll() is None:
                changing.kill()
                changing.wait(timeout=5)
        assert not list(desktop.rglob("*.pending"))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
