# Historical verification reports

This directory contains milestone reports, benchmark evidence, diagnostic logs
and audit records from earlier Majoris Image development passes. These reports
are preserved for traceability; they are **not** the authoritative description
of the current source tree or release status.

Their original source-path examples and historical line numbers may refer to
the layout before the responsibility-based Core directory migration. Consult
[the current architecture](../architecture.md), [public API guide](../api-2.md)
and [test instructions](../TESTING.md) for current references.

Do not rewrite historical test results to imply they were rerun against a
reorganized source tree. Produce a new verification report after actually
building or testing a new release revision.

The [historical README appendices](readme-implementation-history.md) preserve
older implementation notes. Raw `build-*` logs, old packages and dependency
artifacts from Codex are separated from the production source archive; they
are not installed or eligible as evidence for a new release run. Consult
[release readiness](../RELEASE.md) for current qualification.

The [historical format implementation notes](format-scope-implementation-history.md)
retain the earlier detailed layout milestones. The latest release-cleanup
verification report is [Priority 5](verification-priority5-release-cleanup.md).
