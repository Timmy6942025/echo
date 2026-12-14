#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
extern size_t ts16_encode(const uint8_t*,size_t,uint8_t*,size_t);
extern size_t ts16_decode(const uint8_t*,size_t,uint8_t*,size_t);
int main(void){FILE*f=fopen("../../telemetry.txt","rb");fseek(f,0,SEEK_END);long n=ftell(f);fseek(f,0,SEEK_SET);uint8_t*s=malloc(n);fread(s,1,n,f);fclose(f);
uint8_t*e=malloc(n*2);size_t el=ts16_encode(s,n,e,n*2);
uint8_t*d=malloc(n);size_t dl=ts16_decode(e,el,d,n);
printf("el=%zu dl=%zu\n",el,dl);
for(int i=0;i<40;i++) printf("%02x/%02x ",s[i],d[i]); printf("\n");
return 0;}
