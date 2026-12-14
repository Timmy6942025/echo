/* Evaluate adaptive order-1 (context = previous byte) coding of residuals b[i]-b[i-LAG]. */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <math.h>
#define NCTX 256
static uint32_t C[NCTX][256],T[NCTX];
static double run(const uint8_t*d,size_t n,int lag,int init,int incr){
  for(int c=0;c<NCTX;c++){ for(int s=0;s<256;s++) C[c][s]=init; T[c]=init*256; }
  double bits=0; unsigned prev=0;
  for(size_t i=0;i<n;i++){
    unsigned b=d[i];
    int r = (int)b - (i>=(size_t)lag ? (int)d[i-lag] : 0); r&=255;
    unsigned ctx=prev;
    uint32_t t=T[ctx], c=C[ctx][r];
    bits += -log2((double)c/t);
    uint32_t nv=c+incr;
    if(nv>60000){ for(int s=0;s<256;s++) C[ctx][s]>>=1; t=0; for(int s=0;s<256;s++) t+=C[ctx][s]; nv=C[ctx][r]+incr; }
    C[ctx][r]=nv; T[ctx]=t+incr; prev=b;
  }
  return bits/8;
}
int main(void){
  const char*names[]={"telemetry.txt","tele2.txt","logs.txt","json.txt","csv.txt"};
  int lags[]={1,2,4,8,16,34,35,36};
  for(int k=0;k<5;k++){
    char p[256]; snprintf(p,sizeof p,"/home/timmy/echo/%s",names[k]);
    FILE*f=fopen(p,"rb"); fseek(f,0,SEEK_END); long n=ftell(f); fseek(f,0,SEEK_SET);
    uint8_t*d=malloc(n); fread(d,1,n,f); fclose(f);
    printf("=== %s ===\n",names[k]);
    for(int li=0;li<8;li++){
      double best=1e30; int bi=0;
      for(int incr=1;incr<=128;incr*=2){ double s=run(d,n,lags[li],1,incr); if(s<best){best=s;bi=incr;} }
      printf("  lag=%2d incr=%3d size=%9.0f B\n",lags[li],bi,best);
    }
    free(d);
  }
}
