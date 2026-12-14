#ifndef ELZA_H
#define ELZA_H
#include <stddef.h>
#include <stdint.h>
extern unsigned elza_dp_iters;
size_t elza_compress_bound(size_t n);
size_t elza_encode(const uint8_t *src, size_t n, uint8_t *dst, size_t cap);
size_t elza_decode(const uint8_t *src, size_t srclen, uint8_t *dst, size_t n);
#endif
