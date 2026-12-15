# Majoris Image — Optimisation Priority 2 overlay

Base: `vovechkin02/Majoris-Image`, commit
`f91772d2bf2adbdbe454e0b6920cff9ec957ef2a` (Priority 1 complete),
product version 0.1.39.

This is a commit-specific source overlay, not a full checkout. Direct Git
access from the implementation environment failed DNS resolution. The replaced
files and their unchanged header were verified against the exact current Git
blob identities before editing. All other files, including both fixture
corpora and every LFS object, are intentionally omitted. Preserve the existing
repository, SDK patches and Priority 1 profiling tools.

| Original file | Git blob SHA-1 |
| --- | --- |
| `src/gtk/tone-map.c` | `4ee8eb02b51bf7cf63df05dffa9f23b8885d85de` |
| `tests/unit/test-tone-map.c` | `6641a93b6ca9ba265b7d7232261a68d72e086e30` |
| `src/gtk/tone-map.h` (unchanged) | `fd4a949c47e87251cd5810c2fdf6614597620117` |

From the clean checkout, set `UPDATE` to the absolute extracted overlay path.
Check the base and patch, then copy the replacement and additional files:

```sh
git rev-parse HEAD
git apply --check "$UPDATE/priority2.patch"
cp -a "$UPDATE/src/." src/
cp -a "$UPDATE/tests/." tests/
cp -a "$UPDATE/docs/." docs/
git diff --check
```

Do not also apply `priority2.patch` when using the copy method. The patch
contains only the two modifications to existing files; the three new files
(the benchmark source, report and raw measurements) must also be copied if
using the patch method. `APPLY-PRIORITY2.md` and `priority2.patch` are delivery
metadata, not project source; do not commit them to the repo.

The old root `README-APPLY.md` and `existing-source.patch` belong to the
already-integrated Priority 1 overlay. They can now be removed with
`git rm README-APPLY.md existing-source.patch` after checking their contents.
Keep the actual Priority 1 source, tools and evidence.

No new Meson test group is needed: `SDR fallback numerical fidelity` already
builds and runs the extended unit test. The benchmark is optional and compiled
separately as documented in `docs/performance-priority2.md`. The product
version, exported interfaces, dependencies, resource limits and fixture
contracts remain unchanged. Run the target gate before declaring complete
runtime qualification.
