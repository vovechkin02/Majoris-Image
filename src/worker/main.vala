namespace ImageKit {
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
        try {
#if WORKER_PROFILING
            int64 initialized = get_monotonic_time ();
#endif
            WorkerDispatcher.run (args[1], args[2], args[3], args[4], args[5]);
#if WORKER_PROFILING
            stderr.printf ("ImageKit-profile worker-initialization %" + int64.FORMAT + " 1\n",
                initialized - started);
            stderr.printf ("ImageKit-profile worker-operation %" + int64.FORMAT + " 1\n",
                get_monotonic_time () - initialized);
#endif
            return 0;
        } catch (Error e) {
            var exporting = args[1] == "export" || args[1] == "export-buffer" ||
                args[1] == "export-animation" || args[1] == "export-staged" ||
                args[1] == "export-sequence-frame" || args[1] == "export-media-frame" ||
                args[1] == "export-media-source" || args[1] == "export-apng-range" ||
                args[1] == "export-jxl-pair" || args[1] == "export-png-pair" ||
                args[1] == "export-ultra-pair";
            stderr.printf ("%s\n", WorkerFailure.serialize (e, exporting));
            return 1;
        }
    }
}
