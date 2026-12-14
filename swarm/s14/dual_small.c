/* Paired A/B benchmark over fixed-size frames (e.g. 512-byte ESP/1 messages).
 * usage: dual_small [-i PAIRS] [-b BATCH] [-s FRAME] [-p lz|default] FILE...
 */
#define _POSIX_C_SOURCE 200809L
#include "fastlz.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern const char *base_error(void);
extern void base_defaults(FLZParams *p);
extern size_t base_compressBound(size_t n);
extern size_t base_compress(const uint8_t *src, size_t n, uint8_t *dst,
                            size_t cap, const FLZParams *p);
extern size_t base_decompress(const uint8_t *src, size_t n, uint8_t *dst, size_t cap);

static inline unsigned long long cyc(void) {
    unsigned long long v;
#if defined(__aarch64__)
    asm volatile("mrs %0, cntvct_el0" : "=r"(v));
#else
    struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
    v = (unsigned long long)ts.tv_sec*1000000000ull + ts.tv_nsec;
#endif
    return v;
}
static int cmpu(const void *a, const void *b) {
    unsigned long long x=*(const unsigned long long*)a, y=*(const unsigned long long*)b;
    return (x>y)-(x<y);
}
static uint8_t *slurp(const char *path, size_t *n) {
    FILE *f=fopen(path,"rb"); if(!f){perror(path);exit(1);}
    fseek(f,0,SEEK_END); long sz=ftell(f); fseek(f,0,SEEK_SET);
    uint8_t *p=(uint8_t*)malloc((size_t)sz+64);
    if(fread(p,1,(size_t)sz,f)!=(size_t)sz){perror("fread");exit(1);}
    fclose(f); *n=(size_t)sz; return p;
}

int main(int argc, char **argv) {
    int pairs=21, batch=7, frame=512, lzprofile=1;
    int i=1;
    while(i<argc && argv[i][0]=='-') {
        if(!strcmp(argv[i],"-i")){pairs=atoi(argv[++i]);i++;}
        else if(!strcmp(argv[i],"-b")){batch=atoi(argv[++i]);i++;}
        else if(!strcmp(argv[i],"-s")){frame=atoi(argv[++i]);i++;}
        else if(!strcmp(argv[i],"-p")){lzprofile=strcmp(argv[++i],"default")?1:0;i++;}
        else {fprintf(stderr,"unknown option %s\n",argv[i]);return 2;}
    }
    FLZParams p; FLZ_defaults(&p);
    if(lzprofile){
        p.hashBits=11;p.candidates=4;p.minMatch=5;
        p.lazy=2;p.reps=8;p.insLimit=4;p.hashBytes=8;p.ofExact=2;
    }
    printf("pairs=%d batch=%d frame=%d profile=%s\n",pairs,batch,frame,lzprofile?"lz":"default");
    printf("%-14s %8s %9s %9s %8s %9s %9s %8s  %s\n","file","frames","base","opt","dB%","base cyc/B","opt cyc/B","speedup","rt");
    for(;i<argc;i++){
        size_t n; uint8_t *src=slurp(argv[i],&n);
        size_t nf=n/(size_t)frame; if(!nf) nf=1;
        size_t cap=FLZ_compressBound((size_t)frame);
        uint8_t *db=(uint8_t*)malloc(cap+64),*do_=(uint8_t*)malloc(cap+64);
        uint8_t *dec=(uint8_t*)malloc((size_t)frame+64);
        size_t cb=0,co=0;
        for(size_t f=0;f<nf;f++){
            const uint8_t *s=src+f*(size_t)frame;
            size_t zb=base_compress(s,(size_t)frame,db,cap,&p);
            size_t zo=FLZ_compress(s,(size_t)frame,do_,cap,&p);
            if(!zb||!zo){fprintf(stderr,"%s frame %zu compress fail\n",argv[i],f);return 1;}
            cb+=zb; co+=zo;
            size_t dsb=base_decompress(db,zb,dec,(size_t)frame+64);
            if(dsb!=(size_t)frame||memcmp(dec,s,(size_t)frame)){
                fprintf(stderr,"%s frame %zu BASE ROUNDTRIP FAIL ds=%zu err=%s\n",argv[i],f,dsb,base_error());return 1;
            }
            size_t dso=FLZ_decompress(do_,zo,dec,(size_t)frame+64);
            if(dso!=(size_t)frame||memcmp(dec,s,(size_t)frame)){
                fprintf(stderr,"%s frame %zu OPT ROUNDTRIP FAIL ds=%zu err=%s\n",argv[i],f,dso,FLZ_error());return 1;
            }
        }
        unsigned long long tb[pairs],to[pairs];
        for(int r=0;r<pairs;r++){
            unsigned long long t0;
            if(r&1){
                t0=cyc();
                for(int k=0;k<batch;k++) for(size_t f=0;f<nf;f++) base_compress(src+f*frame,(size_t)frame,db,cap,&p);
                tb[r]=cyc()-t0;
                t0=cyc();
                for(int k=0;k<batch;k++) for(size_t f=0;f<nf;f++) FLZ_compress(src+f*frame,(size_t)frame,do_,cap,&p);
                to[r]=cyc()-t0;
            }else{
                t0=cyc();
                for(int k=0;k<batch;k++) for(size_t f=0;f<nf;f++) FLZ_compress(src+f*frame,(size_t)frame,do_,cap,&p);
                to[r]=cyc()-t0;
                t0=cyc();
                for(int k=0;k<batch;k++) for(size_t f=0;f<nf;f++) base_compress(src+f*frame,(size_t)frame,db,cap,&p);
                tb[r]=cyc()-t0;
            }
        }
        qsort(tb,pairs,sizeof(unsigned long long),cmpu);
        qsort(to,pairs,sizeof(unsigned long long),cmpu);
        unsigned long long mb=tb[pairs/2],mo=to[pairs/2];
        double dbps=((double)co-(double)cb)/(double)cb*100.0;
        const char*b=strrchr(argv[i],'/');b=b?b+1:argv[i];
        printf("%-14s %8zu %9zu %9zu %7.3f%% %9.3f %9.3f %8.3fx  OK\n",
               b,nf,cb,co,dbps,(double)mb/n/batch,(double)mo/n/batch,(double)mb/mo);
        fflush(stdout);
        free(src);free(db);free(do_);free(dec);
    }
    return 0;
}
