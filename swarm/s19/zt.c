#include <stdio.h>
#include <stdlib.h>
#include <stddef.h>
size_t ZSTD_compressBound(size_t);
size_t ZSTD_compress(void*, size_t, const void*, size_t, int);
size_t ZSTD_decompress(void*, size_t, const void*, size_t);
unsigned ZSTD_isError(size_t);
int main(void) {
    const char *s="hello hello hello hello"; size_t n=23;
    size_t cap=ZSTD_compressBound(n); void *d=malloc(cap), *o=malloc(n);
    size_t c=ZSTD_compress(d,cap,s,n,1);
    printf("c=%zu iserr=%u dec=%zu\n",c,ZSTD_isError(c),ZSTD_decompress(o,n,d,c));
    return 0;
}
