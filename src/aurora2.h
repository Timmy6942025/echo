/* Aurora2: fast high-ratio LZ77 + context-modeled static Huffman codec. */
#ifndef AURORA2_H
#define AURORA2_H
#include <stddef.h>
#include <stdint.h>

size_t aurora2_compress(const uint8_t *src, size_t n, uint8_t *dst, size_t cap);
size_t aurora2_compress_limit(const uint8_t *src, size_t n, uint8_t *dst, size_t cap, size_t limit);
size_t aurora2_decompress(const uint8_t *src, size_t n, uint8_t *dst, size_t cap);
size_t aurora2_compress_bound(size_t n);
void aurora2_set_fast(int on);

#endif
