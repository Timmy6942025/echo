#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
extern size_t r1_encode(const uint8_t*,size_t,uint8_t*,size_t);
extern size_t r1_decode(const uint8_t*,size_t,uint8_t*,size_t);
int main(void){
  uint8_t in[1]={65},e[64],d[64];
  size_t el=r1_encode(in,1,e,sizeof e);
  printf("el=%zu bytes:",el);for(size_t i=0;i<el;i++)printf(" %02x",e[i]);printf("\n");
  size_t dl=r1_decode(e,el,d,1);
  printf("dl=%zu got=%02x\n",dl,dl?d[0]:0);
  uint64_t x=0;for(int k=0;k<4;k++)x|=(uint64_t)e[12+k]<<(8*k);
  printf("state=%llu slot=%llu\n",(unsigned long long)x,(unsigned long long)(x&65535));
  return 0;
}
