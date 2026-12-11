#ifndef ZFCA_H
#define ZFCA_H
#include <stddef.h>
#include <stdint.h>
/* ZFCA: the ZF sequence+rANS codec with the cache-aware MAXDEC match finder
 * (256 KiB row window, LLC associativity guard, next-row prefetch).  Same
 * wire format as ZF; only the encoder's match search differs.  Built as a
 * separate object (zfca.o) via zfca_rename.h. */
size_t ZFCA_compressBound(size_t n);
size_t ZFCA_compress(const uint8_t *src, size_t n, uint8_t *dst, size_t cap);
size_t ZFCA_compress_fmt(const uint8_t *src, size_t n, uint8_t *dst, size_t cap, int fmt);
size_t ZFCA_decompress(const uint8_t *src, size_t n, uint8_t *dst, size_t cap);
const char *ZFCA_error(void);
#endif
