# Cycle 2, Priority 9 — Image/media interoperability

## Scope

Input: `Majoris-Image-2.0.1-Cycle2-Priority8-Incremental-Sequence-Processing(1).zip`.
The release adds `MotionPhoto`, `MotionPhotoLayout`, `MediaClip`, `MediaFrame`,
`DecoderRegistry.render_media_frame()` and `EncoderRegistry.encode_media_frame()`.
The worker adds explicit motion-range, companion-framing, frame-render and
frame-export operations. Existing worker request versions, ABI baselines,
sequence encoders and benchmarks are unchanged. The libxml2 dependency is
worker-only. The supplied engineering standards v1.8 remain byte-identical.

The native inspector locates conventional Android JPEG XMP/legacy offsets,
indexed Samsung SEF data, and terminal HEIF/AVIF mpvd payloads. It does not
inspect encoded video tracks. Paired assets require an externally verified
identifier. The application retains a private clip until media is finished;
source stamps, bounded reads, cancellation and worker revalidation protect the
handoff. A canonical linear RGBA frame is a still-image input, not a video
session; its HDR flag and timing remain explicit. Metadata-free still export
uses existing publication protections. Full layout and color contracts,
resource limits and exceptions are in `docs/media-interoperability.md`.

## Checks performed

| Check | Result |
| --- | --- |
| Production native inspector compilation | Passed; C11, -Wall -Wextra -Werror, libxml2 2.9.14 |
| Independent native tests | 26 passed |
| Existing Python release-policy tests | 68 passed |
| Python/XML/shell syntax | 29 Python, 4 XML/UI, 2 shell files passed |
| Vala declaration documentation | 728/728 |
| Python declaration documentation | 278/278 |
| Native header documentation | 71/71 |
| Native definition documentation | 217/217 |
| Original engineering standard | Byte-identical |
| Full Meson/Vala/GTK build, GI, ABI and native integration suites | Not run; Meson, valac, GIO, GTK and libvips development dependencies unavailable |
| Real-device Motion Photo/Live Photo and Media playback | Not run; no Media implementation or device captures supplied |

The independent checks compiled the actual new C source into a private shared
object and exercised it through ctypes. A real JPEG generated with Pillow and
a four-frame H.264 MP4 generated with FFmpeg were used to construct modern
XMP, padded and gain-map-directory layouts, legacy MicroVideo and indexed
Samsung SEF layouts. Synthetic HEIF/AVIF top-level box layouts were checked;
these are framing fixtures, not valid complete AVIF pictures. The checks
verified exact byte ranges, timestamps and kinds, companion length, ordinary
still/no-motion classification, malformed length, overflow, padding, MIME,
truncation, invalid box and SEF rejection, and finite float/alpha validation.
All 26 checks were repeated against the final module. The standalone tests
exercise native discovery and sample validation, not Vala staging or playback.

The existing native image processing and headless Core test executables have
been extended; no new Meson test target or benchmark is registered. The native
C test exercises the actual inspector and pixel validation. The Vala test
checks private file lifetime, bytes, cancellation, stale-source rejection,
caller-supplied pairing, render timing, HDR TIFF still export and invalid
sample/metadata handling. These integrated cases still need to run on Debian.

## Release gates

Run the normal full-profile build, unit, integration, security, installed
GIR/VAPI and ABI checks. Verify libxml2 linking in the worker, source identity
and cleanup, all new public APIs and actual HDR still output. The standard
Majoris profile still requires the separately documented libuhdr backport.
Qualify real phone captures, automatic asset pairing in the application/media
subsystem, actual playback and video frame conversion in the Media project.
This source release does not implement video playback, automatic Apple ID
extraction, arbitrary vendor/extended XMP layouts, or motion-photo assembly.
Do not treat the standalone tests as full release qualification.
