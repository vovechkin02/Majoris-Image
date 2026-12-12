namespace ImageKit {
#if WORKER_PROFILING
    /** Reports the kernel high-water RSS of this worker, not the client or Bubblewrap. */
    private void report_worker_memory () {
        try {
            string status;
            FileUtils.get_contents ("/proc/self/status", out status);
            foreach (var line in status.split ("\n")) {
                if (line.has_prefix ("VmHWM:")) {
                    var fields = line.substring (6).strip ().split_set (" \t");
                    int64 peak = int64.parse (fields[0]);
                    if (peak > 0) {
                        stderr.printf ("ImageKit-worker-memory peak_rss_kib=%" +
                            int64.FORMAT + "\n", peak);
                    }
                    return;
                }
            }
        } catch (Error error) {
            // Optional measurements must not change image operation success.
            debug ("Worker peak RSS unavailable: %s", error.message);
        }
    }
#endif

    /** Parses the worker command and transfers control to the validated dispatcher. */
    public int main (string[] args) {
#if WORKER_PROFILING
        int64 started = get_monotonic_time ();
#endif
        if (args.length != 6 || Vips.init ("majoris-image-worker") != 0) {
            return 2;
        }
        Vips.cache_set_max_mem (128 * 1024 * 1024);
        Vips.concurrency_set (2);
        var operation = WorkerOperation.parse (args[1]);
        try {
#if WORKER_PROFILING
            int64 initialized = get_monotonic_time ();
#endif
            WorkerDispatcher.run (operation, args[2], args[3], args[4], args[5]);
#if WORKER_PROFILING
            stderr.printf ("ImageKit-profile worker-initialization %" + int64.FORMAT + " 1\n",
                initialized - started);
            stderr.printf ("ImageKit-profile worker-operation %" + int64.FORMAT + " 1\n",
                get_monotonic_time () - initialized);
            report_worker_memory ();
#endif
            return 0;
        } catch (Error e) {
            var exporting = operation.is_export ();
            stderr.printf ("%s\n", WorkerFailure.serialize (e, exporting));
            return 1;
        }
    }
}
