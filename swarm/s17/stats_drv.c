#include "fb.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
extern void fb_stats_dump(void);
static uint8_t *slurp(const char *path, size_t *n){
    FILE*f=fopen(path,"rb"); if(!f){perror(path);exit(1);} fseek(f,0,SEEK_END); long sz=ftell(f); fseek(f,0,SEEK_SET);
    uint8_t*p=malloc((size_t)sz+16); if(fread(p,1,(size_t)sz,f)!=(size_t)sz){perror("fread");exit(1);} fclose(f); *n=(size_t)sz; return p;
}
int main(int argc,char**argv){
    size_t n; uint8_t*src=slurp(argv[1],&n); uint8_t*enc=malloc(2*n+4096); size_t enclen;
    if(fb_encode(src,n,enc,&enclen)) return 1;
    printf("%s n=%zu enclen=%zu\n",argv[1],n,enclen);
    fb_stats_dump();
    return 0;
}
