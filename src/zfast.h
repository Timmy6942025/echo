#ifndef ZFAST_H
#define ZFAST_H
#include <stddef.h>
#include <stdint.h>
/* ZF1: zstd-class level-1 pipeline (sequence store +
 * Huffman literals + rANS-coded LL/ML/OF symbols with raw extra bits).
 * Own wire format ("ZF2\0" magic); FLZ decoder untouched. */
size_t ZF_compressBound(size_t n);
size_t ZF_compress(const uint8_t *src, size_t n, uint8_t *dst, size_t cap);
/* Opt-in format selector: fmt 3 = ZF3 (default, unchanged), 4 = ZF4.
 * ZF_decompress auto-detects all formats from the magic. */
size_t ZF_compress_fmt(const uint8_t *src, size_t n, uint8_t *dst, size_t cap, int fmt);
size_t ZF_decompress(const uint8_t *src, size_t n, uint8_t *dst, size_t cap);
const char *ZF_error(void);
/* Thread-safe one-time table init; call before spawning decode workers. */
void ZF_init(void);
#endif
