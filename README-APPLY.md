# Majoris Image — Optimisation Priority 1 source update

**Base:** GitHub `vovechkin02/Majoris-Image`, commit
`c00152c831a1fd09898ce5b47ee69a741d3585e4`, product version 0.1.39.

This is a **source overlay**, not a standalone checkout or a replacement for
an existing repository. Direct repository cloning was unavailable in the
implementation environment. All five replaced source/build files were
reconstructed from the exact commit and independently matched their Git blob
SHA-1 before editing. The existing-source patch is included for review and
alternate application. Large qualified fixtures, LFS pointers and other
unchanged repository files are intentionally excluded. Do not delete any files
from `tests/fixtures/` or `tests/fixtures-qualified/` when applying this update.
The production version and ABI remain 0.1.39 because this is test-only work.

## Apply the overlay

Start from the specified clean checkout (or review conflicts on a later
revision). Verify the original files before copying:

| Original path | Git blob SHA-1 |
| --- | --- |
| `src/core/image-loader.vala` | `6bd60ec76dc9f9a16e9bc33b7c74c2f5a9ab851c` |
| `src/gtk/image-view.vala` | `e30acd7bcb6071f3593fcdb309d36eb0dbd23228` |
| `src/gtk/texture-color.c` | `68d93eeb8fd8fd805999b51439dad0cb8f7428ba` |
| `tests/meson.build` | `fa4d070a19b809cd2180d55bd374a63c7299a207` |
| `tests/release/check_qualification.py` | `22833169b0435dd79166b39e642890a34c03c904` |

For example, from the existing checkout, with `UPDATE` set to the absolute
path of this extracted directory:

```sh
git rev-parse HEAD
git apply --check "$UPDATE/existing-source.patch"
cp -a "$UPDATE/src/." src/
cp -a "$UPDATE/tests/." tests/
cp -a "$UPDATE/docs/." docs/
git diff --check
```

The replacement files already contain the patch. Do not also run `git apply`
if using the copy method. Alternatively, apply `existing-source.patch` once,
then copy only the new `tests/performance/` directory and
`docs/performance-priority1.md`.

The existing GitHub fixture payloads and local SDK patches stay in place.
No files are deleted. No LFS download is necessary for the new profiling
scenarios, which generate their own bounded compressed TIFF inputs.

## Build and run

See [performance-priority1.md](docs/performance-priority1.md) for the exact
profiling commands, evidence interpretation and outstanding target execution.
