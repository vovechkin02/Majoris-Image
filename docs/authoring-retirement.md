# Physical authoring retirement (0.1.31)

## Scope

This pre-integration component does not need legacy public API compatibility.
The standard conversion contract remains in [Standard conversion options](standard-conversion-options.md).
The source is based on the correctly packaged Codex 0.1.30 distribution.

## Removed processing paths

- Removed the sequence timing enum, manual loop count, constant frame duration,
  and rounding policy from encoder settings and staging. The actual source loop
  count and exact duration are used; unrepresentable delays fail explicitly.
- Removed explicit JPEG XL minimum luminance, linear threshold, and relative
  threshold settings from Vala, the worker dispatch and worker capability
  catalog. Version 22 and those retired fields are rejected. Ordinary JPEG XL
  SDR/HDR encoding and native metadata decoding are retained. The unused native
  sequence bridge wrapper and its Vala declarations were removed.
- Replaced the production export GObject with direct serialization of typed
  settings. The encoder field parser checks JSON scalar types, integer width,
  finite numbers and retired field names. Outer request validation and existing
  selection/version checks remain. The `ExportOptions` class is now a
  non-installed test adapter, outside the production build source list.

## Verification

The security protocol test now covers malformed scalar fields and rejected
retired authoring settings; sequence tests compare output durations and loop
counts against the source. Ordinary JPEG XL pixel round-trip assertions remain.
The native codec and source metadata regression fixtures remain intact.

## Remaining physical scope reduction

Manual mastering and content-light settings, configurable reference white and
peak luminance, private layout/compression selectors (including named channels
and texture collections), and the non-installed duplicate Core test library
remain. Native JPEG XL explicit-tone helper implementations used by low-level
codec tests also remain; they are no longer reachable through the Vala worker
request. The outer request still uses JSON-GLib for the other request fields.
This release does not claim that every specialist implementation is removed.
Further removal must preserve automatic source metadata and decoding coverage.
The ABI 4 public interface and all 34 encoder identities are unchanged in source.
Full compiled verification is required before release.
