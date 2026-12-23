#ifndef ZF6_H
#define ZF6_H
#include <stddef.h>
#include <stdint.h>
/* ZF6: ultra-fast LZ77 + token-Huffman codec (zstd -1-class ratio,
 * >=600 MB/s-class decode target).  Interleaved offset+literal records,
 * 64 KiB match window, 4-stream static Huffman token codes, two-level
 * token table.  Built as a separate object (zf6.o) from zf6.c under the
 * ZF6_* namespace via zf6_rename.h. */
size_t ZF6_compressBound(size_t n);
size_t ZF6_compress(const uint8_t *src, size_t n, uint8_t *dst, size_t cap);
size_t ZF6_decompress(const uint8_t *src, size_t n, uint8_t *dst, size_t cap);
const char *ZF6_error(void);
#endif
