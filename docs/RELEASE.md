# Release readiness — ImageKit 2.0.1

ImageKit is a reusable image display, conversion and crop control. Its existing
viewing and conversion format inventory, native codecs, ABI 2 and worker
protocol compatibility are retained. Specialist legacy authoring interfaces
remain compatibility-only; see [product scope](product-scope.md) and
[format coverage](format-scope.md).

## Full software qualification

Run on a disposable, provisioned Debian 13 runner as an unprivileged user
with working Bubblewrap namespaces, Xvfb, the complete vendor codec stack,
GI and permission to install/remove the five local packages using `sudo`.
Use the dependencies in `debian/control` and [HDR build](hdr-build.md),
including the compatible libheif, libavif, libjxl, iccDEV and libuhdr builds.
Do not substitute reduced package profiles. The diagnostic CI dependency
installer also needs the mandatory vendor codec packages in its configured
trusted apt repositories; a stock Trixie repository alone is not sufficient. The release runner deliberately
removes and reinstalls packages; do not use it on a production desktop.

Supply the nine checksum-pinned licensed camera RAW files and independent
real-world image corpus described in [testing](TESTING.md). Then run:

```sh
meson setup release-build -Dextended_tests=true -Dglycin=enabled \
  -Dsequence=enabled -Dultrahdr=enabled -Dintrospection=enabled \
  -Draw_fixtures=/absolute/path/raw -Dimage_corpus=/absolute/path/images.tsv
sh tests/release/qualify-debian.sh release-build
```

This command creates a clean POSIX source tarball from the current source,
verifies modes and source identity after extraction, builds all five Debian
packages without diagnostic or nocheck profiles, and runs both installation
cycles with the C, Vala, GI, Files, Photos, HDR gain-map, thumbnail and concurrent
consumer checks. It verifies installed payloads against the produced package
checksum inventories and requires all mandatory native, GTK, security,
interoperability and extended tests, ABI comparisons and performance workload
execution. Source changes invalidate the evidence. The lower-level
`qualify.py --variant full` is useful for developer regression runs but cannot
qualify a complete release.

The build's `meson-logs` directory contains fresh test logs, `debian-package.log`,
`installed-cycle-1.log`, `installed-cycle-2.log`, `package-evidence.json` and,
only after successful software qualification, `release-evidence.json`.
The latter identifies the source SHA-256, installed package payload inventories,
package archive hashes, test count and outstanding qualification categories.
The successful run copies the exact tested package files and source tarball into
`release-artifacts`. The protected release CI uploads these alongside logs.
A successful benchmark run is not a matched performance acceptance decision.

## Clean source packaging

From an extracted source ZIP or Git checkout on POSIX:

```sh
python3 tests/release/source_release.py --archive /tmp/majoris-image-source.tar.gz
python3 tests/release/check_release_modes.py /tmp/majoris-image-source.tar.gz
```

The helper inventories project-owned source directories, documentation,
fixtures, packaging and build definitions, normalizes archive metadata and
preserves executable modes. Generated build products, old `.deb` packages,
Debian staging trees and Python caches are not source inputs. The full source
fingerprint includes paths, normalized modes and file content, rather than only
C and Vala sources. It is independent of Git HEAD and works from a ZIP.
Extract ZIPs with a tool that preserves Unix executable modes; the archive
verification fails rather than silently accepting a non-executable build script.
The release records are diagnostic evidence, not cryptographic attestations of
a trusted runner. Keep them with the exact tested packages.

## Current status and publication requirements

The latest historical Codex snapshot reported 85/88 test suites passed and
three failures: ICC.2 spectral execution, PQ/HLG HEIF sequence metadata and
Lossless JPEG public export (HDR JPEG XL conversion). Stabilization Priority 3
changed the corresponding paths; no fresh full Codex run is bundled to confirm
closure. Do not publish on the strength of the old result. No test is disabled.
See the [current stabilization report](verification/verification-stabilization-priority7.md).

Full production readiness additionally requires actual consumer application
integration (Photos, Files and Media repositories), target-system matched
performance measurements, and calibrated physical HDR and wide-gamut display
qualification using [the HDR presentation procedure](hdr-presentation.md).
The headless/GTK sample consumers do not substitute for the complete apps.
Physical GPU measurements and the matched benchmark process are documented in
[testing](TESTING.md). Generic Glycin ICC fallback remains limited by upstream
color-state attestation; some wide-gamut SDR sequences still stage in sRGB.
These restrictions are not resolved by release tooling. An authorized release
owner must replace `packages@majoris.invalid` with a monitored maintainer
address in the Debian control and changelog before distribution.
