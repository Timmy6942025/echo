#!/usr/bin/env python3
"""Generate fastlz_v5.c: v3 plus skip the already-verified first 4 bytes in match_len."""
from pathlib import Path
src = Path('/home/timmy/echo/swarm/s01/fastlz_v3.c').read_text()

old = """static inline __attribute__((always_inline)) int match_len(const uint8_t *a, const uint8_t *b, int max) {
    int i = 0;
    while (i + 8 <= max) {
        uint64_t x = ld64(a + i) ^ ld64(b + i);
        if (x) return i + (__builtin_ctzll(x) >> 3);
        i += 8;
    }
    while (i < max && a[i] == b[i]) i++;
    return i;
}
"""
new = """static inline  __attribute__((always_inline)) int match_len(const uint8_t *a, const uint8_t *b, int max) {
    int i = 0;
    while (i + 8 <= max) {
        uint64_t x = ld64(a + i) ^ ld64(b + i);
        if (x) return i + (__builtin_ctzll(x) >> 3);
        i += 8;
    }
    while (i < max && a[i] == b[i]) i++;
    return i;
}

/* Same as match_len() when bytes [0..3] are known equal (ld32 probe check). */
static inline __attribute__((always_inline)) int match_len_at4(const uint8_t *a,
                                                              const uint8_t *b,
                                                              int max) {
    if (max <= 4) return max;
    int i = 4;
    while (i + 8 <= max) {
        uint64_t x = ld64(a + i) ^ ld64(b + i);
        if (x) return i + (__builtin_ctzll(x) >> 3);
        i += 8;
    }
    while (i < max && a[i] == b[i]) i++;
    return i;
}
"""
assert src.count(old) == 1, 'match_len'
src = src.replace(old, new)

# reps loop in mc_find
old = """        if (__builtin_expect(d == 0 || d > pos, 0)) continue;
        if (ld32(s + pos - d) != probe) continue;
        int lim = max; if ((uint32_t)lim > d) lim = (int)d;
        int l = match_len(s + pos, s + pos - d, lim);"""
new = """        if (__builtin_expect(d == 0 || d > pos, 0)) continue;
        if (ld32(s + pos - d) != probe) continue;
        int lim = max; if ((uint32_t)lim > d) lim = (int)d;
        int l = match_len_at4(s + pos, s + pos - d, lim);"""
assert src.count(old) == 1, 'reps in mc_find'
src = src.replace(old, new)

# hash candidate loop in mc_find
old = """            if (ld32(s + q) != probe) continue;
            int lim = max; if ((uint32_t)lim > d) lim = (int)d;
            int l = match_len(s + pos, s + q, lim);"""
new = """            if (ld32(s + q) != probe) continue;
            int lim = max; if ((uint32_t)lim > d) lim = (int)d;
            int l = match_len_at4(s + pos, s + q, lim);"""
assert src.count(old) == 1, 'cand in mc_find'
src = src.replace(old, new)

Path('/home/timmy/echo/swarm/s01/fastlz_v5.c').write_text(src)
print('wrote fastlz_v5.c')
