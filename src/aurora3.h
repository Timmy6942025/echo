#ifndef AURORA3_H
#define AURORA3_H
#include <stddef.h>
#include <stdint.h>
size_t aurora3_compress(const uint8_t *src, size_t n, uint8_t *dst, size_t cap);
size_t aurora3_compress_limit(const uint8_t *src, size_t n, uint8_t *dst, size_t cap, size_t limit);
size_t aurora3_decompress(const uint8_t *src, size_t n, uint8_t *dst, size_t cap);
size_t aurora3_compress_bound(size_t n);
size_t aurora3_raw_bound(size_t n);
size_t aurora3_raw_compress(const uint8_t *src, size_t n, uint8_t *dst, size_t cap);
size_t aurora3_raw_compress_fast(const uint8_t *src, size_t n, uint8_t *dst, size_t cap);
size_t aurora3_raw_compress_small(const uint8_t *src, size_t n, uint8_t *dst, size_t cap);
size_t aurora3_raw_compress_small46(const uint8_t *src, size_t n, uint8_t *dst, size_t cap);
size_t aurora3_raw_compress_small27(const uint8_t *src, size_t n, uint8_t *dst, size_t cap);
size_t aurora3_raw_compress_small_cfg(const uint8_t *src, size_t n, uint8_t *dst, size_t cap, int cfgidx);
size_t aurora3_raw_compress_limit(const uint8_t *src, size_t n, uint8_t *dst, size_t cap, size_t limit);
size_t aurora3_raw_compress_v(const uint8_t *src, size_t n, uint8_t *dst, size_t cap, int variant);
size_t aurora3_raw_compress_limit_v(const uint8_t *src, size_t n, uint8_t *dst, size_t cap, size_t limit, int variant);
size_t aurora3_raw_decompress(const uint8_t *src, size_t csize, uint8_t *dst, size_t usize);
size_t aurora3_raw_scratch_size(size_t csize);
size_t aurora3_raw_decompress_scratch(const uint8_t *src, size_t csize, uint8_t *dst, size_t usize,
                                      uint8_t *scratch, size_t scratch_cap);
void aurora3_raw_warm(void);
#endif
