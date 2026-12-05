# Priority 4 — Selected-image export

## Scope

Base: `Majoris-Image-2.0.1-Priority3-Export-Policies(1).zip`.
Majoris Engineering Standards v1.8 remains byte-identical to the supplied
standard. This pass adds selected-page and selected-frame still export, not
animated encoding or an editor widget. Existing export callers retain the
original API and default behavior.

## Implementation

- Add `EncoderRegistry.encode_document()` as an additive public asynchronous
  API. The immutable document selection supplies the index, decoder settings,
  and source identity; output and render settings are snapshotted.
- Use the existing native source pin, worker admission, export transaction,
  source validation, cancellation, and destination publication mechanisms.
- Version 3 explicitly carries the frame/page kind and index. Legacy requests
  remain version 1 or 2. Incompatible workers fail rather than silently
  selecting the first image. The native worker checks the selection and
  removes page-stack and animation metadata before still encoding.
- Native decoders use original-resolution pixels, including existing indexed
  HEIF/AVIF sequence support. Composited APNG selections use the existing
  Glycin adapter and bounded full-resolution MIF1 transport. This path needs
  the APNG loader and does not retain original metadata. No arbitrary fallback
  page or animation selection is advertised.
- RAW preview-only and presentation tone mapping are disabled for document
  export. Coefficient-only JPEG transforms remain restricted to a single
  original JPEG. Sources without a verifiable document stamp are rejected.

The existing Facade and decoder adapter boundaries remain unchanged. No
new codec, GTK dependency, benchmark registration, or pattern hierarchy is
introduced. The public addition is not a replacement for the existing API.

## Verification

| Check | Result |
| --- | --- |
| Python release-policy suite | 68 tests passed |
| Python syntax | 29 files parsed |
| Declaration documentation | Vala 508/508, Python 277/277, native headers 46/46, native definitions 142/142 |
| Engineering standard | Byte-identical |
| Existing ABI baseline files | Unchanged |
| Native compilation and generated API/ABI inspection | Not run: Meson, valac and required development dependencies unavailable |
| Native selected-image integration and protocol cases | Added to existing registrations; not run |
| Performance benchmarks | No new workloads; not run |

Run the focused existing integration and security tests from `docs/TESTING.md`
in both Glycin configurations on Debian 13, followed by the normal correctness
and security suites. Native compilation, actual frame/page output and ABI
verification are required before release acceptance. This report does not
claim successful native execution or performance qualification.
