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
/* Encoder-only match-window override (bytes); the stream format is
 * unchanged, so any ZF5 decoder reads the result. */
size_t ZF5_compress_win(const uint8_t *src, size_t n, uint8_t *dst, size_t cap, uint32_t win);
size_t ZF5_decompress(const uint8_t *src, size_t n, uint8_t *dst, size_t cap);
/* Workspace variant: `scratch` (capacity `scratch_cap`) replaces the
 * internal literal-buffer and decoder-table allocations when scratch_cap >=
 * totlit + 32 + ZF5_SCRATCH_TABLES.  ZF5_totlit() parses a ZF5 header and
 * returns its literal count (0 for a non-ZF5 or malformed header) so callers
 * can size the workspace.  ZF5_warm() touches the decoder's read-only lookup
 * tables so a caller can fault them before timing a decode. */
#define ZF5_SCRATCH_TABLES 20480u
size_t ZF5_decompress_scratch(const uint8_t *src, size_t n, uint8_t *dst,
                              size_t cap, uint8_t *scratch, size_t scratch_cap);
size_t ZF5_totlit(const uint8_t *src, size_t n);
void ZF5_warm(void);
const char *ZF5_error(void);
#endif
