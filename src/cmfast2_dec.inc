    u8 g = (u8)++m->gen;
    if (!g) { memset(m->ex, 0, 256); g = (u8)(m->gen = 1); }
    m->ex_n = 0;
    u32 mpred = 0;
    int mhas = 0;
    if (USE_MATCH) mhas = match_pred(m, &mpred);
    if (mhas && m->mrun >= MATCH_ENGAGE) {
        int bucket = mbucket(m->mrun);
        u32 p12 = m->mp_p[bucket];
        int hit = dec_bit(r, p12);
        mp_update(m, (u32)bucket, hit);
        if (hit) {
            u8 b = (u8)mpred;
            push_byte_t(m, b, ORDER, USE_MATCH, REC);
            match_after(m, 1, b, b);
            return b;
        }
        excl_add(m, mpred);
    }
    u32 c1 = m->prev1;
    int out = -1, kc = 0, nupd = NK;
    Ctx *kc_ctx = NULL; u32 kc_idx = 0;
    Ctx *chain[MAXORD + 1];
    u32 bkt[MAXORD + 1], tg[MAXORD + 1];
#pragma GCC unroll 8
    for (int j = 0; j < NK; j++) {
        int k = KL[j];
        Ctx *c;
        if (k == 2) {
            c = &m->tab2[((u32)m->prev2 << 8) | m->prev1];
        } else {
            u32 bucket, tag;
            ctx_slot(m, k, &bucket, &tag);
            bkt[k] = bucket; tg[k] = tag;
            c = ctx_find(m, bucket, tag, 0);
        }
        chain[k] = c;
        if (!c) continue;
        u32 n = CTX_NSYM(c);
        if (!n) continue;
        const u16 *pl = ctx_pl(m, c, n);
        u32 tot, neff; int has_excl;
        ctx_tot_excl(m, c, pl, n, &tot, &neff, &has_excl);
        if (!tot) continue;
        u32 idx = esc_idx(k, n, tot);
        int escaped = dec_bit(r, esc_p12(m->esc_p[idx]));
        esc_upd(m, idx, escaped);
        if (!escaped) {
            u32 sym, cumprod = 0, freq = 1, symidx = 0;
            if (neff == 1) {
                sym = only_sym_excl(pl, n, m, has_excl, &symidx);
            } else if (n == 2 && !has_excl) {
                u32 v0 = pl[0], v1 = pl[1];
                u32 s0 = v0 & 0xFF, s1 = v1 & 0xFF;
                u32 c0 = v0 >> 8, c1v = v1 >> 8;
                u32 rd = sym_rd(r, tot);
                if (r->code < c0 * rd) { sym = s0; symidx = 0; dec_sym_done(r, 0, c0, rd); }
                else { sym = s1; symidx = 1; dec_sym_done(r, c0 * rd, c1v, rd); }
            } else {
                u32 rd = sym_rd(r, tot);
                if (!has_excl)
                    sym = scan_find_noexcl(m, c, pl, n, rd, r->code, &cumprod, &freq, &symidx);
                else
                    sym = scan_find_excl(m, c, (u16 *)pl, n, rd, r->code, &cumprod, &freq, &symidx);
                dec_sym_done(r, cumprod, freq, rd);
            }
            out = (int)sym; kc = k; kc_ctx = c; kc_idx = symidx;
            nupd = j;
            break;
        }
        excl_add_list(m, pl, n);
    }
    if (out < 0) out = dec_o1_o0_fb(m, r, g, c1);
    u8 b = (u8)out;
    if (!kc) {
        o0_update(m, b);
        if (m->pos >= 1) o1_update(m, c1, b);
    }
    if (kc) {
        ctx_update_idx(m, kc_ctx, kc_idx);
#pragma GCC unroll 8
        for (int j = nupd - 1; j >= 0; j--) {
            int k = KL[j];
            Ctx *c = chain[k];
            if (k != 2 && (!c || c->tag != tg[k])) c = ctx_find(m, bkt[k], tg[k], 1);
            ctx_add_slow(m, c, b);
        }
    } else {
#pragma GCC unroll 8
        for (int j = NK - 1; j >= 0; j--) {
            int k = KL[j];
            Ctx *c = chain[k];
            if (k != 2 && (!c || c->tag != tg[k])) c = ctx_find(m, bkt[k], tg[k], 1);
            ctx_add_slow(m, c, b);
        }
    }
    push_byte_t(m, b, ORDER, USE_MATCH, REC);
    if (USE_MATCH) match_after(m, mhas, (u8)mpred, b);
    return b;
