# Target-system qualification

The installed example consumers demonstrate ImageKit API compatibility, not
integration into the complete Majoris Photos, Files, Paintbrush or Media applications.
Use this procedure on the actual target desktop after a fresh successful
[software and Debian package qualification](RELEASE.md). The target record is
an operator-reviewed record of actual observations, not a replacement for the
software gate, a calibrated instrument or an independent attestation.

## Prepare the target record

Install the exact five packages from `release-artifacts` on the target system.
Use a POSIX checkout or mode-preserving extracted source archive matching the
software evidence. Verify that the target is a real graphical session on the
GPU being tested; do not use Xvfb or the Cairo renderer for physical evidence.

```sh
python3 tests/release/target_qualification.py prepare /tmp/imagekit-target \
  --software /path/to/release-build/meson-logs/release-evidence.json
```

The command verifies the full source fingerprint and the installed package
payload identities. It requires a new directory outside the source tree and
copies the software evidence and its exact test, performance and two installation
cycle logs into the worksheet. Keep all four logs next to the input software
evidence; a status-only JSON is insufficient. Preparation, live capture and
final checking revalidate the copied logs and required profile. It creates
`target-record.json` with
unchecked application scenarios and measurement slots, plus the 18 generated
reference PNGs in `patches/`. Blank records are not successful tests. Preserve
the evidence directory outside the source archive.

## Candidate application integration

Application testing can begin before formal publication prerequisites are
available. Install the exact five packages from a successful candidate run.
Prepare a separate worksheet using the candidate software evidence:

```sh
python3 tests/release/target_qualification.py prepare /tmp/imagekit-integration \
  --candidate --software /path/to/candidate-build/meson-logs/candidate-evidence.json
```

Use the same actual application capture and workflow instructions below, but
pass `--candidate` to every `capture-app` invocation and use the candidate
worksheet directory. After completing the required application scenarios and
recording their performance observations, run:

```sh
python3 tests/release/target_qualification.py check /tmp/imagekit-integration \
  --candidate
```

The candidate check requires all actual application scenarios, including real
stylus observations where specified, but does not require calibrated display
patch measurements or matched CPU/GPU acceptance. It writes only
`candidate-integration-evidence.json`, with status
`recorded_candidate_integration_checks_passed` and `publication_eligible: false`.
It cannot substitute for formal target evidence. The profile is bound to the
software fingerprint and cannot be upgraded by renaming the report. When the
formal release packages are ready, prepare a new release worksheet and repeat
the checks against those exact packages.

## Actual Photos, Files, Paintbrush and Media workflows

Follow the [consumer integration guide](consumer-integration.md). Build the real
applications using their own documented build procedures and
the installed ImageKit development interfaces, not local copies of ImageKit.
Open each application, load an image or decoded frame so its ImageKit libraries
are mapped, and record the process while it is still running:

```sh
python3 tests/release/target_qualification.py capture-app /tmp/imagekit-target \
  --application photos --pid "$PHOTOS_PID" --revision "$PHOTOS_REVISION"
python3 tests/release/target_qualification.py capture-app /tmp/imagekit-target \
  --application files --pid "$FILES_PID" --revision "$FILES_REVISION"
python3 tests/release/target_qualification.py capture-app /tmp/imagekit-target \
  --application paintbrush --pid "$PAINTBRUSH_PID" --revision "$PAINTBRUSH_REVISION"
python3 tests/release/target_qualification.py capture-app /tmp/imagekit-target \
  --application media --pid "$MEDIA_HOST_PID" --revision "$MEDIA_REVISION"
```

Supply the real process IDs and exact application build revisions. Media can
be a library in an application host; in that case record the actual host
process and identify the Media and host revisions in the revision description.
The capture reads `/proc/PID/exe` and `/proc/PID/maps` as the application user,
records the executable fingerprint, and checks the mapped Core library (and
GTK library for Photos, Files and Paintbrush) against the installed Debian library paths.
The mapping device and inode must also match the installed file; a path string
alone is not sufficient. The executable and mapped libraries are checked again
before recording. A substituted library, duplicate build, exited process or
inaccessible mapping blocks capture. Mapping identity alone does not prove that the
application invokes the correct API. Complete every scenario in the record.
Every successful `capture-app` resets that application's scenario results and
performance measurements, including the workload budgets. Capture before testing;
repeat its observations after recapture. Other application records remain intact.
Prior raw evidence files are retained for traceability, but are not automatically
reused.

For each scenario retain a log, screenshot where relevant, exported image
comparison, or other direct observation. Fill `result` with `passed` only
when the workflow and its fidelity checks succeed; use `failed` or
`not_tested` otherwise. Describe the actual outcome in `notes` and set
`evidence` to a relative file path within the evidence directory. Reuse a
log only when it contains the individual scenario's observations. Run the
Media cases using actual decoded frame delivery and real Motion/Live Photo
companions, not a synthetic viewer-only substitute. Paintbrush must exercise real host-owned
pixel writes, mouse and stylus contacts, snapshot save/reopen, fitted and
actual-size presentation at both display scales, and HDR/SDR conversion using
the installed ImageCanvas and Core. Check fallback color provenance when
importing and exporting edited pixels. Files must demonstrate larger-tier reuse
and invalidation, retaining observations of worker launches or equivalent
source-decode instrumentation. Record unavailable stylus
hardware or an unavailable application as not tested; neither qualifies publication.

For each application choose a representative workload (e.g., opening a
photograph and rendering its first preview, changing a file selection to a
ready thumbnail/preview, or delivering a decoded Media frame to the viewer).
Record the fixture, conditions and measurement method in `workload` and the
raw observation log. Set the acceptance limits for median latency in
milliseconds and peak process RSS in MiB before testing; choose limits for
the actual hardware and application. Record at least three measured latency
samples and the peak RSS. The checker calculates the median and rejects
exceeded budgets. These are application-level acceptance measurements, not
automatically matched before-and-after comparisons.

## Physical display measurements

Follow the [physical display procedure](hdr-presentation.md#physical-display-procedure).
Record the two required configurations (SDR and HDR); add further configuration
objects if testing more monitors, compositor preferences or renderer modes.
The same monitor operating in two modes is acceptable; monitor-switch tests
must record which transitions were actually available. Record instrument and
calibration information, ambient conditions, patch geometry, GPU, driver,
GTK, compositor, renderer and the independent target basis for each
configuration. Set the display mode and HDR state independently of the demo.

For every one of the 18 patches under both `automatic` and `sdr`, fill the
following fields:

- `target`: `[luminance_cd_per_m2, CIE_x, CIE_y]` for the physical display
  under that policy, independently established before measurement.
- `tolerance`: positive absolute tolerances for the same three quantities,
  chosen and justified before testing. Input reference nits are not
  necessarily the physical target after compositor tone mapping.
- `measured`: actual instrument readings in the same units and order.
- `presentation_status`: `HDR_SUBMITTED` for PQ/HLG patches under automatic
  policy on an HDR configuration; `SDR_TONE_MAPPED` for those patches in
  SDR policy or on an SDR configuration; `SDR` for SDR patches. Use the demo's
  actual diagnostic and the public `presentation_status` property; do not
  report a native HDR scanout status from texture submission alone.

Attach the actual instrument log, independent target and tolerance basis as
`measurement_evidence` (a single evidence log can reference additional raw
files). Each configuration has 36 measurements. The initial two configurations
therefore require 72 measured rows; reference PNGs cannot be substituted for
observations. Also record the four qualitative display scenarios, including
alpha/reference-white checks, rapid policy changes, monitor/output transitions
and preview/tile/crop/animation agreement. Missing hardware or an unsupported
configuration remains blocked. A human must review the measurement procedure,
calibration and suitability of the targets/tolerances; the checker only tests
the recorded values against them.

## Matched performance and candidate GPU evidence

Use the existing [matched performance procedure](TESTING.md#matched-debian-and-physical-gpu-qualification-v18)
with a suitable earlier source ZIP, on the same target machine. Include the
`--require-gpu` option and let the runner locate its own freshly built
candidate benchmark (do not supply an unrelated GPU executable or fixture):

```sh
python3 tests/release/qualify_matched.py \
  --baseline-archive /path/to/earlier-source.zip \
  --source "$PWD" --workdir /tmp/imagekit-matched \
  --output /tmp/imagekit-target/matched.json --require-gpu --samples 7
```

Set `matched_performance` in the target record to `matched.json`. Copy the
raw measurement JSON files listed in `reference.measurement_file` and
`candidate.measurement_file` in that report to separate local files in the
target evidence directory. Set `matched_baseline_measurements` and
`matched_candidate_measurements` to their relative paths. Keep the raw
measurement directories and logs as well. The matched runner records the complete prepared reference and candidate source
fingerprints, the shared harness fingerprint and the SHA-256 of both JSON inputs; the target validator checks those hashes and
reruns the existing comparison over all 41 mandatory workloads. Each raw report
must also identify the matching source and current harness. Older diagnostic
reports without these bindings must be collected again. A status-only
report, missing workload or changed raw measurement cannot pass. The report must identify the
current complete source digest, pass the existing matched CPU acceptance
policy and have nonzero measured candidate-process GPU residency. This is
not a matched GPU regression comparison or proof of physical HDR scanout.
The GPU counters exclude the compositor's allocations.

## Validate the completed record

Set `operator` and `session` in `target-record.json` to identify the test
session and responsible reviewer. Then run:

```sh
python3 tests/release/target_qualification.py check /tmp/imagekit-target
```

The checker revalidates installed packages and source, verifies the generated
reference files, checks all scenarios and application budgets, compares the
measurement rows, verifies the matched report and records SHA-256 hashes of
referenced evidence. Incomplete or failed records exit nonzero and do not
leave a current `target-evidence.json`. A complete record produces status
`recorded_target_checks_passed` with `operator_review_required: true`.
The result establishes internal consistency of the supplied evidence, not
independent proof of the observations. It does not change the library's
presentation status, mark an unmeasured monitor qualified, or replace the
release owner's final review. Retain the original observations and review
all evidence before publication.

## Final publication review

After reviewing the original observations, follow [release readiness](RELEASE.md#final-target-and-publication-checks)
for the final source, test-log, package and target evidence check. The target
record alone does not establish release readiness.
