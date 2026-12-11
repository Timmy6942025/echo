/* Long-run / rollover / lifetime stress test for Echo.
 *
 * Build: cc -O3 -march=native -std=c11 -Isrc -o longtest longtest.c ../src/echo.c ../src/tables.h ... -lm
 * (or use the one-liner printed by build_longtest.sh notes in STRESS_RESULTS.md)
 *
 * Tests:
 *   1. >10 MB deterministic structured data, single echo_encode/echo_decode.
 *   2. >70 MB streamed through one encoder predictor and one decoder predictor
 *      in blocks, crossing the 64 MB history rollover boundary.
 *   3. Repeated init/free cycles with RSS readback (leak / growth check).
 */
#include "echo.h"
#include "proto.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static int failures = 0;

#define CHECK(cond, ...) do { if (!(cond)) { \
    fprintf(stderr, "FAIL: "); fprintf(stderr, __VA_ARGS__); \
    fputc('\n', stderr); failures++; } } while (0)

/* ---------------- deterministic generator ---------------- */

static uint64_t rng_state;

static void rng_seed(uint64_t s) { rng_state = s; }

static uint64_t rng_next(void) {
    uint64_t z = (rng_state += 0x9E3779B97F4A7C15ULL);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31);
}

/* Five deterministic data shapes, cycled in 64 KiB chunks. */
static void gen_chunk(uint8_t *out, size_t n, int kind) {
    static const char *words[] = {
        "the ", "quick ", "brown ", "fox ", "jumps ", "over ", "lazy ", "dog ",
        "sensor ", "id=", "value=", "timestamp=", "OK\n", "WARN\n", "ERROR\n",
        "alpha,beta,gamma\n", "0123456789", "{\"k\":", "true,false,null "
    };
    const size_t nwords = sizeof(words) / sizeof(words[0]);
    uint64_t base = rng_next();
    for (size_t i = 0; i < n; i++) {
        switch (kind) {
        case 0: { /* text-like lines */
            size_t w = (size_t)(rng_next() % nwords);
            out[i] = (uint8_t)words[w][(i + (size_t)(base % 7)) % strlen(words[w])];
            break;
        }
        case 1: /* high entropy */
            out[i] = (uint8_t)(rng_next() >> 24);
            break;
        case 2: /* short period */
            out[i] = (uint8_t)("abcabcabcXYZ\0"[(i + (size_t)(base & 3)) % 12]);
            break;
        case 3: /* long runs with occasional flips */
            out[i] = (uint8_t)(((i + (size_t)(base & 0xFF)) / 4096) % 256);
            break;
        default: /* mixed alphabet + noise */
            out[i] = (uint8_t)(((i % 17) ? rng_next() % 6 : (rng_next() >> 13)) + 'a');
            break;
        }
    }
}

static void gen_stream(uint8_t *out, size_t n, uint64_t seed) {
    rng_seed(seed);
    const size_t CH = 65536;
    for (size_t off = 0; off < n; off += CH) {
        size_t m = n - off < CH ? n - off : CH;
        gen_chunk(out + off, m, (int)((off / CH) % 5));
    }
}

/* ---------------- RSS helper (Linux) ---------------- */

static long rss_kb(void) {
    FILE *f = fopen("/proc/self/statm", "r");
    if (!f) return -1;
    long total = 0, resident = 0;
    if (fscanf(f, "%ld %ld", &total, &resident) != 2) resident = -1;
    fclose(f);
    if (resident < 0) return -1;
    return resident * (sysconf(_SC_PAGESIZE) / 1024);
}

static double now_s(void) { return (double)clock() / CLOCKS_PER_SEC; }

/* ---------------- test 1: one-shot >10 MB ---------------- */

static void test_big_one_shot(void) {
    const size_t N = 12u * 1024u * 1024u;
    printf("test1: one-shot round trip of %zu bytes\n", N);
    fflush(stdout);
    uint8_t *in = malloc(N);
    if (!in) abort();
    gen_stream(in, N, 0x1122334455667788ULL);

    EchoPredictor ep, dp;
    echo_predictor_init(&ep);
    echo_predictor_init(&dp);
    double t0 = now_s();
    size_t clen = 0;
    uint8_t *enc = echo_encode(in, N, &clen, &ep);
    double t1 = now_s();
    if (!enc) { CHECK(0, "encode returned NULL"); goto done1; }
    size_t dlen = 0;
    uint8_t *dec = echo_decode(enc, clen, &dlen, &dp, N);
    double t2 = now_s();
    if (!dec) { CHECK(0, "decode returned NULL"); free(enc); goto done1; }
    CHECK(dlen == N, "decoded length %zu != %zu", dlen, N);
    if (dlen == N) CHECK(memcmp(in, dec, N) == 0, "decoded bytes differ from input");
    printf("test1: enc %.2fs dec %.2fs  %zu -> %zu (ratio %.5f) %s\n",
           t1 - t0, t2 - t1, N, clen, (double)clen / N,
           (dlen == N && memcmp(in, dec, N) == 0) ? "PASS" : "FAIL");
    free(dec);
    free(enc);
done1:
    echo_predictor_free(&ep);
    echo_predictor_free(&dp);
    free(in);
}

/* ---------------- test 2: rollover ---------------- */

static void test_rollover(void) {
    const size_t BLOCK = 2u * 1024u * 1024u;
    const size_t N = 72u * 1024u * 1024u;  /* > 64 MB history cap */
    printf("test2: streaming %zu bytes in %zu-byte blocks (rollover)\n", N, BLOCK);
    fflush(stdout);
    uint8_t *blk = malloc(BLOCK);
    uint8_t *dec = malloc(BLOCK + 65536);
    size_t cap = 2 * BLOCK + 65536;
    uint8_t *comp = malloc(cap);
    if (!blk || !dec || !comp) abort();
    rng_seed(0xDEADBEEFCAFEBABEULL);

    EchoPredictor ep, dp;
    echo_predictor_init(&ep);
    echo_predictor_init(&dp);
    size_t prev_len = 0, max_len = 0, rollovers = 0, off = 0;
    int mismatch = 0, badlen = 0;
    double t0 = now_s();
    while (off < N) {
        size_t n = N - off < BLOCK ? N - off : BLOCK;
        gen_chunk(blk, n, (int)((off / BLOCK) % 5));
        size_t clen = 0;
        uint8_t *c = echo_encode(blk, n, &clen, &ep);
        if (!c) { CHECK(0, "encode failed at offset %zu", off); mismatch = 1; break; }
        if (clen > cap) { CHECK(0, "compressed block too big at %zu", off); free(c); mismatch = 1; break; }
        memcpy(comp, c, clen);
        free(c);
        size_t dlen = 0;
        uint8_t *d = echo_decode(comp, clen, &dlen, &dp, n);
        if (!d || dlen != n || memcmp(blk, d, n) != 0) {
            CHECK(0, "round-trip mismatch at offset %zu (dlen=%zu expected=%zu)",
                  off, dlen, n);
            if (d) free(d);
            mismatch = 1;
            break;
        }
        free(d);
        if (ep.hist_len > max_len) max_len = ep.hist_len;
        if (prev_len > ep.hist_len + 1024) {
            rollovers++;
            printf("test2: rollover #%u after %zu bytes: hist_len %zu -> %zu (cap %zu)\n",
                   (unsigned)rollovers, off + n, prev_len, ep.hist_len, ep.hist_cap);
        }
        prev_len = ep.hist_len;
        off += n;
        if (off % (16u * 1024u * 1024u) == 0) {
            printf("test2: %zu/%zu bytes, %.1fs\n", off, N, now_s() - t0);
            fflush(stdout);
        }
    }
    double t1 = now_s();
    CHECK(!mismatch && !badlen, "streaming round trip had errors");
    CHECK(rollovers >= 1, "history rollover was NOT observed (hist_cap=%zu, max_len=%zu)",
          ep.hist_cap, max_len);
    printf("test2: %s: %zu bytes in %.1fs, %u rollover(s), hist_cap=%zu, max_len=%zu\n",
           (!mismatch && rollovers >= 1) ? "PASS" : "FAIL",
           off, t1 - t0, (unsigned)rollovers, ep.hist_cap, max_len);
    echo_predictor_free(&ep);
    echo_predictor_free(&dp);
    free(blk); free(dec); free(comp);
}

/* ---------------- test 2b: fast rollover ----------------
 * echo_predictor_push_byte alone advances the history buffer and LZ match
 * tables (the state that actually rolls over) ~70x faster than full
 * arithmetic coding. We stream the first 63 MB through both predictors with
 * push_byte (identical state in encoder and decoder), then finish with real
 * echo_encode/echo_decode blocks that cross the 64 MB boundary. This crosses
 * the rollover with a single long-lived predictor pair while keeping the
 * whole test under two minutes; the entropy models are left fresh but
 * identical on both sides.
 */
static void test_rollover_fast(void) {
    const size_t CH = 1024u * 1024u;
    const size_t PRE = 63u * CH;
    const size_t POST = 9u * CH;   /* 72 MB total > 64 MB history cap */
    printf("test2b: fast rollover: %zu MB predictor-only + %zu MB coded\n",
           PRE >> 20, POST >> 20);
    fflush(stdout);
    uint8_t *blk = malloc(CH);
    if (!blk) abort();
    rng_seed(0x123456789ABCDEFULL);

    EchoPredictor ep, dp;
    echo_predictor_init(&ep);
    echo_predictor_init(&dp);
    double t0 = now_s();
    for (size_t off = 0; off < PRE; off += CH) {
        gen_chunk(blk, CH, (int)((off / CH) % 5));
        for (size_t i = 0; i < CH; i++) {
            uint8_t b = blk[i];
            echo_predictor_push_byte(&ep, b);
            echo_predictor_push_byte(&dp, b);
        }
    }
    printf("test2b: pre-rollover predictor state: hist_len=%zu cap=%zu, %.1fs\n",
           ep.hist_len, ep.hist_cap, now_s() - t0);
    CHECK(ep.hist_len == dp.hist_len && ep.hist_len == PRE,
          "predictor states diverged before rollover: %zu vs %zu",
          ep.hist_len, dp.hist_len);

    size_t rollovers = 0, prev_len = ep.hist_len;
    int mismatch = 0;
    for (size_t off = 0; off < POST; off += CH) {
        gen_chunk(blk, CH, (int)((off / CH + 63) % 5));
        size_t clen = 0;
        uint8_t *c = echo_encode(blk, CH, &clen, &ep);
        if (!c) { CHECK(0, "encode failed at POST offset %zu", off); mismatch = 1; break; }
        size_t dlen = 0;
        uint8_t *d = echo_decode(c, clen, &dlen, &dp, CH);
        if (!d || dlen != CH || memcmp(blk, d, CH) != 0) {
            CHECK(0, "coded rollover mismatch at POST offset %zu", off);
            mismatch = 1;
            if (d) free(d);
            free(c);
            break;
        }
        free(d);
        free(c);
        if (prev_len > ep.hist_len + 1024) {
            rollovers++;
            printf("test2b: rollover at total %zu MB: hist_len %zu -> %zu\n",
                   (PRE + off + CH) >> 20, prev_len, ep.hist_len);
        }
        prev_len = ep.hist_len;
    }
    CHECK(rollovers >= 1, "rollover not observed in fast test (hist_len=%zu)",
          ep.hist_len);
    printf("test2b: %s: %zu MB through one predictor pair in %.1fs, "
           "%u rollover(s)\n",
           (!mismatch && rollovers >= 1) ? "PASS" : "FAIL",
           (PRE + POST) >> 20, now_s() - t0, (unsigned)rollovers);
    echo_predictor_free(&ep);
    echo_predictor_free(&dp);
    free(blk);
}

/* ---------------- test 3: init/free cycles ---------------- */

static void test_lifetime(void) {
    const int CYCLES = 300;
    printf("test3: %d init/free cycles with RSS check\n", CYCLES);
    /* warm up allocator once */
    EchoPredictor p;
    echo_predictor_init(&p);
    for (int i = 0; i < 4096; i++) echo_predictor_push_byte(&p, (uint8_t)i);
    echo_predictor_free(&p);
    long before = rss_kb();
    for (int i = 0; i < CYCLES; i++) {
        echo_predictor_init(&p);
        for (int j = 0; j < 512; j++) {
            echo_predictor_begin_byte(&p);
            uint8_t xb = 0;
            for (int b = 0; b < 8; b++) {
                uint8_t cur = (uint8_t)((i + j + b) & 0xFF);
                echo_predictor_predict(&p, b, cur);
                int x = (cur >> b) & 1;
                echo_predictor_update(&p, b, x);
                xb = (uint8_t)((xb << 1) | x);
            }
            echo_predictor_end_byte(&p, xb);
            echo_predictor_push_byte(&p, (uint8_t)(i + j));
        }
        echo_predictor_free(&p);
    }
    long after = rss_kb();
    printf("test3: RSS before=%ld KB after=%ld KB growth=%ld KB\n",
           before, after, after - before);
    CHECK(before < 0 || after <= before + 8192,
          "RSS grew by %ld KB over %d cycles", after - before, CYCLES);
    printf("test3: %s\n", (before < 0 || after <= before + 8192) ? "PASS" : "FAIL");
}

/* ---------------- test 4: explicit ESP/1 status codes ---------------- */

static void test_proto_status(void) {
    const int NF = 20;
    const size_t MS = 4;
    EchoStreamEncoder enc;
    EchoBuf frames;
    echo_stream_enc_init(&enc, ECHO_PROFILE_ROBUST, 8);
    echo_buf_init(&frames);
    uint8_t msg[MS];
    uint8_t expect[NF * MS];
    for (int i = 0; i < NF; i++) {
        for (size_t j = 0; j < MS; j++) msg[j] = (uint8_t)(i * 7 + j);
        memcpy(expect + i * MS, msg, MS);
        CHECK(echo_stream_encode(&enc, msg, MS, &frames) == ECHO_OK,
              "encode frame %d failed", i);
    }
    size_t offs[NF + 1], off = 0;
    for (int i = 0; i < NF; i++) {
        offs[i] = off;
        size_t fl = 0;
        CHECK(echo_frame_length(frames.data + off, frames.len - off,
                                ECHO_PROFILE_ROBUST, &fl) == ECHO_OK,
              "frame_length %d failed", i);
        off += fl;
    }
    offs[NF] = off;
    CHECK(off == frames.len, "frame offsets cover %zu of %zu bytes",
          off, frames.len);

    /* Clean run: every frame OK, plaintext exact. */
    {
        EchoStreamDecoder d;
        EchoBuf out;
        echo_stream_dec_init(&d, ECHO_PROFILE_ROBUST);
        echo_buf_init(&out);
        int bad = 0;
        for (int i = 0; i < NF; i++) {
            size_t used = 0;
            if (echo_stream_decode(&d, frames.data + offs[i],
                                   offs[i + 1] - offs[i], &out, &used) != ECHO_OK)
                bad++;
        }
        CHECK(bad == 0 && out.len == sizeof(expect) &&
              memcmp(out.data, expect, sizeof(expect)) == 0,
              "clean stream: bad=%d outlen=%zu", bad, out.len);
        printf("test4: clean robust stream %s\n",
               (bad == 0 && out.len == sizeof(expect)) ? "PASS" : "FAIL");
        echo_buf_free(&out);
        echo_stream_dec_free(&d);
    }

    /* Drop frame 4 (not a SYNC): DESYNC at 5,6,7, SYNC at 8 recovers. */
    {
        EchoStreamDecoder d;
        EchoBuf out;
        echo_stream_dec_init(&d, ECHO_PROFILE_ROBUST);
        echo_buf_init(&out);
        int wrong_status = 0;
        for (int i = 0; i < NF; i++) {
            if (i == 4) continue;
            size_t used = 0;
            EchoStatus st = echo_stream_decode(&d, frames.data + offs[i],
                                               offs[i + 1] - offs[i], &out, &used);
            EchoStatus want = (i >= 5 && i <= 7) ? ECHO_ERR_DESYNC : ECHO_OK;
            if (st != want) {
                CHECK(0, "frame %d status=%d want=%d", i, st, want);
                wrong_status++;
            }
        }
        size_t want_len = 16 * MS; /* frames 0..3 plus 8..19 */
        CHECK(wrong_status == 0 && out.len == want_len &&
              memcmp(out.data, expect, 4 * MS) == 0 &&
              memcmp(out.data + 4 * MS, expect + 8 * MS, 12 * MS) == 0,
              "drop recovery: wrong_status=%d outlen=%zu", wrong_status, out.len);
        printf("test4: drop->DESYNC->SYNC recovery %s\n",
               (wrong_status == 0 && out.len == want_len) ? "PASS" : "FAIL");
        echo_buf_free(&out);
        echo_stream_dec_free(&d);
    }

    /* Flip one payload bit: CRC error, then DESYNC until next SYNC. */
    {
        int observed_crc = 0;
        for (int bit = 0; bit < 8 && !observed_crc; bit++) {
            EchoBuf corrupt;
            echo_buf_init(&corrupt);
            echo_buf_append(&corrupt, frames.data, frames.len);
            /* 4-byte header + plain_len varint + comp_len varint => payload. */
            size_t p = offs[2] + 4;
            while (p < offs[3] && (corrupt.data[p] & 0x80)) p++;
            p++;
            while (p < offs[3] && (corrupt.data[p] & 0x80)) p++;
            p++;
            CHECK(p < offs[3] - 1, "could not locate payload of frame 2");
            corrupt.data[p] ^= (uint8_t)(1u << bit);

            EchoStreamDecoder d;
            EchoBuf out;
            echo_stream_dec_init(&d, ECHO_PROFILE_ROBUST);
            echo_buf_init(&out);
            EchoStatus st2 = ECHO_OK;
            int bad = 0;
            for (int i = 0; i < NF; i++) {
                size_t used = 0;
                EchoStatus st = echo_stream_decode(&d, corrupt.data + offs[i],
                                                   offs[i + 1] - offs[i],
                                                   &out, &used);
                if (i == 2) st2 = st;
                if (i > 2 && i < 8 && st != ECHO_ERR_DESYNC) bad++;
            }
            if (st2 == ECHO_ERR_CRC && bad == 0) observed_crc = 1;
            else CHECK(0, "bit %d: frame2 status=%d bad_after=%d", bit, st2, bad);
            echo_buf_free(&out);
            echo_stream_dec_free(&d);
            echo_buf_free(&corrupt);
        }
        CHECK(observed_crc, "no single-bit payload flip produced ECHO_ERR_CRC");
        printf("test4: bitflip->CRC->DESYNC->SYNC %s\n",
               observed_crc ? "PASS" : "FAIL");
    }

    echo_buf_free(&frames);
    echo_stream_enc_free(&enc);
}

int main(int argc, char **argv) {
    echo_init_tables();
    int do_one = 1, do_roll = 1, do_life = 1, do_proto = 1, do_rollfull = 0;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--one") == 0) { do_roll = 0; do_life = 0; do_proto = 0; }
        else if (strcmp(argv[i], "--roll") == 0) { do_one = 0; do_life = 0; do_proto = 0; }
        else if (strcmp(argv[i], "--rollfast") == 0) { do_one = 0; do_life = 0; do_proto = 0; }
        else if (strcmp(argv[i], "--rollfull") == 0) {
            do_one = 0; do_life = 0; do_proto = 0; do_roll = 0; do_rollfull = 1;
        }
        else if (strcmp(argv[i], "--life") == 0) { do_one = 0; do_roll = 0; do_proto = 0; }
        else if (strcmp(argv[i], "--proto") == 0) { do_one = 0; do_roll = 0; do_life = 0; }
    }
    if (do_one) test_big_one_shot();
    if (do_roll) test_rollover_fast();
    if (do_rollfull) test_rollover();
    if (do_life) test_lifetime();
    if (do_proto) test_proto_status();
    printf("\nlongtest summary: %d failure(s)\n", failures);
    return failures ? 1 : 0;
}
