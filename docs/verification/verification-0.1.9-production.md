# Priority 10 verification — Majoris-Image 0.1.9

## Source candidate

Product version 0.1.9, Debian epoch/version 1:0.1.9, ABI 2, installed library
version 2.8.0. The five public capabilities and the complete 34-identity output
catalog are retained. No specialist editing, mastering or authoring API was
added. Legacy compatibility symbols remain pending consumer migration.

## Changes

- Installed Core checks compile the same typed conversion/thumbnail and
  mutable buffer regressions used by the build tree.
- Installed GTK checks compile the Vala canvas presentation/lifecycle test
  and C widget input test against installed headers and VAPI; both run at
  physical scale factors 1 and 2 in Xvfb. The GI check registers and constructs
  ImageCanvas and inspects the typed public API.
- The existing HDR crop and selected-frame consumer workflow additionally
  exercises a floating-point mutable canvas snapshot, HDR TIFF save/reopen,
  typed original-resolution crop and explicit SDR PNG export. The captured
  snapshot is independent of later buffer mutation.
- Actual Paintbrush integration, hardware stylus observations and application
  performance budgets are required by target qualification.
- Maintainer/changelog validation is shared between release preflight and
  publication; candidate Debian archive versions must match the source.
  Protected package qualification is serialized. Source-policy checks run in
  a separate CI job; diagnostic builds do not qualify publication.
- The canvas example is included in the Debian development package.
- ICC pair curve tables and material TIFF raster/profile/scratch storage use
  paired recoverable GLib allocations. Other ownership families are listed in
  [native boundaries](../native-boundaries.md).

## Checks executed against this source

| Check | Outcome |
| --- | --- |
| `python3 -m unittest discover -s tests/release -p 'test_*.py'` | 108/108 passed (policy tests, including mocked command orchestration) |
| `python3 tests/release/check_source_docs.py` | Passed: 1167 Vala, 402 Python, 435 native header, 1077 native implementation declarations counted by the checker |
| `sh -n tests/release/qualify-debian.sh` | Passed |
| `dpkg-parsechangelog -S Version` | 1:0.1.9 |
| Native and Vala compilation, GIR/ABI verification and runtime tests | Not run |
| Debian build and installation cycles | Not run |
| Licensed RAW/corpus qualification | Not run |
| Matched performance, real consumer apps, stylus and physical HDR/GPU | Not run |

The local source-editing environment did not provide Meson, valac or the
required GLib/GTK/native development stack. Dependencies and feature defaults
were not reduced. Source checks are not proof of successful compilation,
ABI equivalence, codec correctness, or production readiness. The real release
maintainer contact is not supplied, and the placeholder must be replaced by
an authorized owner before release qualification. Follow [release readiness](../RELEASE.md)
and [target qualification](../target-qualification.md) on the provisioned
systems. No software, target or publication success evidence is included.
