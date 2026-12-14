p = "/home/timmy/echo/swarm/s13/fastlz.c"
s = open(p).read()
start = s.index("size_t FLZ_decompress(const uint8_t *src")
new = r'''size_t FLZ_decompress(const uint8_t *src, size_t n, uint8_t *dst, size_t cap) {
    g_error = "ok";
    init_tables();
    if (n < 16 || src[0] != 'F' || src[1] != 'L' || src[2] != 'Z' || src[3] != '2') {
        g_error = "bad magic"; return 0;
    }
    uint32_t raw = (uint32_t)(src[4] | (src[5] << 8) | (src[6] << 16) | ((uint32_t)src[7] << 24));
    if (raw > cap) { g_error = "dst too small"; return 0; }
    int litCtx = src[8] & 1;
    int ofmode = (src[8] >> 1) & 3;
    int nearRep = (src[8] >> 6) & 1;
    int reps = src[9];
    if (reps < 0 || reps > MAX_REPS) { g_error = "bad reps"; return 0; }

    uint8_t *padded = (uint8_t *)malloc(n + 32);
    if (!padded) { g_error = "oom padded"; return 0; }
    memcpy(padded, src, n);
    memset(padded + n, 0, 32);

    uint8_t lll[64] = {0}, mml[64] = {0}, ofl[256] = {0};
    size_t boff = 10, remain = n - 10, r;
    r = get_table(src + boff, lll, NLL, remain); if (r == (size_t)-1) goto fail; boff += r; remain -= r;
    r = get_table(src + boff, mml, NML, remain); if (r == (size_t)-1) goto fail; boff += r; remain -= r;
    r = get_table(src + boff, ofl, 256, remain); if (r == (size_t)-1) goto fail; boff += r; remain -= r;

    HuffDec dll, dml, dof;
    huff_dec_init(&dll, lll, NLL, ST_BITS);
    huff_dec_init(&dml, mml, NML, ST_BITS);
    huff_dec_init(&dof, ofl, 256, ST_BITS);

    uint8_t prev_l0[256] = {0}, prev_l1[256] = {0};
    size_t out = 0;
    while (out < raw) {
        size_t blen = raw - out;
        if (blen > BLOCK_SIZE) blen = BLOCK_SIZE;
        size_t btarget = out + blen;

        uint8_t l0[256] = {0}, l1[256] = {0};
        r = get_table_delta(src + boff, l0, prev_l0, 256, n - boff);
        if (r == (size_t)-1) goto fail; boff += r;
        if (litCtx) {
            r = get_table_delta(src + boff, l1, prev_l1, 256, n - boff);
            if (r == (size_t)-1) goto fail; boff += r;
        }
        memcpy(prev_l0, l0, 256);
        if (litCtx) memcpy(prev_l1, l1, 256);

        HuffDec dh0, dh1;
        huff_dec_init(&dh0, l0, 256, LT_BITS);
        if (litCtx) huff_dec_init(&dh1, l1, 256, LT_BITS);

        uint8_t *bstart = padded + boff;
        BitR br = { bstart, padded + n + 32, 0, 0 };
        uint32_t repv[MAX_REPS];
        for (int i = 0; i < MAX_REPS; i++)
            repv[i] = (uint32_t)(i ? (1u << (i > 20 ? 20 : i)) : 1u);
        int ctx = 0;                       /* reset at every block edge */

        while (out < btarget) {
            int lc = br_sym(&br, &dll);
            if (lc >= NLL) { g_error = "bad LL"; goto fail; }
            uint32_t litlen = LL_BASE[lc] + br_get(&br, LL_BITS[lc]);
            if (litlen > btarget - out) { g_error = "lit overflow"; goto fail; }
            const HuffDec *lt = (litCtx && ctx) ? &dh1 : &dh0;
            for (uint32_t k = 0; k < litlen; k++) dst[out++] = (uint8_t)br_sym(&br, lt);
            if (out == btarget) break;
            int mc = br_sym(&br, &dml);
            if (mc >= NML) { g_error = "bad ML"; goto fail; }
            if (mc == 0) {
                if (litlen == 0) { g_error = "empty sequence"; goto fail; }
                ctx = 0; continue;         /* literal-only sequence */
            }
            uint32_t ml = ML_BASE[mc] + br_get(&br, ML_BITS[mc]);
            if (ml == 0 || ml > btarget - out) { g_error = "ml overflow"; goto fail; }
            int code = br_sym(&br, &dof);
            uint32_t d;
            if (code < reps) {
                d = repv[code];
                uint32_t v = d;
                for (int i = code; i > 0; i--) repv[i] = repv[i - 1];
                repv[0] = v;
            } else if (nearRep && code < reps + 4) {
                uint32_t v = br_get(&br, 5);
                int k = code - reps;
                int nd = (int)repv[k] + (int)v - 16;
                d = nd > 0 ? (uint32_t)nd : 1;
                for (int i = reps - 1; i > 0; i--) repv[i] = repv[i - 1];
                repv[0] = d;
            } else {
                int shift = nearRep ? 4 : 0;
                if (code < reps + shift + of_base(ofmode)) {
                    int nb = of_nbits(code, reps, ofmode, nearRep);
                    uint32_t v = br_get(&br, nb);
                    if (ofmode == 1) d = (uint32_t)(code - reps - shift + 1);
                    else d = ((uint32_t)(code - reps - shift) << (ofmode == 2 ? 2 : 3)) + v + 1;
                    for (int i = reps - 1; i > 0; i--) repv[i] = repv[i - 1];
                    repv[0] = d;
                } else {
                    int nb = code - reps - shift - of_base(ofmode);
                    if (nb < 0 || nb > 31) { g_error = "bad OF"; goto fail; }
                    uint32_t v = br_get(&br, nb);
                    d = (1u << nb) + v + 1;
                    for (int i = reps - 1; i > 0; i--) repv[i] = repv[i - 1];
                    repv[0] = d;
                }
            }
            if (d == 0 || d > out) { g_error = "bad distance"; goto fail; }
            for (uint32_t k = 0; k < ml; k++) dst[out + k] = dst[out + k - d];
            out += ml;
            ctx = 1;
        }
        /* advance past this block's byte-aligned bitstream */
        size_t bits = (size_t)(br.p - bstart) * 8 - (size_t)br.n;
        boff += (bits + 7) / 8;
        if (boff > n) { g_error = "stream overrun"; goto fail; }
    }
    free(padded);
    return out;
fail:
    free(padded);
    return 0;
}
'''
s = s[:start] + new + "\n"
open(p, "w").write(s)
print("replaced decompress", len(new))
