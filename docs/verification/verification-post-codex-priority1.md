# Post-Codex Priority 1 — compilation and regression closure

## Baseline and scope

- Input: `Majoris-Image(20261205-021846).zip`.
- Recovery source: `Majoris-Image-2.0.1-Cycle4-Priority2-Rendition-Pairs.zip`.
- Engineering standard: v1.8, unchanged.
- Historical evidence: Codex's archived 45/47 Meson result is retained unchanged.
  It is not a test result for this revision.

## Implementation

- Restore independently supplied SDR/HDR rendition-pair authoring in Core,
  worker dispatch, private transport, native mathematics, and JPEG XL encoding.
  Restore the capability negotiation, C/Vala bindings, two public ABI entries,
  and native tests. Add a public API test for sRGB, PQ, and HLG bases and
  rejection without replacing the existing destination.
- Preserve Codex's gain-map raw-codestream extraction from `jxlc` containers.
  Keep a single definition of the PQ/HLG decode functions in `hdr-transfer.c`,
  rather than reintroducing the duplicate definitions in `bridge.c`.
  Preserve Codex's other Vala, native, fixture, and error-propagation fixes.
- Restore guarded AVIF sequence content-light authoring and its tests. The
  qualification option remains false by default; local libavif 1.2.1 was
  previously observed to crash on the nonzero metadata path. No unsupported
  capability is enabled merely to pass tests.
- Set `MotionPhoto.layout` to a valid GObject enum default. The explicit
  serialized values remain 1–4. This addresses the candidate cause of the
  archived Headless Core API critical assertion; the failing target must be
  rerun to establish the cause and verify the correction.
- Correct DDS, KTX, and KTX2 native catalog multi-image flags and add a
  catalog regression assertion.
- Align HEIF timed-frame preflight with the native 16 Mi-pixel ceiling and
  expose the per-frame limit separately from aggregate work. Keep collection
  budgets and other codec budgets unchanged. Add catalog assertions.
- Preserve the native sequence output-verification checks. Include format,
  bit depth, and transfer in the sequence failure diagnostic and label
  extended animation test operations. Add staged lossless JPEG XL animation
  tests for all three supported transfer representations.
- Restore the deleted historical closure report and original executable bits
  from the preceding archive, including `debian/rules` and the installed
  consumer runner. Keep the supplied patched JPEG XL packages and logs.

## Verification performed in this environment

| Check | Result |
|---|---|
| Python release suite | 68/68 passed |
| Vala declarations | 837/837 documented |
| Python declarations | 281/281 documented |
| Native headers | 203/203 documented |
| Native definitions | 510/510 documented |
| HDR transfer and gain-map reference tests, including restored pair tests | Passed |
| HDR ICC matrix test | Passed |
| ICC decoder allocation-budget test | Passed |
| JPEG XL gain-box framing test | Passed |
| HEIF metadata conversion and attachment test | Passed |
| APNG HDR metadata, guarded AVIF and staged JPEG XL sequence test | Passed |
| Patched libjxl 0.11.2 animation create/add/finish smoke test | Passed for SDR/PQ/HLG |
| Full Meson/Vala/GTK build | Not run |
| Original two failing integration targets | Not rerun |
| Restored native JPEG XL gain-map and public API round trips | Not run |
| HEIF timed sequence encoder | Not run |
| Installed ABI/GIR and Debian package qualification | Not run |
| Physical HDR output | Not run |

All six standalone native suites compiled with `-Wall -Wextra -Werror` and
UndefinedBehaviorSanitizer. The sequence suite linked against the extracted
Codex libjxl packages, local libavif 1.2.1, libpng, libtiff and zlib. It exercised
ordinary PQ/HLG AVIF sequences with the unsafe content-light feature disabled,
APNG metadata, and full staged JPEG XL sample and timeline verification. This
is not equivalent to running the complete worker integration suite.

The local environment lacks Meson, Vala, GTK development files, libvips
headers, and the newer libheif sequence API. The installed libheif 1.19.8
reports neither a HEVC nor an AV1 encoder. No dependency backport was created
in this pass. The archived Codex dependency packages must be installed or
otherwise made available on the full qualification runner.

## Required follow-up

1. Compile the complete project using Codex's provisioned Debian 13 runner.
2. Rerun the Headless Core API test with fatal criticals enabled. If it still
   fails, collect a backtrace and identify the exact enum property.
3. Rerun the decoder/sequence integration test. The earlier generic failure
   has not been conclusively diagnosed. The new format/transfer diagnostic
   and labeled test operations should identify the failed operation. Do not
   relax container, timing, color, or sample checks to obtain a pass.
4. Run the restored JPEG XL native pair and public API tests and compare the
   installed ABI against the restored baseline. Do not delete entries or
   tests if an implementation requires further correction.
5. Qualify the optional AVIF static HDR path using a dependency version that
   demonstrably passes the nonzero content-light test; retain the default
   rejection on incompatible versions.
6. Build and install the Debian packages and run the installed consumers.

## Standards and compatibility

The existing worker sandbox, resource limits, public compatibility names,
request versions, and failure contracts are retained. The restored pair
implementation is an existing operation, not a new abstraction; codec-specific
variation remains at the established encoder boundary. The HDR transfer
functions are shared by the native implementation and standalone tests rather
than duplicated. The new capability metadata is additive. There is no
repository-wide reformatting or unrelated feature development. The declaration
checker passed; full compiler, formatter, ABI, security and package gates
remain unrun for this revision. Priority 1 remains open until these checks
and the archived integration failure are resolved.
