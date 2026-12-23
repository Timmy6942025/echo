#ifndef ELZA_H
#define ELZA_H
#include <stddef.h>
#include <stdint.h>
extern unsigned elza_dp_iters;
size_t elza_compress_bound(size_t n);
size_t elza_encode(const uint8_t *src, size_t n, uint8_t *dst, size_t cap);
size_t elza_decode(const uint8_t *src, size_t srclen, uint8_t *dst, size_t n);
/* Shared-dictionary variants (Helix v5): the block is coded with `dict`
 * as prior history (matches and literal context may reference it).  The
 * decoder reconstructs the block into a dict||block buffer and returns
 * only the block bytes.  dictlen == 0 is byte-identical to the plain
 * functions above. */
size_t elza_encode_dict(const uint8_t *src, size_t n, const uint8_t *dict,
                        size_t dictlen, uint8_t *dst, size_t cap);
size_t elza_decode_dict(const uint8_t *src, size_t srclen, const uint8_t *dict,
                        size_t dictlen, uint8_t *dst, size_t n);
/* Decode-optimised elza variant (64-bit range coder, 2-bit speculative
 * tree decode): a new stream format, block codec 4 (`elza64`). */
extern unsigned elza64_dp_iters;
size_t elza64_compress_bound(size_t n);
size_t elza64_encode(const uint8_t *src, size_t n, uint8_t *dst, size_t cap);
size_t elza64_decode(const uint8_t *src, size_t srclen, uint8_t *dst, size_t n);
#endif
