#!/usr/bin/env python3
"""Generate staged fastlz variants from fastlz_orig.c for A/B isolation."""
from pathlib import Path

D = Path('/home/timmy/echo/swarm/s05')
orig = (D / 'fastlz_orig.c').read_text()

BITR_OLD = '''typedef struct { const uint8_t *p, *lim; uint64_t buf; int n; } BitR;
static inline void br_fill(BitR *b) {
    /* Keep at most 63 bits buffered: load 4 bytes at a time while < 32. */
    while (b->n < 32 && b->p < b->lim) {
        uint64_t v = 0; int k = 0;
        while (k < 4 && b->p < b->lim) { v |= (uint64_t)*b->p++ << (8 * k); k++; }
        b->buf |= v << b->n;
        b->n += 8 * k;
    }
}
static inline uint32_t br_get(BitR *b, int n) {
    if (b->n < n) br_fill(b);
    uint32_t v = (uint32_t)(b->buf & ((1u << n) - 1u));
    b->buf >>= n; b->n -= n;
    return v;
}
static inline int br_sym(BitR *b, const HuffDec *h) {
    if (b->n < h->bits) br_fill(b);
    uint32_t idx = (uint32_t)(b->buf & ((1u << h->bits) - 1u));
    uint16_t e = h->table[idx];
    int len = e & 31;
    b->buf >>= len; b->n -= len;
    return e >> 5;
}'''

BITR_NEW_FILL = '''typedef struct { const uint8_t *p, *lim; uint64_t buf; int n; } BitR;
static inline void br_fill(BitR *b) {
    if (b->p + 4 <= b->lim) {
        b->buf |= (uint64_t)ld32(b->p) << b->n;
        b->p += 4; b->n += 32;
    } else {
        while (b->n < 32 && b->p < b->lim) {
            b->buf |= (uint64_t)*b->p++ << b->n;
            b->n += 8;
        }
    }
}
static inline uint32_t br_get(BitR *b, int n) {
    if (n > 32) n = 32;
    while (b->n < n && b->p < b->lim) br_fill(b);
    uint32_t v = (uint32_t)(b->buf & ((1u << n) - 1u));
    b->buf >>= n; b->n -= n;
    return v;
}
static inline int br_sym(BitR *b, const HuffDec *h) {
    if (b->n < 32) br_fill(b);
    uint32_t idx = (uint32_t)(b->buf & ((1u << h->bits) - 1u));
    uint16_t e = h->table[idx];
    int len = e & 31;
    b->buf >>= len; b->n -= len;
    return e >> 5;
}'''

BITR_NEW_MACRO = BITR_NEW_FILL.replace(
'''static inline int br_sym(BitR *b, const HuffDec *h) {
    if (b->n < 32) br_fill(b);
    uint32_t idx = (uint32_t)(b->buf & ((1u << h->bits) - 1u));
    uint16_t e = h->table[idx];
    int len = e & 31;
    b->buf >>= len; b->n -= len;
    return e >> 5;
}''',
'''#define BR_SYM(b, h, BITS) __extension__({          \\
    BitR *_br = (b);                                \\
    if (_br->n < 32) br_fill(_br);                  \\
    uint32_t _idx = (uint32_t)(_br->buf & ((1u << (BITS)) - 1u)); \\
    uint16_t _e = (h)->table[_idx];                 \\
    int _len = _e & 31;                             \\
    _br->buf >>= _len; _br->n -= _len;              \\
    _e >> 5;                                        \\
})''')

LIT_OLD = '''        for (uint32_t k = 0; k < litlen; k++) dst[out++] = (uint8_t)br_sym(&br, lt);'''
LIT_NEW = '''        uint32_t k = 0;
        while (litlen - k >= 4) {
            dst[out + k]     = (uint8_t)BR_SYM(&br, lt, LT_BITS);
            dst[out + k + 1] = (uint8_t)BR_SYM(&br, lt, LT_BITS);
            dst[out + k + 2] = (uint8_t)BR_SYM(&br, lt, LT_BITS);
            dst[out + k + 3] = (uint8_t)BR_SYM(&br, lt, LT_BITS);
            k += 4;
        }
        while (k < litlen) dst[out + k++] = (uint8_t)BR_SYM(&br, lt, LT_BITS);
        out += litlen;'''

MATCH_OLD = '''        for (uint32_t k = 0; k < ml; k++) dst[out + k] = dst[out + k - d];'''
MATCH_NEW = '''        uint32_t m = 0;
        if (d >= 8) {
            while (ml - m >= 8) {
                st64(dst + out + m, ld64(dst + out + m - d));
                m += 8;
            }
        } else {
            while (ml - m >= 8) {
                dst[out+m]   = dst[out+m-d];
                dst[out+m+1] = dst[out+m+1-d];
                dst[out+m+2] = dst[out+m+2-d];
                dst[out+m+3] = dst[out+m+3-d];
                dst[out+m+4] = dst[out+m+4-d];
                dst[out+m+5] = dst[out+m+5-d];
                dst[out+m+6] = dst[out+m+6-d];
                dst[out+m+7] = dst[out+m+7-d];
                m += 8;
            }
        }
        for (; m < ml; m++) dst[out + m] = dst[out + m - d];'''

SYMS = [('br_sym(&br, &dll)', 'BR_SYM(&br, &dll, ST_BITS)'),
        ('br_sym(&br, &dml)', 'BR_SYM(&br, &dml, ST_BITS)'),
        ('br_sym(&br, &dof)', 'BR_SYM(&br, &dof, ST_BITS)')]

def mk(name, fill, macro, lit, match, syms):
    s = orig
    if fill:
        assert BITR_OLD in s
        s = s.replace(BITR_OLD, BITR_NEW_MACRO if macro else BITR_NEW_FILL)
    if 'st64' in s and False:
        pass
    if match:
        s = s.replace('static inline void st32(uint8_t *p, uint32_t v) { memcpy(p, &v, 4); }',
                      'static inline void st32(uint8_t *p, uint32_t v) { memcpy(p, &v, 4); }\n'
                      'static inline void st64(uint8_t *p, uint64_t v) { memcpy(p, &v, 8); }')
        assert MATCH_OLD in s
        s = s.replace(MATCH_OLD, MATCH_NEW)
    if lit:
        assert LIT_OLD in s
        s = s.replace(LIT_OLD, LIT_NEW)
    if syms:
        for a, b in SYMS + [('br_sym(&br, lt)', 'BR_SYM(&br, lt, LT_BITS)')]:
            s = s.replace(a, b)
    (D / name).write_text(s)
    print(name)

mk('fastlz_v2.c', True, False, False, False, False)   # bit reader only
mk('fastlz_v3.c', True, True,  False, False, True)    # + constant-bits macro
mk('fastlz_v4.c', True, True,  True,  False, True)    # + unrolled literals
mk('fastlz_v5.c', True, True,  False, True,  True)    # + word/unrolled match copy
