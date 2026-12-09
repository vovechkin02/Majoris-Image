# 0.1.0 Priority 1 verification

The reference 2.0.1 source was used without removing native codec or binding
files. The source product version is 0.1.0; the installed compatibility library
version is 2.1.0 (SONAME 2). Debian changelog version is 1:0.1.0.

## Checks performed

- Declaration documentation checker: passed (974/974 recognized Vala declarations,
  398/398 Python declarations, 433/433 native header declarations and
  1076/1076 native definitions).
- Static format inventory: all 34 typed output identifiers match the existing
  encoder descriptor kinds.
- Reference native/VAPI inventory: all 123 files byte-identical to the input archive.
- README repository-relative links: all targets exist.
- Debian changelog parsing: passed.
- Python syntax check of the changed desktop registration test: passed.

## Not run

Meson configuration, valac/C/C++ compilation, new integration tests, full codec
regressions, ABI/GIR/VAPI compatibility checks, installed-consumer and Debian
package builds, and physical HDR testing. Meson and valac are not available in
the editing environment. No dependency was removed or weakened to circumvent
these checks. The new test is registered as `Typed image conversion and thumbnail
component`; the desktop registration test additionally checks that the private
preview cache is not created. Historical reports do not qualify this archive.

## Scope limits

Priority 1 establishes the supported typed API and migration boundary. Legacy
specialist APIs are still compiled for ABI compatibility; physical removal is
not complete. The shared desktop cache remains owned by the desktop host; no
independent freedesktop cache implementation is included. Mutable pixel buffers
and ImageCanvas are later implementation priorities.
