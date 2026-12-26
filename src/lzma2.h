#ifndef LZMA2_H
#define LZMA2_H
#include <stddef.h>
#include <stdint.h>
/* LZMA-family LZ77 + static rANS context-modeled entropy coder
 * (block codec 12, profile 54).  Opt-in; existing codecs untouched. */
size_t lzma2_compress_bound(size_t n);
size_t lzma2_encode(const uint8_t *src, size_t n, uint8_t *dst, size_t cap);
size_t lzma2_decode(const uint8_t *src, size_t srclen, uint8_t *dst, size_t n);
const char *lzma2_error(void);
#endif
