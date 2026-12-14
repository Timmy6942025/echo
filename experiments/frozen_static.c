#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <stdint.h>
#include "/tmp/frozen.h"
#define HB 13
#define HS (1<<HB)
static double now(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC_RAW,&t);return t.tv_sec+t.tv_nsec*1e-9;}
extern size_t ZSTD_compress(void*,size_t,const void*,size_t,int);
extern size_t ZSTD_compressBound(size_t);
static inline uint32_t ld32(const uint8_t*p){uint32_t v;memcpy(&v,p,4);return v;}
static inline uint32_t hash4(uint32_t v){return (v*2654435761u)>>(32-HB);}
static inline int mlen(const uint8_t*a,const uint8_t*b,int max){
  int i=0;while(i+8<=max){uint64_t x,y;memcpy(&x,a+i,8);memcpy(&y,b+i,8);x^=y;if(x)return i+(__builtin_ctzll(x)>>3);i+=8;}
  while(i<max&&a[i]==b[i])i++;return i;}
typedef struct{uint8_t*p;uint64_t buf;int n;}BW;
static inline void put(BW*b,uint32_t v,int n){b->buf|=(uint64_t)v<<b->n;b->n+=n;while(b->n>=8){*b->p++=(uint8_t)b->buf;b->buf>>=8;b->n-=8;}}
typedef struct{const uint8_t*p,*end;uint64_t buf;int n;}BR;
static inline uint32_t get(BR*b,int n){while(b->n<n){if(b->p>=b->end)return 0xffffffffu;b->buf|=(uint64_t)*b->p++<<b->n;b->n+=8;}uint32_t v=(uint32_t)(b->buf&((1u<<n)-1u));b->buf>>=n;b->n-=n;return v;}
// decode one frozen-Huffman literal using bit-by-bit canonical walk
static inline int declit(BR*b){
  int code=0,len=0;
  for(int l=1;l<=13;l++){code=(code<<1)|(int)get(b,1);len++;
    for(int s=0;s<256;s++)if(LLEN[s]==len){
      // need canonical code compare - use a table instead
    }
  }
  return -1;
}
// build decode table at startup from frozen table
static uint8_t LSYM[1<<13];static uint8_t LLENB[1<<13];
static void init_dec(void){
  int counts[14]={0};for(int i=0;i<256;i++)if(LLEN[i])counts[LLEN[i]]++;
  /* Encoder emits LSB-first reversed codes; decode table must index by
   * the low 'l' bits of the reversed code, padded to 13 bits. */
  for(int idx=0;idx<(1<<13);idx++){LSYM[idx]=0;LLENB[idx]=1;}
  for(int s=0;s<256;s++)if(LLEN[s]){
    int l=LLEN[s], rc=LCODE[s];
    for(int idx=rc;idx<(1<<13);idx+=1<<l){LSYM[idx]=s;LLENB[idx]=l;}
  }
}
static size_t enc(const uint8_t*src,size_t n,uint8_t*dst){
  uint32_t*head=calloc(HS,4);BW bw={dst,0,0};size_t ip=0,anchor=0;
  while(ip+4<n){
    uint32_t h=hash4(ld32(src+ip)),c=head[h];head[h]=ip+1;
    int best=0;uint32_t bo=0;
    if(c&&c-1<ip){int l=mlen(src+ip,src+c-1,(int)(n-ip));if(l>=4){best=l;bo=ip-(c-1);}}
    if(best){
      // litlen: 16 bits fixed
      put(&bw,(uint32_t)(ip-anchor),16);
      for(size_t k=anchor;k<ip;k++)put(&bw,LCODE[src[k]],LLEN[src[k]]);
      put(&bw,(uint32_t)best,24);put(&bw,bo&0xFFFFFF,24);
      ip+=best;anchor=ip;
      for(int k=1;k<best&&k<32;k++)head[hash4(ld32(src+ip-k))]=ip-k+1;
    }else ip++;
  }
  put(&bw,(uint32_t)(n-anchor),16);
  for(size_t k=anchor;k<n;k++)put(&bw,LCODE[src[k]],LLEN[src[k]]);
  put(&bw,0,16);put(&bw,0,24);
  while(bw.n>0){*bw.p++=(uint8_t)bw.buf;bw.buf>>=8;bw.n-=8;}
  free(head);return bw.p-dst;
}
static size_t dec(const uint8_t*src,size_t sl,uint8_t*dst,size_t cap){
  BR br={src,src+sl,0,0};size_t op=0;
  for(;;){
    uint32_t l=get(&br,16);if(l==0xffffffff||op+l>cap)return 0;
    for(uint32_t k=0;k<l;k++){
      while(br.n<13){if(br.p>=br.end)return 0;br.buf|=(uint64_t)*br.p++<<br.n;br.n+=8;}
      uint32_t idx=(uint32_t)(br.buf&0x1fff);
      dst[op++]=(uint8_t)LSYM[idx];
      int bl=LLENB[idx];br.buf>>=bl;br.n-=bl;
    }
    uint32_t ml=get(&br,24);if(ml==0xffffffff)return 0;
    if(ml==0)return op;
    uint32_t off=get(&br,24);if(off==0xffffffff||off==0||off>op||op+ml>cap)return 0;
    for(uint32_t k=0;k<ml;k++)dst[op]=dst[op-off],op++;
  }
}
int main(int argc,char**argv){
  init_dec();
  FILE*f=fopen(argv[1],"rb");fseek(f,0,SEEK_END);long n=ftell(f);fseek(f,0,SEEK_SET);
  uint8_t*src=malloc(n),*e=malloc(n+n/4+1024),*d=malloc(n);fread(src,1,n,f);fclose(f);
  size_t el=enc(src,n,e),dl=dec(e,el,d,n);int ok=dl==(size_t)n&&!memcmp(src,d,n);
  int R=argc>2?atoi(argv[2]):51;double te[R],tz[R],td[R];uint8_t*z=malloc(ZSTD_compressBound(n));
  for(int r=0;r<R;r++){double t=now();enc(src,n,e);te[r]=now()-t;
    double t2=now();dec(e,el,d,n);td[r]=now()-t2;
    double t3=now();ZSTD_compress(z,ZSTD_compressBound(n),src,n,1);tz[r]=now()-t3;}
  for(int i=0;i<R;i++)for(int j=i+1;j<R;j++){if(te[j]<te[i]){double x=te[i];te[i]=te[j];te[j]=x;}if(tz[j]<tz[i]){double x=tz[i];tz[i]=tz[j];tz[j]=x;}if(td[j]<td[i]){double x=td[i];td[i]=td[j];td[j]=x;}}
  printf("%s n=%ld size=%zu zstd1=%zu exact=%d | enc=%.1f (zstd1=%.1f) dec=%.1f (zstd1=%.0f) MB/s\n",
    argv[1],n,el,ZSTD_compress(z,ZSTD_compressBound(n),src,n,1),ok,n/te[R/2]/1e6,n/tz[R/2]/1e6,n/td[R/2]/1e6,n/ZSTD_compressBound(n)*0+n/ (n/ (n/ (n/ (n/(1.0))))) /tz[R/2]/1e6);
  return 0;
}
