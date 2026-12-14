#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
extern size_t nrans2_encode(const uint8_t*,size_t,uint8_t*,size_t);
extern size_t nrans2_decode(const uint8_t*,size_t,uint8_t*,size_t);
int main(void){FILE*f=fopen("../../telemetry.txt","rb");fseek(f,0,SEEK_END);long n=ftell(f);fseek(f,0,SEEK_SET);uint8_t*s=malloc(n);fread(s,1,n,f);fclose(f);
uint8_t*e=malloc(n*4+4096);size_t el=nrans2_encode(s,n,e,n*4+4096);printf("el=%zu\n",el);FILE*g=fopen("/tmp/nr2e","wb");fwrite(e,1,el,g);fclose(g);
uint8_t*d=malloc(n);size_t dl=nrans2_decode(e,el,d,n);printf("dl=%zu\n",dl);return 0;}
