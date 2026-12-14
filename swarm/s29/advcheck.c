#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <errno.h>
#include <string.h>
int main(void) {
    void *p = malloc(1 << 20);
    int c[] = {3, 23, 14, 25};
    const char *n[] = {"MADV_WILLNEED", "MADV_POPULATE_WRITE", "MADV_HUGEPAGE", "MADV_DONTNEED"};
    for (int i = 0; i < 4; i++) {
        errno = 0;
        int r = madvise(p, 1 << 20, c[i]);
        printf("%s(%d) rc=%d errno=%d %s\n", n[i], c[i], r, errno, strerror(errno));
    }
    errno = 0;
    int r = mlock(p, 1 << 20);
    printf("mlock rc=%d errno=%d %s\n", r, errno, strerror(errno));
    return 0;
}
