# Contributing

Apply the supplied [Majoris Cross-Project Engineering Standards v1.8](docs/engineering-standards.md)
to all original code, build tooling, tests and documentation. The project is a
clean-slate implementation; no previous image-viewer implementation or API is
an input to this repository.

Use American English, explicit contract types, Vala `var` for clear local
inference, and multiline control flow. Every handwritten declaration must have
meaningful language-appropriate documentation. Prefer GLib/GObject/GIO and
GTK/GDK/GSK before introducing additional abstractions. Use C/C++ only when
native interoperation, correctness or measured performance requires it.

Follow the milestone scope in [roadmap](docs/roadmap.md). Use GoF patterns only
where their intent matches an actual variation; record substantive architectural
decisions in [architecture](docs/architecture.md). Avoid dummy implementations,
false format claims, silent fallbacks and duplicated decoding pipelines.

Before submitting changes, run the documentation checks, compile, and run the
registered Meson tests. Report build, integration, installed-consumer, hardware
and security checks as passed, failed or not run as applicable. Never describe
an unverified dependency, skipped test or simulated HDR path as qualified.
Update the README, API and format status in the same change that affects them.
