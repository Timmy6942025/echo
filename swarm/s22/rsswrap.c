/* Poll /proc/<pid>/status VmRSS in a tight loop while the child runs, and
 * also report wait4 ru_maxrss. Prints: "rc poll_max_kb wait4_max_kb".
 * Usage: rsswrap <command> [args...] */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

static int read_kb(pid_t pid, const char *key) {
    char path[64], line[256];
    snprintf(path, sizeof path, "/proc/%d/status", (int)pid);
    FILE *f = fopen(path, "r");
    if (!f) return 0;
    int kb = 0;
    while (fgets(line, sizeof line, f))
        if (!strncmp(line, key, strlen(key))) {
            kb = (int)strtol(line + strlen(key), NULL, 10);
            break;
        }
    fclose(f);
    return kb;
}

int main(int argc, char **argv) {
    if (argc < 2) return 2;
    pid_t pid = fork();
    if (pid == 0) { execvp(argv[1], &argv[1]); perror("execvp"); _exit(127); }
    int poll_max = 0, status = 0;
    for (;;) {
        int kb = read_kb(pid, "VmRSS:");
        if (kb > poll_max) poll_max = kb;
        int r = waitpid(pid, &status, WNOHANG);
        if (r == pid) break;
        if (r < 0) break;
    }
    struct rusage ru;
    wait4(pid, &status, 0, &ru);
    int rc = WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
    printf("%d %d %ld\n", rc, poll_max, (long)ru.ru_maxrss);
    return 0;
}
