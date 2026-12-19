# Viewing Priority 1 — end-to-end memory ownership

Baseline: supplied Majoris Image 0.1.39 Viewing Priority 2 Integer HDR archive
(SHA-256 b55d07009e9c2bbd07cf53074b89b70ecb073646c7968d94ff4b73393842faa5).

## Scope and implementation

The earlier optimization cycle already transferred the validated response
allocation into immutable GBytes, reused bounded conversion strips, borrowed
eligible linear float rows, and removed redundant rendering work. Historical
[Priority 10 evidence](performance-priority10.md) records renderer-dependent
resident memory after all observed application-owned textures and backing
buffers were released. That evidence does not justify adding a cache, changing
the renderer, lowering pixel precision, or claiming an application leak.

This change addresses two remaining library-controlled ownership costs:

- The existing two-slot admission covers file opening and stream reads as well
  as decoding and fallback preparation. Queued file/stream requests no longer
  allocate their encoded buffers before admission. The same coroutine acquires
  and releases the slot, including exceptions and cancellation. The existing
  request deadline includes the wait. When both slots are occupied, cancellation
  leaves a queued caller stream at its original position.
- Newly acquired still-image bytes are released after validated worker decoding
  and before native texture construction and SDR fallback. Vector and indexed
  sources retain their encoded bytes for subsequent viewing. Caller-supplied
  immutable bytes and caller-owned streams remain caller-owned. The library
  begins asynchronous closure of its own file stream after acquisition.
- The worker no longer requests 64 MiB plus one byte for every input. The
  production reader requests 64 KiB initially and doubles capacity only when
  more data is available. An exact-capacity input requires no additional
  allocation. It rejects input beyond 64 MiB by probing one byte, returns
  distinct I/O and resource errors, and frees partial allocations on failure.
  The ordinary 32 MiB versus RAW 64 MiB dispatch policy is unchanged.

No public interface, worker wire layout, dependency, decoder, pixel format,
resource ceiling, HDR conversion algorithm, sandbox rule or viewing feature
changes. Eager versus lazy HDR fallback and large-image policy are separate
priorities. No general-purpose memory manager, cache, persistent worker or
new abstraction was introduced. The small private C input reader has a direct
native unit test independent of the large codec toolchain.

## Memory effect and evidence

| Scenario | Previous policy | Current policy |
| --- | --- | --- |
| Worker input up to 64 KiB | 67,108,865-byte allocation request | 65,536-byte allocation request |
| Worker input exactly 32 MiB | 67,108,865-byte allocation request | 33,554,432-byte allocation request |
| Worker input exactly 64 MiB | 67,108,865-byte allocation request | 67,108,864-byte allocation request |
| Concurrent library-acquired encoded inputs | One buffer per load before preparation admission | At most two acquisitions/decodes at once |
| File/stream still-image input during HDR fallback | Retained by outer loading coroutine | Released after decoding; native decoded bytes retained |

The C regression measures allocation **requests**, not committed RSS or
GPU memory. A geometric realloc can transiently hold both old and new
allocations. Host GByteArray capacity and allocator behavior can also differ
from logical data length. Caller-owned inputs, completed textures and retained
vector/collection sources are outside the two-slot transient acquisition limit.
The worker's OS address-space and CPU limits remain in force.

The optional existing HDR profiler now records input admission and release
before and after the encoded/response stages, and adds a bounded four-widget
queued scenario at up to 1024 pixels per side. Evidence is rejected if more
than two acquired inputs overlap. The new samples are logical ownership
observations and process counters, not a claim that allocator pages were
returned to the OS. No profiling code is in the installed library.

## Initial implementation validation (retained history)

Executed on Debian 13 with GCC 14.2:

- Direct C input-reader regression: all 13 cases passed at -O2 with
  -Wall -Wextra -Werror; test includes exact data, short reads, both input
  limits, growth boundaries, I/O failures, allocation denial and cleanup.
- Same regression passed UBSan and ASan with leak detection disabled.
  LeakSanitizer cannot run under this environment's tracing restrictions;
  explicit allocator ownership assertions passed.
- Standalone orientation regression: 384 exact cases and 24 allocator-denial
  cases plus invalid requests passed. Standalone tone-map test exited zero.
- Declaration documentation: 1199/1199. Documentation regressions: 8/8.
  Qualification infrastructure: 19/19. Fixture infrastructure: 25/25.
  Frozen fixture integrity: 100 files, 37/37 baseline families.
- Memory-evidence parser tests: 5/5 selected tests, including four-view
  admission and rejection of excess overlap. Two existing profiler tests
  requiring tifffile cannot execute because that module is unavailable.
- Added GTK regression to the existing invalid-worker preparation-limit
  test: queued stream cancellation preserves position and ownership, then
  the same stream loads successfully after slot release. This and the full
  native build are not run here: Meson, Vala, GTK/GLib development and required
  codec SDKs are unavailable.

Historical qualification results are preserved as history, not fresh
verification. The full isolated worker, GTK, installed consumer, strict
fixture, package, and renderer memory gates still require execution on the
target. No new end-to-end RSS or speedup figure is claimed.

## Target closure

Build the baseline and candidate with identical release options and libraries.
Run the mandatory Meson suite and strict release gate, which now includes the
encoded-input test. On each revision compare complete wire response bytes for
the installed corpus and run the existing profiling workloads using matching
fixture sizes, renderer, display, and cycle counts. Candidate example:

```sh
meson compile -C build profile-hdr-memory majoris-image-decode
xvfb-run -a python3 -B tests/performance/profile_memory.py \
    --build-dir build --evidence-dir build/viewing-priority1-memory \
    --scenario all --cycles 5 --single-side 4096 \
    --concurrent-side 2048 --queued-side 1024
```

Run the same paired repeat/replace/concurrent sizes on the baseline with its
original profiler, and compare the candidate's queued workload separately.
Repeat on the target Wayland renderer, comparing native worker RSS and
address-space peaks, consumer RSS/PSS, live allocation counters, first-paint
latency, and final clear/destruction samples. GPU accounting and physical HDR
remain separate target-dependent checks. Acceptance requires no fidelity,
security, lifecycle, or materially regressed latency outcome. Treat renderer
residency separately from actual retained image ownership.

The initial encoded-buffer implementation was followed by a closure audit.
The follow-up below addresses the remaining library-controlled findings.
Full target qualification is still required.

## Closure pass

Baseline: Priority 1 Memory Ownership archive
(SHA-256 1358a508cd14324fda172a14e13c809be8d74de365ef9dbe14885738f4e8dc25).

- The host no longer uses GByteArray growth or a separate 64 KiB append
  buffer. It reads into a fallibly resized allocation in bounded slices and
  transfers that allocation directly into immutable bytes. A one-byte probe
  distinguishes exact capacity from overflow before growing; an empty
  zero-budget stream remains valid to the private reader. Initial and growth
  denial report RESOURCE_LIMIT, preserving any old allocation on growth
  failure until cleanup. GIO read errors and cancellation retain their original
  error domains and caller-owned streams are not closed. Tiny GBytes/GIO
  object allocations retain GLib's normal allocation behavior.
- The private decoder coroutine drops its input reference after writing all
  encoded bytes. The initial presentation retains its own input until metadata
  establishes whether it is a still, vector or collection. The test-only GBytes
  destructor counts actual backing allocations: both still-image encoded
  buffers must be gone while two actual HDR conversions remain held at their
  existing strip checkpoint. The production build has no counters or fault
  injection. A native unit test exercises denial, exact backing-pointer handoff,
  and destruction after the last GBytes reference.
- A second admission regression fills both slots with real pending pipe reads,
  verifies the third stream remains unread, cancels one read, confirms that the
  queued still completes while the other remains pending, then cancels the
  remaining read and verifies slot and storage cleanup. No new queue or scheduler.
- The profiler now records preparation release before decrementing the slot
  counter and rejects more than two total admitted preparations or overlapping
  HDR fallbacks, independently of the narrower encoded-input interval. READY
  publication can follow slot release and is not used as the slot boundary.
  A regression moves the third admission between input and slot release and
  requires rejection.

No public or installed interface, precision, codec dispatch, sandbox,
resource ceiling, or renderer change. The host allocation helper is private
and deliberately narrow; it is not a general allocator abstraction.

### Fresh focused tests

- Host memory native unit: denial, growth, no-copy transfer, and final release
  passed at -O2 with -Wall -Wextra -Werror, and with ASan/UBSan (leak detection
  disabled due to the execution environment). The development header is absent,
  so this local check compiled the actual source/test with a disposable minimal
  ABI declaration header and linked the installed real libglib-2.0.so.0.
  No stub implementation or disposable header is included. The normal Meson
  test builds against the real GLib development header.
- Worker encoded-input native test: 13 cases passed.
- Documentation coverage: 1222/1222; documentation tests 8/8; release-gate
  infrastructure tests 19/19; fixture infrastructure tests 25/25; frozen
  fixtures 100/100 and 37/37 baseline format families.
- Six selected HDR profiler evidence tests passed, including new slot overlap
  rejection. Two fixture-dependent tests remain blocked by missing tifffile.
- Full Vala/GTK/native decoder, integration, installed/package, physical
  renderer qualification and strict external assets are not run here. In
  particular, the new Vala lifetime and stalled-read tests must run on target.

### Matched local worker-input observations

A disposable GCC 14.2 -O2 harness compared the pre-Priority-1 fixed allocation
(64 MiB plus one byte and one fread) with the actual current encoded-input.c.
Each run opened the same sparse zero-filled file and timed allocation/read
through completion, before free. Five fresh processes per variant and size
alternated order; table entries are medians. The process's /proc/self/status
VmPeak and VmHWM were sampled before free. This measures only encoded input,
not codec, sandbox, host, renderer or GPU memory.

| Encoded bytes | Fixed / grown read ms | Fixed / grown VmPeak KiB | Fixed / grown VmHWM KiB |
| --- | ---: | ---: | ---: |
| 65,536 | 0.039 / 0.033 | 68,104 / 2,572 | 696 / 692 |
| 1,048,576 | 0.716 / 0.395 | 68,104 / 3,592 | 1,656 / 1,728 |
| 16,777,216 | 7.034 / 8.813 | 68,104 / 18,952 | 17,016 / 17,088 |
| 34,603,008 | 15.689 / 16.803 | 68,104 / 68,104 | 34,428 / 34,496 |
| 67,108,864 | 19.553 / 20.917 | 68,104 / 68,104 | 66,168 / 66,240 |

Small-input address-space reservation is substantially reduced; RSS is
approximately unchanged. Larger inputs incur a small absolute read-time cost
in this narrow harness. The data do not justify a new reader architecture or
another growth-policy rewrite; target codec-inclusive measurements remain
necessary. The full GTK memory and latency plan above still applies.

**Status:** All identified source-level closure items are addressed. Subsequent
Debian 13 native, foundation and strict qualification passed. See the current
candidate report in [qualification](qualification.md). A reduction in historical
HDR consumer peak RSS still requires matched target measurement.
