#!/usr/bin/env python3
"""V10: NEON pattern-fill match copy + uniform-length literal fast path.
   Starts from the pristine baseline decoder; bit reader unchanged."""
from pathlib import Path

D = Path('/home/timmy/echo/swarm/s05')
s = (D / 'fastlz_orig.c').read_text()

# 1. NEON include + store helpers
s = s.replace('#include <string.h>\n',
'''#include <string.h>
#if defined(__aarch64__) && defined(__ARM_NEON)
#include <arm_neon.h>
#define FLZ_NEON 1
#endif
''')

s = s.replace('static inline void st32(uint8_t *p, uint32_t v) { memcpy(p, &v, 4); }',
'''static inline void st32(uint8_t *p, uint32_t v) { memcpy(p, &v, 4); }
static inline void st64(uint8_t *p, uint64_t v) { memcpy(p, &v, 8); }''')

# 2. HuffDec extended fields
s = s.replace('''    uint8_t  len[256];
    int      bits;                        /* decode table bits */
} HuffDec;''',
'''    uint8_t  len[256];
    int      bits;                        /* decode table bits */
    int      uniform;                     /* 1 if every used code has length ulen */
    uint8_t  ulen;                        /* uniform code length */
    uint8_t  symof[1 << LT_BITS];         /* code index -> symbol (uniform only) */
} HuffDec;''')

# 3. huff_dec_init: detect uniform and build symof
s = s.replace('''        for (uint32_t idx = rev & mask; idx < tsize; idx += step) h->table[idx] = e;
    }
}''',
'''        for (uint32_t idx = rev & mask; idx < tsize; idx += step) h->table[idx] = e;
    }
    /* Detect a uniform-length code: every used symbol has the same length.
     * Then a literal is just a masked window index into symof. */
    h->uniform = 0; h->ulen = 0;
    int L = 0, ns = 0;
    for (int i = 0; i < nsym; i++) if (len[i]) {
        if (!ns) L = len[i];
        else if (len[i] != L) { L = 0; break; }
        ns++;
    }
    if (L && L <= LT_BITS) {
        uint32_t lim = 1u << L;
        for (uint32_t i = 0; i < lim; i++) h->symof[i] = h->table[i] >> 5;
        h->uniform = 1; h->ulen = (uint8_t)L;
    }
}''')

# 4. BR_SYM macro (keep original br_sym function; macro used in new loops)
s = s.replace('''static inline int br_sym(BitR *b, const HuffDec *h) {
    if (b->n < h->bits) br_fill(b);
    uint32_t idx = (uint32_t)(b->buf & ((1u << h->bits) - 1u));
    uint16_t e = h->table[idx];
    int len = e & 31;
    b->buf >>= len; b->n -= len;
    return e >> 5;
}''',
'''static inline int br_sym(BitR *b, const HuffDec *h) {
    if (b->n < h->bits) br_fill(b);
    uint32_t idx = (uint32_t)(b->buf & ((1u << h->bits) - 1u));
    uint16_t e = h->table[idx];
    int len = e & 31;
    b->buf >>= len; b->n -= len;
    return e >> 5;
}
static inline uint8_t br_uniform_sym(BitR *b, const HuffDec *h, uint32_t L, uint32_t mask) {
    if (b->n < (int)L) br_fill(b);
    uint8_t v = h->symof[b->buf & mask];
    b->buf >>= L; b->n -= (int)L;
    return v;
}
#define BR_SYM(b, h, BITS) __extension__({          \\
    BitR *_br = (b);                                \\
    if (_br->n < (BITS)) br_fill(_br);              \\
    uint32_t _idx = (uint32_t)(_br->buf & ((1u << (BITS)) - 1u)); \\
    uint16_t _e = (h)->table[_idx];                 \\
    int _len = _e & 31;                             \\
    _br->buf >>= _len; _br->n -= _len;              \\
    _e >> 5;                                        \\
})''')

# 5. literal loop: uniform fast path
old_lit = '        for (uint32_t k = 0; k < litlen; k++) dst[out++] = (uint8_t)br_sym(&br, lt);'
new_lit = '''        if (lt->uniform) {
            uint32_t L = lt->ulen, mask = (1u << L) - 1u;
            uint32_t k = 0;
            while (litlen - k >= 8) {
                uint8_t tmp[8];
                tmp[0] = br_uniform_sym(&br, lt, L, mask);
                tmp[1] = br_uniform_sym(&br, lt, L, mask);
                tmp[2] = br_uniform_sym(&br, lt, L, mask);
                tmp[3] = br_uniform_sym(&br, lt, L, mask);
                tmp[4] = br_uniform_sym(&br, lt, L, mask);
                tmp[5] = br_uniform_sym(&br, lt, L, mask);
                tmp[6] = br_uniform_sym(&br, lt, L, mask);
                tmp[7] = br_uniform_sym(&br, lt, L, mask);
                st64(dst + out + k, ld64(tmp));
                k += 8;
            }
            while (k < litlen)
                dst[out + k++] = br_uniform_sym(&br, lt, L, mask);
            out += litlen;
        } else {
            for (uint32_t k = 0; k < litlen; k++) dst[out++] = (uint8_t)BR_SYM(&br, lt, LT_BITS);
        }'''
assert old_lit in s
s = s.replace(old_lit, new_lit)

# 6. small-table symbol decodes use macro with constant bits
s = s.replace('br_sym(&br, &dll)', 'BR_SYM(&br, &dll, ST_BITS)')
s = s.replace('br_sym(&br, &dml)', 'BR_SYM(&br, &dml, ST_BITS)')
s = s.replace('br_sym(&br, &dof)', 'BR_SYM(&br, &dof, ST_BITS)')

# 7. NEON match copy
old_match = '        for (uint32_t k = 0; k < ml; k++) dst[out + k] = dst[out + k - d];'
new_match = '''        uint32_t m = 0;
#ifdef FLZ_NEON
        if (d <= 16 && ml >= 16) {
            /* Overlapping copy with period d is periodic: blast a repeated
             * 16-byte pattern built from the d bytes before the output. */
            uint8_t patbuf[16];
            for (int i = 0; i < 16; i++) patbuf[i] = dst[out - d + (i % d)];
            uint8x16_t pat = vld1q_u8(patbuf);
            while (ml - m >= 16) { vst1q_u8(dst + out + m, pat); m += 16; }
            for (; m < ml; m++) dst[out + m] = patbuf[m % 16];
        } else if (d > 16 && ml >= 16) {
            while (ml - m >= 16) {
                vst1q_u8(dst + out + m, vld1q_u8(dst + out + m - d));
                m += 16;
            }
            for (; m < ml; m++) dst[out + m] = dst[out + m - d];
        } else {
            for (; m < ml; m++) dst[out + m] = dst[out + m - d];
        }
#else
        for (; m < ml; m++) dst[out + m] = dst[out + m - d];
#endif'''
assert old_match in s
s = s.replace(old_match, new_match)

(D / 'fastlz_v10.c').write_text(s)
print('wrote fastlz_v10.c')
