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

## Native qualification required

The candidate adds one mandatory test (31 total). Run all 31 tests in
release and NDEBUG builds with the normal SDK, both Xvfb and Wayland;
verify the existing queued-stream, cancellation, deadline, slot recovery,
mapped rendering and playback tests. Repeat the normal foundation,
strict, ABI and Debian installed-only qualification and machine-isolated
autopkgtest. Confirm the public header, VAPI, GIR, typelib, 44 exported
symbols and SONAME remain unchanged. GTK/Vala/Meson and target SDKs
were unavailable for the reduced local verification; these native gates
are pending, not reported as passed. Physical HDR scanout remains outside
software qualification.
