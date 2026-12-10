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
                stdout.printf ("Raster-phase %s elapsed_us=%" + int64.FORMAT +
                    " peak_rss_kib=%" + int64.FORMAT + "\n", phase, elapsed, peak);
                return;
            }
        }
    }
    throw new IOError.FAILED ("Linux process high-water RSS is unavailable");
}
