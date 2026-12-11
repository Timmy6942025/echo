#ifndef PTURBO_H
#define PTURBO_H
#include <stddef.h>
#include <stdint.h>

/* Parallel turbo container: 4-byte magic "PTB1", u32 block count, u32 total
 * raw length, then per block {u32 compressed length, u32 raw length}, then the
 * FLT1 frames.  Blocks are independent (turbo's window is only 64 KB, so
 * splitting a large stream costs at most 64 KB of matches per boundary) and
 * both directions use pthreads.
 *
 * Encode returns a malloc'd container or NULL.  Decode returns a malloc'd
 * buffer of *outlen bytes or NULL. */
uint8_t *pturbo_encode(const uint8_t *in, size_t inlen, size_t *outlen, int threads);
uint8_t *pturbo_decode(const uint8_t *in, size_t inlen, size_t *outlen);

#endif
