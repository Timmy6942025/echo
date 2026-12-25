#ifndef FPPM_H
#define FPPM_H
#include <stddef.h>
#include <stdint.h>
/* FPPM: fast PPM codec (Echo profile 49, opt-in, codec 9).
 * Two block modes chosen by the encoder: a pure order-4/2/1/0 PPM with
 * update exclusion, and an LZ77 parse with an LZMA-style matched-literal
 * binary tree coder.  Payload layout: [flags][crc32][range-coded stream]. */
size_t FPPM_compressBound(size_t n);
size_t FPPM_compress(const uint8_t *src, size_t n, uint8_t *dst, size_t cap);
size_t FPPM_decompress(const uint8_t *src, size_t n, uint8_t *dst, size_t cap);
const char *FPPM_error(void);
#endif
