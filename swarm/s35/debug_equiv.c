#include "fb_stream.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
    const char *path = argc > 1 ? argv[1] : "data/4mb.bin";
    size_t n; FILE *f = fopen(path, "rb");
    fseek(f, 0, SEEK_END); long l = ftell(f); rewind(f); n = (size_t)l;
    uint8_t *in = malloc(n);
    fread(in, 1, n, f); fclose(f);

    size_t onelen = 0;
    uint8_t *one = malloc(n + 4096);
    fb_encode(in, n, one, &onelen);

    size_t chunk = 65536;
    FBEncStream es; fb_enc_init(&es);
    uint8_t *obuf = malloc(chunk * 2 + 256);
    uint8_t *cs = malloc(n + 4096);
    size_t clen = 0;
    for (size_t off = 0; off < n; off += chunk) {
        size_t m = n - off; if (m > chunk) m = chunk;
        size_t dl = 0;
        fb_enc_chunk(&es, in + off, m, obuf, &dl);
        memcpy(cs + clen, obuf, dl); clen += dl;
    }
    size_t dl = 0;
    fb_enc_finish(&es, obuf, &dl);
    memcpy(cs + clen, obuf, dl); clen += dl;

    printf("one=%zu chunked=%zu diff=%+zd\n", onelen, clen,
           (ssize_t)clen - (ssize_t)(onelen - 1));
    size_t lim = onelen - 1 < clen ? onelen - 1 : clen;
    size_t first = 0;
    while (first < lim && one[1 + first] == cs[first]) first++;
    printf("first payload diff at %zu (one=%02x cs=%02x)\n", first,
           one[1+first], cs[first]);
    for (size_t k = first > 8 ? first - 8 : 0; k < first + 8 && k < lim; k++)
        printf("  %zu: one=%02x cs=%02x\n", k, one[1+k], cs[k]);

    uint8_t *d1 = malloc(n), *d2 = malloc(n);
    int r1 = fb_decode(one, onelen, d1, n);
    FILE *tmp = fopen("/tmp/s35_dbg.bin", "wb");
    fwrite(cs, 1, clen, tmp); fclose(tmp);
    tmp = fopen("/tmp/s35_dbg.bin", "rb");
    FBDecStream ds; fb_dec_init(&ds, tmp);
    int r2 = 0;
    for (size_t off = 0; off < n; off += chunk) {
        size_t m = n - off; if (m > chunk) m = chunk;
        r2 |= fb_dec_chunk(&ds, d2 + off, m);
    }
    fclose(tmp);
    size_t pd = 0;
    while (pd < n && d1[pd] == d2[pd]) pd++;
    printf("decode rc=%d/%d first plaintext diff at %zu\n", r1, r2, pd);
    return 0;
}
