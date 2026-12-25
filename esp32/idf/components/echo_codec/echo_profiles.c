#include "echo_profiles.h"

#define DECL_PROFILE(p) \
    extern void p##_echo_stream_enc_init(EchoStreamEncoder *e, EchoProfile profile, uint32_t sync_interval); \
    extern void p##_echo_stream_enc_free(EchoStreamEncoder *e); \
    extern EchoStatus p##_echo_stream_encode(EchoStreamEncoder *e, const uint8_t *msg, size_t len, EchoBuf *out); \
    extern void p##_echo_stream_dec_init(EchoStreamDecoder *d, EchoProfile profile); \
    extern void p##_echo_stream_dec_free(EchoStreamDecoder *d); \
    extern EchoStatus p##_echo_stream_decode(EchoStreamDecoder *d, const uint8_t *frame, size_t len, EchoBuf *out, size_t *consumed); \
    extern void p##_echo_buf_init(EchoBuf *b); \
    extern void p##_echo_buf_free(EchoBuf *b); \
    extern void p##_echo_buf_clear(EchoBuf *b); \
    extern void p##_echo_init_tables(void); \
    extern void p##_echo_predictor_init(EchoPredictor *p); \
    extern void p##_echo_predictor_free(EchoPredictor *p); \
    extern int p##_echo_predictor_set_profile(EchoPredictor *p, unsigned profile); \
    extern uint32_t p##_echo_predictor_drop_mask(const EchoPredictor *p);

DECL_PROFILE(tiny)
DECL_PROFILE(balanced)
DECL_PROFILE(max)

#define DEFINE_API(p, label) { \
    label, \
    p##_echo_stream_enc_init, p##_echo_stream_enc_free, p##_echo_stream_encode, \
    p##_echo_stream_dec_init, p##_echo_stream_dec_free, p##_echo_stream_decode, \
    p##_echo_buf_init, p##_echo_buf_free, p##_echo_buf_clear, \
    p##_echo_init_tables, p##_echo_predictor_init, p##_echo_predictor_free, \
    p##_echo_predictor_set_profile, p##_echo_predictor_drop_mask \
}

static const EchoProfileApi apis[] = {
    DEFINE_API(tiny, "tiny"),
    DEFINE_API(balanced, "balanced"),
    DEFINE_API(max, "max"),
};

int echo_profile_count(void) { return (int)(sizeof(apis) / sizeof(apis[0])); }

const EchoProfileApi *echo_profile_api(int index) {
    if (index < 0 || index >= echo_profile_count()) return NULL;
    return &apis[index];
}
