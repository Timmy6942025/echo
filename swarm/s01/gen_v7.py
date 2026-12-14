#!/usr/bin/env python3
"""Generate fastlz_v7.c: v3 + 4-byte fingerprint stored in each hash slot.

The match decision is unchanged: the fingerprint is exactly ld32(src+pos) at
insertion time, which is what the old code re-loaded and compared.
"""
from pathlib import Path
src = Path('/home/timmy/echo/swarm/s01/fastlz_v3.c').read_text()

old = """typedef struct {
    const uint8_t *src;
    size_t n;
    uint32_t *tab;
    int C, HB, hb, minMatch, lazy, reps, insLimit, maxMatch;
    uint32_t repv[MAX_REPS];
} MatchCtx;
"""
new = """typedef struct {
    uint32_t pos;                         /* inserted position + 1, 0 = empty */
    uint32_t fp;                          /* ld32(src + pos) at insertion */
} HashEnt;

typedef struct {
    const uint8_t *src;
    size_t n;
    HashEnt *tab;
    int C, HB, hb, minMatch, lazy, reps, insLimit, maxMatch;
    uint32_t repv[MAX_REPS];
} MatchCtx;
"""
assert src.count(old) == 1
src = src.replace(old, new)

old = """    uint32_t h;
    if (m->hb == 8) h = hash8(ld64(m->src + pos), m->HB);
    else h = hash4(ld32(m->src + pos), m->HB);
    uint32_t *slot = m->tab + (size_t)h * m->C;
    if (__builtin_expect(m->C == 4, 1)) {
        slot[3] = slot[2]; slot[2] = slot[1]; slot[1] = slot[0];
    } else {
        for (int j = m->C - 1; j > 0; j--) slot[j] = slot[j - 1];
    }
    slot[0] = (uint32_t)pos + 1;"""
new = """    uint32_t h, fp;
    if (m->hb == 8) {
        uint64_t v = ld64(m->src + pos);
        h = hash8(v, m->HB); fp = (uint32_t)v;
    } else {
        fp = ld32(m->src + pos); h = hash4(fp, m->HB);
    }
    HashEnt *slot = m->tab + (size_t)h * m->C;
    if (__builtin_expect(m->C == 4, 1)) {
        slot[3] = slot[2]; slot[2] = slot[1]; slot[1] = slot[0];
    } else {
        for (int j = m->C - 1; j > 0; j--) slot[j] = slot[j - 1];
    }
    slot[0].pos = (uint32_t)pos + 1;
    slot[0].fp = fp;"""
assert src.count(old) == 1, 'insert'
src = src.replace(old, new)

old = """        const uint32_t *slot = m->tab + (size_t)h * m->C;
        for (int c = 0; c < m->C; c++) {
#ifdef FLZ_STATS
            st_cands++;
#endif
            uint32_t v = slot[c];
            if (!v) continue;
            size_t q = v - 1;
            if (q >= pos) continue;
            uint32_t d = (uint32_t)(pos - q);
            if (ld32(s + q) != probe) continue;"""
new = """        const HashEnt *slot = m->tab + (size_t)h * m->C;
        for (int c = 0; c < m->C; c++) {
#ifdef FLZ_STATS
            st_cands++;
#endif
            uint32_t v = slot[c].pos;
            if (!v) continue;
            size_t q = v - 1;
            if (q >= pos) continue;
            uint32_t d = (uint32_t)(pos - q);
            if (slot[c].fp != probe) continue;"""
assert src.count(old) == 1, 'find'
src = src.replace(old, new)

old = """    m.tab = (uint32_t *)calloc(tabSize, sizeof(uint32_t));"""
new = """    m.tab = (HashEnt *)calloc(tabSize, sizeof(HashEnt));"""
assert src.count(old) == 1
src = src.replace(old, new)

Path('/home/timmy/echo/swarm/s01/fastlz_v7.c').write_text(src)
print('wrote fastlz_v7.c')
