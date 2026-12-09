# Priority 1 — SDR sequence color fidelity

## Scope

Retain every existing viewing and conversion codec, worker protocol and ABI
baseline. Improve ordinary color-managed sequence conversion rather than add
specialist authoring operations.

## Implementation

- Fidelity-first complete-document conversion selects a common Rec.2020 SDR
  working output for eligible wide-gamut or unknown-color animations and
  independent HEIF, AVIF and TIFF collections. Existing explicit sRGB
  conversion remains available. The capability catalog lists the supported
  SDR profiles separately from its legacy fields.
- PNG staging uses a shared Rec.2020 SDR ICC matrix-shaper profile with the
  inverse BT.2020 transfer (CICP 14). Native sequence writers check the
  staged ICC against the expected colorants and transfer before copying codes.
  APNG writes the matching CICP declaration, HEIF and AVIF use NCLX, and
  JPEG XL and WebP use the matching ICC. TIFF uses its existing page-local
  ICC handling. WebP verifies the encoded profile rather than silently
  discarding it.
- Native JPEG XL sequence decoding recognizes supported structured wide-gamut
  color encodings and uses validated decoder-output RGB ICC data where
  appropriate, rejecting unsupported explicit HDR declarations. This expands
  verified native decoding without guessing the color state of a Glycin frame.
- Expanded existing registered tests for APNG staging, exact samples, timing,
  invalid staging and JPEG XL sequence signaling, plus a public API wide-gamut
  APNG complete-document round trip.

## Evidence

The supplied Codex baseline reported 89/89 Meson suites passed, five production
Debian packages built and two installed consumer cycles passed. The baseline
results do not qualify this changed source. Locally, 86 Python release tests
passed and source declaration documentation passed (2,784 declarations).
A Little CMS runtime check confirmed the shared parametric curve is recognized
as monotonic. The complete native, Vala and GTK build, new codec regressions,
ABI check and installed package testing were not run here. No registered suite
was disabled. The clean ZIP retains all 541 baseline source paths plus this
report, and restores the original POSIX executable modes from the baseline
source tarball. Generated historical build products are excluded.

## Limitations

Glycin 1 has no generic decoded-frame ICC attestation; strict fidelity export
continues to reject that unverified fallback. Common Rec.2020 SDR staging is
not unrestricted per-frame ICC preservation or guaranteed preservation of
colors outside Rec.2020. GIF and other fixed-profile collection routes retain
format-specific color limits. Existing HDR-to-SDR tone mapping and unusual
ICC profiles are not redesigned. New paths require fresh Codex verification,
particularly HEIF/AVIF and WebP encoder interoperability.
