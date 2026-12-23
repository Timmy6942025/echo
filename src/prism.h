#ifndef PRISM_H
#define PRISM_H

#include <stddef.h>
#include <stdint.h>

/* Prism: reversible structured-data transform (profile 35).
 *
 * prism_transform_encode() parses CSV / key=value log / JSONL input into a
 * columnar byte stream (PZ2 container) that compresses better with the
 * existing Echo engines.  Returns a malloc'd buffer, or NULL when the input
 * is too small or cannot be transformed.  The caller owns the buffer.
 *
 * prism_transform_decode() inverts a PZ2 stream into exactly orig_len bytes
 * (malloc'd), or returns NULL on malformed input. */
uint8_t *prism_transform_encode(const uint8_t *in, size_t inlen, size_t *outlen);
uint8_t *prism_transform_decode(const uint8_t *in, size_t inlen, size_t orig_len,
                                size_t *outlen);

#endif
