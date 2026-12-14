/* Tiny launcher: execs a codec from a small address space and prints the
 * codec's own per-process peak RSS (KB on Linux) plus its exit status.
 *
 *Rationale: when Python forks a child, ru_maxrss for that child includes the
 * Python parent's pages inherited before exec. A ~1 MB launcher avoids that
 * contamination. Usage: rsswrap <command> [args ...] -> "exitcode maxrss_kb".
 */
#include <stdio.h>
#include <stdlib.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

int main(int argc, char **argv) {
    if (argc < 2) {
        fprintf(stderr, "usage: rsswrap <command> [args...]\n");
        return 2;
    }
    pid_t pid = fork();
    if (pid < 0) { perror("fork"); return 2; }
    if (pid == 0) {
        execvp(argv[1], &argv[1]);
        perror("execvp");
        _exit(127);
    }
    int status = 0;
    struct rusage ru;
    if (wait4(pid, &status, 0, &ru) < 0) { perror("wait4"); return 2; }
    int rc = WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
    printf("%d %ld\n", rc, (long)ru.ru_maxrss);
    return 0;
}
