#define _POSIX_C_SOURCE 200809L
#include "fastlz.c"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static uint8_t *slurp(const char*p,size_t*n){FILE*f=fopen(p,"rb");fseek(f,0,SEEK_END);long z=ftell(f);fseek(f,0,SEEK_SET);uint8_t*b=malloc(z+64);if(fread(b,1,z,f)!=(size_t)z)abort();fclose(f);*n=z;return b;}
static uint32_t ck(const uint8_t*a,int n){uint32_t c=0;for(int i=0;i<n;i++)c=c*33u+a[i];return c;}
int main(int argc,char**argv){
 size_t n; uint8_t*src=slurp(argv[1],&n);
 FLZParams pp; FLZ_defaults(&pp);
 pp.hashBits=11;pp.candidates=4;pp.minMatch=5;pp.lazy=2;pp.reps=8;pp.insLimit=4;pp.hashBytes=8;pp.ofExact=2;
 uint8_t*lits=malloc(BLOCK_SIZE+1);
 for(size_t pos=0;pos<n;pos+=BLOCK_SIZE){
  size_t blen=n-pos; if(blen>BLOCK_SIZE)blen=BLOCK_SIZE;
  size_t nl=0; Freqs fr; Seq*sq=parse(src+pos,blen,&pp,lits,&fr,&nl);
  uint8_t l0[256]={0}; huff_lengths(fr.lit[0],256,l0,LIT_MAXBITS);
  fprintf(stderr,"ENC pos=%zu l0ck=%08x nseq=%llu\n",pos,ck(l0,256),(unsigned long long)fr.nseq);
  free(sq);
 }
 size_t cap=FLZ_compressBound(n); uint8_t*dst=malloc(cap+64); uint8_t*dec=malloc(n+64);
 size_t cs=FLZ_compress(src,n,dst,cap,&pp);
 fprintf(stderr,"cs=%zu\n",cs);
 /* manual walk */
 size_t boff=10,remain=n-10,r;
 uint8_t lll[64]={0},mml[64]={0},ofl[256]={0};
 r=get_table(src+boff,lll,NLL,remain);boff+=r;remain-=r;
 r=get_table(src+boff,mml,NML,remain);boff+=r;remain-=r;
 r=get_table(src+boff,ofl,256,remain);boff+=r;remain-=r;
 fprintf(stderr,"small tables end boff=%zu\n",boff);
 uint8_t pl0[256]={0},pl1[256]={0};
 size_t out=0;
 while(out<n){
  size_t blen=n-out;if(blen>BLOCK_SIZE)blen=BLOCK_SIZE;
  size_t blo=src[boff]|(src[boff+1]<<8);boff+=2;
  uint8_t l0[256]={0},l1[256]={0};
  r=get_table_delta(src+boff,l0,pl0,256,n-boff);boff+=r;
  if(pp.litCtx){r=get_table_delta(src+boff,l1,pl1,256,n-boff);boff+=r;}
  fprintf(stderr,"DEC out=%zu blo=%zu l0ck=%08x bstart=%zu\n",out,blo,ck(l0,256),boff);
  memcpy(pl0,l0,256);memcpy(pl1,l1,256);
  boff+=blo; out+=blen;
 }
 size_t ds=FLZ_decompress(dst,cs,dec,n+64);
 fprintf(stderr,"ds=%zu err=%s\n",ds,FLZ_error());
 return 0;
}
