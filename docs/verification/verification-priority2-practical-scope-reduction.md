# Priority 2: Practical specialist-functionality reduction

## Scope and compatibility

ImageKit remains an image display, crop, and conversion control. Every existing
codec, format identifier, public ABI 2 entry point, protocol 1 key, and explicit
compatibility-only authoring option is retained. This revision does not remove
specialist encoder implementations or introduce a reduced build profile. Such
removal would require an explicit compatibility migration under the pinned
engineering standards. The ordinary destination-based export policy is unchanged.

## Implementation

- Replace repeated optional encoder capability checks with one typed reader.
  Missing flags remain false, wrong JSON types are rejected, and disabled parent
  capabilities cannot enable their children. Invalid flag diagnostics now include
  the exact protocol key. Required envelope and format-entry checks remain separate.
- Consolidate independent rendition-pair option validation using the same reader.
  Keep the published capability keys and ordering.
- Derive legacy texture compression, generated-mipmap, and supercompression
  selector lists from shared BC inventories; preserve the historical KTX2 option
  order. Reuse the ASTC footprint inventory in the collection catalog.
- Replace duplicated DDS/KTX/KTX2 BC identifier mappings and both Vulkan header
  mappings with one seven-row native table. Unknown identifiers and selectors
  retain their rejection behavior. No block compression or pixel algorithm changes.

Production source line counts (including comments and blank lines):

| File | Before | After |
| --- | ---: | ---: |
| `encoder-catalog.vala` | 901 | 719 |
| `encoder-layouts.vala` | 497 | 520 |
| `texture-codecs.c` | 2202 | 2175 |
| Total | 3600 | 3414 |

Net reduction: 186 lines, approximately 5.2% of these three files. This measures
consolidation, not total package size or runtime performance. The legacy catalog
still describes specialist compatibility features; no binary size reduction or
specialist feature removal is claimed.

## Verification

- All 86 Python release-policy tests passed.
- Declaration documentation: Vala 934/934, Python 338/338, native headers 414/414,
  native definitions 1104/1104 (2790 total).
- Native `test-ktx2-block-layout`, `test-texture-layouts`, and
  `test-bc-data-textures` passed for both baseline and candidate with GCC,
  warnings treated as errors (unused parameters exempted in temporary stubs),
  and undefined-behavior sanitization. Linked real zlib and Zstandard; temporary
  aborting stubs for unavailable ASTC and external DDS block encoders were never
  invoked. These runs are not full codec integration qualification.
- A separate matched harness compared 42 complete array and layered header
  outputs (seven BC profiles, three containers, two header paths). All bytes
  matched; the concatenated output SHA-256 for both builds was
  `3fdc08f0b31e68e544d292d866f82fc5fc37b35c6cf5d8f16372d067c97891ff`.
- Existing native header regression extended with independent standardized
  identifier expectations and rejection of invalid selector suffixes.
- Existing worker protocol suite extended with capability type rejection,
  missing-flag defaults, parent gating, and exact legacy selector ordering.
  The new Vala regression has not been executed locally because the complete
  Vala/GLib/JSON-GLib build stack is unavailable.

## Outstanding qualification

Run the complete clean Meson build, all registered tests and Debian package
qualification in the target environment. The historical 89-suite passing Codex
record predates this revision and the Priority 1 wide-gamut changes. No test has
been disabled. Generic Glycin ICC verification and the remaining fidelity,
metadata, large-image, application, and hardware tasks are unchanged. Retain
existing public contracts until an intentional ABI migration is approved.
