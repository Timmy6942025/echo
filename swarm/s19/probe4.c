#define _POSIX_C_SOURCE 200809L
#include "fastlz.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
int main(void) {
    const char *f = "/home/timmy/echo/telemetry.txt";
    FILE *fp = fopen(f,"rb"); fseek(fp,0,SEEK_END); long sz=ftell(fp); fseek(fp,0,SEEK_SET);
    size_t n=(size_t)sz; uint8_t *src=malloc(n), *dst=malloc(FLZ_compressBound(n)), *dec=malloc(n+64);
    if(fread(src,1,n,fp)!=n) return 1; fclose(fp);
    int vals[11] = {10,1,8,0,0,0,0,4,256,0,0};
    const char *names[11] = {"hashBits","candidates","minMatch","lazy","reps","litCtx",
                             "insLimit","hashBytes","maxMatch","ofExact","nearRep"};
    for (int i=0;i<11;i++) {
        FLZParams p; FLZ_defaults(&p);
        int *q=(int*)&p; /* fields are contiguous ints in declaration order */
        q[i]=vals[i];
        size_t cs=FLZ_compress(src,n,dst,FLZ_compressBound(n),&p);
        size_t ds=cs?FLZ_decompress(dst,cs,dec,n):0;
        printf("%-11s=%-3d size=%-7zu rt=%s (%s)\n", names[i], vals[i], cs,
               (ds==n&&!memcmp(src,dec,n))?"OK":"FAIL", FLZ_error());
    }
    return 0;
}
