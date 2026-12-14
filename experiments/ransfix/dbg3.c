#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
extern size_t rfix_encode(const uint8_t*,size_t,uint8_t*,size_t);
extern size_t rfix_decode(const uint8_t*,size_t,uint8_t*,size_t);
int main(void){FILE*f=fopen("../../telemetry.txt","rb");fseek(f,0,SEEK_END);long n=ftell(f);fseek(f,0,SEEK_SET);uint8_t*s=malloc(n);fread(s,1,n,f);fclose(f);uint8_t*e=malloc(n*4);size_t el=rfix_encode(s,n,e,n*4);uint8_t*d=malloc(n);size_t dl=rfix_decode(e,el,d,n);long bad=0,first=-1;for(long i=0;i<n;i++)if(s[i]!=d[i]){if(first<0)first=i;bad++;}printf("el=%zu dl=%zu bad=%ld first=%ld\n",el,dl,bad,first);return 0;}
