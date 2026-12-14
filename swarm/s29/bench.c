/* Page-fault / lazy-calloc benchmark for the Echo general predictor.
 *
 * Build: see run.sh.  echo.c is compiled with calloc/malloc redirected to
 * the wrappers in wrap.c.  Each repetition creates a fresh EchoPredictor,
 * encodes one corpus, and frees the predictor, which is exactly what the
 * `echo enc` CLI does per invocation.  Wall time, CPU time and minor faults
 * are recorded separately for predictor init and for the coding loop.
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>
#include <sys/resource.h>
#include <errno.h>

#include "echo.h"

/* from wrap.c */
extern void s29_set_strategy(int st);
extern void s29_reset_counters(void);
extern unsigned long s29_pages_touched;
extern unsigned long s29_advice_failed;
extern int s29_advice_errno;

enum {
    S29_BASE = 0, S29_PRETOUCH, S29_FULLZERO, S29_WILLNEED,
    S29_POPULATE_W, S29_HUGEPAGE, S29_MLOCK, S29_POP_MLOCK, S29_N
};
static const char *names[S29_N] = {
    "BASE(calloc lazy)", "PRETOUCH(1 store/page)", "FULLZERO(malloc+memset)",
    "MADV_WILLNEED", "MADV_POPULATE_WRITE", "MADV_HUGEPAGE",
    "MLOCK", "POPULATE_WRITE+MLOCK"
};

static double now_s(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

static double cpu_s(void)
{
    struct rusage r;
    getrusage(RUSAGE_SELF, &r);
    return (double)r.ru_utime.tv_sec + 1e-6 * r.ru_utime.tv_usec
         + (double)r.ru_stime.tv_sec + 1e-6 * r.ru_stime.tv_usec;
}

static long minflt_ru(void)
{
    struct rusage r;
    getrusage(RUSAGE_SELF, &r);
    return r.ru_minflt;
}

/* Cross-check against /proc/self/stat field 10 (minflt) when present. */
static long minflt_proc(void)
{
    FILE *f = fopen("/proc/self/stat", "r");
    if (!f) return -1;
    char buf[4096];
    size_t n = fread(buf, 1, sizeof(buf) - 1, f);
    fclose(f);
    buf[n] = 0;
    char *p = strrchr(buf, ')');
    if (!p) return -1;
    p++;
    /* Tokens after ')': [0]=state(field 3), [1]=ppid(4), ..., [7]=minflt(10). */
    int tok = 0;
    char *save = NULL;
    for (char *t = strtok_r(p, " \t\n", &save); t;
         t = strtok_r(NULL, " \t\n", &save)) {
        if (tok == 7) return strtol(t, NULL, 10);
        tok++;
    }
    return -1;
}

static uint64_t fnv(const uint8_t *p, size_t n)
{
    uint64_t h = 0xcbf29ce484222325ULL;
    for (size_t i = 0; i < n; i++) { h ^= p[i]; h *= 0x100000001b3ULL; }
    return h;
}

static int cmp_double(const void *a, const void *b)
{
    double x = *(const double *)a, y = *(const double *)b;
    return (x > y) - (x < y);
}

static void stats(const double *v, int n, double *mn, double *med, double *mean)
{
    double *s = malloc(sizeof(double) * n);
    memcpy(s, v, sizeof(double) * n);
    qsort(s, n, sizeof(double), cmp_double);
    *mn = s[0];
    *med = s[n / 2];
    double sum = 0;
    for (int i = 0; i < n; i++) sum += v[i];
    *mean = sum / n;
    free(s);
}

int main(int argc, char **argv)
{
    const char *path = argc > 1 ? argv[1] : "telemetry.txt";
    int reps = argc > 2 ? atoi(argv[2]) : 5;
    FILE *f = fopen(path, "rb");
    if (!f) { perror(path); return 1; }
    fseek(f, 0, SEEK_END);
    long flen = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *in = malloc(flen);
    if (fread(in, 1, flen, f) != (size_t)flen) return 1;
    fclose(f);

    echo_init_tables();

    long pf_ru = minflt_ru(), pf_proc = minflt_proc();
    fprintf(stderr, "input=%s bytes=%ld reps=%d minflt(rusage)=%ld minflt(/proc/stat)=%ld\n",
            path, flen, reps, pf_ru, pf_proc);

    /* Reference output produced by the unmodified strategy. */
    uint64_t ref_hash = 0;
    size_t ref_len = 0;

    printf("# strategy,rep,wall_total_s,wall_init_s,wall_code_s,cpu_total_s,"
           "cpu_init_s,cpu_code_s,flt_init,flt_code,flt_total,minflt_proc_total,"
           "pages_forced,advice_fail,advice_errno,out_len,out_hash,digest\n");

    for (int st = 0; st < S29_N; st++) {
        double wt[64], wi[64], wc[64], ct[64], ci[64], cc[64];
        long fi[64], fc[64], pr[64];
        long pages[64], fails[64];
        int errs[64];
        uint64_t hashes[64]; size_t lens[64]; uint64_t digests[64];
        int nrec = 0;

        s29_set_strategy(st);
        for (int rep = -1; rep < reps; rep++) {   /* rep -1 = warm-up */
            long m0 = minflt_ru(), p0 = minflt_proc();
            double w0 = now_s(), c0 = cpu_s();
            s29_reset_counters();

            EchoPredictor p;
            echo_predictor_init(&p);
            long m1 = minflt_ru();
            double w1 = now_s(), ci_now = cpu_s();

            size_t outlen = 0;
            uint8_t *out = echo_encode(in, flen, &outlen, &p);
            long m2 = minflt_ru();
            double w2 = now_s(), c1 = cpu_s();

            uint64_t h = fnv(out, outlen);
            uint64_t dg = echo_predictor_digest(&p);
            long p1 = minflt_proc();

            if (rep >= 0) {
                wt[nrec] = w2 - w0; wi[nrec] = w1 - w0; wc[nrec] = w2 - w1;
                ct[nrec] = c1 - c0;
                ci[nrec] = ci_now - c0; cc[nrec] = c1 - ci_now;
                fi[nrec] = m1 - m0; fc[nrec] = m2 - m1;
                pr[nrec] = p1 - p0;
                pages[nrec] = (long)s29_pages_touched;
                fails[nrec] = (long)s29_advice_failed;
                errs[nrec] = s29_advice_errno;
                hashes[nrec] = h; lens[nrec] = outlen; digests[nrec] = dg;
                nrec++;
            }
            if (rep < 0 && st == S29_BASE) { ref_hash = h; ref_len = outlen; }

            echo_predictor_free(&p);
            free(out);
        }

        double wmin, wmed, wmean, imin, wi_med, imean,
               cmin, wc_med, cmean, tmin, tmed, tmean,
               ci_med, cc_med, junk;
        stats(wt, nrec, &wmin, &wmed, &wmean);
        stats(wi, nrec, &imin, &wi_med, &imean);
        stats(wc, nrec, &cmin, &wc_med, &cmean);
        stats(ct, nrec, &tmin, &tmed, &tmean);
        stats(ci, nrec, &junk, &ci_med, &junk);
        stats(cc, nrec, &junk, &cc_med, &junk);
        long fi_sum = 0, fc_sum = 0, pr_sum = 0;
        for (int i = 0; i < nrec; i++) {
            fi_sum += fi[i]; fc_sum += fc[i]; pr_sum += pr[i];
        }
        int identical = 1;
        for (int i = 0; i < nrec; i++)
            if (hashes[i] != ref_hash || lens[i] != ref_len ||
                digests[i] != digests[0]) identical = 0;

        fprintf(stderr,
            "%-24s wall min/med %.4f/%.4f s  cpu min/med %.4f/%.4f s  "
            "wall init/code med %.4f/%.4f s  cpu init/code med %.4f/%.4f s  "
            "MB/s(cpu med) %6.2f  flt init/code/total %ld/%ld/%ld  /proc %ld  "
            "pages_forced %ld  advice_fail %ld (errno %d)  "
            "out=%zu hash=%016llx digest=%016llx identical=%d\n",
            names[st], wmin, wmed, tmin, tmed, wi_med, wc_med, ci_med, cc_med,
            flen / tmed / 1e6,
            fi_sum / nrec, fc_sum / nrec, (fi_sum + fc_sum) / nrec,
            pr_sum / nrec, pages[0], fails[0], errs[0], lens[0],
            (unsigned long long)hashes[0], (unsigned long long)digests[0],
            identical);

        for (int i = 0; i < nrec; i++)
            printf("%d,%d,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%ld,%ld,%ld,%ld,%ld,%ld,%ld,%zu,%016llx,%016llx\n",
                   st, i, wt[i], wi[i], wc[i], ct[i], ci[i], cc[i],
                   fi[i], fc[i], fi[i] + fc[i], pr[i], pages[i], fails[i],
                   (long)errs[i], lens[i],
                   (unsigned long long)hashes[i], (unsigned long long)digests[i]);
    }
    free(in);
    return 0;
}
