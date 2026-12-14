#include "fastlz.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static uint8_t *slurp(const char*p,size_t*n){FILE*f=fopen(p,"rb");fseek(f,0,SEEK_END);long s=ftell(f);fseek(f,0,SEEK_SET);uint8_t*b=malloc(s+1);fread(b,1,s,f);fclose(f);*n=s;return b;}
int main(int c,char**v){FLZParams p;FLZ_defaults(&p);
 /* tuned: hb=11 c=4 m=5 lazy=2 r=8 ins=4 hbytes=8 ofexact=2 */
 if(c>2&&!strcmp(v[2],"tuned")){p.hashBits=11;p.candidates=4;p.minMatch=5;p.lazy=2;p.reps=8;p.insLimit=4;p.hashBytes=8;p.ofExact=2;}
 size_t n;uint8_t*s=slurp(v[1],&n);uint8_t*d=malloc(n+8192);
 size_t z=FLZ_compress(s,n,d,n+8192,&p);
 uint64_t ll,li,ml,of;FLZ_stats(&ll,&li,&ml,&of);
 printf("%-16s n=%zu comp=%zu litbits=%llu(%.2f bits/litbyte) ll=%llu ml=%llu of=%llu\n",v[1],n,z,(unsigned long long)li,(double)li/ (li? 1:1), (unsigned long long)ll,(unsigned long long)ml,(unsigned long long)of);
 return 0;}
