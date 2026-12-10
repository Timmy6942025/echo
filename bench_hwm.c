/* LD_PRELOAD helper for peak-RSS measurement.
 *
 * getrusage(RUSAGE_CHILDREN)/wait4 report bogus ru_maxrss in this container
 * (a 200 MB allocator comes back as ~1 MB), while /proc/self/status is
 * accurate.  This destructor prints the kernel's VmHWM at process exit so a
 * harness can read the true peak without sampling races.
 *
 *   gcc -shared -fPIC -O2 -o /tmp/echo_hwm.so bench_hwm.c
 *   LD_PRELOAD=/tmp/echo_hwm.so ./echo enc in out turbo 2>&1 >/dev/null
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <string.h>
#include <unistd.h>

__attribute__((destructor)) static void hwm_report(void) {
    FILE *f = fopen("/proc/self/status", "r");
    if (!f) return;
    char line[256];
    long hwm = -1;
    while (fgets(line, sizeof line, f)) {
        if (strncmp(line, "VmHWM:", 6) == 0) {
            sscanf(line + 6, "%ld", &hwm);
            break;
        }
    }
    fclose(f);
    if (hwm >= 0) dprintf(2, "HWM %ld KiB\n", hwm);
}
