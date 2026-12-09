"""Validate generated desktop metadata against the public thumbnail command."""

import argparse
import configparser
import os
import struct
import subprocess
import tempfile
from pathlib import Path


def main() -> int:
    """Verifies desktop thumbnailer registration and its advertised MIME types."""
    parser = argparse.ArgumentParser(description=__doc__)
    for field in (
        "thumbnailer",
        "registration",
        "source_fixtures",
        "generated",
        "generator",
        "template",
    ):
        parser.add_argument(field, type=Path)
    parser.add_argument("mode", choices=("native", "glycin"))
    args = parser.parse_args()
    thumbnailer, registration = args.thumbnailer, args.registration
    source_fixtures, generated = args.source_fixtures, args.generated
    generator, template = args.generator, args.template
    mode = args.mode
    generator, template = generator.resolve(), template.resolve()
    thumbnailer = thumbnailer.resolve()
    source_fixtures = source_fixtures.resolve()
    generated = generated.resolve()
    config = configparser.ConfigParser(interpolation=None)
    config.read(registration)
    desktop = config["Thumbnailer Entry"]
    assert desktop["Exec"].endswith(" %u %o %s")
    assert desktop["Exec"].startswith(desktop["TryExec"])
    mimes = desktop["MimeType"].rstrip(";").split(";")
    assert len(mimes) == len(set(mimes))
    assert {"image/jpeg", "image/png", "image/tiff", "image/x-exr"} <= set(mimes)

    cases = [
        ("image/png", source_fixtures / "rgb16.png", (24, 16)),
        ("image/tiff", generated / "orientation-6.tiff", (2, 3)),
        ("image/x-exr", source_fixtures / "multipart.exr", (32, 16)),
        ("image/svg+xml", source_fixtures / "vector.svg", None),
        ("image/gif", generated / "animated.gif", (8, 8)),
        ("image/webp", generated / "animated.webp", (8, 8)),
        ("image/jp2", generated / "jpeg2000.jp2", (8, 8)),
        ("image/apng", generated / "partial.apng", (2, 1)),
        ("image/qoi", generated / "fallback.qoi", (2, 1)),
    ]
    with tempfile.TemporaryDirectory(prefix="majoris-registration-test-") as tmp:
        root = Path(tmp)
        configs = root / "glycin-loaders" / "1+" / "conf.d"
        configs.mkdir(parents=True)
        (configs / "arbitrary.conf").write_text(
            "[loader:image/x-majoris-test]\nExec=/usr/bin/true\n"
            "[loader:image/x-majoris-no-executable]\nExec=/missing/decoder\n"
        )
        clean_env = dict(os.environ, XDG_DATA_HOME=tmp, XDG_DATA_DIRS=tmp)

        def run_generator(name, selected, env):
            """Invokes the installed thumbnailer registration generator and checks its
            result.
            """
            target = root / name
            subprocess.run(
                [generator, template, target, desktop["TryExec"], selected],
                env=env,
                check=True,
                timeout=10,
            )
            result = configparser.ConfigParser(interpolation=None)
            result.read(target)
            return set(result["Thumbnailer Entry"]["MimeType"].rstrip(";").split(";"))

        invalid = root / "invalid.thumbnailer"
        for selected in ("NATIVE", "native ", "unknown", ""):
            response = subprocess.run(
                [generator, template, invalid, desktop["TryExec"], selected],
                env=clean_env,
                capture_output=True,
                check=False,
                timeout=10,
            )
            assert response.returncode != 0 and not invalid.exists()
        response = subprocess.run(
            [generator, root / "missing-template", invalid, desktop["TryExec"], "baseline"],
            env=clean_env,
            capture_output=True,
            check=False,
            timeout=10,
        )
        assert response.returncode != 0 and not invalid.exists()
        native = run_generator("native.thumbnailer", "native", clean_env)
        glycin = run_generator("simulated.thumbnailer", "glycin", clean_env)
        assert glycin - native == {"image/x-majoris-test"}
        assert set(mimes) <= native
        assert run_generator("baseline.thumbnailer", "baseline", clean_env) == set(
            mimes
        )
        available = run_generator("default.thumbnailer", "system", os.environ)
        assert available == run_generator("explicit.thumbnailer", mode, os.environ)
        system_without = run_generator("without.thumbnailer", "system", clean_env)
        assert system_without == (glycin if mode == "glycin" else native)
        assert set(mimes) <= available
        assert "image/x-canon-cr2" in native
        empty_plugins = root / "no-plugins"
        empty_plugins.mkdir()
        reduced = run_generator(
            "reduced.thumbnailer",
            "native",
            dict(clean_env, LIBHEIF_PLUGIN_PATH=str(empty_plugins)),
        )
        assert (
            reduced <= native and {"image/png", "image/tiff", "image/x-exr"} <= reduced
        )

        out = Path(tmp) / "out.png"
        failed = subprocess.run(
            [
                str(thumbnailer),
                (source_fixtures / "corrupt.bin").as_uri(),
                str(out),
                "48",
            ],
            env=dict(os.environ, XDG_CACHE_HOME=tmp),
            check=False,
            capture_output=True,
            timeout=10,
        )
        assert failed.returncode != 0 and not out.exists()
        for mime, fixture, size in cases:
            if mime not in available:
                print(f"{mime} omitted by this build")
                continue
            if mime == "image/jp2" and fixture.stat().st_size == 0:
                print("JPEG 2000 sample generation unavailable in this build")
                continue
            subprocess.run(
                [str(thumbnailer), fixture.as_uri(), str(out), "48"],
                env=dict(os.environ, XDG_CACHE_HOME=tmp),
                check=True,
                timeout=10,
            )
            png = out.read_bytes()
            assert png.startswith(b"\x89PNG\r\n\x1a\n") and b"Thumb::URI" in png
            width, height, depth = struct.unpack_from(">IIB", png, 16)
            assert 0 < width <= 48 and 0 < height <= 48 and depth == 8
            if size:
                assert (width, height) == size, (mime, width, height, size)
            if mime in ("image/qoi", "image/x-exr"):
                assert png[25] == 6  # RGB with alpha
            print(f"{mime}: {width}x{height} SDR thumbnail")
        assert not (Path(tmp) / "majoris-image" / "thumbnails-v2").exists(), (
            "The desktop thumbnailer must not populate the private preview cache"
        )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
