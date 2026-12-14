#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
extern size_t rfix_encode(const uint8_t*,size_t,uint8_t*,size_t);
extern size_t rfix_decode(const uint8_t*,size_t,uint8_t*,size_t);
int main(void){FILE*f=fopen("../../telemetry.txt","rb");fseek(f,0,SEEK_END);long n=ftell(f);fseek(f,0,SEEK_SET);uint8_t*s=malloc(n);fread(s,1,n,f);fclose(f);uint8_t*e=malloc(n*2);size_t el=rfix_encode(s,n,e,n*2);printf("el=%zu\n",el);return 0;}
