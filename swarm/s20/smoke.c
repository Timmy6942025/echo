#include "proto.h"
#include "fastlz_container.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
static void test(const uint8_t *m, size_t n){
  static uint8_t c[8192], d[8192];
  FLCBTableSet ts; memset(&ts,0,sizeof ts);
  size_t cl=FLCB_compress(m,n,c,sizeof c,&ts);
  if(!cl){printf("ENCFAIL n=%zu %s\n",n,FLCB_error());exit(1);}
  size_t dl=FLCB_decompress(c,cl,d,sizeof d,&ts);
  if(dl!=n||memcmp(m,d,n)){printf("RTFAIL n=%zu cl=%zu dl=%zu %s\n",n,cl,dl,FLCB_error());exit(1);}
  printf("n=%zu cl=%zu mode=%u\n",n,cl,c[0]&3);
}
int main(void){
  echo_init_tables();
  uint8_t b[1024];
  for(size_t i=0;i<sizeof b;i++) b[i]=(uint8_t)("sensor-01|t=25.31|h=51.20|id=123|ok=1\n"[i%41]);
  test(b,1);test(b,5);test(b,16);test(b,40);test(b,80);test(b,256);test(b,512);test(b,1024);
  /* batch with shared tables: same generator */
  FLCBTableSet st; memset(&st,0,sizeof st);
  uint8_t out[8192], dec[8192]; size_t total=0;
  for(int i=0;i<8;i++){
    size_t cl=FLCB_compress(b,256,out+total,sizeof out-total,&st);
    if(!cl){printf("BENCFAIL %s\n",FLCB_error());return 1;}
    total+=cl;
  }
  size_t off=0; FLCBTableSet dt; memset(&dt,0,sizeof dt);
  for(int i=0;i<8;i++){
    size_t n=(out[off]>>4)==1?0:0; /* just parse len */
    size_t p=1; uint64_t v=0;
    do{uint8_t x=out[off+p++];v|=(uint64_t)(x&0x7f);v<<=0;}while(0);
    /* use decoder directly: find container length via first varint */
    p=1; v=0; int sh=0; uint8_t x;
    do{x=out[off+p++];v|=(uint64_t)(x&0x7f)<<sh;sh+=7;}while(x&0x80);
    size_t cl=(size_t)(p+v);
    size_t dl=FLCB_decompress(out+off,cl,dec,sizeof dec,&dt);
    if(dl!=256||memcmp(b,dec,256)){printf("BRTFAIL i=%d dl=%zu %s\n",i,dl,FLCB_error());return 1;}
    off+=cl;
  }
  printf("batch total=%zu\n",total);
  return 0;
}
