#ifndef ECHO_PROFILES_H
#define ECHO_PROFILES_H

#include <stddef.h>
#include <stdint.h>
#include "echo.h"
#include "proto.h"

typedef struct {
    const char *name;
    void (*stream_enc_init)(EchoStreamEncoder *e, EchoProfile profile,
                            uint32_t sync_interval);
    void (*stream_enc_free)(EchoStreamEncoder *e);
    EchoStatus (*stream_encode)(EchoStreamEncoder *e, const uint8_t *msg,
                                size_t len, EchoBuf *out);
    void (*stream_dec_init)(EchoStreamDecoder *d, EchoProfile profile);
    void (*stream_dec_free)(EchoStreamDecoder *d);
    EchoStatus (*stream_decode)(EchoStreamDecoder *d, const uint8_t *frame,
                                size_t len, EchoBuf *out, size_t *consumed);
    void (*buf_init)(EchoBuf *b);
    void (*buf_free)(EchoBuf *b);
    void (*buf_clear)(EchoBuf *b);
    void (*init_tables)(void);
    void (*predictor_init)(EchoPredictor *p);
    void (*predictor_free)(EchoPredictor *p);
    int (*predictor_set_profile)(EchoPredictor *p, unsigned profile);
    uint32_t (*predictor_drop_mask)(const EchoPredictor *p);
} EchoProfileApi;

const EchoProfileApi *echo_profile_api(int index);
int echo_profile_count(void);

#endif /* ECHO_PROFILES_H */
