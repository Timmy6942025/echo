import re, sys
p = "/home/timmy/echo/swarm/s13/fastlz.c"
s = open(p).read()
start = s.index("size_t FLZ_compress(const uint8_t *src")
end = s.index("/* ------------------------------------------------------------------ */\n/* public decompress", start)
new = r'''size_t FLZ_compress(const uint8_t *src, size_t n, uint8_t *dst, size_t cap,
                    const FLZParams *p) {
    g_error = "ok";
#ifdef FLZ_STATS
    st_ll = st_lit = st_ml = st_of = 0;
#endif
    FLZParams local;
    if (!p) { FLZ_defaults(&local); p = &local; }
    if (cap < 32) { g_error = "small buffer"; return 0; }

    uint8_t *lits = (uint8_t *)malloc(BLOCK_SIZE + 1);
    if (!lits) { g_error = "oom lits"; return 0; }

    uint8_t *h = dst;
    memset(h, 0, 10 + TABLE_GAP);
    h[0] = 'F'; h[1] = 'L'; h[2] = 'Z'; h[3] = '2';
    st32(h + 4, (uint32_t)n);
    h[8] = (uint8_t)((p->litCtx ? 1 : 0) | ((p->ofExact & 3) << 1) |
                     ((p->nearRep ? 1 : 0) << 6));
    h[9] = (uint8_t)p->reps;

    /* Body starts after a reserved gap for the three global small tables.
     * The gap is patched in once all blocks have been parsed. */
    uint8_t *body = h + 10 + TABLE_GAP;
    if (body + 64 > dst + cap) { free(lits); g_error = "header space"; return 0; }
    uint8_t *out = body;

    uint32_t gll[NLL] = {0}, gml[NML] = {0}, gof[256] = {0};
    uint8_t prev_l0[256] = {0}, prev_l1[256] = {0};
    HuffEnc ell, eml, eof;              /* global small-table encoders */
    int small_ready = 0;
    size_t pos = 0;

    while (pos < n) {
        size_t blen = n - pos;
        if (blen > BLOCK_SIZE) blen = BLOCK_SIZE;
        size_t nl = 0;
        Freqs fr;
#ifdef FLZ_STATS
        struct timespec tp0, tp1; clock_gettime(CLOCK_MONOTONIC, &tp0);
#endif
        Seq *seq = parse(src + pos, blen, p, lits, &fr, &nl);
#ifdef FLZ_STATS
        clock_gettime(CLOCK_MONOTONIC, &tp1);
        fprintf(stderr, "parse %.3f ms\n",
                (tp1.tv_sec-tp0.tv_sec)*1e3 + (tp1.tv_nsec-tp0.tv_nsec)/1e6);
#endif
        if (!seq) { free(lits); return 0; }

        /* The LL/ML/OF distributions are stationary; freeze them from the
         * first block so a single table set covers the whole stream. */
        if (!small_ready) {
            uint8_t lll[64] = {0}, mml[64] = {0}, ofl[256] = {0};
            huff_lengths(fr.ll, NLL, lll, SMALL_MAXBITS);
            huff_lengths(fr.ml, NML, mml, SMALL_MAXBITS);
            huff_lengths(fr.of, 256, ofl, SMALL_MAXBITS);
            huff_enc_init(&ell, lll, NLL);
            huff_enc_init(&eml, mml, NML);
            huff_enc_init(&eof, ofl, 256);
            small_ready = 1;
        }

        /* Per-block literal tables, delta-coded against the prior block. */
        uint8_t l0[256] = {0}, l1[256] = {0};
        huff_lengths(fr.lit[0], 256, l0, LIT_MAXBITS);
        if (p->litCtx) huff_lengths(fr.lit[1], 256, l1, LIT_MAXBITS);
        out += put_table_delta(out, l0, prev_l0, 256);
        if (p->litCtx) out += put_table_delta(out, l1, prev_l1, 256);
        memcpy(prev_l0, l0, 256);
        if (p->litCtx) memcpy(prev_l1, l1, 256);

        HuffEnc eh0, eh1;
        huff_enc_init(&eh0, l0, 256);
        if (p->litCtx) huff_enc_init(&eh1, l1, 256);

        BitW bw = { out, dst + cap, 0, 0 };
        size_t litpos = 0;
        for (uint64_t i = 0; i < fr.nseq; i++) {
            const Seq *s = &seq[i];
            int lc = ll_code(s->litlen);
#ifdef FLZ_STATS
            st_ll += ell.packed[lc] >> 16; st_ll += LL_BITS[lc];
#endif
            bw_sym(&bw, &ell, lc);
            bw_put(&bw, s->litlen - LL_BASE[lc], LL_BITS[lc]);
            const HuffEnc *eh = (p->litCtx && s->ctx) ? &eh1 : &eh0;
            for (uint32_t k = 0; k < s->litlen; k++) {
#ifdef FLZ_STATS
                st_lit += eh->packed[lits[litpos]] >> 16;
#endif
                bw_sym(&bw, eh, lits[litpos++]);
            }
            if (s->ml == 0) {
#ifdef FLZ_STATS
                st_ml += eml.packed[0] >> 16;
#endif
                bw_sym(&bw, &eml, 0);
                continue;
            }
            int mc = ml_code(s->ml);
#ifdef FLZ_STATS
            st_ml += eml.packed[mc] >> 16; st_ml += ML_BITS[mc];
            st_of += eof.packed[s->code] >> 16;
            if (s->rep == 255) st_of += s->delta ? 5 : of_nbits(s->code, p->reps, p->ofExact, p->nearRep);
#endif
            bw_sym(&bw, &eml, mc);
            bw_put(&bw, s->ml - ML_BASE[mc], ML_BITS[mc]);
            bw_sym(&bw, &eof, s->code);
            if (s->rep == 255) {
                if (s->delta) {
                    bw_put(&bw, (uint32_t)(s->delta + 16) & 31u, 5);
                } else {
                    int nb = of_nbits(s->code, p->reps, p->ofExact, p->nearRep);
                    if (nb) bw_put(&bw, (s->off - 1) & ((1u << nb) - 1u), nb);
                }
            }
        }
        bw_flush(&bw);                  /* byte-align at every block edge */
        out = bw.p;
        free(seq);
        pos += blen;
    }

    /* Patch the global small tables into the reserved header gap. */
    if (!small_ready) {                 /* n == 0 */
        free(lits);
        memset(h + 10, 0, 5);
        return 10 + 5;
    }
    uint8_t small[TABLE_GAP], *sp = small;
    {
        uint8_t lll[64] = {0}, mml[64] = {0}, ofl[256] = {0};
        /* rebuild lengths from the encoders' length arrays */
        for (int i = 0; i < NLL; i++) lll[i] = 0 /* filled below */;
    }
    /* huff_enc_init stored lengths in h->len; read them back. */
    {
        uint8_t lll[64] = {0}, mml[64] = {0}, ofl[256] = {0};
        memcpy(lll, ell.len, NLL);
        memcpy(mml, eml.len, NML);
        memcpy(ofl, eof.len, 256);
        sp += put_table(sp, lll, NLL);
        sp += put_table(sp, mml, NML);
        sp += put_table(sp, ofl, 256);
    }
    size_t small_len = (size_t)(sp - small);
    if (small_len > TABLE_GAP) { g_error = "table gap"; free(lits); return 0; }
    size_t body_len = (size_t)(out - body);
    memmove(h + 10 + small_len, body, body_len);
    memcpy(h + 10, small, small_len);
    free(lits);
    return 10 + small_len + body_len;
}

'''
s = s[:start] + new + s[end:]
open(p, "w").write(s)
print("replaced compress", len(new))
