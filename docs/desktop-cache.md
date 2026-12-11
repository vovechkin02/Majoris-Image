# Desktop thumbnail cache

Majoris-Image provides direct, headless integration with the per-user global
cache described by the [freedesktop.org Thumbnail Managing Standard](https://specifications.freedesktop.org/thumbnail/latest-single/).
No new daemon or codec pipeline is required.

## API and ownership

- `ThumbnailGenerator.lookup_desktop(source, size, cancel)` returns immutable
  PNG bytes from the requested tier or null for a miss. It neither creates
  directories nor decodes an image.
- `ThumbnailGenerator.get_desktop(source, size, cancel)` looks up a valid entry,
  tries the nearest valid larger tier on a miss, otherwise generates from the
  source, and attempts atomic publication. Cache
  unavailability does not prevent generation. Source failures and cancellation
  propagate to the caller.
- `generate_desktop()` and `generate_uncached()` remain uncached for hosts
  such as GNOME that own thumbnail publication and failure-cache policy.
- `generate()` retains the existing bounded private cache for arbitrary-sized
  previews. It is not populated by the shared-cache API. Full-resolution previews
  use ImageView, not the SDR thumbnail cache.

## Cache identity

The root is `$XDG_CACHE_HOME/thumbnails` (GLib applies the XDG default).
The filename is the lowercase MD5 of the absolute GIO source URI, followed
by `.png`. The hash is a filename convention, not an integrity mechanism.

| Preset | Directory | Maximum edge |
| --- | --- | ---: |
| NORMAL | normal | 128 |
| LARGE | large | 256 |
| EXTRA_LARGE | x-large | 512 |
| DOUBLE_EXTRA_LARGE | xx-large | 1024 |

The PNG validator checks bounded dimensions, chunk framing, CRCs and pixel
payload before checking the mandatory `Thumb::URI` and `Thumb::MTime` plain
PNG text fields. `Thumb::Size` is verified when present. Duplicate or non-plain
identity fields are conservatively treated as misses. Majoris-generated entries
created from original sources also contain `Thumb::Size` and `Majoris::SourceStamp`, a SHA-256 digest of the
available GIO source identity (including subsecond time, size and file ID).
The stamp is validated when present; it does not establish authenticity.
External entries without it remain interoperable but can only be validated at
the timestamp/size granularity provided by the external producer.

Source identity and GIO read-access information are checked before and after
cache access or worker generation. If the backend cannot report read access,
the source is not eligible for shared cache lookup or publication; uncached
generation remains available. Temporary stream/byte sources and sources
without a usable modification timestamp are not persistently cached. Thumbnail cache paths
are not themselves eligible for standard thumbnail caching. The worker and
fallback still produce color-managed SDR thumbnails at the original aspect ratio.

## Larger-tier reuse (0.1.25)

After an exact miss and acquisition of the requested tier's stripe lock,
`get_desktop()` checks larger tiers in ascending size order. Every candidate
undergoes the same PNG, directory, source URI, timestamp, optional size and
optional source-stamp validation as an exact hit. An already-fitting PNG is
returned unchanged and published to the requested tier. Otherwise the validated
immutable PNG bytes are staged in a library-owned temporary source and reduced
by the existing sandboxed worker, using its linear-light alpha-aware resizing
and SDR encoding. The staged source is released after use. No larger cache
filename is passed back into a decoder, no source image is upscaled, and no
new image codec runs in the application process.

The derivative inherits precisely the donor's validated identity fields. An
external entry with only coarse timestamp evidence never receives a newly
asserted stronger stamp or source size. Strongly stamped donors retain that
stamp. The original source is revalidated before publication and return;
cancellation and source changes propagate. Invalid, unsafe or undecodable
larger entries are skipped and a miss falls back to original-source generation.
A cache failure does not prevent ordinary generation. The donor file is not
modified, and the private preview cache remains separate.

Rescaling is a preview-quality optimization, not a promise of bit-identical
pixels to fresh original-source rendering. Existing exact hits take precedence;
`lookup_desktop()` and the host-owned uncached thumbnailer contract are unchanged.
Weak external stamps retain their existing same-second freshness limitation.

## Publication and concurrency

The existing native bounded file reader rejects symlink final components,
nonregular files, oversized entries and concurrent content changes. Shared
cache directories must be owned by the effective user, non-symlink and private;
unsafe directories are treated as unavailable, not modified. Newly created
cache directories use mode 0700. The existing atomic publisher writes a
mode-0600 staging file, synchronizes it and replaces the target by rename.
A cancellation observed before publication prevents publication; a cancellation
or source change after rename cannot undo an already committed cache entry.
Freshness is checked again on subsequent access.

Cooperating Majoris processes use stable bounded striped locks in
`$XDG_CACHE_HOME/majoris-image/desktop-thumbnail-locks`. A waiter rechecks the
cache after acquiring its stripe. An interrupted publication is recovered on
the next generation for the same cache entry. Other desktop applications need
not use these locks; their concurrent atomic replacements are compatible but
may duplicate work. The shared cache is not subjected to Majoris private-cache
eviction, nor are third-party failure markers created or removed. Failed decode
requests propagate; the host can apply its normal failure-cache policy. This
API does not implement repository-local `.sh_thumbnails`.

## Verification

The native PNG fixture test checks metadata, rejection of mismatched identities,
preservation of original PNG pixels, and inheritance of weak and strong identity. The cross-process desktop cache test
checks independent standard PNG reuse, each size directory, corrupt and stale
entries, same-second invalidation, duplicate identity rejection, concurrency,
cancellation, symlink final components, private directory policy, and separation
from arbitrary preview caching. It also checks exact-tier lookup, nearest-tier
selection, no-worker reuse of an already-fitting donor, sandboxed downscaling,
weak stamp preservation, unsafe or stale donor fallback, and source changes
during reduction. Both are registered in the mandatory release
suite. Full target compilation and integration execution are required before
claiming runtime qualification.
