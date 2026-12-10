#ifndef TURBO_H
#define TURBO_H

#include <stddef.h>
#include <stdint.h>

/* Turbo: LZ4-style token stream with 16-bit offsets and no entropy stage.
 * This is the speed profile: it trades ratio for encode/decode throughput.
 * Wire format: "FLT1" | u32 raw length (LE) | token stream.
 */
size_t TURBO_compress(const uint8_t *src, size_t n, uint8_t *dst, size_t cap);
size_t TURBO_decompress(const uint8_t *src, size_t n, uint8_t *dst, size_t cap);
size_t TURBO_compressBound(size_t n);
const char *TURBO_error(void);

#endif
