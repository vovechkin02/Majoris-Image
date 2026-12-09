# Priority 5 — final documentation and release cleanup

## Scope

The input is the Priority 4 Target Qualification source archive. The existing
34 export identifiers, decoder and codec implementations, fixtures, runtime
configuration, public ABI baselines and Debian definitions are unchanged.
No specialist authoring or editing feature has been introduced. Historical
format and README details were preserved in the verification documentation;
current guides now describe the implemented baseline without a chronological
roadmap. Historical reports remain in the source to keep existing references
and development evidence available, not as release qualification records.

## Implementation

- Reproducible ZIP packaging uses the existing source inventory and normalized
  POSIX modes. TAR and ZIP CLI output is staged before atomic replacement and
  source changes invalidate the archive operation.
- Software evidence records the SHA-256 of the mandatory qualification log.
  Final publication review revalidates the target record, confirms its software
  evidence is identical, validates mandatory test results, checks the exact
  source TAR bytes and modes, and matches all five production package hashes.
- The maintainer contact and current changelog signer must agree and must not
  contain a placeholder address. The real authorized identity was not supplied;
  the existing placeholder remains a blocker. A syntax check is not proof of
  ownership or authority.
- The new final publication policy suite is registered and mandatory. The
  publication record does not sign, upload, install or distribute anything.

## Verification of this revision

Executed locally:

- All 99 Python release unit tests passed, including six new tests (five final
  publication tests and one deterministic ZIP test).
- All 2,849 tracked declarations are documented (935 Vala, 388 Python,
  418 native headers, 1,108 native definitions).
- Python syntax compilation and Debian qualification shell syntax passed.
- All 252 protected files (runtime sources, fixtures, packaging, root Meson
  configuration and ABI inventories) and existing executable modes match the
  supplied archive byte-for-byte or mode-for-mode as applicable.
- The encoder identifier inventory contains the original 34 entries.

The new policy tests use synthetic source and evidence records, including
mocked package metadata and target validation. They do not demonstrate
physical display measurements, real application integration or current native
codec behavior. Full native/Vala/Meson, Debian package, installed-consumer,
licensed corpus and hardware qualification were not run in this environment.
The earlier 89-suite Codex result is historical only. No release evidence has
been created without the corresponding successful tests.

## Remaining release actions

Set an authorized monitored maintainer contact, then follow the full procedure
in [release readiness](../RELEASE.md). Run fresh software qualification,
actual target application and display checks and matched performance/GPU
qualification. Review the original measurements and run `publication.py` on
the qualified system. Generic Glycin ICC restrictions, sequence gamut and
metadata carrier limits, and bounded full-frame exports remain documented
product limitations; they are not fixed by publication tooling.
