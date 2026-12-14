#include "fastlz.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
int main(void){
  uint8_t src[2048], out[16384];
  for(size_t i=0;i<sizeof src;i++) src[i]=(uint8_t)("abcabcabcabcABCDEF0123456789"[i%28]);
  FLZParams p; FLZ_defaults(&p);
  p.hashBits=11;p.candidates=4;p.minMatch=5;p.lazy=2;p.reps=8;p.insLimit=4;p.hashBytes=8;p.ofExact=2;
  for(size_t cap=2048;cap<=16384;cap*=2){
    size_t c=FLZ_compress(src,2048,out,cap,&p);
    printf("cap=%zu bound=%zu c=%zu err=%s\n",cap,FLZ_compressBound(2048),c,FLZ_error());
  }
  return 0;
}
