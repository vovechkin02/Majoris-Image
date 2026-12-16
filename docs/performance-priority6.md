# Optimization Priority 6 — Encoded input and worker transport

The qualified baseline is `8d03906e15a1ea0217a077161fd0bb0e332e95ac`.
The commit containing this report identifies the candidate. Its loader
source is Git blob `302040198ed20a611f73e7fae84c9b2659974222`. Production
changes stay in the private Vala loader. The worker, protocol, pixel
validation, decoder limits, sandbox, public API and previous optimizations
are preserved.

The bounded GIO input reader reuses one 64 KiB array. It appends only
the count returned by each read and keeps the caller's stream open.
`ByteArray.free_to_bytes` transfers the accumulated storage. The
response reader writes into one validated payload allocation and
transfers that allocation into immutable `GBytes`. It now reuses one
byte of the validated header to probe for EOF.

### Stalled worker and cancellation

A new regression starts the normal isolated mock worker and supplies
more input than fits in its pipe. The worker reads the selector and then
stops reading. The old path blocked the GTK main thread in
`anon_pipe_write` and the 75-second Meson group timed out. Even the
cancel timer could wait until the mock's sleep ended. The fix sets
nonblocking mode on the parent-owned stdin descriptor and keeps the
existing GIO write, forced termination, and reaping path. It adds no
runtime dependency. The isolated mock regression also verifies ordinary
worker failure and signal termination, and continues testing cancellation
before a response header and during a partial payload.

The existing loading group now exercises empty and single-byte streams,
both sides of the 64 KiB boundary, multiple full chunks, repeated short
reads, a non-seekable stream, the exact 64 MiB limit and its adjacent
sizes, read failure, pre-cancellation and caller stream ownership.
Existing pending-stream tests cover cancellation during a read.

### Generated C and real allocation trace

The generated coroutine stores the scratch pointer and its length
before the first yield. `g_input_stream_read_async` receives that
pointer. The used prefix lowers to pointer arithmetic and a length
passed to `g_byte_array_append`, with no slice allocation. The final
`g_byte_array_free_to_bytes` consumes the array after the coroutine
clears its owned reference. The generated response EOF call passes
the header base pointer and length one. Payload allocation,
pixel-aligned slices, immutable ownership transfer and failure cleanup
continue to use the existing single allocation.

The full 64 MiB Heaptrack run completed 1,025 asynchronous reads in
both builds. The baseline returned 1,025 temporary `GBytes` results
including EOF. Candidate reads returned counts into one scratch
array. The trace shows the baseline's 1,024 data result allocations
and separate EOF result stack, both absent from the candidate. Whole
trace allocation calls fell from 26,972 to 20,823, a 22.8% reduction
in this instrumented process. Both runs made 11 reallocations under
`g_byte_array_append`. Those allocation calls do not establish how
often the allocator moved the buffer. The bounded growth and final
ownership contract were kept.

### Correctness and target qualification

Six matched indexed worker responses passed literal byte comparison
across 662,326,856 bytes. Parent-owned decoded payload hashes and
metadata also matched for all six after traversing the real sandbox,
fixed header parser, byte and float validation, and ownership transfer.
The cases include RGBA8, RGBA16 and RGBA32F. The large RAW fixture was
33,900,585 encoded bytes. The maximum HDR response was 268,435,456
pixel bytes.

Both clean Debian 13 builds passed 22/22 mandatory Meson groups and
their installed consumer suites. Strict qualification passed all 119
canonical fixtures across 37 format families, 138/138 independent
numerical comparisons and 138/138 installed GTK presentations. The
packaged installation and QEMU `installed-api` autopkgtest passed.
Exact public symbols, SONAME and dependency fields matched the
qualified baseline. The sandbox and resource-limit tests retained their
existing assertions. The Vala changes produced C that passed the
Clang syntax check. GCC ASan/UBSan with leak detection, and a separate
LeakSanitizer build, passed full-limit input, small SDR and maximum HDR
response checks. The declaration checker passed 1,165/1,165.

Cancellation after the request reached the main context took 0.56–12.15
ms during blocked input transmission, 0.45–0.57 ms before a response
header, and 0.44–0.70 ms during partial response reception across the
focused and final build runs. Those intervals end when the public
cancelled result is delivered. The tests also verify concurrent
admission, replacement, detach and disposal.

### Matched profiling method

The comparison used GCC 14.2.0 and optimized Meson release builds on
the same Debian 13.5 WSL2 host, with an AMD Ryzen 7 7700X and Linux
6.18.58.1. GTK 4.18.6 reported `GskGLRenderer` on
`GdkWaylandDisplay` at scale 1 with a 640 × 480 viewport.
A temporary copy of the existing Priority
1 GTK profiler retained its rendering and RSS probes and accepted
file, caller-owned stream and preloaded immutable byte inputs. Its
load loop drives the GLib context with blocking dispatch and a bounded
timeout source. It avoids a fixed sleep between GIO callbacks, so its
wall times are not directly comparable to the earlier HDR sampler.
Each workload ran two alternating pairs with three cycles per
process. The headless 64 MiB read ran seven alternating pairs.

The ordinary-limit workload is a valid JPEG padded to 32 MiB. The
64 MiB workload exercises input acquisition alone. Immutable byte
loads create their `Bytes` before the timed load. The worker probe
uses a private, drained stderr pipe in the temporary profile build.
Production protocol bytes and restrictions use the existing transport.
Parent reads and worker writes overlap. Worker output timing includes
building the small header and writing the existing pixel buffer.
Parent header wait includes worker computation before its first output.

### Findings

For the 64 MiB input-only workload, the candidate took 5.5 ms longer
on the Windows-mounted filesystem. The ext4 medians were 81.37 and
87.16 ms. Pinning to logical CPU 15 gave 48.76 and 53.74 ms. The
repeatable difference was concentrated in the append interval. The
candidate kept the same 11 growth calls and nearly identical peak
RSS. The trade-off is about 5–6 ms at the absolute encoded limit and
substantially fewer allocations. The matched GUI workloads did not
show a material acquisition or load-to-paint regression. Preloaded
immutable bytes bypassed the bounded reader.

Nonblocking writes reduced median 32 MiB file input transmission from
57.57 to 40.51 ms and large RAW transmission from 58.67 to 37.43 ms
under normal GLib dispatch. The worker still allocates its bounded
input storage with `malloc` and reads directly into it. The allocation
call took about 0.01 ms and performs no eager zero fill. The candidate
RAW read took 19.44 ms, compared with 1,227.14 ms for decoding and
normalization. The worker's combined measured phases from allocation
through output took 172.24 → 153.70 ms for the ordinary-limit JPEG,
1,525.96 → 1,515.63 ms for large RAW, and 534.05 → 502.42 ms for the
maximum HDR fixture. These intervals include blocking on the output
pipe.

The maximum HDR response window moved from 333.91 to 301.88 ms. Within
the candidate, asynchronous payload reads took 250.77 ms, float
validation 29.45 ms, the trailing-byte check 15.87 ms, and completion
8.63 ms. Header validation, allocation and immutable ownership transfer
together took less than 0.1 ms. The parent also waited about 206 ms for
the header before the response window began, including the worker's
176 ms decode and 29 ms float validation.

A control restored the old sampler's 1 ms sleep after each nonblocking
main-context iteration. With the same 256 MiB HDR input and default
1 MiB chunks, median asynchronous payload reads went from 275.84 to
4,912.13 ms on the baseline and 250.77 to 4,901.92 ms on the candidate.
The worker's overlapping output time rose with the reader. This
isolates a substantial scheduling artifact in earlier profile windows.
The current measurements do not isolate a cost attributable to the
1 MiB chunk size. The existing chunk size, buffer ownership and
validation were retained.

Peak repeated HDR consumer RSS was 1,338,008 → 1,337,912 KiB and settled
RSS was 640,172 → 640,284 KiB. Concurrent HDR settled RSS was
419,300 → 419,460 KiB. The maximum strict HDR presentation completed
in 2,763.7 ms in one run. The matched workload times below, including
replacement and concurrent loading, support stability and the input
transmission improvement. They do not establish a general paint speedup.

Raw observations are retained in the
[input runs](performance-priority6-input.tsv),
[matched GTK runs](performance-priority6-transport.tsv),
[phase probes](performance-priority6-phase-details.tsv), and
[decoded output comparisons](performance-priority6-exact.tsv).
In the phase TSV, values are microseconds unless documented here.
`INPUT` starts with encoded bytes, read count and temporary byte-result
count, then acquisition, append and final ownership. `SEND` records
the parent write and close interval. `WORKER` starts with encoded bytes,
then allocation, input read, decode/normalization, float validation
and output. `RESPONSE` starts with payload bytes and storage bits, then
header wait, header validation, allocation, reads, float validation,
trailing-data check, process completion and immutable ownership.

### Full 64 MiB input-only acquisition

| Metric | Median baseline / candidate | Range baseline / candidate |
| --- | ---: | ---: |
| Acquisition (ms) | 429.37 / 434.87 | 407.86–440.72 / 431.24–448.85 |
| Append (ms) | 27.99 / 35.53 | 25.61–29.17 / 32.49–37.83 |
| Ownership transfer (µs) | 5.00 / 5.00 | 4.00–5.00 / 4.00–6.00 |
| Peak RSS (KiB) | 80,156.00 / 80,140.00 | 80,008.00–80,452.00 / 80,092.00–80,336.00 |

### Complete ImageView workload timings

| Workload | Entry point | Scenario | Acquire median (ms) | Response window median (ms) | Load-to-paint median (ms) | Load-to-paint range (ms) | Peak RSS median (KiB) | Settled RSS median (KiB) |
| --- | --- | --- | ---: | ---: | ---: | ---: | ---: | ---: |
| small | file | repeat | 4.63 / 4.44 | 3.27 / 3.49 | 40.34 / 40.52 | 37.98–67.67 / 38.22–67.60 | 200,844.00 / 201,022.00 | 200,822.00 / 201,022.00 |
| medium | stream | repeat | 5.41 / 5.49 | 25.88 / 25.21 | 232.98 / 231.86 | 223.89–386.59 / 219.31–388.45 | 325,164.00 / 324,868.00 | 288,094.00 / 288,012.00 |
| ordinary | file | repeat | 220.40 / 221.49 | 72.60 / 75.71 | 612.85 / 607.40 | 591.62–715.14 / 585.68–658.47 | 636,552.00 / 636,682.00 | 419,550.00 / 419,492.00 |
| ordinary | stream | repeat | 222.50 / 216.55 | 75.92 / 74.94 | 610.16 / 586.09 | 598.69–692.99 / 570.89–677.89 | 636,366.00 / 592,574.00 | 419,226.00 / 419,238.00 |
| ordinary | bytes | repeat | 4.56 / 4.64 | 76.08 / 76.40 | 386.93 / 358.89 | 364.87–453.14 / 347.44–425.21 | 669,132.00 / 669,158.00 | 452,036.00 / 452,302.00 |
| raw | file | repeat | 226.55 / 227.73 | 273.68 / 283.90 | 2,437.77 / 2,395.49 | 2,330.45–2,587.52 / 2,333.27–2,526.23 | 1,781,616.00 / 1,781,552.00 | 991,926.00 / 991,968.00 |
| hdr | file | repeat | 23.81 / 23.31 | 333.91 / 301.88 | 2,027.96 / 1,989.59 | 1,955.12–2,263.30 / 1,925.13–2,129.09 | 1,338,008.00 / 1,337,912.00 | 640,172.00 / 640,284.00 |
| hdr | file | replace | 48.69 / 47.66 | 320.16 / 318.37 | 2,069.95 / 2,016.36 | 2,030.56–2,227.74 / 1,970.93–2,029.62 | 1,337,786.00 / 1,337,690.00 | 1,033,200.00 / 1,033,256.00 |
| hdr-pair | file | concurrent | 35.80 / 18.36 | 146.60 / 143.08 | 757.94 / 726.48 | 703.14–809.40 / 697.99–802.29 | 713,086.00 / 713,452.00 | 419,300.00 / 419,460.00 |

### Response phases in repeat-file workloads

| Phase | Small SDR | 32 MiB ordinary | Large RAW | 256 MiB HDR payload |
| --- | ---: | ---: | ---: | ---: |
| Parent input transmission | 0.11 / 0.12 | 57.57 / 40.51 | 58.67 / 37.43 | 21.00 / 19.27 |
| Worker fixed input allocation | 0.01 / 0.01 | 0.01 / 0.01 | 0.01 / 0.01 | 0.01 / 0.01 |
| Worker input read | 0.01 / 0.01 | 40.45 / 21.17 | 40.73 / 19.44 | 3.30 / 1.76 |
| Worker decode and normalization | 0.09 / 0.08 | 63.97 / 63.73 | 1,217.09 / 1,227.14 | 175.07 / 176.26 |
| Worker output float validation | 0.00 / 0.00 | 0.00 / 0.00 | 0.00 / 0.00 | 29.32 / 29.46 |
| Worker header and payload output | 0.02 / 0.02 | 68.40 / 71.26 | 259.88 / 270.18 | 319.58 / 285.43 |
| Parent wait for complete header | 17.51 / 17.38 | 64.04 / 63.78 | 1,217.12 / 1,227.17 | 204.65 / 205.61 |
| Parent validate header | 0.01 / 0.01 | 0.01 / 0.01 | 0.01 / 0.01 | 0.01 / 0.01 |
| Parent payload allocation | 0.01 / 0.01 | 0.02 / 0.02 | 0.02 / 0.02 | 0.03 / 0.03 |
| Parent asynchronous payload read | 0.03 / 0.03 | 61.94 / 64.23 | 248.38 / 259.07 | 275.84 / 250.77 |
| Parent float validation | 0.00 / 0.00 | 0.00 / 0.00 | 0.00 / 0.00 | 36.54 / 29.45 |
| Parent trailing-data check | 0.01 / 0.01 | 4.96 / 4.80 | 13.22 / 13.66 | 14.32 / 15.87 |
| Parent wait and completion | 1.95 / 2.08 | 6.26 / 5.65 | 8.63 / 10.33 | 8.15 / 8.63 |
| Parent immutable ownership transfer | 0.00 / 0.00 | 0.00 / 0.00 | 0.00 / 0.00 | 0.00 / 0.00 |

## Completion

Priority 6 passed automated qualification. The isolated input benchmark
shows a small elapsed-time trade-off for the allocation reduction. The
measured GUI and worker results do not show a material performance or
retention regression. The only further production correction addresses
the demonstrated blocked-write cancellation defect. The existing GIO
transport, worker and protocol remain in place.

The strict and installed reports, Heaptrack traces, input hashes,
generated C excerpts, sanitizer diagnostics, and full protocol comparison
remain in `build/priority6/`. Installed Debian and QEMU evidence are in
`build/priority6-debian-installed/` and `build/priority6-autopkgtest/`.
Physical HDR display qualification remains a separate hardware check.
