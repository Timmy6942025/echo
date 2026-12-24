#ifndef CMFAST2_H
#define CMFAST2_H
#include <stddef.h>
#include <stdint.h>
/* CMFAST2: fast PPM coder with streak match model, record/column
 * contexts and BCJ filter (Echo profile 42, opt-in).  Payload starts
 * with a mode/filter byte and a CRC32 of the original bytes; the
 * original length comes from the Echo container header. */
size_t CMFAST2_compressBound(size_t n);
size_t CMFAST2_compress(const uint8_t *src, size_t n, uint8_t *dst, size_t cap);
size_t CMFAST2_decompress(const uint8_t *src, size_t n, uint8_t *dst, size_t cap);
const char *CMFAST2_error(void);
#endif
