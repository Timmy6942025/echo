#include "proto.h"
#include "fastlz_container.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
int main(void){
  echo_init_tables();
  static uint8_t b[8192], c[16384], d[8192];
  for(size_t i=0;i<sizeof b;i++) b[i]=(uint8_t)("abcabcabcabcABCDEF0123456789"[i%28]);
  FLCBTableSet ts; memset(&ts,0,sizeof ts);
  for(size_t n=128;n<=8192;n*=2){
    size_t cl=FLCB_compress(b,n,c,sizeof c,&ts);
    size_t dl=FLCB_decompress(c,cl,d,sizeof d,&ts);
    printf("n=%zu cl=%zu mode=%u rt=%d err=%s\n",n,cl,c[0]&3,dl==n&&!memcmp(b,d,n),FLCB_error());
  }
  /* shared tables: compress several similar messages with one ts */
  memset(&ts,0,sizeof ts);
  size_t total=0; size_t cls[8];
  for(int i=0;i<6;i++){
    b[0]=(uint8_t)('A'+i);
    size_t cl=FLCB_compress(b,2048,c+total,sizeof c-total,&ts);
    cls[i]=cl;
    printf("  msg%d cl=%zu mode=%u err=%s\n",i,cl,c[total]&3,FLCB_error());
    total+=cl;
  }
  size_t off=0; FLCBTableSet dt; memset(&dt,0,sizeof dt);
  for(int i=0;i<6;i++){
    size_t cl=cls[i];
    size_t dl=FLCB_decompress(c+off,cl,d,sizeof d,&dt);
    printf("  dec%d cl=%zu dl=%zu rt=%d err=%s\n",i,cl,dl,dl==2048&&!memcmp(b,d,2048),FLCB_error());
    off+=cl;
  }
  return 0;
}
