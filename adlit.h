#ifndef ADLIT_H
#define ADLIT_H
#include <stddef.h>
#include <stdint.h>
size_t adlit_encode(const uint8_t *src, size_t n, uint8_t *dst, size_t cap);
size_t adlit_decode(const uint8_t *src, size_t srclen, uint8_t *dst, size_t n);
#endif
