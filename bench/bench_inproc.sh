#!/usr/bin/env bash
# Low-variance in-process benchmark: Echo profiles vs libzstd -1.
# Usage: ./bench_inproc.sh [file] [iterations]
set -e
cd "$(dirname "$0")/.."
cat > /tmp/echo_inbench.c <<'EOF'
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "fastlz.h"
#include "turbo.h"
extern size_t ZSTD_compress(void *, size_t, const void *, size_t, int);
extern size_t ZSTD_decompress(void *, size_t, const void *, size_t);
extern size_t ZSTD_compressBound(size_t);
extern unsigned ZSTD_isError(size_t);
static double now(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC_RAW,&t);return t.tv_sec+t.tv_nsec*1e-9;}
static int cd(const void*a,const void*b){double x=*(const double*)a,y=*(const double*)b;return x<y?-1:x>y?1:0;}
static void st(double*t,int n,const char*s,size_t raw){qsort(t,n,sizeof(double),cd);printf("  %-12s median=%7.2f min=%7.2f MB/s\n",s,raw/t[n/2]/1e6,raw/t[0]/1e6);}
int main(int argc,char**argv){
  FILE*f=fopen(argv[1],"rb");fseek(f,0,SEEK_END);long n=ftell(f);fseek(f,0,SEEK_SET);
  uint8_t*src=malloc(n);fread(src,1,n,f);fclose(f);
  int R=argc>2?atoi(argv[2]):101;
  size_t zc=ZSTD_compressBound(n);uint8_t*z=malloc(zc),*zd=malloc(n);
  size_t zl=ZSTD_compress(z,zc,src,n,1);
  if(ZSTD_isError(zl)||ZSTD_decompress(zd,n,z,zl)!=(size_t)n||memcmp(src,zd,n)){puts("ZSTD FAIL");return 1;}
  double tz[R],tzd[R];
  for(int i=0;i<R;i++){
    double t=now();ZSTD_compress(z,zc,src,n,1);tz[i]=now()-t;
    t=now();ZSTD_decompress(zd,n,z,zl);tzd[i]=now()-t;
  }

  /* Turbo speed profile */
  size_t tc=TURBO_compressBound(n);uint8_t*te=malloc(tc),*td=malloc(n);
  size_t tl=TURBO_compress(src,n,te,tc);
  if(!tl||TURBO_decompress(te,tl,td,n)!=(size_t)n||memcmp(src,td,n)){puts("TURBO FAIL");return 1;}
  double tte[R],ttd[R];
  for(int i=0;i<R;i++){
    double t=now();TURBO_compress(src,n,te,tc);tte[i]=now()-t;
    t=now();TURBO_decompress(te,tl,td,n);ttd[i]=now()-t;
  }

  /* FLZ entropy profile (fastx parameters) */
  FLZParams p;FLZ_defaults(&p);p.hashBits=13;p.candidates=2;p.minMatch=4;p.lazy=1;p.reps=4;p.insLimit=4;p.hashBytes=4;p.ofExact=0;p.litCtx=1;p.accel=0;p.overlap=1;p.maxMatch=65535;
  size_t ec=FLZ_compressBound(n);uint8_t*e=malloc(ec),*d=malloc(n);
  size_t el=FLZ_compress(src,n,e,ec,&p);
  if(!el||FLZ_decompress(e,el,d,n)!=(size_t)n||memcmp(src,d,n)){puts("ECHO FAIL");return 1;}
  double tef[R],tdf[R];
  for(int i=0;i<R;i++){
    double t=now();FLZ_compress(src,n,e,ec,&p);tef[i]=now()-t;
    t=now();FLZ_decompress(e,el,d,n);tdf[i]=now()-t;
  }

  printf("%s raw=%ld zstd1=%zu turbo=%zu fastx=%zu (all byte-exact)\n",argv[1],n,zl,tl,el);
  st(tte,R,"turbo-enc",n);  st(tz,R,"zstd1-enc",n);
  st(ttd,R,"turbo-dec",n);  st(tzd,R,"zstd1-dec",n);
  st(tef,R,"fastx-enc",n);  st(tdf,R,"fastx-dec",n);
  return 0;
}
EOF
gcc -O3 -mcpu=native -funroll-loops -std=c11 -Isrc -o /tmp/echo_inbench /tmp/echo_inbench.c src/fastlz.c src/turbo.c -lm -l:libzstd.so.1
/tmp/echo_inbench "${1:-tests/data/text.txt}" "${2:-101}"
