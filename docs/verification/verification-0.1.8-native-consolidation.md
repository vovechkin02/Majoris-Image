# Priority 9 verification — Majoris-Image 0.1.8

## Source changes

- Desktop MIME registration migrated from handwritten C to Vala; the installed
  command, template, modes and native discovery functions are retained.
- Shared decoder catalog and typed worker operation dispatch. The original
  26 operation tokens are preserved, including retired-operation rejection.
- Unused private native worker-path alias removed; public Core worker-path
  symbol and both ABI baselines are unchanged.
- Twelve native modules migrate their verified owned allocations to GLib;
  one additional JPEG XL adapter changes the paired release calls. The
  remaining allocator families are recorded in `../native-boundaries.md`.

## Executed checks

| Check | Result |
| --- | --- |
| Python release-policy suite (`unittest discover -s tests/release -p 'test_*.py'`) | 105 passed |
| Declaration documentation scanner | Vala 1167/1167; Python 398/398; native headers 435/435; native definitions 1077/1077 |
| Operation token comparison with 0.1.7 | 26/26 retained |
| Encoder registry and ABI baseline files | Byte-identical |
| Worker transport and failure contract source files | Byte-identical |
| Archived fixture files | 19 byte-identical |
| README relative Markdown links | Passed |

A textual count of direct libc `malloc`, `calloc`, `realloc`, `free` calls in
native C (including any matching comments) decreases from 307 to 213. This
is a source metric, not a performance measurement or a complete ownership
qualification.

## Not run

Meson and valac are not installed in the execution environment, and GLib/GTK
and vendor codec development dependencies are not available. No dependency
requirements were reduced. The new compiled worker-operation test, desktop
registration integration, changed C unit tests, full codec test matrix,
installed ABI/GIR comparison, and performance qualification were not run.
The existing ABI baseline is retained but actual binary ABI compatibility
is unverified. The remaining native ownership families require further
coordinated migration before strict GLib-only allocation can be claimed.
