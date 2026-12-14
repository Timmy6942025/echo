#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

typedef int (*encfn)(const uint8_t *, size_t, uint8_t *, size_t *);
typedef int (*decfn)(const uint8_t *, size_t, uint8_t *, size_t);

extern int fb_encode_A(const uint8_t *, size_t, uint8_t *, size_t *);
extern int fb_decode_A(const uint8_t *, size_t, uint8_t *, size_t);
extern int fb_encode_B(const uint8_t *, size_t, uint8_t *, size_t *);
extern int fb_decode_B(const uint8_t *, size_t, uint8_t *, size_t);

static uint64_t nsnow(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
}
static uint8_t *slurp(const char *path, size_t *n)
{
    FILE *f = fopen(path, "rb"); if (!f) { perror(path); exit(1); }
    fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *p = malloc((size_t)sz + 16);
    if (fread(p, 1, (size_t)sz, f) != (size_t)sz) { perror("fread"); exit(1); }
    fclose(f); *n = (size_t)sz; return p;
}
static int cmpu64(const void *a, const void *b)
{
    uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b;
    return (x > y) - (x < y);
}
int main(int argc, char **argv)
{
    if (argc < 2) { fprintf(stderr, "usage: bench_ab FILE [reps]\n"); return 1; }
    int REPS = argc > 2 ? atoi(argv[2]) : 15;
    if (REPS < 3) REPS = 3;
    if (REPS % 2) REPS++;
    size_t n; uint8_t *src = slurp(argv[1], &n);
    uint8_t *ea = malloc(2*n+4096), *eb = malloc(2*n+4096), *dec = malloc(n+16);
    size_t la = 0, lb = 0;
    int ra = fb_encode_A(src,n,ea,&la) || fb_decode_A(ea,la,dec,n) || memcmp(src,dec,n);
    int rb = fb_encode_B(src,n,eb,&lb) || fb_decode_B(eb,lb,dec,n) || memcmp(src,dec,n);
    if (ra || rb || la != lb || memcmp(ea,eb,la)) {
        fprintf(stderr,"FAIL/A-B MISMATCH %s ra=%d rb=%d la=%zu lb=%zu bytecmp=%d\n",
                argv[1], ra, rb, la, lb, memcmp(ea,eb,la));
        return 2;
    }
    uint64_t ta[REPS], tb[REPS], tda[REPS], tdb[REPS];
    for (int r = 0; r < REPS; r++) {
        /* alternate order to cancel drift */
        if (r & 1) {
            uint64_t t0=nsnow(); fb_encode_A(src,n,ea,&la); uint64_t t1=nsnow();
            fb_encode_B(src,n,eb,&lb); uint64_t t2=nsnow();
            ta[r]=t1-t0; tb[r]=t2-t1;
        } else {
            uint64_t t0=nsnow(); fb_encode_B(src,n,eb,&lb); uint64_t t1=nsnow();
            fb_encode_A(src,n,ea,&la); uint64_t t2=nsnow();
            tb[r]=t1-t0; ta[r]=t2-t1;
        }
        if (memcmp(ea,eb,la)) { fprintf(stderr,"enc mismatch rep %d\n",r); return 3; }
    }
    double rat[REPS], rfirst[REPS], rsecond[REPS];
    int nf=0, ns=0;
    for(int r=0;r<REPS;r++) {
        rat[r]=(double)ta[r]/(double)tb[r];
        if (r & 1) rfirst[nf++]=rat[r];   /* A ran first */
        else rsecond[ns++]=rat[r];       /* A ran second */
    }
    qsort(rat,REPS,sizeof(double),cmpu64);
    qsort(rfirst,nf,sizeof(double),cmpu64);
    qsort(rsecond,ns,sizeof(double),cmpu64);
    uint64_t ma=0,mb=0; for(int r=0;r<REPS;r++){ma+=ta[r];mb+=tb[r];}
    printf("%-13s n=%-7zu enc=%-7zu ratio_med=%.3f [Afirst=%.3f Asecond=%.3f] A_mean=%9llu B_mean=%9llu RT=OK IDENTICAL\n",
           strrchr(argv[1],'/')?strrchr(argv[1],'/')+1:argv[1], n, la,
           rat[REPS/2], rfirst[nf/2], rsecond[ns/2],
           (unsigned long long)(ma/REPS),(unsigned long long)(mb/REPS));
    return 0;
}
