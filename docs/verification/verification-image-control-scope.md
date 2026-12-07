# Image-control scope cleanup verification

## Source and compatibility

Input: Majoris Image 2.0.1 Post-Codex Priority 3 MultiInk Device Closure.
The project version, ABI 2 and worker protocol are unchanged. The change
removes the worker's photographic effects rather than merely hiding controls.
The ABI symbol inventories are unchanged; existing adjustment properties
remain compatibility fields and validation explicitly rejects non-neutral
requests. Geometry and HLG interpretation still use the existing recipe
contract. Copying a structurally valid legacy recipe does not authorize its
execution or silently erase its fields.

The removed files are `src/worker/color-adjustments.vala` and
`src/worker/tone-adjustments.vala`. Their Meson entries, invocation sites,
and the now-unused `FloatOps.power_two()` helper were removed. The remaining
float operations are shared by the SDR tone mapper and alpha compositing.
The native codec paths, HDR conversion, ICC interpretation, crop geometry,
metadata policy, texture export and frame/page handling are otherwise unchanged.

The RenderOptions regression covers every compatibility field, direct and
serialized rejection, and valid geometry. The JPEG integration regression
also covers ordinary preview/export rejection and destination non-publication.
The crop integration test and render-options benchmark use geometry and
sampling settings instead of active creative effects.

## Checks executed on this source

| Check | Result |
| --- | --- |
| Source declaration documentation | 2,559/2,559 documented (879 Vala, 281 Python, 380 native headers, 1,019 native definitions) |
| Python release policy tests | 68 passed across four suites |
| References to removed worker modules/helper in active sources and tests | None |
| Full Meson build and Vala unit/integration tests | Not run; Meson, valac and required development packages unavailable |
| Installed ABI/GIR comparison, package and physical display qualification | Not run |

Existing `build-*` directories, earlier verification reports and archived
packages are historical evidence from the supplied source archive, not
binaries or logs produced from this change. Do not install them as this
revision. The required next gate is a clean native build and execution of the
complete Meson suite, particularly the RenderOptions, JPEG, GTK crop, HDR/ICC,
worker and export tests, followed by ABI and installed consumer checks.
