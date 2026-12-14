#!/usr/bin/env python3
"""Generate fastlz_v6.c: v3 + 8-byte probe reused by every match comparison."""
from pathlib import Path
src = Path('/home/timmy/echo/swarm/s01/fastlz_v3.c').read_text()

anchor = """    while (i < max && a[i] == b[i]) i++;
    return i;
}

"""
helpers = """    while (i < max && a[i] == b[i]) i++;
    return i;
}

/* Extension when the first 8 bytes are already known to be equal. */
static inline __attribute__((always_inline)) int match_len_from8(const uint8_t *a,
                                                                const uint8_t *b,
                                                                int max) {
    int i = 8;
    while (i + 8 <= max) {
        uint64_t x = ld64(a + i) ^ ld64(b + i);
        if (x) return i + (__builtin_ctzll(x) >> 3);
        i += 8;
    }
    while (i < max && a[i] == b[i]) i++;
    return i;
}

/* Compare candidate b against source a using the already-loaded 8-byte
 * probe at a.  Returns the first mismatch (clamped to lim), or lim if the
 * whole window matches.  Identical result to match_len(), but the first
 * 8-byte load and xor are shared across all candidates at this position. */
static inline __attribute__((always_inline)) int match_fast(const uint8_t *a,
                                                           const uint8_t *b,
                                                           uint32_t probe4,
                                                           uint64_t probe8,
                                                           int have8, int lim) {
    if (__builtin_expect(have8, 1)) {
        uint64_t x = ld64(b) ^ probe8;
        if (x) {
            int l = __builtin_ctzll(x) >> 3;
            return l > lim ? lim : l;
        }
        if (lim <= 8) return lim;
        return match_len_from8(a, b, lim);
    }
    if (ld32(b) != probe4) return 0;
    return match_len(a, b, lim);
}

"""
assert src.count(anchor) == 1
src = src.replace(anchor, helpers, 1)

old = """    uint32_t probe = ld32(s + pos);
    uint64_t probe8 = ld64(s + pos);
    /* repeat offsets first */"""
new = """    uint32_t probe = ld32(s + pos);
    int have8 = (pos + 8 <= m->n);
    uint64_t probe8 = have8 ? ld64(s + pos) : 0;
    /* repeat offsets first */"""
assert src.count(old) == 1
src = src.replace(old, new)

old = """        if (ld32(s + pos - d) != probe) continue;
        int lim = max; if ((uint32_t)lim > d) lim = (int)d;
        int l = match_len(s + pos, s + pos - d, lim);
        if (l > best) { best = best = best; }"""
# placeholder; real replacement below
old = """        if (ld32(s + pos - d) != probe) continue;
        int lim = max; if ((uint32_t)lim > d) lim = (int)d;
        int l = match_len(s + pos, s + pos - d, lim);
        if (l > best) { best = l; bestOff = d; bestRep = r; }"""
new = """        int lim = max; if ((uint32_t)lim > d) lim = (int)d;
        int l = match_fast(s + pos, s + pos - d, probe, probe8, have8, lim);
        if (l < 4) continue;
        if (l > best) { best = l; bestOff = d; bestRep = r; }"""
assert src.count(old) == 1, 'reps'
src = src.replace(old, new)

old = """        uint32_t h = (m->hb == 8) ? hash8(probe8, m->HB)
                                  : hash4(probe, m->HB);"""
new = """        uint32_t h = (m->hb == 8)
                   ? (have8 ? hash8(probe8, m->HB) : hash8(ld64(s + pos), m->HB))
                   : hash4(probe, m->HB);"""
assert src.count(old) == 1
src = src.replace(old, new)

old = """            if (ld32(s + q) != probe) continue;
            int lim = max; if ((uint32_t)lim > d) lim = (int)d;
            int l = match_len(s + pos, s + q, lim);
            if (l > best || (l == best && l > 0 && bestRep >= 0 && d < bestOff)) {"""
new = """            int lim = max; if ((uint32_t)lim > d) lim = (int)d;
            int l = match_fast(s + pos, s + q, probe, probe8, have8, lim);
            if (l < 4) continue;
            if (l > best || (l == best && l > 0 && bestRep >= 0 && d < bestOff)) {"""
assert src.count(old) == 1, 'cand'
src = src.replace(old, new)

Path('/home/timmy/echo/swarm/s01/fastlz_v6.c').write_text(src)
print('wrote fastlz_v6.c')
