# Testing

Build with the full codec stack and a non-root user. A complete software run:

```sh
meson setup build -Dextended_tests=true -Dglycin=enabled -Dsequence=enabled \
  -Dultrahdr=enabled -Dintrospection=enabled
meson compile -C build
meson test -C build --print-errorlogs --suite unit --suite integration --suite security --suite extended
meson test -C build --benchmark --suite performance --print-errorlogs
```

Use a headless build and a Glycin-disabled diagnostic build to exercise conditional
compilation. Use Xvfb for GTK tests; retain sanitizer and fuzz runs. External RAW
and corpus tests require lawful local fixtures; configure `-Draw_fixtures` and
`-Dimage_corpus` for those tests and run the interoperability suite. Missing external
fixtures are not evidence of successful interoperability.

## Test responsibilities

| Area | Coverage |
| --- | --- |
| `unit` | Native formats, color/HDR, geometry, pixel transport and scheduling; source and release policy |
| `integration` | Public conversion, source decoding, crops, mutable pixels, thumbnails, GTK and consumer workflows |
| `security` | Worker protocol, malformed input, fuzz smoke, isolation and failure handling |
| `extended` | Large-image tile coverage and repeated GTK lifecycle |
| `interoperability` | External RAW and real-world corpus fixtures |
| `platform` | Opt-in Wayland lifecycle |
| `performance` | Representative benchmark workloads; run with `--benchmark` |

Source-only checks can run without native dependencies:

```sh
python3 -m unittest discover -s tests/release -p 'test_*.py'
python3 tests/release/check_source_docs.py
```

Meson registers the same unittest discovery once as `Source and release policy`,
with a separate declaration-documentation check. CI also runs those commands as
an independent early check. Do not register individual policy modules again.
Integration tests link the ordinary Core library. Focused native and protocol
tests use private implementation sources without a duplicate Core build.
Specialist input layouts remain tested using independent or test-only fixtures;
ordinary writers are checked against the currently supported output settings.
The worker regression checks unsupported versions once, with separate current-schema
field, type, geometry, selection and route validation. Qualification requires exact
registered test names and fresh successful results. The installed consumer checks
exercise the actual headers, VAPI and introspection, not just build-tree linkage.

## Representative performance comparison

The permanent performance suite retains representative Glycin, native codec,
worker, viewer, raster and canvas measurements. The optional current collector
compares 26 measurements: five ordinary consumer workloads, two APNG workloads,
six viewer memory metrics, nine raster/canvas timings, three host/worker peaks,
and default PNG latency. PNG diagnostic pixel/size checks still run for levels
0, 1, 3, 6 and 9. Both small and large viewer lifecycle measurements remain.

Compile the exact source and build before collecting. Use identical machine,
codec versions, build settings, fixtures and harness on reference and candidate.
Store outputs outside source directories:

```sh
python3 tests/release/collect_performance.py --source "$PWD" --build "$PWD/build" \
  --workdir /tmp/image-reference-run --output /tmp/image-reference.json
# Repeat from the independently built candidate tree with distinct output paths.
python3 tests/release/compare_performance.py --baseline /tmp/image-reference.json \
  --current /tmp/image-candidate.json --output /tmp/image-comparison.json
```

Schema 4 requires new measurements. There is no automatic rewriting of older
source trees. Comparison retains the existing 15% relative latency/live-memory
limit, 20% MAD fraction and 64/128 MiB retained/live absolute growth limits.
Incomplete, noncomparable or noisy measurements are inconclusive, not passes.
The long-cycle viewer diagnostic remains available in `tests/benchmarks/` for
investigating retained RSS; resident memory alone does not prove a leak.
Collect fresh matched reference and candidate measurements when the harness changes.
