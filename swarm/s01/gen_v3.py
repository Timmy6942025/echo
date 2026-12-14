#!/usr/bin/env python3
"""Generate fastlz_v3.c: force inlining + specialize common loop counts."""
from pathlib import Path
src = Path('/home/timmy/echo/swarm/s01/base/fastlz.c').read_text()

AI = '__attribute__((always_inline)) '
for decl in [
    'static inline int match_len(const uint8_t *a, const uint8_t *b, int max) {',
    'static inline void mc_insert(MatchCtx *m, size_t pos) {',
    'static inline int mc_find_reps(MatchCtx *m, size_t pos, uint32_t *off, int *repIdx) {',
    'static inline int mc_find(MatchCtx *m, size_t pos, uint32_t *off, int *repIdx) {',
]:
    assert src.count(decl) == 1, decl
    src = src.replace(decl, decl.replace('static inline ', 'static inline ' + AI))

old = """    for (int j = m->C - 1; j > 0; j--) slot[j] = slot[j - 1];
    slot[0] = (uint32_t)pos + 1;"""
new = """    if (__builtin_expect(m->C == 4, 1)) {
        slot[3] = slot[2]; slot[2] = slot[1]; slot[1] = slot[0];
    } else {
        for (int j = m->C - 1; j > 0; j--) slot[j] = slot[j - 1];
    }
    slot[0] = (uint32_t)pos + 1;"""
assert src.count(old) == 1
src = src.replace(old, new)

old = """    uint32_t probe = ld32(s + pos);
    /* repeat offsets first */"""
new = """    uint32_t probe = ld32(s + pos);
    uint64_t probe8 = ld64(s + pos);
    /* repeat offsets first */"""
assert src.count(old) == 1
src = src.replace(old, new)

old = """        uint32_t h = (m->hb == 8) ? hash8(ld64(s + pos), m->HB)
                                  : hash4(ld32(s + pos), m->HB);"""
new = """        uint32_t h = (m->hb == 8) ? hash8(probe8, m->HB)
                                  : hash4(probe, m->HB);"""
assert src.count(old) == 1
src = src.replace(old, new)

old = """                for (int r = m.reps - 1; r > 0; r--) m.repv[r] = m.repv[r - 1];
                m.repv[0] = off;"""
new = """                if (__builtin_expect(m.reps == 8, 1)) {
                    m.repv[7] = m.repv[6]; m.repv[6] = m.repv[5];
                    m.repv[5] = m.repv[4]; m.repv[4] = m.repv[3];
                    m.repv[3] = m.repv[2]; m.repv[2] = m.repv[1];
                    m.repv[1] = m.repv[0];
                } else {
                    for (int r = m.reps - 1; r > 0; r--) m.repv[r] = m.repv[r - 1];
                }
                m.repv[0] = off;"""
assert src.count(old) == 1
src = src.replace(old, new)

Path('/home/timmy/echo/swarm/s01/fastlz_v3.c').write_text(src)
print('wrote fastlz_v3.c')
