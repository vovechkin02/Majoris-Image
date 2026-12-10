# Engineering cleanup — 0.1.15

Stabilization Priority 6 reduces duplicated internal policy and corrects
first-party diagnostic sources without altering the public ABI 3 contract.
The input is the 0.1.14 shared desktop thumbnail cache release. All codec,
resource, sandbox, thumbnail and image-processing requirements remain in place.

## Implementation decisions

- The shared export options object owns the worker output suffix rule (Ultra
  HDR JPEG uses `jpg`; other tokens retain their existing spelling). All five
  previous copies now call the same helper. Protocol validation remains at
  the existing boundary; the helper is not a second format registry.
- Explicit sample-layout validation interprets metadata, color and alpha
  choices once using existing enums. Precision-layout checks use one required
  profile rather than constructing different temporary profile arrays.
- The fallback encoder uses a local decoded document and sets the async out
  parameter only on success. The existing storage cleanup runs on every path.
- Internal viewport struct fields follow Vala's public-field requirement;
  the type remains internal. The unused-in-production PQ/SDR presentation
  wrapper is removed, and its test calls the canonical encoding helper.
- The JPEG coefficient adapter uses the nondeprecated GExiv2 tag query and
  typed policy comparisons. Negative supplementary-group counts fail before
  allocation; the invalid-buffer tests no longer retain unused objects.
- Current architecture, product scope and release status are separate from
  historical design and test descriptions. The original edited documents are
  provided in a companion archive. The current README links this record.

## Bounded exceptions and remaining work

The crop focus outline still uses GTK's deprecated snapshot/style-context
methods: replacing it without GTK visual and accessibility qualification
could change the focus indicator. Shared private sources intentionally compile
in more than one target; an unused-method diagnostic in one target is not
proof that a method is globally unused. No global warning suppression was
introduced. Legacy exported string properties and codec-specific layout
selectors remain for ABI 3 and existing validation contracts. Removing them
would require a coordinated API migration, not an incidental warning fix.

The source-policy tests and declaration checker are local evidence only.
Full Meson/valac and native compilation, compiler warning inventory, formatter
checks, ABI/GIR comparisons, installed consumers, codec fidelity, matched
performance and physical target qualification must run on the target toolchain.
The previous successful Codex 0.1.9 build does not qualify this revision.
