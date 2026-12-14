#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

extern int fb_encode_A(const uint8_t *, size_t, uint8_t *, size_t *); /* base copy 1 */
extern int fb_encode_B(const uint8_t *, size_t, uint8_t *, size_t *); /* base copy 2 (sanity) */
extern int fb_encode_C(const uint8_t *, size_t, uint8_t *, size_t *); /* candidate */

static uint64_t nsnow(void)
{
    struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
}
static uint8_t *slurp(const char *path, size_t *n)
{
    FILE *f=fopen(path,"rb"); if(!f){perror(path);exit(1);}
    fseek(f,0,SEEK_END); long sz=ftell(f); fseek(f,0,SEEK_SET);
    uint8_t*p=malloc((size_t)sz+16);
    if(fread(p,1,(size_t)sz,f)!=(size_t)sz){perror("fread");exit(1);}
    fclose(f); *n=(size_t)sz; return p;
}
static int cmpu64(const void *a,const void *b)
{ uint64_t x=*(const uint64_t*)a,y=*(const uint64_t*)b; return (x>y)-(x<y); }
static int cmpdbl(const void *a,const void *b)
{ double x=*(const double*)a,y=*(const double*)b; return (x>y)-(x<y); }

int main(int argc,char **argv)
{
    if(argc<2){fprintf(stderr,"usage: bench_ab3 FILE [reps]\n");return 1;}
    int REPS=argc>2?atoi(argv[2]):15; if(REPS<3)REPS=3; if(REPS%2)REPS++;
    size_t n; uint8_t*src=slurp(argv[1],&n);
    uint8_t*ea=malloc(2*n+4096),*eb=malloc(2*n+4096),*ec=malloc(2*n+4096);
    size_t la=0,lb=0,lc=0;
    if(fb_encode_A(src,n,ea,&la)||fb_encode_B(src,n,eb,&lb)||fb_encode_C(src,n,ec,&lc)
       ||la!=lb||la!=lc||memcmp(ea,eb,la)||memcmp(ea,ec,la)){
        fprintf(stderr,"MISMATCH la=%zu lb=%zu lc=%zu\n",la,lb,lc); return 2;
    }
    double rs[REPS], ro[REPS];
    for(int r=0;r<REPS;r++){
        uint64_t a1,b1,c1,a2,b2,c2;
        if(r&1){
            uint64_t t0=nsnow(); fb_encode_A(src,n,ea,&la); a1=nsnow()-t0;
            t0=nsnow(); fb_encode_B(src,n,eb,&lb); b1=nsnow()-t0;
            t0=nsnow(); fb_encode_C(src,n,ec,&lc); c1=nsnow()-t0;
            t0=nsnow(); fb_encode_C(src,n,ec,&lc); c2=nsnow()-t0;
            t0=nsnow(); fb_encode_B(src,n,eb,&lb); b2=nsnow()-t0;
            t0=nsnow(); fb_encode_A(src,n,ea,&la); a2=nsnow()-t0;
        }else{
            uint64_t t0=nsnow(); fb_encode_C(src,n,ec,&lc); c1=nsnow()-t0;
            t0=nsnow(); fb_encode_B(src,n,eb,&lb); b1=nsnow()-t0;
            t0=nsnow(); fb_encode_A(src,n,ea,&la); a1=nsnow()-t0;
            t0=nsnow(); fb_encode_A(src,n,ea,&la); a2=nsnow()-t0;
            t0=nsnow(); fb_encode_B(src,n,eb,&lb); b2=nsnow()-t0;
            t0=nsnow(); fb_encode_C(src,n,ec,&lc); c2=nsnow()-t0;
        }
        if(memcmp(ea,eb,la)||memcmp(ea,ec,la)){fprintf(stderr,"enc mismatch rep %d\n",r);return 3;}
        /* paired: A vs B sanity, A vs C candidate; average both orderings */
        double ab=((double)a1/b1+(double)a2/b2)*0.5;
        double ac=((double)a1/c1+(double)a2/c2)*0.5;
        rs[r]=ab; ro[r]=ac;
    }
    qsort(rs,REPS,sizeof(double),cmpdbl); qsort(ro,REPS,sizeof(double),cmpdbl);
    printf("%-13s n=%-7zu enc=%-7zu sanity_med=%.3f opt_med=%.3f norm_speedup=%.3f "
           "sanity[%.3f,%.3f] opt[%.3f,%.3f]\n",
           strrchr(argv[1],'/')?strrchr(argv[1],'/')+1:argv[1],n,la,
           rs[REPS/2],ro[REPS/2],ro[REPS/2]/rs[REPS/2],
           rs[0],rs[REPS-1],ro[0],ro[REPS-1]);
    return 0;
}
