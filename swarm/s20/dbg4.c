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
  size_t q=10; int NS[5]={256,256,49,40,256};
  for(int t=0;t<5;t++){
    if(q+2>c){printf("trunc at t=%d q=%zu\n",t,q);break;}
    unsigned cnt=out[q]|((unsigned)out[q+1]<<8); q+=2;
    printf("t=%d cnt=%u q=%zu\n",t,cnt,q);
    if(cnt>(unsigned)NS[t]||q+2u*cnt>c){printf("  range fail\n");break;}
    for(unsigned i=0;i<cnt;i++){unsigned s=out[q++],l=out[q++]; if(s>=(unsigned)NS[t]||l==0||l>11){printf("  sym fail i=%u s=%u l=%u q=%zu\n",i,s,l,q);goto done;}}
  }
  printf("tables end q=%zu c=%zu bits=%zu\n",q,c,c-q);
done: return 0;
}
