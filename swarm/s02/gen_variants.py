#!/usr/bin/env python3
"""Generate behavior-identical fb.c variants from fb_base.c.
All changes preserve the exact (lo,f) sequence, hence byte-identical streams.
"""
import re

BASE = open('fb_base.c').read()

def aos(src):
    """Pack key/gs/tot/last* into one 64B-aligned per-context struct so a hot
    access touches one cache line instead of six separate arrays."""
    old_struct = """typedef struct {
    uint16_t cnt[NCTX][256];
    uint16_t gs[NCTX][16];
#if CG
    uint16_t cg[NCTX][17];       /* cumulative group sums, cg[0]=0 */
#endif
    uint16_t tot[NCTX];
    ctxkey_t key[NCTX];
#if LAST
    uint16_t lasts[NCTX];
    uint16_t lastlo[NCTX];
    uint16_t lastf[NCTX];
#endif
#if SEED == 1
    uint16_t cnt1[256][256];   /* order-1 fallback model, used to seed new contexts */
    uint16_t gs1[256][16];
    uint16_t tot1[256];
#endif
} Model;"""
    new_struct = """typedef struct __attribute__((aligned(64))) {
    uint16_t gs[16];             /* 16 group sums                    */
    uint16_t tot;                /* total count                      */
    ctxkey_t key;                /* full context key (0xffffffff=free)*/
#if LAST
    uint16_t lasts;              /* cached last symbol               */
    uint16_t lastlo;             /* its prefix sum                   */
    uint16_t lastf;              /* its frequency                    */
#endif
    uint8_t pad[64 - 32 - 2 - 4 - 6]; /* pad to exactly one cache line */
} Hot;

typedef struct {
    Hot h[NCTX];
    uint16_t cnt[NCTX][256];
#if CG
    uint16_t cg[NCTX][17];
#endif
#if SEED == 1
    uint16_t cnt1[256][256];
    uint16_t gs1[256][16];
    uint16_t tot1[256];
#endif
} Model;"""
    assert old_struct in src
    src = src.replace(old_struct, new_struct)
    for f in ('gs', 'tot', 'key', 'lasts', 'lastlo', 'lastf'):
        src = src.replace('model.%s[c]' % f, 'model.h[c].%s' % f)
        src = src.replace('model.%s[last]' % f, 'model.h[last].%s' % f)
    src = src.replace('memset(model.key, 0xff, sizeof model.key);',
                      'for (unsigned ci = 0; ci < NCTX; ci++) model.h[ci].key = 0xffffffff;')
    return src

def storecnt(src):
    """Avoid the read-modify-write of cnt[s] on the coding path: we already
    hold the exact pre-update frequency f, so store f+1 directly.  lastf=f+1
    is the same value the old code stored after re-reading cnt[s]."""
    src = src.replace('static inline int model_update(unsigned c, int g, int j)',
                      'static inline int model_update(unsigned c, int g, int j, unsigned nf)')
    src = src.replace('    cnt[g * 16 + j]++;\n', '    cnt[g * 16 + j] = (uint16_t)nf;\n')
    src = src.replace('model_update(c, (int)g, (int)j)', 'model_update(c, (int)g, (int)j, f + 1)')
    src = src.replace('model.lastf[c] = (uint16_t)cnt[g * 16 + j];',
                      'model.lastf[c] = (uint16_t)(f + 1);')
    return src

def hints(src):
    """Static branch hints: LAST hit and same-context are the common cases;
    renorm/rescale are rare on telemetry."""
    src = src.replace('if (model.key[c] != k) {', 'if (__builtin_expect(model.key[c] != k, 0)) {')
    src = src.replace('if (model.lasts[c] == s) {', 'if (__builtin_expect(model.lasts[c] == s, 1)) {')
    src = src.replace('if (model.lasts[c] != 0xffff) {', 'if (__builtin_expect(model.lasts[c] != 0xffff, 1)) {')
    src = src.replace('while (range < (1u << 24)) {', 'while (__builtin_expect(range < (1u << 24), 0)) {')
    src = src.replace('while (*range < (1u << 24)) {', 'while (__builtin_expect(*range < (1u << 24), 0)) {')
    src = src.replace('if (t >= MAXTOT) {', 'if (__builtin_expect(t >= MAXTOT, 0)) {')
    return src

variants = {
    'fb_aos.c':   aos(BASE),
    'fb_store.c': storecnt(BASE),
    'fb_both.c':  aos(storecnt(BASE)),
    'fb_hints.c': hints(BASE),
    'fb_all.c':   hints(aos(storecnt(BASE))),
}
for name, src in variants.items():
    open(name, 'w').write(src)
    print('wrote', name)
