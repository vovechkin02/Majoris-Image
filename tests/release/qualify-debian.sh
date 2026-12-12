#!/bin/sh
# Run the complete release gate on a disposable, provisioned Debian runner.
set -eu
variant=release
if [ "${1:-}" = "--candidate" ]; then
    variant=candidate
    shift
fi
if [ "$#" -ne 1 ]; then
    echo "Usage: $0 [--candidate] RELEASE_BUILD" >&2
    exit 2
fi
build=$(realpath "$1")
root=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
cd "$root"
[ "$(id -u)" -ne 0 ] || { echo "Run worker and package builds as an unprivileged user" >&2; exit 2; }
[ -f "$build/meson-info/meson-info.json" ] || { echo "Configure the release build first" >&2; exit 2; }
python3 - "$build" "$root" <<'PYTHON'
import json
import sys
from pathlib import Path

build, root = map(Path, sys.argv[1:])
info = json.loads((build / "meson-info/meson-info.json").read_text())
if Path(info["directories"]["source"]).resolve() != root.resolve():
    raise SystemExit("Release build is configured for a different source tree")
PYTHON
mkdir -p "$build/meson-logs"
evidence="$build/meson-logs/package-evidence.json"
first_cycle="$build/meson-logs/package-cycle-1.json"
rm -f "$first_cycle" "$evidence" "$build/meson-logs/release-evidence.json" \
    "$build/meson-logs/candidate-evidence.json" \
    "$build/meson-logs/debian-package.log" "$build/meson-logs/installed-cycle-1.log" \
    "$build/meson-logs/installed-cycle-2.log" \
    "$build/meson-logs/qualification.json" "$build/meson-logs/testlog-qualification.json" \
    "$build/meson-logs/raw-preflight.json" \
    "$build/meson-logs/performance-qualification.json" \
    "$build/meson-logs/benchmarklog-performance-qualification.json" \
    "$build/meson-logs/testlog-performance-qualification.json"
rm -rf -- "$build/release-artifacts"
# Fail on incomplete profiles or missing licensed fixtures before building or
# modifying the installed package set. The final gate still runs real tests.
meson setup --reconfigure "$build"
python3 tests/release/qualify.py "$build" --variant "$variant" --preflight
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
mkdir "$work/source"
digest=$(python3 tests/release/source_release.py --archive "$work/source.tar.gz")
python3 tests/release/check_release_modes.py "$work/source.tar.gz"
[ "$(python3 tests/release/source_release.py --zip "$work/source.zip")" = "$digest" ]
tar -xzf "$work/source.tar.gz" -C "$work/source"
[ "$(python3 tests/release/source_release.py --source "$work/source")" = "$digest" ]
(
    cd "$work/source" || exit 1
    # The full release must never inherit diagnostic or nocheck profiles.
    unset DEB_BUILD_PROFILES DEB_BUILD_OPTIONS
    dpkg-buildpackage -us -uc -b
) > "$build/meson-logs/debian-package.log" 2>&1 || {
    cat "$build/meson-logs/debian-package.log" >&2
    exit 1
}
set -- "$work"/libmajoris-image5_*.deb "$work"/libmajoris-image-gtk4-5_*.deb \
    "$work"/libmajoris-image-dev_*.deb "$work"/majoris-image-worker_*.deb \
    "$work"/majoris-image-thumbnailer_*.deb
[ "$#" -eq 5 ]
version=$(dpkg-parsechangelog -S Version)
for package in "$@"; do
    test -f "$package"
    [ "$(dpkg-deb -f "$package" Version)" = "$version" ] || {
        echo "Candidate package version does not match source: $package" >&2
        exit 1
    }
done
# Keep exact candidate packages even if a later test fails. Only fresh release
# evidence establishes qualification; artifact presence does not.
mkdir "$build/release-artifacts"
cp "$work/source.tar.gz" "$work/source.zip" "$@" "$build/release-artifacts/"
meson compile -C "$build"
for cycle in 1 2; do
    installed=$(dpkg-query -W -f='${db:Status-Status} ${Package}\n' \
        libmajoris-image-dev libmajoris-image-gtk4-5 majoris-image-thumbnailer \
        libmajoris-image5 majoris-image-worker 2>/dev/null | awk '$1 == "installed" { print $2 }')
    if [ -n "$installed" ]; then
        # dpkg-query emits one fixed Debian package name per line.
        sudo apt-get remove -y $installed
    fi
    test ! -e /usr/libexec/majoris-image-worker
    sudo apt-get install -y "$@"
    (
        MAJORIS_TEST_STRESS=1 python3 tests/release/installed_consumers.py "$build/tests/large.tiff" &&
        python3 tests/release/installed_consumers.py --gainmap
    ) > "$build/meson-logs/installed-cycle-$cycle.log" 2>&1 || {
        cat "$build/meson-logs/installed-cycle-$cycle.log" >&2
        exit 1
    }
    if [ "$cycle" -eq 1 ]; then
        python3 tests/release/package_evidence.py "$first_cycle" "$digest" "$@" --cycle 1
    else
        python3 tests/release/package_evidence.py "$evidence" "$digest" "$@" \
            --cycle 2 --first-cycle "$first_cycle"
    fi
done
python3 tests/release/qualify.py "$build" --variant "$variant" --installed --package-evidence "$evidence"
