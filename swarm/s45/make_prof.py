#!/usr/bin/env python3
"""Generate echo_prof.c from the pristine echo.c by inserting cycle-counter
instrumentation at decode phase boundaries.  No core file is modified.
"""
import sys

src = open('/home/timmy/echo/swarm/s45/echo.c').read()

HEADER = r'''
/* ---- S45 decode-phase instrumentation (generated, not core) ---- */
#include <stdio.h>
uint64_t s45_ph_begin, s45_ph_predict, s45_ph_apm_pred, s45_ph_rc, s45_ph_io,
         s45_ph_update, s45_ph_apm_upd, s45_ph_push, s45_ph_init, s45_ph_decinit;
static inline uint64_t s45_cyc(void) {
    uint64_t v;
    __asm__ __volatile__("mrs %0, cntvct_el0" : "=r"(v));
    return v;
}
void s45_reset(void) {
    s45_ph_begin = s45_ph_predict = s45_ph_apm_pred = s45_ph_rc = s45_ph_io =
    s45_ph_update = s45_ph_apm_upd = s45_ph_push = s45_ph_decinit = 0;
}
void s45_dump(void) {
    fprintf(stderr,
      "BEGIN %llu PREDICT %llu APM_PRED %llu RC %llu IO %llu "
      "UPDATE %llu APM_UPD %llu PUSH %llu DECINIT %llu\n",
      (unsigned long long)s45_ph_begin, (unsigned long long)s45_ph_predict,
      (unsigned long long)s45_ph_apm_pred, (unsigned long long)s45_ph_rc,
      (unsigned long long)s45_ph_io, (unsigned long long)s45_ph_update,
      (unsigned long long)s45_ph_apm_upd, (unsigned long long)s45_ph_push,
      (unsigned long long)s45_ph_decinit);
}
'''

R = []

def rep(old, new, count=1):
    global src
    n = src.count(old)
    if n != count:
        sys.exit(f'replacement expected {count} got {n}: {old[:70]!r}')
    src = src.replace(old, new)

rep('#include <string.h>\n', '#include <string.h>\n' + HEADER)

rep('void echo_predictor_init(EchoPredictor *p) {\n',
    'void echo_predictor_init(EchoPredictor *p) {\n    uint64_t _s45_t0 = s45_cyc();\n')
rep('    echo_predictor_set_mask(p, ECHO_DROP);\n}\n',
    '    echo_predictor_set_mask(p, ECHO_DROP);\n    s45_ph_init += s45_cyc() - _s45_t0;\n}\n')

rep('void echo_dec_init(EchoDecoder *d, const uint8_t *data, size_t len) {\n',
    'void echo_dec_init(EchoDecoder *d, const uint8_t *data, size_t len) {\n    uint64_t _s45_t0 = s45_cyc();\n')
rep('    for (int i = 0; i < 32; i++) d->code = (d->code << 1) | echo_br_bit(&d->br);\n}\n',
    '    for (int i = 0; i < 32; i++) d->code = (d->code << 1) | echo_br_bit(&d->br);\n'
    '    s45_ph_decinit += s45_cyc() - _s45_t0;\n}\n')

rep('uint16_t echo_predictor_predict(EchoPredictor *p, int j, uint8_t byte_so_far) {\n    EchoBitState *bs = &p->bs;\n',
    'uint16_t echo_predictor_predict(EchoPredictor *p, int j, uint8_t byte_so_far) {\n'
    '    uint64_t _s45_t0 = s45_cyc();\n    EchoBitState *bs = &p->bs;\n')
rep('    /* ---- Two-stage APM chain. */\n    int c1 =',
    '    /* ---- Two-stage APM chain. */\n    uint64_t _s45_ta = s45_cyc();\n    int c1 =')
rep('    bs->p_int = (uint16_t)((pr << 4) | (pr >> 8));\n    return bs->p_int;\n}\n',
    '    bs->p_int = (uint16_t)((pr << 4) | (pr >> 8));\n'
    '    s45_ph_apm_pred += s45_cyc() - _s45_ta;\n'
    '    s45_ph_predict += s45_cyc() - _s45_t0;\n'
    '    return bs->p_int;\n}\n')

rep('void echo_predictor_update(EchoPredictor *p, int x) {\n    EchoBitState *bs = &p->bs;\n',
    'void echo_predictor_update(EchoPredictor *p, int x) {\n'
    '    uint64_t _s45_t0 = s45_cyc();\n    EchoBitState *bs = &p->bs;\n')
rep('    apm_update(&p->apm1, bs->a1_ctx, bs->a1_idx, bs->a1_w, x);\n'
    '    apm_update(&p->apm2, bs->a2_ctx, bs->a2_idx, bs->a2_w, x);\n}\n',
    '    uint64_t _s45_ta = s45_cyc();\n'
    '    apm_update(&p->apm1, bs->a1_ctx, bs->a1_idx, bs->a1_w, x);\n'
    '    apm_update(&p->apm2, bs->a2_ctx, bs->a2_idx, bs->a2_w, x);\n'
    '    s45_ph_apm_upd += s45_cyc() - _s45_ta;\n'
    '    s45_ph_update += s45_cyc() - _s45_t0;\n}\n')

rep('int echo_br_bit(EchoBitReader *br) {\n    if (br->nbits == 0) {\n'
    '        uint8_t b = (br->pos < br->len) ? br->data[br->pos++] : 0;\n'
    '        br->bitbuf = b; br->nbits = 8;\n',
    'int echo_br_bit(EchoBitReader *br) {\n    if (br->nbits == 0) {\n'
    '        uint64_t _s45_t = s45_cyc();\n'
    '        uint8_t b = (br->pos < br->len) ? br->data[br->pos++] : 0;\n'
    '        s45_ph_io += s45_cyc() - _s45_t;\n'
    '        br->bitbuf = b; br->nbits = 8;\n')

rep('int echo_dec_bit(EchoDecoder *d, uint16_t p1_int) {\n',
    'int echo_dec_bit(EchoDecoder *d, uint16_t p1_int) {\n    uint64_t _s45_t0 = s45_cyc();\n')
rep('        d->code = (d->code << 1) | echo_br_bit(&d->br);\n    }\n    return bit;\n}\n',
    '        d->code = (d->code << 1) | echo_br_bit(&d->br);\n    }\n'
    '    s45_ph_rc += s45_cyc() - _s45_t0;\n'
    '    return bit;\n}\n')

rep('static uint8_t decode_byte(EchoDecoder *d, EchoPredictor *p) {\n'
    '    uint8_t cur = 0, out = 0;\n'
    '    echo_predictor_begin_byte(p);\n',
    'static uint8_t decode_byte(EchoDecoder *d, EchoPredictor *p) {\n'
    '    uint8_t cur = 0, out = 0;\n'
    '    uint64_t _s45_t = s45_cyc();\n'
    '    echo_predictor_begin_byte(p);\n'
    '    s45_ph_begin += s45_cyc() - _s45_t;\n')
rep('    echo_predictor_push_byte(p, out);\n    return out;\n}\n',
    '    uint64_t _s45_tp = s45_cyc();\n'
    '    echo_predictor_push_byte(p, out);\n'
    '    s45_ph_push += s45_cyc() - _s45_tp;\n'
    '    return out;\n}\n')

open('/home/timmy/echo/swarm/s45/echo_prof.c', 'w').write(src)
print('wrote echo_prof.c', len(src), 'bytes')
