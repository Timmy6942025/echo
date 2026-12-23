#ifndef ZF5_H
#define ZF5_H
#include <stddef.h>
#include <stdint.h>
/* ZF5: LZ77 + static Huffman fast codec (zstd -1-class ratio, >=200 MB/s
 * decode).  4-stream literal Huffman, joint (LL,ML) sequence table, 32 KiB
 * match window.  Built as a separate object (zf5.o) from zf5.c under the
 * ZF5_* namespace via zf5_rename.h. */
size_t ZF5_compressBound(size_t n);
size_t ZF5_compress(const uint8_t *src, size_t n, uint8_t *dst, size_t cap);
size_t ZF5_decompress(const uint8_t *src, size_t n, uint8_t *dst, size_t cap);
const char *ZF5_error(void);
#endif
