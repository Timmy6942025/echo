#ifndef PPM_LITE_H
#define PPM_LITE_H

#include <stddef.h>
#include <stdint.h>

/* PPM-lite: hashed order-6 PPM with escape+exclusion, bounded memory.
 * Zero model bytes on the wire: the decoder rebuilds the model from the
 * decoded byte stream.  Designed as an `auto` prose candidate only:
 * 2^20 context entries (16 MB) + 8 MB symbol pool. */
#define ECHO_PROFILE_PPM 29u

#define PPM_LITE_ORDER   6
#define PPM_LITE_HASHBITS 20     /* context table entries = 2^20 */
#define PPM_LITE_POOL_MB 8      /* symbol-storage pool */

typedef struct Ppm Ppm;

Ppm *ppm_new(int order, int hashbits, size_t pool_bytes, int use_match);
void ppm_free(Ppm *p);

/* Encode n bytes; returns malloc'd payload (no header). */
uint8_t *ppm_encode(Ppm *p, const uint8_t *in, size_t n, size_t *outlen);
/* Bounded encode: gives up (returns NULL) once the payload cannot be
 * strictly smaller than `limit` bytes.  A completed encode is identical
 * to the unbounded one. */
uint8_t *ppm_encode_limit(Ppm *p, const uint8_t *in, size_t n, size_t limit,
                          size_t *outlen);
/* Decode exactly `expected` bytes from the payload. */
uint8_t *ppm_decode(Ppm *p, const uint8_t *in, size_t inlen, size_t expected,
                    size_t *outlen);

#endif
