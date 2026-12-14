#include "proto.h"
#include "fastlz_container.h"
#include <stdio.h>
#include <string.h>
int main(void){
  echo_init_tables();
  uint8_t src[1]={0x41}, c[64], d[64];
  FLCBTableSet ts; memset(&ts,0,sizeof ts);
  size_t cl=FLCB_compress(src,1,c,sizeof c,&ts);
  printf("cl=%zu bytes:",cl); for(size_t i=0;i<cl;i++)printf(" %02x",c[i]); printf("\n");
  size_t dl=FLCB_decompress(c,cl,d,sizeof d,&ts);
  printf("dl=%zu err=%s\n",dl,FLCB_error());
  return 0;
}
