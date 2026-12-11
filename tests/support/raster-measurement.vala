/** Highest kernel-reported RSS sampled so far in this benchmark process. */
private int64 observed_peak_rss_kib = 0;

/** Reports elapsed microseconds and process-lifetime peak RSS for a verified raster phase. */
internal void report_raster_phase (string phase, int64 started) throws Error {
    var elapsed = get_monotonic_time () - started;
    string status;
    FileUtils.get_contents ("/proc/self/status", out status);
    foreach (var line in status.split ("\n")) {
        if (line.has_prefix ("VmHWM:")) {
            var fields = line.substring (6).strip ().split_set (" \t");
            var peak = int64.parse (fields[0]);
            if (fields.length > 1 && peak > 0 && elapsed > 0) {
                // Linux batched RSS accounting can make a later VmHWM reading lower.
                observed_peak_rss_kib = int64.max (observed_peak_rss_kib, peak);
                stdout.printf ("Raster-phase %s elapsed_us=%" + int64.FORMAT +
                    " peak_rss_kib=%" + int64.FORMAT + "\n", phase, elapsed, observed_peak_rss_kib);
                return;
            }
        }
    }
    throw new IOError.FAILED ("Linux process high-water RSS is unavailable");
}
