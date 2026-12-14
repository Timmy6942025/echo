/* Microbenchmark: baseline scalar vs NEON match_len on long matches. */
#define _POSIX_C_SOURCE 200809L
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <math.h>
#if defined(__aarch64__) && defined(__ARM_NEON)
#include <arm_neon.h>
#endif
static inline uint32_t ld32(const uint8_t *p){uint32_t v;memcpy(&v,p,4);return v;}
static inline uint64_t ld64(const uint8_t *p){uint64_t v;memcpy(&v,p,8);return v;}

static int ml_base(const uint8_t *a,const uint8_t *b,int max){
  int i=0;
  while(i+8<=max){uint64_t x=ld64(a+i)^ld64(b+i);if(x)return i+(__builtin_ctzll(x)>>3);i+=8;}
  while(i<max&&a[i]==b[i])i++;
  return i;
}
static int ml_neon(const uint8_t *a,const uint8_t *b,int max){
  int i=0;
  if(i+8<=max){uint64_t x=ld64(a+i)^ld64(b+i);if(x)return i+(__builtin_ctzll(x)>>3);i+=8;}
#if defined(__aarch64__) && defined(__ARM_NEON)
  while(i+32<=max){
    uint8x16_t d0=veorq_u8(vld1q_u8(a+i),vld1q_u8(b+i));
    uint8x16_t d1=veorq_u8(vld1q_u8(a+i+16),vld1q_u8(b+i+16));
    if(vmaxvq_u8(vorrq_u8(d0,d1))){
      if(vmaxvq_u8(d0)){
        uint64_t lo=vgetq_lane_u64(vreinterpretq_u64_u8(d0),0);
        if(lo)return i+(__builtin_ctzll(lo)>>3);
        uint64_t hi=vgetq_lane_u64(vreinterpretq_u64_u8(d0),1);
        return i+8+(__builtin_ctzll(hi)>>3);
      }
      uint64_t lo=vgetq_lane_u64(vreinterpretq_u64_u8(d1),0);
      if(lo)return i+16+(__builtin_ctzll(lo)>>3);
      uint64_t hi=vgetq_lane_u64(vreinterpretq_u64_u8(d1),1);
      return i+24+(__builtin_ctzll(hi)>>3);
    }
    i+=32;
  }
  while(i+16<=max){
    uint8x16_t d=veorq_u8(vld1q_u8(a+i),vld1q_u8(b+i));
    if(vmaxvq_u8(d)){
      uint64_t lo=vgetq_lane_u64(vreinterpretq_u64_u8(d),0);
      if(lo)return i+(__builtin_ctzll(lo)>>3);
      uint64_t hi=vgetq_lane_u64(vreinterpretq_u64_u8(d),1);
      return i+8+(__builtin_ctzll(hi)>>3);
    }
    i+=16;
  }
#endif
  while(i+8<=max){uint64_t x=ld64(a+i)^ld64(b+i);if(x)return i+(__builtin_ctzll(x)>>3);i+=8;}
  while(i<max&&a[i]==b[i])i++;
  return i;
}
static int ml_neon2(const uint8_t *a,const uint8_t *b,int max){
  int i=0;
#if defined(__aarch64__) && defined(__ARM_NEON)
  while(i+16<=max){
    uint64x2_t x=vreinterpretq_u64_u8(veorq_u8(vld1q_u8(a+i),vld1q_u8(b+i)));
    uint64_t lo=vgetq_lane_u64(x,0);
    if(lo)return i+(__builtin_ctzll(lo)>>3);
    uint64_t hi=vgetq_lane_u64(x,1);
    if(hi)return i+8+(__builtin_ctzll(hi)>>3);
    i+=16;
  }
#endif
  while(i+8<=max){uint64_t x=ld64(a+i)^ld64(b+i);if(x)return i+(__builtin_ctzll(x)>>3);i+=8;}
  while(i<max&&a[i]==b[i])i++;
  return i;
}
static int ml_scalar16(const uint8_t *a,const uint8_t *b,int max){
  int i=0;
  while(i+16<=max){
    uint64_t x0=ld64(a+i)^ld64(b+i);
    uint64_t x1=ld64(a+i+8)^ld64(b+i+8);
    if(__builtin_expect((x0|x1)!=0,0)){
      if(x0)return i+(__builtin_ctzll(x0)>>3);
      return i+8+(__builtin_ctzll(x1)>>3);
    }
    i+=16;
  }
  while(i+8<=max){uint64_t x=ld64(a+i)^ld64(b+i);if(x)return i+(__builtin_ctzll(x)>>3);i+=8;}
  while(i<max&&a[i]==b[i])i++;
  return i;
}
static double now(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec+t.tv_nsec*1e-9;}
int main(void){
  enum{N=8192,IT=200000};
  static uint8_t A[N+64],B[N+64];
  for(int i=0;i<N+64;i++){A[i]=(uint8_t)(i*7+3);B[i]=A[i];}
  int lens[]={8,16,64,256,1024,2048};
  printf("%8s %10s %10s %10s %10s %8s %8s %8s\n","len","base_s","vmaxvq_s","lanes_s","unroll_s","sp_max","sp_lanes","sp_unr");
  for(unsigned k=0;k<sizeof(lens)/sizeof(lens[0]);k++){
    int L=lens[k];
    /* put a mismatch just after L so measured length is L */
    B[L]^=1;
    volatile int sink=0;
    double tb=1e9,t1=1e9,t2=1e9,t3=1e9;
    for(int r=0;r<5;r++){
      double t0=now(); for(int j=0;j<IT;j++) sink+=ml_base(A,B,L); tb=fmin(tb,now()-t0);
      t0=now(); for(int j=0;j<IT;j++) sink+=ml_neon(A,B,L); t1=fmin(t1,now()-t0);
      t0=now(); for(int j=0;j<IT;j++) sink+=ml_neon2(A,B,L); t2=fmin(t2,now()-t0);
      t0=now(); for(int j=0;j<IT;j++) sink+=ml_scalar16(A,B,L); t3=fmin(t3,now()-t0);
    }
    printf("%8d %10.4f %10.4f %10.4f %10.4f %8.3f %8.3f %8.3f (sink=%d)\n",
           L,tb,t1,t2,t3,tb/t1,tb/t2,tb/t3,sink);
    B[L]^=1;
  }
  return 0;
}
