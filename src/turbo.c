/* Turbo: fast LZ token codec (speed profile).
 *
 * Tokens are byte-aligned: one control byte holds literal length (high
 * nibble) and match length minus 4 (low nibble). 15 in either nibble means
 * "read extension bytes". A match is followed by a 16-bit little-endian
 * distance. Distances 0xFFFC..0xFFFF are reserved for the four repeat
 * offsets; the current encoder emits plain distances only.  (A repeat
 * probe on hash miss was measured and rejected: −1% size for −20–40%
 * encode speed, flipping the zstd-1 encode wins; see SPEC.md.)
 *
 * The match table is deliberately small (4 KB): it stays resident in L1 and
 * a five-byte CRC32C hash rejects the extra collisions.  This is ~45% faster
 * than the previous 8 K-entry table on text and wins every speed corpus,
 * at the cost of a somewhat larger turbo stream.  (2 K/4 K-entry tables
 * were measured and rejected under the no-regression gate: −5% size for
 * −8% text encode at 2 K, and a coin-flip text encode at 4 K; see SPEC.md.)
 */
#include "turbo.h"

#include <stdlib.h>
#include <string.h>

#if defined(__ARM_FEATURE_CRC32)
#include <arm_acle.h>
#define TURBO_CRC_HASH 1
#else
#define TURBO_CRC_HASH 0
#endif

#define TURBO_HB      10          /* hash table bits (1 K entries, 4 KB) */
#define TURBO_MIN     5           /* minimum match length */
#define TURBO_MAXDIST 0xFFFBu     /* largest plain distance */
#define TURBO_REPS    4

static const char *g_turbo_error = "ok";

const char *TURBO_error(void) { return g_turbo_error; }

size_t TURBO_compressBound(size_t n) { return n + n / 8 + 256; }

static inline uint32_t t_ld32(const uint8_t *p) {
    uint32_t v;
    memcpy(&v, p, 4);
    return v;
}

static inline uint64_t t_ld64(const uint8_t *p) {
    uint64_t v;
    memcpy(&v, p, 8);
    return v;
}

static inline int t_mlen(const uint8_t *a, const uint8_t *b, int max) {
    int i = 0;
    while (i + 8 <= max) {
        uint64_t x = t_ld64(a + i) ^ t_ld64(b + i);
        if (x) return i + (__builtin_ctzll(x) >> 3);
        i += 8;
    }
    while (i < max && a[i] == b[i]) i++;
    return i;
}

/* Hash the five-byte prefix (the minimum match length).  Hashing only four
 * bytes lets positions with a different fifth byte evict useful candidates;
 * exact five-byte hashing is both smaller and faster on text-like data.
 * ARMv8 CRC32C is the fast path; the multiply is a portable fallback. */
static inline uint32_t t_hash(const uint8_t *p, uint32_t p4, size_t rem) {
#if TURBO_CRC_HASH
    (void)rem;
    return __crc32cb(__crc32cw(0, p4), p[4]) >> (32 - TURBO_HB);
#else
    (void)p4;
    uint64_t v;
    if (rem >= 8) v = t_ld64(p) & 0xFFFFFFFFFFULL;
    else { v = 0; memcpy(&v, p, 5); }
    return (uint32_t)((v * 0x9E3779B97F4A7C15ULL) >> (64 - TURBO_HB));
#endif
}

static inline uint8_t *t_put_ext(uint8_t *op, uint32_t v) {
    while (v >= 255) { *op++ = 255; v -= 255; }
    *op++ = (uint8_t)v;
    return op;
}

size_t TURBO_compress(const uint8_t *src, size_t n, uint8_t *dst, size_t cap) {
    g_turbo_error = "ok";
    if (!src || !dst) { g_turbo_error = "null"; return 0; }
    if (n > 0xFFFFFFFFu) { g_turbo_error = "too large"; return 0; }
    if (cap < TURBO_compressBound(n)) { g_turbo_error = "dst too small"; return 0; }

    uint8_t *op = dst;
    memcpy(op, "FLT1", 4);
    uint32_t rl = (uint32_t)n;
    memcpy(op + 4, &rl, 4);
    op += 8;

    uint32_t *tab = (uint32_t *)malloc(((size_t)1 << TURBO_HB) * sizeof(uint32_t));
    if (!tab) { g_turbo_error = "oom"; return 0; }
    memset(tab, 0xFF, ((size_t)1 << TURBO_HB) * sizeof(uint32_t));

    size_t ip = 0, anchor = 0;
    uint32_t misses = 0;
    while (ip + TURBO_MIN <= n) {
        uint32_t p4 = t_ld32(src + ip);
        uint32_t h = t_hash(src + ip, p4, n - ip);
        uint32_t cand = tab[h];
        tab[h] = (uint32_t)ip;

        int best = 0;
        uint32_t bo = 0;
        if (cand != 0xFFFFFFFFu) {
            uint32_t q = cand;
            uint32_t d = (uint32_t)ip - q;
            const uint8_t *bb = src + q;
            if (d <= TURBO_MAXDIST && t_ld32(bb) == p4 &&
                bb[4] == src[ip + 4]) {
                int l;
                {
                    const uint8_t *aa = src + ip;
                    int mx = (int)(n - ip);
                    if (mx < 9) {
                        int ii = 5;
                        while (ii < mx && aa[ii] == bb[ii]) ii++;
                        l = ii;
                    } else {
                        uint32_t x32 = t_ld32(aa + 5) ^ t_ld32(bb + 5);
                        if (x32 & 0xFFFFFFu)
                            l = 5 + (int)(__builtin_ctz(x32) >> 3);
                        else
                            l = 8 + t_mlen(aa + 8, bb + 8, mx - 8);
                    }
                }
                if (l > best) { best = l; bo = d; }
            }
        }
        if (best >= TURBO_MIN) {
            size_t ll = ip - anchor;
            uint32_t ml = (uint32_t)best;
            uint8_t *ctrl = op++;
            uint32_t lc = ll < 15 ? (uint32_t)ll : 15;
            uint32_t mc = (ml - 4) < 15 ? (ml - 4) : 15;
            *ctrl = (uint8_t)((lc << 4) | mc);
            if (lc == 15) op = t_put_ext(op, (uint32_t)(ll - 15));
            if (ll <= 16 && anchor + 16 <= n && op + 16 <= dst + cap) {
                memcpy(op, src + anchor, 16);
                op += ll;
            } else {
                memcpy(op, src + anchor, ll);
                op += ll;
            }
            uint16_t z = (uint16_t)bo;
            memcpy(op, &z, 2);
            op += 2;
            if (mc == 15) op = t_put_ext(op, ml - 4 - 15);
            ip += ml;
            anchor = ip;
            misses = 0;
            /* No table seed here: the next loop iteration inserts this
             * position itself, and seeding would overwrite the candidate
             * it is about to probe. */
        } else {
            ip += 1 + (misses >> 6);
            if (misses < 4096) misses++;
        }
    }

    size_t ll = n - anchor;
    uint8_t *ctrl = op++;
    uint32_t lc = ll < 15 ? (uint32_t)ll : 15;
    *ctrl = (uint8_t)(lc << 4);
    if (lc == 15) op = t_put_ext(op, (uint32_t)(ll - 15));
    memcpy(op, src + anchor, ll);
    op += ll;

    free(tab);
    return (size_t)(op - dst);
}

size_t TURBO_decompress(const uint8_t *src, size_t n, uint8_t *dst, size_t cap) {
    g_turbo_error = "ok";
    if (!src || !dst) { g_turbo_error = "null"; return 0; }
    if (n < 8 || memcmp(src, "FLT1", 4) != 0) { g_turbo_error = "bad magic"; return 0; }
    uint32_t raw;
    memcpy(&raw, src + 4, 4);
    if ((size_t)raw > cap) { g_turbo_error = "dst too small"; return 0; }

    const uint8_t *ip = src + 8;
    const uint8_t *lim = src + n;
    size_t out = 0;
    uint32_t rv[TURBO_REPS] = {1, 2, 4, 8};

    while (ip < lim && out < raw) {
        uint8_t ctrl = *ip++;
        uint32_t ll = ctrl >> 4;
        uint32_t ml = (uint32_t)(ctrl & 15) + 4;
        if (ll == 15) {
            uint32_t v = 0;
            while (ip < lim && *ip == 255) { v += 255; ip++; }
            if (ip >= lim) { g_turbo_error = "bad litlen"; return 0; }
            v += *ip++;
            ll = 15 + v;
        }
        if (ll > raw - out) { g_turbo_error = "lit overflow"; return 0; }
        if (ll > (size_t)(lim - ip)) { g_turbo_error = "truncated literals"; return 0; }
        {
            uint8_t *op = dst + out;
            if (ll <= 16 && out + 16 <= raw && ip + 16 <= lim)
                memcpy(op, ip, 16);
            else if (ll)
                memcpy(op, ip, ll);
            ip += ll;
            out += ll;
        }
        if (out == raw) break;
        if (ip + 2 > lim) { g_turbo_error = "bad offset"; return 0; }
        uint16_t z;
        memcpy(&z, ip, 2);
        ip += 2;
        if (ml == 19) {
            uint32_t v = 0;
            while (ip < lim && *ip == 255) { v += 255; ip++; }
            if (ip >= lim) { g_turbo_error = "bad matchlen"; return 0; }
            v += *ip++;
            ml += v;
        }
        if (ml > raw - out) { g_turbo_error = "match overflow"; return 0; }

        uint32_t d;
        if (z >= 0xFFFC) {
            uint32_t ri = 0xFFFFu - z;
            if (ri >= TURBO_REPS) { g_turbo_error = "bad rep"; return 0; }
            d = rv[ri];
            if (ri > 0) {
                uint32_t v = rv[ri];
                for (int r = (int)ri; r > 0; r--) rv[r] = rv[r - 1];
                rv[0] = v;
            }
        } else {
            d = z;
            if (d == 0 || d > out) { g_turbo_error = "bad distance"; return 0; }
            for (int r = TURBO_REPS - 1; r > 0; r--) rv[r] = rv[r - 1];
            rv[0] = d;
        }
        {
            uint8_t *op = dst + out;
            const uint8_t *mp = op - d;
            uint32_t k = 0;
            if (d >= 16) {
                if (ml <= 16) {
                    if (out + ml + 16 <= raw) {
                        memcpy(op, mp, 16);
                    } else {
                        while (k < ml) op[k] = mp[k], k++;
                    }
                } else {
                    while (k + 16 <= ml) {
                        memcpy(op + k, mp + k, 16);
                        k += 16;
                    }
                    if (out + ml + 16 <= raw) {
                        memcpy(op + k, mp + k, 16);
                        k = ml;
                    }
                    while (k < ml) op[k] = mp[k], k++;
                }
            } else if (d == 1) {
                memset(op, mp[0], ml);
            } else {
                for (k = 0; k < ml; k++) op[k] = mp[k];
            }
        }
        out += ml;
    }
    if (out != raw) { g_turbo_error = "short output"; return 0; }
    return out;
}
