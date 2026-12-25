#ifndef ZF7_H
#define ZF7_H
#include <stddef.h>
#include <stdint.h>
/* ZF7: ultra-fast LZ77 + token-Huffman codec (zstd -1-class ratio,
 * >=700 MB/s-class decode target).  Interleaved offset+literal records,
 * 64 KiB match window, 4-stream static Huffman token codes, 11-bit
 * token table, direct offset encoding, header-selected rk3 fast loop.
 * Built as a separate object (zf7.o) from zf7.c under the ZF7_*
 * namespace via zf7_rename.h. */
size_t ZF7_compressBound(size_t n);
size_t ZF7_compress(const uint8_t *src, size_t n, uint8_t *dst, size_t cap);
size_t ZF7_decompress(const uint8_t *src, size_t n, uint8_t *dst, size_t cap);
const char *ZF7_error(void);
#endif
