#ifndef FB_TLS_H
#define FB_TLS_H
#include <stddef.h>
#include <stdint.h>

/* Thread-local-state copy of the core byte coder (see fb_tls.c). */
int fb_tls_encode(const uint8_t *src, size_t n, uint8_t *dst, size_t *dstlen);
int fb_tls_decode(const uint8_t *src, size_t srclen, uint8_t *dst, size_t n);
const char *fb_tls_config_name(void);
void fb_tls_tables_init(void);
void fb_tls_prime(const uint8_t *src, size_t n);
void fb_tls_reset(void);
size_t fb_tls_model_size(void);
void fb_tls_get_model(void *dst);
void fb_tls_set_model(const void *src);

#endif
