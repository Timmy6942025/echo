#ifndef PLZ_H
#define PLZ_H
#include <stddef.h>
#include <stdint.h>

/* Parallel stateless LZ container: 4-byte magic "PLZ1", uint32 block count,
 * then per block: uint32 compressed length + LZ frame. Blocks are independent
 * so encode and decode use pthreads. Zero model bytes, deterministic framing. */
uint8_t *plz_encode(const uint8_t *in, size_t inlen, size_t *outlen, int threads);
uint8_t *plz_decode(const uint8_t *in, size_t inlen, size_t *outlen);

#endif
