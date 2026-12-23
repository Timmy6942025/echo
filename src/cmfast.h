#ifndef CMFAST_H
#define CMFAST_H
#include <stddef.h>
#include <stdint.h>
/* CMFAST: fast PPM coder with streak match model, record/column
 * contexts and BCJ filter (Echo profile 40, opt-in).  Payload starts
 * with a mode/filter byte and a CRC32 of the original bytes; the
 * original length comes from the Echo container header. */
size_t CMFAST_compressBound(size_t n);
size_t CMFAST_compress(const uint8_t *src, size_t n, uint8_t *dst, size_t cap);
size_t CMFAST_decompress(const uint8_t *src, size_t n, uint8_t *dst, size_t cap);
const char *CMFAST_error(void);
#endif
