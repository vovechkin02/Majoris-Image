# Contributing

Apply the supplied [Majoris Engineering Standards v1.10](docs/engineering-standards.md)
to all original code, build tooling, tests and documentation. The project is a
clean-slate implementation; no previous image-viewer implementation or API is
an input to this repository.

Use American English, explicit contract types, Vala `var` for clear local
inference, and multiline control flow. Every handwritten declaration must have
meaningful language-appropriate documentation. Prefer GLib/GObject/GIO and
GTK/GDK/GSK before introducing additional abstractions. Use C/C++ only when
native interoperation, correctness or measured performance requires it.

Follow the milestone scope in [roadmap](docs/roadmap.md). Use design patterns
only where their intent matches an actual responsibility or variation. Record
substantive architectural decisions in [architecture](docs/architecture.md).
Avoid dummy implementations,
false format claims, silent fallbacks and duplicated decoding pipelines.

## Package-independent naming

Apply the naming requirements in §2.3 of the shared standard. Names in private
implementation scopes describe responsibilities; do not add branding or repeat
scope names. Terms such as image, texture, input, and preparation are permitted
when they identify the domain or operation, not the owning package.

The ABI 1 migration deliberately removes the former generated package
prefixes. Vala's nested `Majoris.Image` namespace has an empty C identifier
and lower-case prefix; the compiler emits `ImageView`, `ImageInfo` and
`image_view_*` from the actual type names, including private bridge methods.
Do not add duplicate compatibility aliases or override each generated member.
C linkage retains one unique responsibility prefix, and native header guards
use their domain and subsystem. GType names are process-global: consumers
must not register another type under the same name.

The following bounded identities are not implementation prefixes:

| Boundary | Retain | Reason and limit |
| --- | --- | --- |
| Source and introspection namespaces | `Majoris.Image`, `MajorisImage` and GIR version 0.1 | Existing namespace contracts, not repeated in C identifiers. |
| Flat C linkage | `image_view_`, `image_preparation_`, `image_input_`, `image_texture_`, `image_tone_map_`, `image_output_`, `image_test_`, `image_memory_profile_` | Meaningful responsibility and collision avoidance; do not prepend a product qualifier. |
| Package and build/test identities | Installed library/worker and Debian names, `MAJORIS_IMAGE_TEST_WORKER`, `IMAGEVIEW_TEST`, `IMAGEVIEW_MEMORY_PROFILE` | External package, environment and build configuration contracts; test switches stay test-only. |

Before changing a public name, inventory declarations, cross-language calls,
generated bindings and tests, and record the compatibility migration. Verify
native compilation, installed consumers, public ABI and introspection. Do not
introduce cosmetic aliases or unrelated renames.

## Verification

Before submitting changes, run the documentation checks, compile, and run the
registered Meson tests. Report build, integration, installed-consumer, hardware
and security checks as passed, failed or not run as applicable. Never describe
an unverified dependency, skipped test or simulated HDR path as qualified.
Update the README, API and format status in the same change that affects them.
