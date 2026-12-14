/* Allocation wrappers for the page-fault experiment.
 *
 * echo.c is compiled with -Dcalloc=s29_calloc -Dmalloc=s29_malloc so every
 * predictor allocation passes through here.  The active strategy is selected
 * from the benchmark before each run.  None of the strategies change the
 * *contents* of allocated memory: calloc-zero pages stay zero, and pre-touch
 * writes only zero bytes.
 */
#define _GNU_SOURCE
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <errno.h>

/* Strategy ids (kept in sync with bench.c). */
enum {
    S29_BASE = 0,
    S29_PRETOUCH,       /* one write per 4 KiB page */
    S29_FULLZERO,       /* malloc + memset instead of calloc */
    S29_WILLNEED,       /* madvise(MADV_WILLNEED) */
    S29_POPULATE_W,     /* madvise(MADV_POPULATE_WRITE) */
    S29_HUGEPAGE,       /* madvise(MADV_HUGEPAGE) */
    S29_MLOCK,          /* mlock() */
    S29_POP_MLOCK,      /* populate_write + mlock */
    S29_N
};

static int s29_strategy = S29_BASE;
/* Number of pages we actually forced in (informational). */
unsigned long s29_pages_touched;
/* Number of madvise/mlock calls that failed (informational). */
unsigned long s29_advice_failed;
/* errno of the first failed advice call in the current run. */
int s29_advice_errno;

void s29_set_strategy(int st) { s29_strategy = st; }
void s29_reset_counters(void)
{
    s29_pages_touched = 0;
    s29_advice_failed = 0;
    s29_advice_errno = 0;
}
static void advice_fail(void)
{
    s29_advice_failed++;
    if (!s29_advice_errno) s29_advice_errno = errno;
}

#ifndef MADV_POPULATE_WRITE
#define MADV_POPULATE_WRITE 23
#endif
#ifndef MADV_HUGEPAGE
#define MADV_HUGEPAGE 14
#endif
#ifndef MADV_WILLNEED
#define MADV_WILLNEED 3
#endif

static void *s29_post(void *ptr, size_t bytes)
{
    if (!ptr || bytes == 0) return ptr;
    switch (s29_strategy) {
    case S29_PRETOUCH: {
        volatile unsigned char *p = (volatile unsigned char *)ptr;
        for (size_t i = 0; i < bytes; i += 4096) {
            p[i] = 0;                 /* keep the byte zero: no output change */
            s29_pages_touched++;
        }
        break;
    }
    case S29_WILLNEED:
        if (madvise(ptr, bytes, MADV_WILLNEED)) advice_fail();
        break;
    case S29_POPULATE_W:
        if (madvise(ptr, bytes, MADV_POPULATE_WRITE)) advice_fail();
        else s29_pages_touched += (bytes + 4095) / 4096;
        break;
    case S29_HUGEPAGE:
        if (madvise(ptr, bytes, MADV_HUGEPAGE)) advice_fail();
        break;
    case S29_MLOCK:
        if (mlock(ptr, bytes)) advice_fail();
        else s29_pages_touched += (bytes + 4095) / 4096;
        break;
    case S29_POP_MLOCK:
        if (madvise(ptr, bytes, MADV_POPULATE_WRITE)) advice_fail();
        if (mlock(ptr, bytes)) advice_fail();
        break;
    default:
        break;
    }
    return ptr;
}

void *s29_calloc(size_t n, size_t s)
{
    size_t bytes = n * s;
    if (s29_strategy == S29_FULLZERO) {
        void *p = malloc(bytes ? bytes : 1);
        if (!p) return NULL;
        memset(p, 0, bytes);
        s29_pages_touched += (bytes + 4095) / 4096;
        return p;
    }
    void *p = calloc(n ? n : 1, s ? s : 1);
    return s29_post(p, bytes);
}

void *s29_malloc(size_t s)
{
    void *p = malloc(s ? s : 1);
    return s29_post(p, s);
}
