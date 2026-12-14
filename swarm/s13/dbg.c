#define _POSIX_C_SOURCE 200809L
#include "fastlz.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static uint8_t *slurp(const char *p,size_t *n){FILE*f=fopen(p,"rb");fseek(f,0,SEEK_END);long z=ftell(f);fseek(f,0,SEEK_SET);uint8_t*b=malloc(z+64);fread(b,1,z,f);fclose(f);*n=z;return b;}
int main(int argc,char**argv){
  size_t n; uint8_t*src=slurp(argv[1],&n);
  FLZParams p; FLZ_defaults(&p);
  p.hashBits=11;p.candidates=4;p.minMatch=5;p.lazy=2;p.reps=8;p.insLimit=4;p.hashBytes=8;p.ofExact=2;
  size_t cap=FLZ_compressBound(n); uint8_t*dst=malloc(cap+64); uint8_t*dec=malloc(n+64);
  size_t cs=FLZ_compress(src,n,dst,cap,&p);
  printf("n=%zu cs=%zu cap=%zu hdr=%c%c%c%c flags=%02x reps=%d\n",n,cs,cap,dst[0],dst[1],dst[2],dst[3],dst[8],dst[9]);
  /* dump first 40 bytes */
  printf("bytes:"); for(int i=0;i<40 && i<cs;i++) printf(" %02x",dst[i]); printf("\n");
  size_t ds=FLZ_decompress(dst,cs,dec,n+64);
  printf("ds=%zu err=%s\n",ds,FLZ_error());
  if(ds){size_t b=0;while(b<ds&&dec[b]==src[b])b++;printf("first diff %zu\n",b);}
  printf("blk2 tables:"); for(int i=11908;i<11956 && i<cs;i++) printf(" %02x",dst[i]); printf("\n");
  printf("src[65536..65551]:"); for(int i=65536;i<65552;i++) printf(" %02x",src[i]); printf("\n");
  printf("dec[65536..65551]:"); for(int i=65536;i<65552;i++) printf(" %02x",dec[i]); printf("\n");
  return 0;
}
