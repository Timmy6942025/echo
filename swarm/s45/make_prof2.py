#!/usr/bin/env python3
"""Low-overhead decode profiler: 6 counter reads per byte (phases only).
Generated from pristine echo.c; core files untouched.
"""
import sys
src = open('/home/timmy/echo/swarm/s45/echo.c').read()

HEADER = r'''
/* ---- S45 byte-level decode-phase instrumentation (generated) ---- */
#include <stdio.h>
uint64_t s45_ph_begin, s45_ph_predict, s45_ph_rc, s45_ph_update,
         s45_ph_push, s45_ph_init;
static inline uint64_t s45_cyc(void) {
    uint64_t v; __asm__ __volatile__("mrs %0, cntvct_el0" : "=r"(v)); return v;
}
void s45_reset(void) {
    s45_ph_begin = s45_ph_predict = s45_ph_rc = s45_ph_update = s45_ph_push = 0;
}
void s45_dump(void) {
    fprintf(stderr, "BEGIN %llu PREDICT %llu RC %llu UPDATE %llu PUSH %llu\n",
      (unsigned long long)s45_ph_begin, (unsigned long long)s45_ph_predict,
      (unsigned long long)s45_ph_rc, (unsigned long long)s45_ph_update,
      (unsigned long long)s45_ph_push);
}
'''

def rep(old, new, count=1):
    global src
    n = src.count(old)
    if n != count:
        sys.exit(f'expected {count} got {n}: {old[:60]!r}')
    src = src.replace(old, new)

rep('#include <string.h>\n', '#include <string.h>\n' + HEADER)
rep('void echo_predictor_init(EchoPredictor *p) {\n',
    'void echo_predictor_init(EchoPredictor *p) {\n    uint64_t _s45_t0 = s45_cyc();\n')
rep('    echo_predictor_set_mask(p, ECHO_DROP);\n}\n',
    '    echo_predictor_set_mask(p, ECHO_DROP);\n    s45_ph_init += s45_cyc() - _s45_t0;\n}\n')

old = '''static uint8_t decode_byte(EchoDecoder *d, EchoPredictor *p) {
    uint8_t cur = 0, out = 0;
    echo_predictor_begin_byte(p);
    for (int j = 0; j < 8; j++) {
        uint16_t prob = echo_predictor_predict(p, j, cur);
        int x = echo_dec_bit(d, prob);
        echo_predictor_update(p, x);
        cur = (uint8_t)((cur << 1) | x);
        out = (uint8_t)((out << 1) | x);
    }
    echo_predictor_push_byte(p, out);
    return out;
}
'''
new = '''static uint8_t decode_byte(EchoDecoder *d, EchoPredictor *p) {
    uint8_t cur = 0, out = 0;
    uint64_t _t;
    _t = s45_cyc(); echo_predictor_begin_byte(p); s45_ph_begin += s45_cyc() - _t;
    for (int j = 0; j < 8; j++) {
        _t = s45_cyc(); uint16_t prob = echo_predictor_predict(p, j, cur);
        s45_ph_predict += s45_cyc() - _t;
        _t = s45_cyc(); int x = echo_dec_bit(d, prob);
        s45_ph_rc += s45_cyc() - _t;
        _t = s45_cyc(); echo_predictor_update(p, x);
        s45_ph_update += s45_cyc() - _t;
        cur = (uint8_t)((cur << 1) | x);
        out = (uint8_t)((out << 1) | x);
    }
    _t = s45_cyc(); echo_predictor_push_byte(p, out); s45_ph_push += s45_cyc() - _t;
    return out;
}
'''
rep(old, new)
open('/home/timmy/echo/swarm/s45/echo_prof2.c', 'w').write(src)
print('wrote echo_prof2.c')
