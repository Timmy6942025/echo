/* Compact FastLZ container -- s20 experiment, never linked into core. */
#include "fastlz_container.h"
#include "fastlz.h"

#include <stdlib.h>
#include <string.h>

static const char *flcb_err = "ok";
const char *FLCB_error(void) { return flcb_err; }

static void put_uvar(uint8_t *p, size_t *pos, uint64_t v) {
    do {
        uint8_t b = (uint8_t)(v & 0x7f);
        v >>= 7;
        if (v) b |= 0x80;
        p[(*pos)++] = b;
    } while (v);
}
static int get_uvar(const uint8_t *p, size_t n, size_t *pos, uint64_t *v) {
    uint64_t x = 0;
    int shift = 0;
    for (size_t i = 0; i < n && i < 10; i++) {
        uint8_t b = p[i];
        x |= (uint64_t)(b & 0x7f) << shift;
        if (!(b & 0x80)) { *pos = i + 1; *v = x; return 0; }
        shift += 7;
    }
    return -1;
}

static const int NSYM[5] = { 256, 256, 49, 40, 256 };

/* Parse the five canonical tables emitted by fastlz.c put_table(). */
static int parse_tables(const uint8_t *p, size_t n, size_t *pos,
                        uint8_t lens[5][256]) {
    size_t q = 10; /* skip the FLZ1 magic/len/flags header */
    for (int t = 0; t < 5; t++) {
        if (q + 2 > n) return -1;
        unsigned cnt = p[q] | ((unsigned)p[q + 1] << 8);
        q += 2;
        if (cnt > (unsigned)NSYM[t] || q + 2u * cnt > n) return -1;
        memset(lens[t], 0, 256);
        for (unsigned i = 0; i < cnt; i++) {
            unsigned sym = p[q++], l = p[q++];
            if (sym >= (unsigned)NSYM[t] || l == 0 || l > 11) return -1;
            lens[t][sym] = (uint8_t)l;
        }
    }
    *pos = q;
    return 0;
}

/* Rebuild a standard FLZ1 header from saved code lengths. */
static size_t build_header(uint8_t *hdr, size_t rawlen, uint8_t flags,
                           uint8_t reps, uint8_t lens[5][256]) {
    size_t q = 0;
    hdr[q++] = 'F'; hdr[q++] = 'L'; hdr[q++] = 'Z'; hdr[q++] = '1';
    hdr[q++] = (uint8_t)rawlen; hdr[q++] = (uint8_t)(rawlen >> 8);
    hdr[q++] = (uint8_t)(rawlen >> 16); hdr[q++] = (uint8_t)(rawlen >> 24);
    hdr[q++] = flags; hdr[q++] = reps;
    for (int t = 0; t < 5; t++) {
        unsigned cnt = 0;
        for (int i = 0; i < NSYM[t]; i++) if (lens[t][i]) cnt++;
        hdr[q++] = (uint8_t)cnt; hdr[q++] = (uint8_t)(cnt >> 8);
        for (int i = 0; i < NSYM[t]; i++)
            if (lens[t][i]) { hdr[q++] = (uint8_t)i; hdr[q++] = lens[t][i]; }
    }
    return q;
}

static int same_tables(const uint8_t a[5][256], const uint8_t b[5][256]) {
    for (int t = 0; t < 5; t++)
        if (memcmp(a[t], b[t], 256)) return 0;
    return 1;
}

/* Exact lz profile from cli.c, so sizes match the shipped "enc ... lz". */
static void flz_params(FLZParams *p) {
    FLZ_defaults(p);
    p->hashBits = 11; p->candidates = 4; p->minMatch = 5;
    p->lazy = 2; p->reps = 8; p->insLimit = 4; p->hashBytes = 8;
    p->ofExact = 2;
}

size_t FLCB_compress(const uint8_t *src, size_t n, uint8_t *dst, size_t cap,
                     FLCBTableSet *ts) {
    flcb_err = "ok";
    if (cap < 4) { flcb_err = "cap"; return 0; }

    /* Raw fallback: always valid, and usually smallest for tiny messages. */
    size_t pos = 0;
    dst[pos++] = (uint8_t)(0x10 | FLCB_MODE_RAW);
    put_uvar(dst, &pos, n);
    if (pos + n > cap) { flcb_err = "cap-raw"; return 0; }
    memcpy(dst + pos, src, n);
    size_t rawlen = pos + n;

    FLZParams p; flz_params(&p);
    /* fastlz.c checks `q + 4096 <= dst + cap` AFTER writing the tables,
     * so FLZ_compressBound(n) = n+4096 is not always enough headroom. */
    size_t tmpcap = FLZ_compressBound(n) + 8192;
    uint8_t *tmp = (uint8_t *)malloc(tmpcap);
    if (!tmp) { flcb_err = "oom"; return rawlen; }
    size_t c = FLZ_compress(src, n, tmp, tmpcap, &p);
    if (!c) { free(tmp); flcb_err = FLZ_error(); return rawlen; }

    uint8_t lens[5][256]; size_t tp;
    if (parse_tables(tmp, c, &tp, lens)) {
        free(tmp); flcb_err = "parse"; return rawlen;
    }
    size_t bits = c - tp;

    /* Shared mode is legal only when this message's optimal Huffman table
     * is byte-identical to the cached one. */
    int share = ts && ts->valid && ts->flags == tmp[8] &&
                ts->reps == tmp[9] && same_tables(lens, ts->lens);

    size_t q = 0;
    unsigned mode;
    if (share) {
        dst[q++] = (uint8_t)(0x10 | FLCB_MODE_SHARED);
        put_uvar(dst, &q, n);
        if (q + bits > cap) { free(tmp); flcb_err = "cap-shared"; return rawlen; }
        memcpy(dst + q, tmp + tp, bits);
        q += bits;
        mode = FLCB_MODE_SHARED;
    } else {
        dst[q++] = (uint8_t)(0x10 | FLCB_MODE_OWN);
        put_uvar(dst, &q, n);
        dst[q++] = tmp[8];
        dst[q++] = tmp[9];
        for (int t = 0; t < 5; t++) {
            unsigned cnt = 0;
            for (int i = 0; i < NSYM[t]; i++) if (lens[t][i]) cnt++;
            put_uvar(dst, &q, cnt);
            for (int i = 0; i < NSYM[t]; i++)
                if (lens[t][i]) {
                    dst[q++] = (uint8_t)i;
                    dst[q++] = lens[t][i];
                }
        }
        if (q + bits > cap) { free(tmp); flcb_err = "cap-own"; return rawlen; }
        memcpy(dst + q, tmp + tp, bits);
        q += bits;
        mode = FLCB_MODE_OWN;
    }

    if (ts && mode == FLCB_MODE_OWN) {
        ts->hdr_len = build_header(ts->hdr, n, tmp[8], tmp[9], lens);
        memcpy(ts->lens, lens, sizeof(ts->lens));
        ts->flags = tmp[8]; ts->reps = tmp[9]; ts->valid = 1;
    }
    free(tmp);

    /* If the FLZ container is bigger than raw bytes, emit raw instead.
     * Only overwrite the prefix; the raw variant was written above and is
     * still available in dst, so recompute it here for clarity. */
    if (rawlen <= q) {
        pos = 0;
        dst[pos++] = (uint8_t)(0x10 | FLCB_MODE_RAW);
        put_uvar(dst, &pos, n);
        memcpy(dst + pos, src, n);
        return rawlen;
    }
    return q;
}

size_t FLCB_decompress(const uint8_t *src, size_t n, uint8_t *dst, size_t cap,
                       FLCBTableSet *ts) {
    flcb_err = "ok";
    if (n < 2 || (src[0] >> 4) != 1) { flcb_err = "magic"; return 0; }
    int mode = src[0] & 3;
    size_t pos = 1, u;
    uint64_t rawlen64 = 0;
    if (get_uvar(src + pos, n - pos, &u, &rawlen64) || rawlen64 > cap) {
        flcb_err = "len"; return 0;
    }
    pos += u;
    size_t rawlen = (size_t)rawlen64;

    if (mode == FLCB_MODE_RAW) {
        if (n - pos < rawlen) { flcb_err = "trunc-raw"; return 0; }
        memcpy(dst, src + pos, rawlen);
        return rawlen;
    }

    uint8_t *flat = NULL;
    const uint8_t *bitstream;
    size_t bits;
    if (mode == FLCB_MODE_OWN) {
        if (pos + 2 > n) { flcb_err = "flags"; return 0; }
        uint8_t flags = src[pos++], reps = src[pos++];
        uint8_t lens[5][256];
        for (int t = 0; t < 5; t++) {
            uint64_t cnt64 = 0;
            size_t cu;
            if (get_uvar(src + pos, n - pos, &cu, &cnt64)) { flcb_err = "cnt"; return 0; }
            pos += cu;
            if (cnt64 > (uint64_t)NSYM[t]) { flcb_err = "cnt-range"; return 0; }
            memset(lens[t], 0, 256);
            for (uint64_t i = 0; i < cnt64; i++) {
                if (pos + 2 > n) { flcb_err = "table-trunc"; return 0; }
                unsigned sym = src[pos++], l = src[pos++];
                if (sym >= (unsigned)NSYM[t] || l == 0 || l > 11) {
                    flcb_err = "sym"; return 0;
                }
                lens[t][sym] = (uint8_t)l;
            }
        }
        uint8_t hdr[4096];
        size_t hl = build_header(hdr, rawlen, flags, reps, lens);
        flat = (uint8_t *)malloc(hl + (n - pos) + 32);
        if (!flat) { flcb_err = "oom"; return 0; }
        memcpy(flat, hdr, hl);
        memcpy(flat + hl, src + pos, n - pos);
        if (ts) {
            memcpy(ts->hdr, hdr, hl);
            ts->hdr_len = hl;
            memcpy(ts->lens, lens, sizeof(ts->lens));
            ts->flags = flags; ts->reps = reps; ts->valid = 1;
        }
        bitstream = flat; bits = hl + (n - pos);
    } else if (mode == FLCB_MODE_SHARED) {
        if (!ts || !ts->valid) { flcb_err = "no-table-set"; return 0; }
        flat = (uint8_t *)malloc(ts->hdr_len + (n - pos) + 32);
        if (!flat) { flcb_err = "oom3"; return 0; }
        memcpy(flat, ts->hdr, ts->hdr_len);
        flat[4] = (uint8_t)rawlen; flat[5] = (uint8_t)(rawlen >> 8);
        flat[6] = (uint8_t)(rawlen >> 16); flat[7] = (uint8_t)(rawlen >> 24);
        memcpy(flat + ts->hdr_len, src + pos, n - pos);
        bitstream = flat; bits = ts->hdr_len + (n - pos);
    } else { flcb_err = "mode"; return 0; }

    size_t got = FLZ_decompress(bitstream, bits, dst, cap);
    if (got != rawlen) {
        if (!got) flcb_err = FLZ_error();
        else flcb_err = "len-mismatch";
    } else flcb_err = "ok";
    free(flat);
    return got;
}
