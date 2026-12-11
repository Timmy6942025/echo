#ifndef PECHO_H
#define PECHO_H
#include <stddef.h>
#include <stdint.h>
uint8_t *pecho_encode(const uint8_t *in, size_t inlen, size_t *outlen, int threads);
uint8_t *pecho_decode(const uint8_t *in, size_t inlen, size_t *outlen);
extern unsigned g_pecho_profile;
#endif
