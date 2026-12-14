/*
 * Agent 46 — exact wire-overhead / loss-recovery measurement harness.
 *
 * Reads a corpus, splits it into fixed-size frames, encodes with the Echo
 * byte-stream predictor using several framing variants, simulates 0-5%
 * frame loss, decodes, and reports on-wire bytes, delivered bytes and
 * byte-exact round-trip verification.
 *
 * Variants:
 *   esp1      core ESP/1 robust framing (magic|ver/flags|seq16|varints|payload|CRC32C)
 *   crc8/crc16  my copy of the framing logic with a smaller CRC trailer
 *   esp2      core ESP/2 session framing, with optional digest and
 *             NACK-retransmission repair instead of periodic SYNC
 *
 * Build from the swarm dir:
 *   gcc -O3 -std=c11 -I.. -o measure measure.c ../proto.c ../session.c \
 *       ../echo.c ../numeric.c ../fb.c \
 *       -DORDER=3 -DHASHBITS=12 -DSEED=2 -DMAXTOT=8192 -DRECIP=1 \
 *       -DSCANV=1 -DLAST=1 -DCFG_ID=44 ../fastlz.c ../plz.c -lm
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#include "proto.h"
#include "session.h"

/* ------------------------------------------------------------------ */
/* Utilities                                                           */
/* ------------------------------------------------------------------ */

static void put_varint(EchoBuf *b, uint64_t v) {
    uint8_t tmp[10];
    int n = 0;
    do {
        uint8_t byte = (uint8_t)(v & 0x7F);
        v >>= 7;
        if (v) byte |= 0x80;
        tmp[n++] = byte;
    } while (v);
    echo_buf_append(b, tmp, (size_t)n);
}

static int get_varint(const uint8_t *p, size_t len, uint64_t *out, size_t *used) {
    uint64_t v = 0;
    int shift = 0;
    size_t i = 0;
    while (i < len && i < 10) {
        uint8_t byte = p[i++];
        v |= (uint64_t)(byte & 0x7F) << shift;
        if (!(byte & 0x80)) { *out = v; *used = i; return 0; }
        shift += 7;
    }
    return -1;
}

static uint32_t rng_state = 0x9E3779B9u;
static void rng_seed(uint32_t s) { rng_state = s ? s : 1; }
static uint32_t rng_next(void) {
    uint32_t x = rng_state;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    rng_state = x;
    return x;
}

/* ------------------------------------------------------------------ */
/* Frame record                                                        */
/* ------------------------------------------------------------------ */

typedef struct {
    uint16_t seq;
    int sync;
    size_t plen;
    size_t clen;
    size_t off;      /* offset of this frame in the wire buffer */
    size_t len;      /* full on-wire frame length */
    size_t framing;  /* len - clen (magic, flags, seq, varints, CRC) */
} Rec;

typedef struct {
    Rec *v;
    size_t n, cap;
} RecList;

static void rec_add(RecList *l, Rec r) {
    if (l->n == l->cap) {
        l->cap = l->cap ? l->cap * 2 : 256;
        l->v = realloc(l->v, l->cap * sizeof(Rec));
        if (!l->v) abort();
    }
    l->v[l->n++] = r;
}

/* ------------------------------------------------------------------ */
/* My copy of ESP/1 framing, parameterised by CRC trailer length.      */
/* crc_bytes = 4 reproduces core ESP/1 robust byte-for-byte.           */
/* ------------------------------------------------------------------ */

static void my_encode(EchoPredictor *pred, uint32_t *seqp, uint32_t *sincep,
                      uint32_t sync_interval, int crc_bytes,
                      const uint8_t *msg, size_t len, EchoBuf *out, RecList *rec) {
    int sync = 0;
    if (sync_interval && *sincep >= sync_interval) sync = 1;
    if (sync) {
        echo_predictor_free(pred);
        echo_predictor_init(pred);
        *sincep = 0;
    }

    size_t clen = 0;
    uint8_t *comp = echo_encode(msg, len, &clen, pred);
    if (!comp) abort();

    size_t before = out->len;
    int flags = ECHO_FLAG_CRC;
    if (sync) flags |= ECHO_FLAG_SYNC;
    uint8_t hdr[4] = {
        ECHO_MAGIC,
        (uint8_t)((ECHO_VERSION << 4) | (flags & 0x0F)),
        (uint8_t)(*seqp >> 8),
        (uint8_t)(*seqp & 0xFF)
    };
    echo_buf_append(out, hdr, 4);
    put_varint(out, len);
    put_varint(out, clen);
    echo_buf_append(out, comp, clen);

    uint32_t crc = echo_crc32c(msg, len);
    /* Emit the most-significant crc_bytes bytes (decoder shifts got down). */
    for (int i = 0; i < crc_bytes; i++) {
        uint8_t c = (uint8_t)(crc >> (8 * (3 - i)));
        echo_buf_append(out, &c, 1);
    }
    free(comp);

    Rec r;
    memset(&r, 0, sizeof(r));
    r.seq = (uint16_t)*seqp;
    r.sync = sync;
    r.plen = len;
    r.clen = clen;
    r.off = before;
    r.len = out->len - before;
    r.framing = r.len - clen;
    rec_add(rec, r);

    (*seqp)++;
    (*sincep)++;
}

typedef struct {
    EchoPredictor pred;
    uint16_t expect;
    int lost;
    int crc_bytes;
    uint64_t delivered;
    uint64_t rt_fail;
} MyDec;

static void my_dec_init(MyDec *d, int crc_bytes) {
    echo_predictor_init(&d->pred);
    d->expect = 0; d->lost = 0; d->crc_bytes = crc_bytes;
    d->delivered = 0; d->rt_fail = 0;
}

/* Returns 1 if the frame delivered a message, 0 otherwise. */
static int my_decode(MyDec *d, const uint8_t *frame, size_t len,
                     const uint8_t *expect_plain, EchoBuf *out) {
    if (len < 4) return 0;
    int flags = frame[1] & 0x0F;
    uint16_t seq = (uint16_t)((frame[2] << 8) | frame[3]);
    size_t pos = 4;
    uint64_t plen = 0, clen = 0;
    size_t used = 0;
    if (get_varint(frame + pos, len - pos, &plen, &used)) return 0;
    pos += used;
    if (get_varint(frame + pos, len - pos, &clen, &used)) return 0;
    pos += used;
    if (len < pos + (size_t)clen + (size_t)d->crc_bytes) return 0;

    uint16_t diff = (uint16_t)(seq - d->expect);
    if (diff & 0x8000u) return 0;            /* late duplicate */

    if (flags & ECHO_FLAG_SYNC) {
        echo_predictor_free(&d->pred);
        echo_predictor_init(&d->pred);
        d->lost = 0;
        d->expect = seq;
    }
    if (d->lost) return 0;
    if (seq != d->expect) { d->lost = 1; return 0; }

    size_t olen = 0;
    uint8_t *plain = echo_decode(frame + pos, (size_t)clen, &olen,
                                 &d->pred, (size_t)plen);
    if (!plain) { d->lost = 1; return 0; }

    uint32_t want = 0;
    for (int i = 0; i < d->crc_bytes; i++)
        want = (want << 8) | frame[pos + (size_t)clen + (size_t)i];
    uint32_t got = echo_crc32c(plain, olen);
    if (d->crc_bytes == 4) {
        /* full value already assembled */
    } else {
        got >>= (32 - 8 * d->crc_bytes);     /* top N bytes of CRC32C */
    }
    if (got != want) { free(plain); d->lost = 1; return 0; }

    /* Byte-exact round-trip verification of every delivered frame. */
    if (olen != plen || memcmp(plain, expect_plain, olen) != 0) d->rt_fail++;

    echo_buf_append(out, plain, olen);
    free(plain);
    d->expect++;
    d->delivered += olen;
    return 1;
}

/* ------------------------------------------------------------------ */
/* Loss simulation over a list of frames                               */
/* ------------------------------------------------------------------ */

static void simulate(const uint8_t *wire, const RecList *l,
                     const uint8_t *raw, size_t framelen, double p,
                     uint32_t seed, int crc_bytes,
                     uint64_t *delivered, uint64_t *rt_fail,
                     uint64_t *delivered_frames) {
    rng_seed(seed);
    MyDec d;
    my_dec_init(&d, crc_bytes);
    EchoBuf out;
    echo_buf_init(&out);
    for (size_t i = 0; i < l->n; i++) {
        double r = (double)(rng_next() >> 8) / (double)(1u << 24);
        if (r < p) continue;                         /* frame lost on the wire */
        const Rec *f = &l->v[i];
        size_t expect_off = i * framelen;
        if (my_decode(&d, wire + f->off, f->len,
                      raw + expect_off, &out)) (*delivered_frames)++;
    }
    *delivered = d.delivered;
    *rt_fail = d.rt_fail;
    echo_buf_free(&out);
    echo_predictor_free(&d.pred);
}

/* ------------------------------------------------------------------ */
/* Core ESP/1 baseline (for equivalence cross-check)                   */
/* ------------------------------------------------------------------ */

static void core_baseline(const uint8_t *raw, size_t rawlen, size_t framelen,
                          uint32_t sync, EchoBuf *wire, RecList *rec) {
    EchoStreamEncoder e;
    echo_stream_enc_init(&e, ECHO_PROFILE_ROBUST, sync);
    size_t n = (rawlen + framelen - 1) / framelen;
    for (size_t i = 0; i < n; i++) {
        size_t off = i * framelen;
        size_t len = rawlen - off < framelen ? rawlen - off : framelen;
        size_t before = wire->len;
        if (echo_stream_encode(&e, raw + off, len, wire) != ECHO_OK) abort();
        Rec r;
        memset(&r, 0, sizeof(r));
        const uint8_t *f = wire->data + before;
        r.seq = (uint16_t)((f[2] << 8) | f[3]);
        r.sync = (f[1] & ECHO_FLAG_SYNC) != 0;
        r.plen = len;
        size_t pos = 4;
        uint64_t v = 0, u = 0;
        get_varint(f + pos, wire->len - before - pos, &v, &u); pos += u;
        get_varint(f + pos, wire->len - before - pos, &v, &u); pos += u;
        r.clen = (size_t)v;
        r.off = before;
        r.len = wire->len - before;
        r.framing = r.len - r.clen;
        rec_add(rec, r);
    }
    echo_stream_enc_free(&e);
}

/* ------------------------------------------------------------------ */
/* Main                                                                */
/* ------------------------------------------------------------------ */

static const uint32_t SYNCs[] = {0, 5, 10, 20, 50, 100, 1000000};
static const double LOSSes[] = {0.0, 0.01, 0.02, 0.05};
static const int CRCs[] = {4, 2, 1};

int main(int argc, char **argv) {
    if (argc < 4) {
        fprintf(stderr, "usage: %s CORPUS FRAMELEN SEEDS [prefix_bytes]\n", argv[0]);
        return 2;
    }
    const char *path = argv[1];
    size_t framelen = (size_t)strtoul(argv[2], NULL, 10);
    int seeds = atoi(argv[3]);
    size_t limit = argc > 4 ? (size_t)strtoul(argv[4], NULL, 10) : 0;

    FILE *fp = fopen(path, "rb");
    if (!fp) { perror(path); return 2; }
    fseek(fp, 0, SEEK_END);
    long fsz = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    if (limit && (size_t)fsz > limit) fsz = (long)limit;
    uint8_t *raw = malloc((size_t)fsz);
    if (fread(raw, 1, (size_t)fsz, fp) != (size_t)fsz) { perror("fread"); return 2; }
    fclose(fp);
    size_t rawlen = (size_t)fsz;
    size_t nframes = (rawlen + framelen - 1) / framelen;

    printf("CONFIG corpus=%s raw_bytes=%zu frame_len=%zu frames=%zu seeds=%d\n",
           path, rawlen, framelen, nframes, seeds);

    /* ---- 1. Core baseline, all sync intervals ---- */
    for (unsigned si = 0; si < sizeof(SYNCs)/sizeof(SYNCs[0]); si++) {
        uint32_t sync = SYNCs[si];
        EchoBuf wire; echo_buf_init(&wire);
        RecList rec = {0};
        core_baseline(raw, rawlen, framelen, sync, &wire, &rec);

        size_t framing = 0, payload = 0, nsync = 0;
        for (size_t i = 0; i < rec.n; i++) {
            framing += rec.v[i].framing;
            payload += rec.v[i].clen;
            nsync += rec.v[i].sync ? 1 : 0;
        }
        printf("ENCODE variant=esp1_crc32 sync=%u wire=%zu framing=%zu payload=%zu "
               "nsync=%zu frame_min=%zu frame_max=%zu\n",
               sync, wire.len, framing, payload, nsync,
               rec.n ? rec.v[0].len : 0, rec.n ? rec.v[rec.n-1].len : 0);

        for (unsigned li = 0; li < sizeof(LOSSes)/sizeof(LOSSes[0]); li++) {
            double p = LOSSes[li];
            uint64_t del = 0, rtf = 0, df = 0;
            for (int s = 1; s <= seeds; s++) {
                uint64_t d = 0, f = 0, frames = 0;
                simulate(wire.data, &rec, raw, framelen, p,
                         (uint32_t)(0x1234 + s * 7919), 4, &d, &f, &frames);
                del += d; rtf += f; df += frames;
            }
            printf("LOSS variant=esp1_crc32 sync=%u loss=%.3f delivered=%llu "
                   "delivered_frames=%llu rt_fail=%llu\n",
                   sync, p, (unsigned long long)(del / seeds),
                   (unsigned long long)(df / seeds),
                   (unsigned long long)rtf);
        }
        echo_buf_free(&wire);
        free(rec.v);
    }

    /* ---- 2. My framing copy, smaller CRCs ---- */
    for (unsigned ci = 0; ci < sizeof(CRCs)/sizeof(CRCs[0]); ci++) {
        int crc = CRCs[ci];
        if (crc == 4) continue;   /* cross-checked against core below */
        for (unsigned si = 0; si < sizeof(SYNCs)/sizeof(SYNCs[0]); si++) {
            uint32_t sync = SYNCs[si];
            EchoPredictor pred;
            echo_predictor_init(&pred);
            uint32_t seq = 0, since = 0;
            EchoBuf wire; echo_buf_init(&wire);
            RecList rec = {0};
            for (size_t i = 0; i < nframes; i++) {
                size_t off = i * framelen;
                size_t len = rawlen - off < framelen ? rawlen - off : framelen;
                my_encode(&pred, &seq, &since, sync, crc, raw + off, len,
                          &wire, &rec);
            }
            echo_predictor_free(&pred);
            size_t framing = 0, payload = 0, nsync = 0;
            for (size_t i = 0; i < rec.n; i++) {
                framing += rec.v[i].framing;
                payload += rec.v[i].clen;
                nsync += rec.v[i].sync ? 1 : 0;
            }
            printf("ENCODE variant=crc%d sync=%u wire=%zu framing=%zu payload=%zu "
                   "nsync=%zu\n", crc * 8, sync, wire.len, framing, payload, nsync);

            for (unsigned li = 0; li < sizeof(LOSSes)/sizeof(LOSSes[0]); li++) {
                double p = LOSSes[li];
                uint64_t del = 0, rtf = 0, df = 0;
                for (int s = 1; s <= seeds; s++) {
                    uint64_t d = 0, f = 0, frames = 0;
                    simulate(wire.data, &rec, raw, framelen, p,
                             (uint32_t)(0x1234 + s * 7919), crc,
                             &d, &f, &frames);
                    del += d; rtf += f; df += frames;
                }
                printf("LOSS variant=crc%d sync=%u loss=%.3f delivered=%llu "
                       "delivered_frames=%llu rt_fail=%llu\n",
                       crc * 8, sync, p, (unsigned long long)(del / seeds),
                       (unsigned long long)(df / seeds),
                       (unsigned long long)rtf);
            }
            echo_buf_free(&wire);
            free(rec.v);
        }
    }

    /* ---- 3. Equivalence check: my crc32 copy vs core ---- */
    {
        EchoPredictor pred; echo_predictor_init(&pred);
        uint32_t seq = 0, since = 0;
        EchoBuf a; echo_buf_init(&a);
        RecList ra = {0};
        for (size_t i = 0; i < nframes; i++) {
            size_t off = i * framelen;
            size_t len = rawlen - off < framelen ? rawlen - off : framelen;
            my_encode(&pred, &seq, &since, 50, 4, raw + off, len, &a, &ra);
        }
        echo_predictor_free(&pred);
        EchoBuf b; echo_buf_init(&b);
        RecList rb = {0};
        core_baseline(raw, rawlen, framelen, 50, &b, &rb);
        printf("EQUIV my_crc32_vs_core=%s my_wire=%zu core_wire=%zu\n",
               (a.len == b.len && memcmp(a.data, b.data, a.len) == 0) ? "PASS" : "FAIL",
               a.len, b.len);
        echo_buf_free(&a); echo_buf_free(&b);
        free(ra.v); free(rb.v);
    }

    /* ---- 4. ESP/2 session with digest + NACK retransmission repair ---- */
    {
        const uint32_t digests[] = {0, 20, 50};
        for (unsigned di = 0; di < sizeof(digests)/sizeof(digests[0]); di++) {
            uint32_t digest = digests[di];
            EchoSessionEncoder se;
            echo_session_enc_init(&se, ECHO_PROFILE_ROBUST, ECHO_PROFILE_MAX,
                                  0, digest);
            EchoBuf wire; echo_buf_init(&wire);
            RecList rec = {0};
            for (size_t i = 0; i < nframes; i++) {
                size_t off = i * framelen;
                size_t len = rawlen - off < framelen ? rawlen - off : framelen;
                size_t before = wire.len;
                if (echo_session_send(&se, 0, raw + off, len, &wire) != ECHO_OK) abort();
                Rec r; memset(&r, 0, sizeof(r));
                const uint8_t *f = wire.data + before;
                r.seq = (uint32_t)((f[2] << 24) | (f[3] << 16) | (f[4] << 8) | f[5]);
                r.sync = (f[1] & ECHO_SFLAG_SYNC) != 0;
                r.plen = len;
                size_t pos = 10;
                uint64_t v = 0, u = 0;
                get_varint(f + pos, wire.len - before - pos, &v, &u); pos += u; /* plen */
                v = 0; u = 0;
                get_varint(f + pos, wire.len - before - pos, &v, &u); pos += u; /* clen */
                size_t clen = (size_t)v;
                r.clen = clen;
                r.off = before;
                r.len = wire.len - before;
                r.framing = r.len - clen;
                rec_add(&rec, r);
            }
            echo_session_enc_free(&se);

            size_t framing = 0, payload = 0;
            for (size_t i = 0; i < rec.n; i++) {
                framing += rec.v[i].framing;
                payload += rec.v[i].clen;
            }
            printf("ENCODE variant=esp2_digest%u sync=0 wire=%zu framing=%zu "
                   "payload=%zu\n", digest, wire.len, framing, payload);

            for (unsigned li = 0; li < sizeof(LOSSes)/sizeof(LOSSes[0]); li++) {
                double p = LOSSes[li];
                uint64_t sum_del = 0, sum_rtf = 0, sum_retrans = 0, sum_nack = 0;
                for (int s = 1; s <= seeds; s++) {
                    rng_seed((uint32_t)(0x1234 + s * 7919));
                    EchoSessionDecoder sd;
                    echo_session_dec_init(&sd, ECHO_PROFILE_ROBUST);
                    EchoBuf out; echo_buf_init(&out);
                    uint8_t lostflag[4096], repaired[4096];
                    if (rec.n > sizeof(lostflag)) abort();
                    memset(repaired, 0, sizeof(repaired));
                    uint64_t retrans = 0, nack = 0;
                    /* NACK feedback latency: a lost frame is repaired 4
                     * frames later. Keep the reorder gap inside the 64-slot
                     * window so this measures repair cost, not window overflow. */
                    const size_t NACK_DELAY = 4;
                    for (size_t i = 0; i < rec.n; i++) {
                        /* Inject a due retransmission before the next original. */
                        if (i >= NACK_DELAY && lostflag[i - NACK_DELAY] &&
                            !repaired[i - NACK_DELAY]) {
                            size_t j = i - NACK_DELAY;
                            const Rec *f = &rec.v[j];
                            retrans += f->len;
                            repaired[j] = 1;
                            echo_session_recv(&sd, wire.data + f->off, f->len,
                                              &out, NULL);
                            EchoStatus st;
                            do { st = echo_session_flush(&sd, &out, NULL); }
                            while (st == ECHO_OK);
                        }
                        double r = (double)(rng_next() >> 8) / (double)(1u << 24);
                        lostflag[i] = (r < p);
                        if (lostflag[i]) { nack++; continue; }
                        const Rec *f = &rec.v[i];
                        echo_session_recv(&sd, wire.data + f->off, f->len,
                                          &out, NULL);
                        EchoStatus st;
                        do { st = echo_session_flush(&sd, &out, NULL); }
                        while (st == ECHO_OK);
                    }
                    /* Repair any tail losses that had no later frame. */
                    for (size_t i = 0; i < rec.n; i++) {
                        if (!lostflag[i] || repaired[i]) continue;
                        const Rec *f = &rec.v[i];
                        retrans += f->len;
                        echo_session_recv(&sd, wire.data + f->off, f->len,
                                          &out, NULL);
                        EchoStatus st;
                        do { st = echo_session_flush(&sd, &out, NULL); }
                        while (st == ECHO_OK);
                    }
                    /* Verify: every delivered byte must equal the corpus. */
                    if (out.len != rawlen || memcmp(out.data, raw, rawlen) != 0)
                        sum_rtf++;
                    sum_del += out.len;
                    sum_retrans += retrans;
                    sum_nack += nack;
                    echo_buf_free(&out);
                    echo_session_dec_free(&sd);
                }
                printf("REPAIR variant=esp2_digest%u loss=%.3f delivered=%llu "
                       "delivered_pct=%.3f retrans_bytes=%llu nack_frames=%llu "
                       "rt_fail_runs=%llu\n",
                       digest, p,
                       (unsigned long long)(sum_del / seeds),
                       100.0 * (double)sum_del / (double)seeds / (double)rawlen,
                       (unsigned long long)(sum_retrans / seeds),
                       (unsigned long long)(sum_nack / seeds),
                       (unsigned long long)sum_rtf);
            }
            echo_buf_free(&wire);
            free(rec.v);
        }
    }

    free(raw);
    return 0;
}
