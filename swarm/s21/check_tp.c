#define _POSIX_C_SOURCE 200809L
#include "zstd_min.h"
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
static double now_s(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return (double)t.tv_sec+(double)t.tv_nsec*1e-9;}
int main(int argc,char**argv){
  FILE*f=fopen(argv[1],"rb");fseek(f,0,SEEK_END);long sz=ftell(f);fseek(f,0,SEEK_SET);
  uint8_t*in=malloc(sz);fread(in,1,sz,f);fclose(f);
  uint8_t*out=malloc(ZSTD_compressBound(sz));
  for(int li=0;li<4;li++){
    int lv=(int[]){1,3,9,19}[li];
    ZSTD_CCtx*c=ZSTD_createCCtx();
    ZSTD_CCtx_setParameter(c,ZSTD_c_compressionLevel,lv);
    ZSTD_CCtx_setParameter(c,ZSTD_c_nbWorkers,1);
    size_t cl=ZSTD_compress2(c,out,ZSTD_compressBound(sz),in,sz);
    double best=1e9;
    for(int r=0;r<5;r++){
      double a=now_s();ZSTD_compress2(c,out,ZSTD_compressBound(sz),in,sz);double b=now_s();
      if(b-a<best)best=b-a;
      printf("L%d rep%d: %.6f s -> %.2f MB/s, size=%zu\n",lv,r,b-a,(double)sz/(b-a)/1e6,cl);
    }
    ZSTD_freeCCtx(c);
  }
  return 0;
}
