# Shared source and build boundaries

The 0.1.20 cleanup preserves ABI 3, worker protocol tokens, all codec identities,
and the existing sandbox isolation. It changes private source ownership and test
build composition, not format or presentation policy.

| Boundary | Owner | Rationale |
| --- | --- | --- |
| Decoder routing | `decoder-policy.vala` | Core and GTK share one label classifier |
| Native sequence timing | `decoder-timing.vala` | Core-only delay and early-stop rules |
| Output color policy | `presentation.vala` | Pure decisions shared by production and tests |
| Output inspection and texture preparation | `presentation-output.vala` | GTK/native integration isolated from policy |
| Encoder policies | `encoder-policies.vala` | Closed typed choices and stable token mapping |
| Encoder settings | `encoder-settings.vala` | Independent validated processing configuration |
| ABI compatibility | `export-options.vala` | Existing public properties and wire schema |

Core, worker and protocol tests use a single shared source list in Meson.
The worker remains a separate executable and does not link the public Core
library. No new installed library, GObject public type or dependency is added.
The policy/output separation is an Adapter boundary using the existing policy;
it does not introduce a generic strategy framework or a second rendering path.

Four target definitions (`GTK_DECODER_POLICY`, `PRESENTATION_POLICY_ONLY`,
`TILE_COVERAGE_TEST`, `RENDER_OPTIONS_DEFAULT_CHECK`) are retired. The existing tile regression now exercises
forward and inverse viewport transforms and texture reuse decisions rather than
compiling out those methods. The worker-protocol regression checks extended
and HLG gain-map classification, and verifies the default transform of a legacy
request using the same complete recipe implementation as Core and the worker. The remaining client/worker conditionals
preserve distinct process and serialization responsibilities; optional-feature
and diagnostic switches remain intentional. Removing them mechanically would
risk compiling client publication or worker-only validation into the wrong target.
Generated source copies remain where required to avoid Meson/valac path collisions.

The change retains the two external allocator exceptions, private codec layout
strings, and ABI compatibility properties documented elsewhere. It does not
claim physical retirement of specialist settings or completion of previously
unverified ICC and sequence fidelity cases.

## Verification

Run the existing decoder routing, HDR presentation, viewport tile coverage,
and worker protocol tests, then the full Meson suites and installed ABI checks.
Source documentation, policy tests, and deterministic packaging are independent
checks; they do not substitute for compilation or target qualification.

## 0.1.25 discovery test cleanup

The Glycin discovery unit target now compiles the complete production discovery
module, including the default-root entry point. It checks the sorted, unique
image MIME inventory without requiring any particular installed loader. The
`GLYCIN_DISCOVERY_TEST` exclusion is retired. Existing controlled-root tests
continue verifying precedence, validation and MIME aliases. Client/worker
and genuine feature-availability definitions are retained.
