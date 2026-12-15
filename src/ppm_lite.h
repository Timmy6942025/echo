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
/* PPM v2 (profile 32): update exclusion + a lower rescale threshold.
 * Lanes 2 selects the larger geometry for explicit use; lanes 1 (auto)
 * keeps the shipped memory footprint. */
#define PPM_V2_MAXTOT    4096
#define PPM_V2_HASHBITS  21
#define PPM_V2_POOL_MB   32   /* pool saturates at 32 MB on 100 MB enwik8 */
#define PPM_V2_ORDER_BIG 8    /* orders 7 and 8 pay above the geometry threshold */
#define PPM_V2_ORDER_HUGE 10  /* 1 GB enwik9: 186,371,536 vs 189,791,468 at order 8 */
#define PPM_V2_HUGE_MB  128   /* 1 GB enwik9: 189,948,129 vs 202,611,221 for long */
#define PPM_V2_HUGE_HASHBITS 22

typedef struct Ppm Ppm;

Ppm *ppm_new(int order, int hashbits, size_t pool_bytes, int use_match);
/* Model variant: updex = only contexts at or above the coding order learn;
 * maxtot = rescale threshold (0 keeps the default); sse2 = second SSE stage
 * on the escape decision.  (0, 0, 0) is the shipped profile-29 model. */
void ppm_set_model(Ppm *p, int updex, uint32_t maxtot, int sse2);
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
