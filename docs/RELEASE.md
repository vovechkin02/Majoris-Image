# Release readiness — Majoris-Image 0.1.39

ImageKit is a reusable image display, conversion, crop and mutable canvas component. Its existing
viewing and conversion format inventory and native codecs are retained.
The current matched library and worker contract uses ABI 5. Specialist legacy authoring interfaces
are removed from the public API or remain private implementation work; see [product scope](product-scope.md) and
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

Before running the release gate, the release owner must set the authorized,
monitored maintainer identity in `debian/control` and the current entry in
`debian/changelog`. The placeholder address cannot qualify publication.
Change it before testing because it is part of the source fingerprint.

Supply the nine checksum-pinned licensed camera RAW files and independent
real-world image corpus described in [testing](TESTING.md), using absolute
fixture paths. Then run:

```sh
meson setup release-build -Dextended_tests=true -Dglycin=enabled \
  -Dsequence=enabled -Dultrahdr=enabled -Dintrospection=enabled \
  -Draw_fixtures=/absolute/path/raw -Dimage_corpus=/absolute/path/images.tsv
python3 tests/release/qualify.py release-build --preflight
sh tests/release/qualify-debian.sh release-build
```

The optional standalone preflight validates the configured full profile, authorized
maintainer and changelog signer, source identity and both fixture inventories without installing packages or claiming
test success. The package gate repeats it after reconfiguration, before any
package build or installed-package changes. The full gate still executes the
actual RAW and image-corpus tests.

The package gate creates a clean POSIX source tarball and matching ZIP from the current source,
verifies modes and source identity after extraction, builds all five Debian
packages without diagnostic or nocheck profiles, and runs both installation
cycles with the C, Vala, GI, Files, Photos, mutable canvas, typed pixel export,
HDR gain-map, thumbnail and concurrent consumer checks. Both cycles also run the entire public conversion matrix against the installed libraries and inspect the installed ABI 5 C header, VAPI and GIR scope. All five candidate
package versions must match the source changelog before installation. It verifies installed payloads against the produced package
checksum inventories after **each** installation cycle, requires identical package identities between cycles, and requires all mandatory native, GTK, security,
interoperability and extended tests, ABI comparisons and performance workload
execution. Every registered test in the selected full release suites must execute and pass; a skipped or omitted test is not a pass. Wayland platform tests remain separate target checks. Source changes invalidate the evidence. The lower-level
`qualify.py --variant full` is useful for developer regression runs but cannot
qualify a complete release.

The build's `meson-logs` directory contains fresh test logs, `debian-package.log`,
`installed-cycle-1.log`, `installed-cycle-2.log`, `package-cycle-1.json`, `package-evidence.json` and,
only after successful software qualification, `release-evidence.json`.
The latter identifies the source SHA-256, installed package payload inventories,
package archive hashes, required test count, exact qualification and performance log hashes, benchmark identities and raw raster observations, both installed-cycle log hashes and
outstanding qualification categories.
The exact candidate package files, source tarball and source ZIP are copied into
`release-artifacts` as soon as package compilation succeeds, even if later
qualification fails. Artifact presence alone does not establish qualification;
require fresh `release-evidence.json`. The protected release CI uploads these
alongside logs.
The performance gate requires every registered performance benchmark to execute successfully, including three isolated samples of each new raster workload. It removes stale log candidates and fingerprints the fresh Meson JSON log. Publication checks that log again and reconstructs the nine raster phase measurements (three observations each). A successful benchmark run is not a matched performance acceptance decision. The required consumer codec matrix exercises all 34 still encoder
identifiers in the full profile. Matched performance must include fingerprinted
ordinary preview, crop, thumbnail and GIF traversal requests in addition to
the existing scaling and lifecycle workloads. See [testing](TESTING.md).

## Independent candidate qualification

When the authorized maintainer or licensed fixtures are unavailable, use the
same disposable runner and complete mandatory codec stack. Do not invent
external evidence or disable native dependencies to obtain a passing result.

```sh
meson setup candidate-build -Dextended_tests=true -Dglycin=enabled \
  -Dsequence=enabled -Dultrahdr=enabled -Dintrospection=enabled
python3 tests/release/qualify.py candidate-build --variant candidate --preflight
sh tests/release/qualify-debian.sh --candidate candidate-build
```

This mode runs all selected unit, integration, security and extended suites,
requires the existing mandatory tests except the two external-corpus tests,
checks ABI 5, runs both installed package cycles with the full public
conversion matrix, and executes every registered performance benchmark.
Interoperability (licensed corpus) and physical platform checks are not
included in this candidate profile. It checks the same full codec feature
macros as release mode. The package runner still builds all five runtime and
development packages and verifies their exact installed payloads.

Both package profiles now run the 6 MP PNG diagnostic at levels 0, 1, 3, 6
and 9 against the installed library. Every level must have a positive elapsed
time and output size and identical decoded pixel fingerprint. The raw rows are
retained in the installation log; these are not matched performance results.
The editable metadata regression also runs against the installed public API,
including source deletion, crop, pixel mutation, removal and re-preservation.
The installed GI check exercises the standard precision, compression and
quality discovery API and compression level property.

Successful candidate runs produce `candidate-evidence.json` with status
`candidate_software_checked`. They do not produce `release-evidence.json`,
and explicitly record licensed corpus and release identity as not qualified.
Both reports are invalidated before a new packaged qualification starts
because the logs are shared. Candidate mode does not relax the formal release
or publication requirements; rerun the full release gate once its external
inputs are available. The existing 39 mandatory performance observations are
unchanged. The PNG diagnostic is additional correctness evidence, not a new
latency acceptance threshold in candidate qualification. The separate matched
performance gate in 0.1.38 additionally requires 41 workloads, including nine
raster/canvas phases, three separate process RSS peaks, and five PNG-level
timings with decoded pixel fingerprints and encoded sizes. See
[performance and fidelity closure](performance-fidelity.md#0138-matched-performance-and-consolidation-pass).

The candidate packages may also be used for independent actual application
integration recording; see [candidate application integration](target-qualification.md#candidate-application-integration).
This is not formal target or publication evidence. Formal target validation
now recomputes the 41-workload comparison from both hash-bound measurement
files; retain those files together with the matched report. The installed
consumer runner requires matching Core and GTK pkg-config API versions of at
least 5.0.0. Runtime package dependencies prevent mixed Core/GTK/worker/
thumbnailer versions during ordinary Debian package installation.

## Clean source packaging

From an extracted source ZIP or Git checkout on POSIX:

```sh
python3 tests/release/source_release.py --archive /tmp/majoris-image-source.tar.gz
python3 tests/release/source_release.py --zip /tmp/majoris-image-source.zip
python3 tests/release/check_release_modes.py /tmp/majoris-image-source.tar.gz
```

The helper inventories project-owned source directories, documentation,
fixtures, packaging and build definitions, normalizes archive metadata and
preserves executable modes in both TAR and ZIP archives. ZIP publication verifies every entry
against the source tree, including normalized Unix modes, content and unique names. Archive creation
stages the output before replacing the destination, and rejects source changes
during packaging. Generated build products, old `.deb` packages,
Debian staging trees and Python caches are not source inputs. The full source
fingerprint includes paths, normalized modes and file content, rather than only
C and Vala sources. It is independent of Git HEAD and works from a ZIP.
Extract ZIPs with a tool that preserves Unix executable modes; the archive
verification fails rather than silently accepting a non-executable build script.
The release records are diagnostic evidence, not cryptographic attestations of
a trusted runner. Keep them with the exact tested packages.

## Current status

The last independently supplied compiled evidence is Codex 0.1.30: 102 Meson
regressions, 117 Python policy tests, 45 performance benchmarks, 34 encoder
identities, 496 required ABI symbols and both installed-package cycles.
That evidence applies to its exact source, not 0.1.31–0.1.34. Repeat the
complete build, native tests, installed checks and performance qualification
against 0.1.34. The source-policy checks in this revision are documented in
[performance and fidelity closure](performance-fidelity.md). Physical HDR,
GPU, stylus and actual application qualification remain external.

Known software limitations include unverified generic Glycin ICC fallback,
perceptual gamut-boundary solving for arbitrary ICC LUT profiles (the actual
ICC LUT now handles destination conversion), colors outside the common Rec.2020 timed sequence
staging gamut, carrier-dependent
metadata retention and bounded full-frame fallback exports. See
[format scope](format-scope.md) and [metadata preservation](metadata-preservation.md).

## Final target and publication checks

Full production readiness requires actual Photos, Files, Paintbrush and Media integration,
matched target performance, calibrated physical HDR and wide-gamut display
measurements, and physical GPU measurements. Synthetic sample consumers and
policy tests do not substitute for these observations. Follow the [consumer integration guide](consumer-integration.md) and
[target qualification](target-qualification.md) and retain the original
measurements and observations outside the source tree. After the target check
passes, review the original evidence and run on the qualified system:

```sh
python3 tests/release/publication.py release-build /tmp/imagekit-target \
  /tmp/publication-evidence.json --reviewer 'Authorized reviewer name'
```

The checker verifies the current source fingerprint, matching software and
target records, the exact mandatory Meson qualification log, both installation cycle logs, the five package
archive hashes, the complete tested source TAR and ZIP including modes, and the
maintainer identity. It reruns the target evidence validator rather than
accepting a stale success record. It rejects missing or changed artifacts and
removes a previous output before validating. The final record is generated
only after all checks pass. It records the responsible reviewer and does not
claim to have published, signed, or uploaded anything. The contact syntax check
cannot verify address ownership or reviewer authority; these remain release
owner responsibilities.

The release owner must retain the complete original evidence, verify its
provenance, approve the remaining documented format limits, and publish the
exact checked artifacts using the organization's distribution/signing process.
No final evidence has been fabricated for this source archive.

## 0.1.35 candidate status

The 0.1.34 Codex candidate software qualification applies to the previous source
revision, not this release. Repeat native compilation, the complete candidate
qualification and installed regressions for the revised worker and native
codecs. Source-policy and archive checks alone do not establish native success.
See [physical authoring retirement](authoring-retirement.md).

## 0.1.36 candidate status

Requalify the updated exact APNG staging transport and source-aware parameter
queries, including installed conversion and introspection regressions. The
0.1.34 compiled evidence does not qualify 0.1.35 or 0.1.36.


## 0.1.43 candidate and target evidence

Run both candidate package cycles and the complete existing public conversion and
editable-metadata regressions. Transfer `candidate-evidence.json` (or formal
`release-evidence.json`) together with its original Meson qualification log,
performance qualification log and both installed-cycle logs. The target tool
copies and revalidates them before any application capture. Rerun matched
collection with the synchronized current harness: older raw measurements lacking
source identity are not eligible for target acceptance. See
[production qualification](production-qualification.md) and
[target qualification](target-qualification.md).
