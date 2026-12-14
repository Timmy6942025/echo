#!/usr/bin/env python3
"""Generate fastlz_v2.c: incremental 8-byte hash (no multiply per position)."""
from pathlib import Path
src = Path('/home/timmy/echo/swarm/s01/base/fastlz.c').read_text()

# Add rolling-hash constants/helper after hash8().
old = """static inline uint32_t hash8(uint64_t v, int bits) {
    return (uint32_t)((v * 0x9E3779B185EBCA87ull) >> (64 - bits));
}
"""
new = """static inline uint32_t hash8(uint64_t v, int bits) {
    return (uint32_t)((v * 0x9E3779B185EBCA87ull) >> (64 - bits));
}

/* Incremental form of hash8: for consecutive positions we update the full
 * 64-bit product with a subtract/add instead of reloading 8 bytes and
 * multiplying.  The arithmetic is identical modulo 2^64, so hash values (and
 * therefore compressed output) are unchanged. */
#define FLZ_K 0x9E3779B185EBCA87ull
static uint64_t g_klo[256], g_khi[256];
static int g_kinit = 0;
static inline void flz_kinit(void) {
    if (g_kinit) return;
    for (unsigned i = 0; i < 256; i++) {
        g_klo[i] = (uint64_t)i * FLZ_K;
        g_khi[i] = ((uint64_t)i << 56) * FLZ_K;
    }
    g_kinit = 1;
}
"""
assert src.count(old) == 1
src = src.replace(old, new)

# Extend MatchCtx.
old = """    int C, HB, hb, minMatch, lazy, reps, insLimit, maxMatch;
    uint32_t repv[MAX_REPS];
} MatchCtx;
"""
new = """    int C, HB, hb, minMatch, lazy, reps, insLimit, maxMatch;
    uint32_t repv[MAX_REPS];
    uint64_t rollH;                       /* full hash8 product at rollPos */
    size_t   rollPos;                     /* SIZE_MAX = invalid */
} MatchCtx;

static inline uint32_t mc_hash8(MatchCtx *m, size_t pos) {
    if (pos + 8 <= m->n) {
        if (m->rollPos == pos) return (uint32_t)(m->rollH >> (64 - m->HB));
        if (m->rollPos != (size_t)-1 && m->rollPos + 1 == pos) {
            uint64_t h = m->rollH - g_klo[m->src[pos]] + g_khi[m->src[pos + 8]];
            m->rollH = h; m->rollPos = pos;
            return (uint32_t)(h >> (64 - m->HB));
        }
        uint64_t h = ld64(m->src + pos) * FLZ_K;
        m->rollH = h; m->rollPos = pos;
        return (uint32_t)(h >> (64 - m->HB));
    }
    /* Legacy tail behaviour: hash8() reads 8 bytes even near the end. */
    m->rollPos = (size_t)-1;
    return hash8(ld64(m->src + pos), m->HB);
}
"""
assert src.count(old) == 1
src = src.replace(old, new)

# mc_insert: use rolling hash.
old = """    if (m->hb == 8) h = hash8(ld64(m->src + pos), m->HB);
    else h = hash4(ld32(m->src + pos), m->HB);"""
new = """    if (m->hb == 8) h = mc_hash8(m, pos);
    else h = hash4(ld32(m->src + pos), m->HB);"""
assert src.count(old) == 1
src = src.replace(old, new)

# mc_find: use rolling hash.
old = """        uint32_t h = (m->hb == 8) ? hash8(ld64(s + pos), m->HB)
                                  : hash4(ld32(s + pos), m->HB);"""
new = """        uint32_t h = (m->hb == 8) ? mc_hash8(m, pos)
                                  : hash4(ld32(s + pos), m->HB);"""
assert src.count(old) == 1
src = src.replace(old, new)

# Initialize rolling state in parse.
old = """    m.reps = p->reps; m.insLimit = p->insLimit; m.maxMatch = p->maxMatch;
    for (int r = 0; r < MAX_REPS; r++)"""
new = """    m.reps = p->reps; m.insLimit = p->insLimit; m.maxMatch = p->maxMatch;
    m.rollPos = (size_t)-1; m.rollH = 0;
    flz_kinit();
    for (int r = 0; r < MAX_REPS; r++)"""
assert src.count(old) == 1
src = src.replace(old, new)

Path('/home/timmy/echo/swarm/s01/fastlz_v2.c').write_text(src)
print('wrote fastlz_v2.c')
