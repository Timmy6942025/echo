/* Block-local alphabet-rank transform + uniform range coder.
 *
 * Blocks of 96 bytes are mapped to ranks in their sorted alphabet.  The
 * alphabet itself is coded enumeratively (k with an adaptive 12-symbol
 * model, then a presence bit per byte position), and ranks are range-coded
 * with frequency 1 over k.  Blocks with more than 12 distinct symbols are
 * rejected; the caller falls back to the plain block-order-0
 * representation.
 */
#include "ranku.h"
#include <string.h>

#define RANK_BLOCK 96
#define RANK_KMAX 12

static inline void shift_low(uint64_t *low, uint8_t *cache, unsigned *cache_size,
                             uint8_t **op)
{
    uint32_t lowhi = (uint32_t)(*low >> 32);
    if (lowhi != 0 || (uint32_t)(*low) < 0xff000000u) {
        *(*op)++ = (uint8_t)(*cache + lowhi);
        for (unsigned q = 0; q < *cache_size; q++)
            *(*op)++ = (uint8_t)(0xffu + lowhi);
        *cache = (uint8_t)(*low >> 24);
        *cache_size = 0;
    } else {
        (*cache_size)++;
    }
    *low = (uint32_t)(*low << 8);
}

static inline void renorm_dec(uint32_t *code, uint32_t *range, const uint8_t **ip,
                              const uint8_t **endp)
{
    while (*range < (1u << 24)) {
        *code = (*code << 8) | (uint8_t)(*ip < *endp ? *(*ip)++ : 0);
        *range <<= 8;
    }
}

/* Adaptive model for the per-block alphabet size k (1..RANK_KMAX).  Counts
 * start at one each and are shared across the whole stream, so the code
 * converges to the file's actual k distribution instead of paying
 * log2(RANK_KMAX) for every block.  Encoder and decoder update identically
 * after each block. */
static void k_model_rescale(uint32_t count[RANK_KMAX], uint32_t *total)
{
    uint32_t t = 0;
    for (int i = 0; i < RANK_KMAX; i++) {
        count[i] = (count[i] + 1) >> 1;
        t += count[i];
    }
    *total = t;
}

static unsigned block_alphabet(const uint8_t *src, size_t len, uint8_t *alpha)
{
    uint8_t seen[256];
    memset(seen, 0, sizeof seen);
    for (size_t i = 0; i < len; i++) seen[src[i]] = 1;
    unsigned k = 0;
    for (unsigned b = 0; b < 256; b++)
        if (seen[b]) alpha[k++] = (uint8_t)b;
    return k;
}

int ranku_encode(const uint8_t *src, size_t n, uint8_t *dst, size_t *dstlen)
{
    if (!n) { *dstlen = 0; return -1; }
    for (size_t off = 0; off < n; off += RANK_BLOCK) {
        size_t len = n - off < RANK_BLOCK ? n - off : RANK_BLOCK;
        uint8_t alpha[256];
        if (block_alphabet(src + off, len, alpha) > RANK_KMAX) return -1;
    }

    uint8_t *op = dst + 1;
    uint64_t low = 0;
    uint32_t range = 0xffffffffu;
    uint8_t cache = 0;
    unsigned cache_size = 1;
    uint32_t kcount[RANK_KMAX], ktot = RANK_KMAX;
    for (int i = 0; i < RANK_KMAX; i++) kcount[i] = 1;

    for (size_t off = 0; off < n; off += RANK_BLOCK) {
        size_t len = n - off < RANK_BLOCK ? n - off : RANK_BLOCK;
        uint8_t alpha[256], rank[256];
        unsigned k = block_alphabet(src + off, len, alpha);
        for (unsigned i = 0; i < k; i++) rank[alpha[i]] = (uint8_t)i;

        /* k-1 with the adaptive k-size model. */
        {
            uint32_t cum = 0;
            for (unsigned i = 0; i < k - 1; i++) cum += kcount[i];
            uint32_t rdiv = range / ktot;
            low += (uint64_t)rdiv * cum;
            range = rdiv * kcount[k - 1];
            kcount[k - 1]++;
            if (++ktot >= 32768) k_model_rescale(kcount, &ktot);
            while (range < (1u << 24)) {
                shift_low(&low, &cache, &cache_size, &op);
                range <<= 8;
            }
        }
        /* Enumerative subset coding: presence bit at each position with
         * total = remaining positions, cumulative = remaining positions
         * without the symbol. */
        unsigned ai = 0, rem = k;
        for (unsigned m = 256; m > 0 && rem > 0; m--) {
            unsigned present = alpha[ai] == (uint8_t)(256 - m);
            uint32_t rdiv = range / m;
            if (present) {
                low += (uint64_t)rdiv * (m - rem);
                range = rdiv * rem;
                ai++;
                rem--;
            } else {
                range = rdiv * (m - rem);
            }
            while (range < (1u << 24)) {
                shift_low(&low, &cache, &cache_size, &op);
                range <<= 8;
            }
        }
        if (k == 1) continue;
        for (size_t i = 0; i < len; i++) {
            unsigned r = rank[src[off + i]];
            uint32_t rdiv = range / k;
            low += (uint64_t)rdiv * r;
            range = rdiv;
            while (range < (1u << 24)) {
                shift_low(&low, &cache, &cache_size, &op);
                range <<= 8;
            }
        }
    }
    for (int i = 0; i < 5; i++)
        shift_low(&low, &cache, &cache_size, &op);
    dst[0] = 0;
    *dstlen = (size_t)(op - dst);
    return 0;
}

int ranku_decode(const uint8_t *src, size_t srclen, uint8_t *dst, size_t n)
{
    if (!n || srclen < 1) return -1;
    const uint8_t *ip = src + 3;
    const uint8_t *end = src + srclen;
    uint32_t code = 0;
    for (int q = 0; q < 4; q++)
        code = (code << 8) | (uint8_t)(ip < end ? *ip++ : 0);
    uint32_t range = 0xffffffffu;
    uint32_t kcount[RANK_KMAX], ktot = RANK_KMAX;
    for (int i = 0; i < RANK_KMAX; i++) kcount[i] = 1;

    for (size_t off = 0; off < n; off += RANK_BLOCK) {
        size_t len = n - off < RANK_BLOCK ? n - off : RANK_BLOCK;

        uint32_t rdiv = range / ktot;
        unsigned v = code / rdiv;
        if (v >= ktot) v = ktot - 1;
        unsigned sym = 0, cum = 0;
        while (sym < RANK_KMAX - 1 && v >= cum + kcount[sym])
            cum += kcount[sym++];
        code -= rdiv * cum;
        range = rdiv * kcount[sym];
        kcount[sym]++;
        if (++ktot >= 32768) k_model_rescale(kcount, &ktot);
        renorm_dec(&code, &range, &ip, &end);
        unsigned k = sym + 1;

        uint8_t alpha[256];
        unsigned ai = 0, rem = k;
        for (unsigned m = 256; m > 0 && rem > 0; m--) {
            rdiv = range / m;
            v = code / rdiv;
            if (v >= m) v = m - 1;
            unsigned zero_freq = m - rem;
            if (v < zero_freq) {
                range = rdiv * zero_freq;
            } else {
                code -= rdiv * zero_freq;
                range = rdiv * rem;
                alpha[ai++] = (uint8_t)(256 - m);
                rem--;
            }
            renorm_dec(&code, &range, &ip, &end);
        }

        if (k == 1) {
            memset(dst + off, alpha[0], len);
            continue;
        }
        for (size_t i = 0; i < len; i++) {
            rdiv = range / k;
            unsigned r = code / rdiv;
            if (r >= k) r = k - 1;
            code -= rdiv * r;
            range = rdiv;
            renorm_dec(&code, &range, &ip, &end);
            dst[off + i] = alpha[r];
        }
    }
    return 0;
}
