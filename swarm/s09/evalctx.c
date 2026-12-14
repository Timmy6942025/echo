/* Fast evaluation of adaptive byte-model code lengths under various contexts. */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <math.h>
#define NCTX 4096
static uint32_t C[NCTX][256], T[NCTX];
static double log2tab[65537];
static double run(const uint8_t*d,size_t n,int mode,int init,int incr){
  memset(C,0,sizeof(C)); memset(T,0,sizeof(T));
  for(int c=0;c<NCTX;c++){ for(int s=0;s<256;s++) C[c][s]=init; T[c]=init*256; }
  double bits=0; uint32_t prev=0;
  for(size_t i=0;i<n;i++){
    unsigned b=d[i]; unsigned ctx=0;
    switch(mode){
      case 0: ctx=prev; break;
      case 1: ctx=prev*4+(unsigned)(i&3); break;
      case 2: ctx=prev*35+(unsigned)(i%35); break;
      case 3: ctx=prev*8+(unsigned)(i&7); break;
      case 4: ctx=prev ^ (unsigned)(i&3); break;
      case 5: ctx=(prev<<2)|(unsigned)(i&3); break; // same as 1 mod hash
      case 6: ctx=prev*2+((i>>1)&1); break;
      case 7: ctx=prev; { // prev + last digit flag
        ctx = prev*2 + ((prev>='0'&&prev<='9')?1:0); break; }
      case 8: ctx=prev; { // context = (prev, byte 2 back) hashed to 12 bits
        static uint32_t prev2=0; ctx=((prev<<8)|prev2)&4095; prev2=prev; break; }
    }
    if(ctx>=NCTX) ctx%=NCTX;
    uint32_t t=T[ctx]; uint32_t c=C[ctx][b];
    double p=(double)c/t; bits += -log2(p);
    uint32_t nv=c+incr;
    if(nv>60000){ for(int s=0;s<256;s++) C[ctx][s]>>=1; t=0; for(int s=0;s<256;s++) t+=C[ctx][s]; nv=C[ctx][b]+incr; }
    C[ctx][b]=nv; T[ctx]=t+incr;
    prev=b;
  }
  return bits/8;
}
int main(int argc,char**argv){
  const char*names[]={"telemetry.txt","tele2.txt","logs.txt","json.txt","csv.txt"};
  for(int k=0;k<5;k++){
    char path[256]; snprintf(path,sizeof path,"/home/timmy/echo/%s",names[k]);
    FILE*f=fopen(path,"rb"); fseek(f,0,SEEK_END); long n=ftell(f); fseek(f,0,SEEK_SET);
    uint8_t*d=malloc(n); fread(d,1,n,f); fclose(f);
    printf("=== %s (%ld bytes) ===\n",names[k],n);
    for(int mode=0;mode<=8;mode++){
      double best=1e30; int bi=0;
      for(int incr=1;incr<=128;incr*=2){ double s=run(d,n,mode,1,incr); if(s<best){best=s;bi=incr;} }
      printf("  mode%d best incr=%3d size=%9.0f B  bits/B=%.4f\n",mode,bi,best,best*8/n);
    }
    free(d);
  }
}
