#ifndef RANS4_H
#define RANS4_H
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* 4-lane NEON rANS with a byte-symbol adaptive (data-trained) order-1 model.
 *
 * order = 1 : context is the byte following the current byte (the byte that
 *             precedes it in coder processing order; the reverse-order rANS
 *             decoder has already recovered it).
 * order = 2 : context is the 12-bit hash of the following two bytes.
 *
 * Frequencies are normalised to a power of two (2^12), so the state multiply
 * is a shift and renormalisation is shift-only.
 */
size_t rans4_max_compressed(size_t n);

/* Returns compressed size, or 0 on error. */
size_t rans4_compress(const uint8_t *src, size_t n, uint8_t *dst,
                      size_t dstcap, int order);

/* Returns decompressed size, or 0 on error. */
size_t rans4_decompress(const uint8_t *src, size_t srclen, uint8_t *dst,
                        size_t dstcap);

/* Accessors used by the benchmark harness. */
size_t rans4_header_size(int order);

#ifdef __cplusplus
}
#endif
#endif
