# Priority 4 — actual application and hardware qualification

## Scope

This revision extends target-system qualification without changing runtime
source, codec support, ABI 2, worker protocol 1, or dependencies. The input is
`Majoris-Image-2.0.1-Priority3-Metadata-Large-Image-Consistency(1).zip`.
The earlier Codex 89-suite result is historical and does not establish a
successful build of this revision.

## Implementation

- Generate an initially unqualified record tied to the full source digest,
  fresh software evidence and installed Debian package identities.
- Capture actual application process executable hashes and mapped installed
  Core/GTK library paths. Reject missing or duplicate library mappings.
- Define 11 real application scenarios, representative latency and RSS
  acceptance measurements, and four qualitative display cases per mode.
- Reuse 18 tagged reference PNGs and require physical measurements under
  automatic and SDR policies in both SDR and HDR configurations (72 rows).
  Validate finite luminance/chromaticity measurements against independently
  supplied targets/tolerances and check expected presentation status.
- Bind matched CPU and candidate GPU evidence to the full candidate source
  digest; explicit external GPU binaries cannot qualify as the runner's own
  candidate workload. Reject missing, stale or unmeasured results.
- Require a new target evidence directory outside the source and local
  observational attachments; hash those attachments and the record in the
  final report. Recheck packages and source. A passed record still requires
  operator review; the checker does not itself attest physical measurements.
- Register the new policy tests in Meson and the mandatory release inventory.
  Document the actual target workflow in `docs/target-qualification.md`.

## Verification in the implementation environment

- Python release-policy tests: 93/93 passed (seven new target-record tests).
- Declaration documentation: 2,829/2,829 documented (935 Vala, 368 Python,
  418 native header and 1,108 native implementation declarations).
- New policy tests use synthetic observation records and mocked installed
  package identities. They exercise unfilled records, complete records,
  missing measurements, wrong presentation, nonfinite and out-of-tolerance
  samples, stale evidence, substituted patches, application budgets and GPU
  provenance, and installed-path mapping selection. These are not physical
  tests or observations of actual consumer applications.
- Command-line help and source fingerprint generation executed successfully.
- Full native/Vala/GTK compilation, installed Debian package cycles and
  matched performance benchmarks were not run in this environment.
- Actual Photos, Files and Media sources and running applications were not
  supplied. Calibrated display measurements, physical GPU telemetry and
  actual application performance observations remain to be collected on the
  target system. The implementation does not substitute example consumers,
  synthetic tests, or generated reference patches for those measurements.

## Acceptance

Run fresh software qualification first. On the real target, follow
`docs/target-qualification.md`, capture the live applications and supply
actual observations and raw measurement evidence. Review the chosen
acceptance targets, instrument calibration, application revisions and all
recorded evidence before treating the release as production-qualified.
