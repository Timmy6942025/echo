#ifndef FB_H
#define FB_H
#include <stddef.h>
#include <stdint.h>

/* Compressed stream layout:
 *   byte 0      : model config id (see fb.h FB_CONFIG_*)
 *   bytes 1..   : raw range-coded bytes (no length prefix; caller knows src size)
 * The config byte makes each variant's stream self-describing and lets the
 * decoder choose the same model as the encoder.
 */
int fb_encode(const uint8_t *src, size_t n, uint8_t *dst, size_t *dstlen);
int fb_decode(const uint8_t *src, size_t srclen, uint8_t *dst, size_t n);
const char *fb_config_name(void);

#endif
