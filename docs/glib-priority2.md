# GLib Priority 2 — event-driven preparation and integration waits

## Scope and ownership

Base: `e1c59361579320d8b3523445f31b2aa4e54032d9` (native GLib Priority 1
qualification). The existing two-slot process-wide preparation limit is
unchanged. The private native admission module uses a GLib mutex to protect
the count and borrowed waiting sources. A failed acquisition attaches its
disarmed source to the initiating context before connecting cancellation
or publishing the source to the admission list, then rechecks capacity
under the admission lock. Release makes registered sources ready in their
initiating contexts. Cancellation also makes the source ready, never
resumes a coroutine on the cancelling thread. Attach-before-publication is
a private precondition: the older ordering allowed concurrent attachment
and readiness updates, risking a missed wakeup. The existing animation
deadline wait uses the same corrected attach-before-connect ordering.
The waiting coroutine unregisters before destroying its source, disconnects
cancellation before returning, and checks cancellation again. Only the
pipeline taking ownership releases the slot after cleanup. Notifications
are hints, not reservations; every contender retries acquisition. This
preserves the existing non-FIFO policy without a job queue or new public
API. No worker, format, codec, pixel, resource-limit or ABI contract changes
are intended.

The loading and viewing integration tests wait on the GTK frame clock
for allocation and paint, and on existing ImageView property notifications
for visible frame changes and playback completion. These waits retain
bounded watchdogs and state assertions, disconnect their handlers and
remove tick callbacks. The existing queued-stream cancellation test now
cancels from a separate thread while both slots are held, retaining the
unread-stream and slot-recovery assertions. Deliberate timed observations
and private-state probes without a corresponding signal remain unchanged.

## Focused evidence

The local reduced C build used x86-64 Debian GCC 14.2.0, `-O2 -Wall
-Wextra -Werror`, GLib 2.84.4 runtime and matching upstream headers with
locally generated configuration/visibility headers. It is not a full
native SDK build. Both normal and NDEBUG builds passed all six GLib
admission cases and the ten existing Priority 1 cases. The native
admission tests include the registration recheck, cross-context release,
release of an armed poll, real cross-thread GCancellable notification
while both slots are held, already-cancelled registration, and paired
release/cancellation threads with a shared start gate. Polls are bounded
by a five-second failure watchdog, with no latency-dependent assertion.
The admission suite passed 100 additional repetitions per build
configuration (1,200 case executions). Four NDEBUG negative controls
failed at their intended assertions: omitted release notification,
omitted registration recheck, omitted cancellation wakeup, and attempted
publication before attachment. Documentation coverage passed 1,469/1,469;
documentation, foundation qualification and fixture infrastructure
regressions passed 8/8, 23/23 and 25/25.

The opt-in benchmark uses the same admission operations and a private
main context for both policies. It fills both slots, schedules release at
2, 7, 12 or 17 ms and compares the previous 25 ms polling model against
source notification. Twenty pairs alternate execution order within each
release delay. The measured
interval is release to acquisition, in microseconds, not input loading,
decoder throughput or user-visible end-to-end latency.

| Policy | Samples | Minimum (µs) | Median (µs) | Maximum (µs) |
| --- | ---: | ---: | ---: | ---: |
| 25 ms polling control | 20 | 7,905 | 15,491 | 23,010 |
| Source notification | 20 | 3 | 4 | 6 |

[Closure raw paired samples](evidence/glib-priority2-admission-closure.csv);
[previous candidate raw samples](evidence/glib-priority2-admission.csv).

Reproduce from a configured release build:

```sh
meson compile -C build benchmark-preparation-admission
timeout 10 build/tests/performance/benchmark-preparation-admission
```

Run outside the normal mandatory suite; the benchmark has no
machine-dependent latency assertion. On a native target, compare the
production baseline and candidate under actual queued file/stream loads as
well. The focused benchmark justifies removing the fixed polling delay;
it does not establish application-wide speedup or fairness.

## Native qualification

Implementation `91f387ea9b01df19fa43b711880ac1ddd548d4d4` matched all 796 archive files after accounting
for line endings and hydrated LFS assets. The archive passed CRC validation
and SHA-256 `9dceb825913db0bd0f4e16b5bf588a7900f053d4923308a66757063a46605f78`.
The matched baseline is `e1c59361579320d8b3523445f31b2aa4e54032d9`.

Native release and NDEBUG builds used Debian 13.5 amd64, WSL2 kernel
6.18.58.1, GCC 14.2.0, Vala 0.56.18, Meson 1.7.0, Ninja 1.12.1,
GLib/GObject/GIO 2.84.4 and GTK 4.18.6. The established codec SDKs,
Bubblewrap, fixture Python environment and Mesa software GL were used.
Compiler command lines confirmed NDEBUG only in the designated build and
GLib assertions active in both. GCC reported additional instances of
existing unused-parameter and closure-cast diagnostics in Vala-generated
test callbacks. The warnings were reviewed and retained in the logs.

The 31 mandatory tests passed in both builds on Xvfb and WSLg Wayland.
All six admission and ten Priority 1 cases passed in each build. Each
admission suite then passed 100 repetitions. Removing release, atomic
recheck or cancellation notification, or publishing an unattached source
caused the intended failures in disposable NDEBUG builds. The restored
suite passed. Documentation coverage was 1,469/1,469, with 8/8
documentation, 23/23 foundation tooling and 25/25 fixture checks.

### Matched performance

The native admission benchmark retained 20 paired samples. Values
measure slot release to acquisition in microseconds.
[Raw admission CSV](evidence/glib-priority2-native-admission.csv)

| Policy | Minimum | Median | Maximum |
| --- | ---: | ---: | ---: |
| 25 ms polling control | 5,983 | 15,499.5 | 23,024 |
| Source notification | 3 | 6.0 | 10 |

The queued-load probe reused the existing GTK loading test and real
sandboxed worker in two disposable release builds with identical probe
code. Two blocked GIO input streams filled both preparation slots. The
queued request used a real PNG file or a memory stream containing the
same PNG. The release trigger cancels one admitted load and measures
through queued completion. The cancellation trigger cancels the queued
load while both slots remain occupied. The probe checked unread
canceled streams, zero leaked slots and successful reuse. Baseline and
candidate alternated order on logical CPUs 2 and 4 under the same Xvfb
session. The table shows 20 samples per entry.
[Raw queued-load CSV](evidence/glib-priority2-native-queued.csv)

| Input | Trigger | Baseline median (µs) | Candidate median (µs) |
| --- | --- | ---: | ---: |
| file | release | 36,071.5 | 20,438.5 |
| file | cancel | 44.5 | 36.5 |
| stream | release | 36,705.0 | 18,797.0 |
| stream | cancel | 41.5 | 49.0 |

The existing sequence profiler verified worker outputs and mapped GTK
pixels across five workloads, using four alternating rounds. The
decoder binaries were byte-identical. The first report compared each
commit's own test harness. Because Priority 2 changes the harness's
paint waits, the follow-up used the same candidate test harness on both
production revisions. Values below are baseline / candidate.
[Original harness comparison](evidence/glib-priority2-native-sequence.json) ·
[Matched harness comparison](evidence/glib-priority2-native-sequence-matched-harness.json)

| Workload | First paint (ms) | Playback median (ms) | Consumer peak RSS (KiB) |
| --- | ---: | ---: | ---: |
| apng-independent | 70.37 / 70.88 | 40.693 / 40.654 | 151,300 / 151,438 |
| apng-dependent | 73.92 / 73.40 | 40.715 / 40.636 | 152,234 / 151,390 |
| gif | 60.83 / 61.05 | 40.661 / 40.634 | 152,028 / 151,172 |
| webp | 73.65 / 73.23 | 40.668 / 40.747 | 152,302 / 151,058 |
| tiff | 68.91 / 68.31 | — | 151,146 / 151,776 |

With the matched harness, the largest absolute difference in median
first-paint time was 0.60 ms. Animated playback medians differed by
at most 0.08 ms, and median consumer peak RSS differed by at most
1,244 KiB. The initial first-paint difference did not reproduce when
the paint wait was held constant.

### Release and installed packages

Foundation and strict passed on both display backends. Each strict run
covered 119 cases across 37 families, 138 independent comparisons, 138
staged-install presentations, maximum raster and HDR resource checks,
and installed C, Vala and PyGObject consumers.

The public header, VAPI, GIR and typelib matched byte for byte. The
shared library retained 44 public exports and SONAME
`libmajoris-image.so.0`. The admission helpers are private. The three
Debian packages retained the existing dependency metadata and both
Debian entry points retained Git mode `100755`.

The first package build had no GTK session bus. With a genuine session
bus, the package recipe passed all 31 tests and produced the runtime,
development and GIR packages. Those exact packages passed installed-only
foundation and strict tests and the machine-isolated `installed-api`
autopkgtest in Debian 13 QEMU with working namespaces. Full logs and
packages are in `build-glib-p2-evidence/`.

GLib Priority 2 is closed for native software qualification. Physical
HDR scanout remains unverified.
