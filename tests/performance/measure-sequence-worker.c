#define _GNU_SOURCE
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

/** Runs one measured child without inheriting the Python fixture buffer. */
int
main(int argc, char **argv)
{
    if (argc < 3) {
        fprintf(stderr, "Usage: measure-sequence-worker METRICS EXEC [ARGS...]\n");
        return 1;
    }
    struct timespec started, ended;
    if (clock_gettime(CLOCK_MONOTONIC, &started) != 0) {
        return 1;
    }
    pid_t parent = getpid();
    pid_t child = fork();
    if (child < 0) {
        perror("fork");
        return 1;
    }
    if (child == 0) {
        // The Python wall-clock timeout kills the meter; do not leave its worker running.
        if (prctl(PR_SET_PDEATHSIG, SIGKILL) != 0 || getppid() != parent) {
            _exit(1);
        }
        execv(argv[2], &argv[2]);
        perror("execv");
        _exit(1);
    }
    struct rusage usage;
    int status;
    pid_t joined;
    do {
        joined = wait4(child, &status, 0, &usage);
    } while (joined < 0 && errno == EINTR);
    if (joined != child || !WIFEXITED(status) || WEXITSTATUS(status) != 0 ||
        clock_gettime(CLOCK_MONOTONIC, &ended) != 0) {
        return 1;
    }
    double elapsed_ms = (ended.tv_sec - started.tv_sec) * 1000.0 +
        (ended.tv_nsec - started.tv_nsec) / 1000000.0;
    double cpu_ms = (usage.ru_utime.tv_sec + usage.ru_stime.tv_sec) * 1000.0 +
        (usage.ru_utime.tv_usec + usage.ru_stime.tv_usec) / 1000.0;
    // Separate resource evidence from the worker's binary stdout and diagnostic stderr.
    FILE *metrics = fopen(argv[1], "wx");
    if (!metrics) {
        perror("metrics");
        return 1;
    }
    int written = fprintf(metrics,
        "{\"elapsed_ms\":%.6f,\"cpu_ms\":%.6f,\"peak_rss_kib\":%ld}\n",
        elapsed_ms, cpu_ms, usage.ru_maxrss);
    int closed = fclose(metrics);
    return written < 0 || closed != 0 ? 1 : 0;
}
