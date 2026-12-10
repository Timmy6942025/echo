#ifndef RANKU_H
#define RANKU_H
#include <stddef.h>
#include <stdint.h>

/* Block-local alphabet-rank transform with a uniform rank coder.
 *
 * The input is split into 96-byte blocks (the segment structure used by the
 * `local` profile).  Each block's distinct symbols are sorted and written as
 * side information (count byte + symbols); the bytes themselves are replaced
 * by their rank in that alphabet and range-coded with probability 1/k.
 * The alphabet is nearly incompressible, but the ranks cost only log2(k)
 * bits each instead of modelling 256 absolute symbol values.
 *
 * Wire format (caller supplies the profile/subtype framing):
 *   side information for ceil(n/96) blocks, then a self-contained range
 *   stream.  The original length is known to the decoder from the container.
 */
int ranku_encode(const uint8_t *src, size_t n, uint8_t *dst, size_t *dstlen);
int ranku_decode(const uint8_t *src, size_t srclen, uint8_t *dst, size_t n);

#endif
