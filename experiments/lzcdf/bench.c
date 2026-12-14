#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>
extern size_t lzcdf_encode(const uint8_t*,size_t,uint8_t*,size_t);
extern size_t lzcdf_decode(const uint8_t*,size_t,uint8_t*,size_t);
static double now(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC_RAW,&t);return t.tv_sec+t.tv_nsec*1e-9;}
int main(int argc,char**argv){FILE*f=fopen(argv[1],"rb");if(!f)return 1;fseek(f,0,SEEK_END);long n=ftell(f);fseek(f,0,SEEK_SET);uint8_t*s=malloc(n?n:1);fread(s,1,n,f);fclose(f);
uint8_t*e=malloc(n*8+65536);double b=now();size_t el=lzcdf_encode(s,n,e,n*8+65536);double en=now()-b;
uint8_t*d=malloc(n+16);b=now();size_t dl=lzcdf_decode(e,el,d,n);double de=now()-b;
int ok=dl==(size_t)n&&!memcmp(s,d,n);printf("%s raw=%ld enc=%zu dec=%zu ok=%d encode=%.2f MB/s decode=%.2f MB/s\n",argv[1],n,el,dl,ok,n/en/1e6,n/de/1e6);return ok?0:1;}
