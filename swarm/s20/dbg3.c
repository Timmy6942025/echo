#include "fastlz.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
int main(void){
  uint8_t src[2048], out[16384];
  for(size_t i=0;i<sizeof src;i++) src[i]=(uint8_t)("abcabcabcabcABCDEF0123456789"[i%28]);
  FLZParams p; FLZ_defaults(&p);
  p.hashBits=11;p.candidates=4;p.minMatch=5;p.lazy=2;p.reps=8;p.insLimit=4;p.hashBytes=8;p.ofExact=2;
  size_t c=FLZ_compress(src,2048,out,sizeof out,&p);
  printf("c=%zu err=%s first16:",c,FLZ_error());
  for(int i=0;i<16;i++)printf(" %02x",out[i]);printf("\n");
  if(c){ uint8_t dec[2048]; size_t d=FLZ_decompress(out,c,dec,sizeof dec); printf("d=%zu err=%s rt=%d\n",d,FLZ_error(),d==2048&&!memcmp(src,dec,2048)); }
  return 0;
}
