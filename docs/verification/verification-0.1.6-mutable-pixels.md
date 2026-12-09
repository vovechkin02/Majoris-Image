# Majoris-Image 0.1.6 — mutable pixel storage

## Implementation boundary

The Core library adds `MutablePixelBuffer`, `PixelFormat`, `PixelColor` and
private packed-sample translation. The immutable `PixelBuffer` layout remains
unchanged; its new sample accessor is additive. All six storage formats share
one canonical linear RGBA representation. HDR range is explicit, alpha is
straight, and unrepresentable values are rejected. Region writes validate all
input before committing and publish one dirty rectangle and revision. Staged
writes can reject stale revisions. Snapshots own independent bytes and can
cover an entire raster or a rectangle. Existing crop and conversion paths
import original pixels and export canonical snapshots without another codec
pipeline. No GTK canvas, brushes, layers or editing history are introduced.

## Observed checks

- Python release-policy suite: 105 tests passed.
- Source declaration documentation checker: 1100/1100 Vala, 398/398 Python,
  436/436 native header declarations and 1080/1080 native definitions. This
  checks documentation presence, not its semantic quality.
- An independent Python mirror of the binary16 rounding algorithm matched
  Python's `struct` binary16 representation for 119,372 finite samples,
  including all finite half bit patterns. This is a mathematical cross-check,
  not execution of the Vala implementation.
- All previous native codec, worker, GTK, thumbnail and VAPI source files
  retained unchanged. Existing output identities remain unchanged.

## Pending qualification

Meson, valac, and GLib development metadata are not available in the editing
environment. Full build, new public binding regression tests, encoder
round-trip execution, generated C review, ABI/GIR comparison, memory and
performance qualification, and installed consumers are not run. The build
dependencies are unchanged. Target release qualification must include
`Mutable pixel storage and snapshots` and the existing consumer codec matrix.

The documented single-owner/thread contract is intentional. No live writable
pointer or concurrent mutation is supported. Applications can stage bulk
changes through independent bytes and commit them against a revision. The
canonical pixel geometry budget remains 16,777,216 pixels and 16,384 pixels
per edge. Large synchronous operations require exclusive ownership away from
GTK's main thread. `ImageCanvas` is the next priority.
