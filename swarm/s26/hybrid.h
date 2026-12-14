#ifndef HYBRID_H
#define HYBRID_H

#include <stddef.h>
#include <stdint.h>

/* Hybrid LZ + byte-CDF coder.
 * LZ77 parsing and structural coding follow fastlz; literal bytes are coded
 * with an adaptive 256-symbol byte-CDF range coder instead of Huffman. */
typedef struct {
    int hashBits;     /* hash table log2 size, 10..18 */
    int candidates;   /* hash candidates per probe, 1..8 */
    int minMatch;     /* minimum match length, 3..8 */
    int lazy;         /* 0=greedy, 1=lazy, 2=aggressive lazy */
    int reps;         /* number of repeat offsets, 0..8 */
    int litCtx;       /* kept for API compatibility (unused) */
    int insLimit;     /* max positions inserted per match */
    int hashBytes;    /* 4 or 8 byte hash input */
    int maxMatch;     /* maximum single match length */
    int ofExact;      /* offset code mode 0..3 */
    int nearRep;      /* 1 = allow previous distance + small delta */
} HZParams;

void HZ_defaults(HZParams *p);
size_t HZ_compressBound(size_t n);
size_t HZ_compress(const uint8_t *src, size_t n, uint8_t *dst, size_t cap,
                   const HZParams *p);
size_t HZ_decompress(const uint8_t *src, size_t n, uint8_t *dst, size_t cap);
const char *HZ_error(void);

#endif
