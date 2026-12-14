#!/usr/bin/env python3
"""Third generation: 8-byte hot struct (key/gs stay in their own compact
arrays) plus an optional one-iteration-ahead prefetch."""
from gen_variants import BASE, storecnt, hints
from gen_variants2 import OLD_STRUCT

HOT8 = """typedef struct {
    uint16_t tot;                /* total count        */
    uint16_t lasts;              /* cached last symbol */
    uint16_t lastlo;             /* its prefix sum     */
    uint16_t lastf;              /* its frequency      */
} Hot8;

typedef struct {
    Hot8 h[NCTX];                /* 32KB for H12        */
    uint16_t cnt[NCTX][256];
    uint16_t gs[NCTX][16];
    ctxkey_t key[NCTX];
#if CG
    uint16_t cg[NCTX][17];
#endif
#if SEED == 1
    uint16_t cnt1[256][256];
    uint16_t gs1[256][16];
    uint16_t tot1[256];
#endif
} Model;"""


def hot8(src):
    assert OLD_STRUCT in src
    src = src.replace(OLD_STRUCT, HOT8)
    for f in ('tot', 'lasts', 'lastlo', 'lastf'):
        src = src.replace('model.%s[c]' % f, 'model.h[c].%s' % f)
        src = src.replace('model.%s[last]' % f, 'model.h[last].%s' % f)
    return src


def prefetch(src):
    """Prefetch next iteration's hot struct in the ENCODER.  At iteration i
    the next context is ctx_index(p1, s) with s=src[i] (p1=src[i-1]).  A pure
    cache hint: no observable change to the coded stream.  Decode cannot look
    ahead because the next symbol is not known yet, so it is left alone."""
    old = """        unsigned c = ctx_index(p2, p1);
        ctxkey_t k = ctx_key(p2, p1);
        ctx_enter(c, k, p1);
"""
    new = """        unsigned c = ctx_index(p2, p1);
        ctxkey_t k = ctx_key(p2, p1);
        __builtin_prefetch(&model.h[ctx_index(p1, src[i])]);
        ctx_enter(c, k, p1);
"""
    assert src.count(old) == 2, src.count(old)
    return src.replace(old, new, 1)


variants = {
    'fb_hot8all.c':       hints(storecnt(hot8(BASE))),
    'fb_hot8allpf.c':     prefetch(hints(storecnt(hot8(BASE)))),
    'fb_compactallpf.c':  prefetch(hints(storecnt(
                              __import__('gen_variants2').compact(BASE)))),
}
for name, src in variants.items():
    open(name, 'w').write(src)
    print('wrote', name)
