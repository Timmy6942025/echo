#!/usr/bin/env python3
"""Second generation of behavior-identical fb.c variants.

Key finding from gen1: a 64B per-context hot struct helps telemetry/tele2
but hurts binary (hot working set grows from ~180KB to 4MB, past L2).
These variants pack only the small fields (key/tot/last*) into 16 bytes,
keeping gs[] in its own compact array.
"""
from gen_variants import BASE, storecnt, hints, aos

OLD_STRUCT = """typedef struct {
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

SMALL_HOT = """typedef struct {
    ctxkey_t key;                /* full context key (0xffffffff = unused) */
    uint16_t tot;                /* total count                            */
    uint16_t lasts;              /* cached last symbol                     */
    uint16_t lastlo;             /* its prefix sum                         */
    uint16_t lastf;              /* its frequency                          */
    uint16_t pad;                /* 16 bytes / context -> 64KB for H12     */
} Hot;

typedef struct {
    Hot h[NCTX];
    uint16_t cnt[NCTX][256];
    uint16_t gs[NCTX][16];
#if CG
    uint16_t cg[NCTX][17];
#endif
#if SEED == 1
    uint16_t cnt1[256][256];
    uint16_t gs1[256][16];
    uint16_t tot1[256];
#endif
} Model;"""

FULL_HOT48 = """typedef struct __attribute__((aligned(16))) {
    uint16_t gs[16];             /* 16 group sums                          */
    ctxkey_t key;                /* full context key (0xffffffff = unused) */
    uint16_t tot;                /* total count                            */
    uint16_t lasts;              /* cached last symbol                     */
    uint16_t lastlo;             /* its prefix sum                         */
    uint16_t lastf;              /* its frequency                          */
    uint16_t pad;                /* 48 bytes / context -> 192KB for H12    */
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


def repack(src, struct_text, move_gs):
    assert OLD_STRUCT in src
    src = src.replace(OLD_STRUCT, struct_text)
    fields = ['key', 'tot', 'lasts', 'lastlo', 'lastf'] + (['gs'] if move_gs else [])
    for f in fields:
        src = src.replace('model.%s[c]' % f, 'model.h[c].%s' % f)
        src = src.replace('model.%s[last]' % f, 'model.h[last].%s' % f)
    src = src.replace('memset(model.key, 0xff, sizeof model.key);',
                      'for (unsigned ci = 0; ci < NCTX; ci++) model.h[ci].key = 0xffffffff;')
    return src


def compact(src):
    return repack(src, SMALL_HOT, move_gs=False)


def hot48(src):
    return repack(src, FULL_HOT48, move_gs=True)


def no_ren_hint(src):
    src = src.replace('while (__builtin_expect(range < (1u << 24), 0)) {',
                      'while (range < (1u << 24)) {')
    src = src.replace('while (__builtin_expect(*range < (1u << 24), 0)) {',
                      'while (*range < (1u << 24)) {')
    return src


variants = {
    'fb_compact.c':     compact(BASE),
    'fb_compactall.c':  hints(storecnt(compact(BASE))),
    'fb_hot48.c':       hot48(BASE),
    'fb_hot48all.c':    hints(storecnt(hot48(BASE))),
    'fb_storehints.c':  hints(storecnt(BASE)),
    'fb_allnoren.c':    no_ren_hint(hints(storecnt(aos(BASE)))),
}
for name, src in variants.items():
    open(name, 'w').write(src)
    print('wrote', name)
