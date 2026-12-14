#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

extern int fb_encode_A(const uint8_t *, size_t, uint8_t *, size_t *); /* base */
extern int fb_encode_B(const uint8_t *, size_t, uint8_t *, size_t *); /* base (sanity) */
extern int fb_encode_C(const uint8_t *, size_t, uint8_t *, size_t *); /* candidate */

static uint64_t nsnow(void)
{ struct timespec ts; clock_gettime(CLOCK_MONOTONIC,&ts);
  return (uint64_t)ts.tv_sec*1000000000ULL+(uint64_t)ts.tv_nsec; }
static uint8_t *slurp(const char *p,size_t *n)
{ FILE*f=fopen(p,"rb"); if(!f){perror(p);exit(1);} fseek(f,0,SEEK_END); long s=ftell(f);
  fseek(f,0,SEEK_SET); uint8_t*b=malloc((size_t)s+16);
  if(fread(b,1,(size_t)s,f)!=(size_t)s){perror("fread");exit(1);} fclose(f); *n=(size_t)s; return b; }
static int cmpu(const void*a,const void*b){uint64_t x=*(const uint64_t*)a,y=*(const uint64_t*)b;return(x>y)-(x<y);}
static int cmpd(const void*a,const void*b){double x=*(const double*)a,y=*(const double*)b;return(x>y)-(x<y);}

static uint64_t batch(int which,const uint8_t*src,size_t n,uint8_t*out,size_t*l,int k)
{
    uint64_t t0=nsnow();
    for(int j=0;j<k;j++) {
        if(which==0) fb_encode_A(src,n,out,l);
        else if(which==1) fb_encode_B(src,n,out,l);
        else fb_encode_C(src,n,out,l);
    }
    return nsnow()-t0;
}

int main(int argc,char**argv)
{
    if(argc<2){fprintf(stderr,"usage: bench_ab4 FILE [reps] [batch]\n");return 1;}
    int REPS=argc>2?atoi(argv[2]):15; if(REPS<3)REPS=3;
    int BATCH=argc>3?atoi(argv[3]):4; if(BATCH<1)BATCH=1;
    size_t n; uint8_t*src=slurp(argv[1],&n);
    uint8_t*buf=malloc(2*n+4096); size_t l=0;
    size_t la=0,lb=0,lc=0;
    if(fb_encode_A(src,n,buf,&la)||fb_encode_B(src,n,buf,&lb)||fb_encode_C(src,n,buf,&lc)
       ||la!=lb||la!=lc){fprintf(stderr,"SIZE MISMATCH\n");return 2;}
    uint64_t ta[REPS],tb[REPS],tc[REPS];
    for(int r=0;r<REPS;r++){
        /* rotate which coder runs first to cancel ordering effects */
        int o=r%3;
        if(o==0){ta[r]=batch(0,src,n,buf,&l,BATCH);tb[r]=batch(1,src,n,buf,&l,BATCH);tc[r]=batch(2,src,n,buf,&l,BATCH);}
        else if(o==1){tb[r]=batch(1,src,n,buf,&l,BATCH);tc[r]=batch(2,src,n,buf,&l,BATCH);ta[r]=batch(0,src,n,buf,&l,BATCH);}
        else {tc[r]=batch(2,src,n,buf,&l,BATCH);ta[r]=batch(0,src,n,buf,&l,BATCH);tb[r]=batch(1,src,n,buf,&l,BATCH);}
    }
    qsort(ta,REPS,8,cmpu);qsort(tb,REPS,8,cmpu);qsort(tc,REPS,8,cmpu);
    double rs[REPS],ro[REPS];
    for(int r=0;r<REPS;r++){rs[r]=(double)ta[r]/tb[r];ro[r]=(double)ta[r]/tc[r];}
    qsort(rs,REPS,sizeof(double),cmpd);qsort(ro,REPS,sizeof(double),cmpd);
    printf("%-13s n=%-7zu enc=%-7zu reps=%d bat=%d sanity=%.3f opt=%.3f norm=%.3f "
           "amed=%llu bmed=%llu cmed=%llu\n",
           strrchr(argv[1],'/')?strrchr(argv[1],'/')+1:argv[1],n,la,REPS,BATCH,
           rs[REPS/2],ro[REPS/2],ro[REPS/2]/rs[REPS/2],
           (unsigned long long)ta[REPS/2],(unsigned long long)tb[REPS/2],(unsigned long long)tc[REPS/2]);
    return 0;
}
