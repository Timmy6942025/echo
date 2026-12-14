/* Independent round-trip verifier: decode winner blobs from disk and compare
 * byte-for-byte with the original corpora. Does not reuse tuner state.
 * Usage: ./verify CORPUS WINNER
 */
#define _POSIX_C_SOURCE 200809L
#include "fastlz.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint8_t *slurp(const char *path, size_t *n) {
    FILE *f=fopen(path,"rb"); if(!f){perror(path);exit(1);}
    fseek(f,0,SEEK_END); long sz=ftell(f); fseek(f,0,SEEK_SET);
    uint8_t *p=malloc((size_t)sz? (size_t)sz:1);
    if (fread(p,1,(size_t)sz,f)!=(size_t)sz){perror("read");exit(1);}
    fclose(f); *n=(size_t)sz; return p;
}

int main(int argc, char **argv) {
    if (argc<3) { fprintf(stderr,"usage: %s CORPUS WINNER\n",argv[0]); return 2; }
    size_t n, cn;
    uint8_t *src=slurp(argv[1],&n), *enc=slurp(argv[2],&cn);
    uint8_t *dec=malloc(n+64);
    size_t dn=FLZ_decompress(enc,cn,dec,n);
    int ok = (dn==n && !memcmp(src,dec,n));
    printf("%-16s raw=%8zu enc=%8zu dec=%8zu %s\n", argv[1],n,cn,dn,
           ok?"BYTE-EXACT OK":"FAIL");
    free(src); free(enc); free(dec);
    return ok?0:1;
}
