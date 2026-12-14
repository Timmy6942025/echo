#ifndef FB_PAR_H
#define FB_PAR_H
#include <stddef.h>
#include <stdint.h>

/* Parallel byte coder.
 *
 * The core fb coder is stateful (one global adaptive model), so it cannot be
 * called concurrently.  fb_par splits the input into B independent blocks and
 * codes each block with a fresh, thread-local model.  Block 0 is coded cold
 * and doubles as a training prefix for blocks 1..B-1: the encoder has those
 * bytes anyway, and the decoder recovers them in one short serial step before
 * launching the parallel block decoders.  No dictionary bytes are transmitted.
 *
 * Boundaries are a pure function of (n, B); the stream stores B and every
 * block's byte length:
 *   [magic "PFB3"][u32 B][u32 len_0 .. len_B-1][block_0 .. block_B-1]
 * Each block payload is a normal fb stream (CFG_ID byte + range-coded bytes).
 */
int fb_par_encode(const uint8_t *src, size_t n, uint8_t *dst, size_t *dstlen,
                  int nthreads);
int fb_par_decode(const uint8_t *src, size_t srclen, uint8_t *dst, size_t n,
                  int nthreads);

int    fb_par_nblocks(size_t n, int nthreads);
size_t fb_par_block_off(size_t n, int nblocks, int i);
size_t fb_par_block_len(size_t n, int nblocks, int i);
size_t fb_par_encode_bound(size_t n, int nblocks);
const char *fb_par_config_name(void);

#endif
