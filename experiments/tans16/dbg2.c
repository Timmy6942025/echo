#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
extern size_t ts16_encode(const uint8_t*,size_t,uint8_t*,size_t);
extern size_t ts16_decode(const uint8_t*,size_t,uint8_t*,size_t);
int main(void){FILE*f=fopen("../../telemetry.txt","rb");fseek(f,0,SEEK_END);long n=ftell(f);fseek(f,0,SEEK_SET);uint8_t*s=malloc(n);fread(s,1,n,f);fclose(f);
uint8_t*e=malloc(n*2);size_t el=ts16_encode(s,n,e,n*2);uint8_t*d=malloc(n);ts16_decode(e,el,d,n);
long bad=0,first=-1;for(long i=0;i<n;i++) if(s[i]!=d[i]){if(first<0)first=i;bad++;}
printf("bad=%ld first=%ld\n",bad,first);
return 0;}
