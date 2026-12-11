#ifndef FASTLZ_H
#define FASTLZ_H

#include <stddef.h>
#include <stdint.h>

/* FastLZ: self-contained LZ77 + canonical Huffman codec.
 * No external compression libraries are used. */

typedef struct {
    int hashBits;     /* hash table log2 size, 10..18 */
    int candidates;   /* hash candidates per probe, 1..8 */
    int minMatch;     /* minimum match length, 3..8 */
    int lazy;         /* 0=greedy, 1=lazy, 2=aggressive lazy */
    int reps;         /* number of repeat offsets, 0..8 */
    int litCtx;       /* 1 = separate Huffman table for literals after match */
    int insLimit;     /* max positions inserted per match (0 = none, 256 = all) */
    int hashBytes;    /* 4 or 8 byte hash input */
    int maxMatch;     /* maximum single match length */
    int ofExact;      /* offset code mode 0..3 */
    int nearRep;
    int accel;
    int overlap;      /* 1 = allow match length > offset (decoder overlap
                       * copy); 0 = legacy cap len<=offset, bit-identical */
      /* 1 = allow "previous distance + small delta" codes */
} FLZParams;

void FLZ_defaults(FLZParams *p);

size_t FLZ_compressBound(size_t n);
size_t FLZ_compress(const uint8_t *src, size_t n, uint8_t *dst, size_t cap,
                    const FLZParams *p);
size_t FLZ_decompress(const uint8_t *src, size_t n, uint8_t *dst, size_t cap);
const char *FLZ_error(void);
void FLZ_stats(uint64_t *ll_bits, uint64_t *lit_bits, uint64_t *ml_bits,
               uint64_t *of_bits);

#endif
