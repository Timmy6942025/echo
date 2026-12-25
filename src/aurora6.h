#ifndef AURORA6_H
#define AURORA6_H
#include <stddef.h>
#include <stdint.h>
/* Aurora6: small-file LZ77 + static Huffman codec (profile 52 / block codec
 * 11).  Optimal DP parse, 4-stream context-modeled literal Huffman, separate
 * LL/ML/OF sequence tables with rep-rank symbols, backward bitstreams;
 * decode >=200 MB/s on small files.  Opt-in profile. */
#define AURORA6_SCRATCH_TABLES 49152u
size_t aurora6_compressBound(size_t n);
size_t aurora6_compress(const uint8_t *src, size_t n, uint8_t *dst, size_t cap);
/* Profile 53 extended format: selectable pair code and bitmap mode.
 * Decodes with aurora6_decompress*. */
size_t aurora6_compress_x(const uint8_t *src, size_t n, uint8_t *dst, size_t cap);
/* `cap` is the expected uncompressed size (the stream does not store it). */
size_t aurora6_decompress(const uint8_t *src, size_t n, uint8_t *dst, size_t cap);
size_t aurora6_decompress_scratch(const uint8_t *src, size_t n, uint8_t *dst,
                                  size_t cap, uint8_t *scratch, size_t scratch_cap);
size_t aurora6_totlit(const uint8_t *src, size_t n);
size_t aurora6_scratch_need(const uint8_t *src, size_t n);
void aurora6_warm(void);
void aurora6_warm_bufs(uint8_t *out, size_t outcap, uint8_t *scratch, size_t scratchcap);
const char *aurora6_error(void);
#endif
