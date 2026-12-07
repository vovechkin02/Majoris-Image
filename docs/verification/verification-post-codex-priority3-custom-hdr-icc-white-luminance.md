# Priority 3 custom HDR ICC carriers and reference-white authoring

## Baseline and scope

Input: Majoris-Image 2.0.1 Post-Codex Priority 3 Material ICC Provenance
(619 files). Preserve the Engineering Standards v1.8, existing ABI baselines,
mandatory dependencies, prior qualification records, executable permissions,
existing defaults and isolated worker transaction boundaries. The historical
build artifacts do not qualify the source in this revision.

## Implementation

- Share matrix-shaper ICC pair authoring between PNG and JPEG XL. Validate
  bounded ICC.1 display profiles, unique/nonoverlapping tags, invertible
  colorants and all 65,536 values of each monotonic TRC. Require explicit
  custom-primary full-range RGB CICP and compatible TRCs for HDR bases;
  reject conflicting luminance tags. HLG uses a D65 1000-nit reference
  display. Quantize the actual selected base before computing the signed
  independent rendition ratios, with both endpoints checked numerically.
- Extend the existing SDR custom ICC pair API to JPEG XL and add explicit
  custom PQ/HLG selection through `encode_gain_map_pair_with_icc_transfer`.
  PNG embeds iCCP without contradictory cICP. JPEG XL retains the base ICC
  and authors a compressed alternate ICC with the same matrix colorants and
  the appropriate alternate transfer. Its gain-map reader now handles the
  validated custom matrix bases, in addition to previous LUT support.
- Advertise independent carrier/transfer capabilities. Add worker envelope
  20 for custom HDR pairs over the existing PQ/HLG representation schemas;
  retain envelope 19 for SDR. Reject malformed or downgraded requests and
  preserve the previous capability and geometry/alpha/security checks.
- Author the standard OpenEXR `whiteLuminance` attribute for normalized
  still output and independently staged multipart parts using the existing
  reference-white option (1–10000 nits, default 203). Reopening applies the
  declared white relative to 203 without scaling alpha. Multipart assembly
  verifies attribute preservation. Exact source-channel and named-channel
  paths retain their existing restrictions. No invented MaxCLL/MaxFALL
  equivalents are introduced.
- Generate two independent LittleCMS ICC fixtures from the existing custom
  gamma profile. Add a mandatory native custom ICC endpoint test and extend
  the native PNG/JPEG XL, EXR, public API and worker protocol regressions.

## Verification on this revision

| Check | Result |
| --- | --- |
| HDR transfer and gain-map arithmetic | Passed with UBSan and warnings as errors |
| Custom ICC SDR/PQ/HLG endpoint arithmetic | Passed with UBSan and warnings as errors |
| ICC MPE/PCS validation, sparse and differing-grid projection, environment binding | Passed with UBSan and warnings as errors |
| ICC material channel composition | Passed with UBSan and warnings as errors |
| ICC matrix colorants and inverses | Passed with UBSan and warnings as errors |
| HEIF/AVIF sample-description assembly | Passed with UBSan and warnings as errors |
| Independent custom PQ/HLG fixture generation | Passed using the installed LittleCMS runtime |
| Native PNG carrier and expanded test translation units | Compiled with warnings as errors; not linked or executed |
| Python release tests | 68/68 passed |
| Declaration documentation | 878 Vala + 281 Python + 349 headers + 961 native definitions = 2469/2469 |
| Actual PNG/JPEG XL custom profile carrier round trips | Not run locally |
| OpenEXR native and public reference-white readback | Not run locally |
| Complete Meson/Vala/worker/ICC.2 CMM execution | Not run locally |
| Installed ABI/GIR, codec/security and Debian package qualification | Not run locally |

The standalone suites exercise production arithmetic and validation rather
than substituted codec implementations. No replacement codec stubs were used.
The full profile is expected to register 78 Meson targets (one additional
required endpoint test; the existing carrier and EXR targets were extended).
Codex must compile the complete source and run the full inventory against the
mandatory dependencies. In particular, the native JPEG XL tests check base
ICC retention, alternate ICC colorants and HDR endpoint reconstruction; the
EXR tests check still/multipart metadata and physical RGB calibration.

## Remaining boundaries

This revision does not establish unrestricted ICC.2 material-device conformance
or general sparse intermediate evaluation. The material pipeline continues to
accept bounded RGB image input. Authoring arbitrary nonlinear LUT profiles
requires a well-defined invertible rendition contract beyond the validated
matrix/TRC path. JPEG Ultra HDR, HEIF and AVIF custom-profile authoring is not
added here; their existing conventional carrier support remains. Glycin 1's
inability to attest arbitrary decoded-frame ICC transforms remains a deliberate
fail-closed boundary. Additional external production interoperability fixtures,
other native standardized HDR authoring fields and full current-source
qualification remain outstanding. Full Priority 3 completion cannot be certified.

## Archive integrity

619 baseline files retained; 28 modified, 6 added, none removed.
Syntax checks passed: {'XML/UI': 4, 'Python': 29, 'shell': 2}. Original permission bits, engineering standards,
ABI baselines and historical evidence remain intact.
