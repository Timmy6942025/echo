#include "session.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails = 0;
#define CHECK(c, msg) do { if (!(c)) { printf("FAIL: %s (line %d)\n", msg, __LINE__); fails++; } } while (0)

#define NMSG 300
#define MSGLEN 48

typedef struct { uint8_t f[512]; size_t n; uint16_t stream; uint32_t seq; } Frame;

static void make_messages(uint8_t msgs[NMSG][MSGLEN]) {
    for (int i = 0; i < NMSG; i++) {
        for (int j = 0; j < MSGLEN; j++)
            msgs[i][j] = (uint8_t)((i * 31 + j * 7 + (j >> 2) * 13) & 0xFF);
        msgs[i][0] = (uint8_t)(i >> 8);
        msgs[i][1] = (uint8_t)i;
    }
}

static void encode_all(EchoSessionEncoder *e, EchoProfile wire,
                       uint8_t msgs[NMSG][MSGLEN], Frame frames[NMSG]) {
    EchoBuf out; echo_buf_init(&out);
    for (int i = 0; i < NMSG; i++) {
        size_t old = out.len;
        EchoStatus st = echo_session_send(e, (uint16_t)(i % 7),
                                          msgs[i], MSGLEN, &out);
        CHECK(st == ECHO_OK, "session send");
        frames[i].n = out.len - old;
        CHECK(frames[i].n <= sizeof(frames[i].f), "frame fits");
        memcpy(frames[i].f, out.data + old, frames[i].n);
        frames[i].seq = (uint32_t)i;
        frames[i].stream = (uint16_t)(i % 7);
    }
    (void)wire;
    echo_buf_free(&out);
}

/* Decode frames in a given order and verify the concatenated plaintext. */
static void decode_order(const char *name, EchoProfile wire,
                         uint8_t msgs[NMSG][MSGLEN], Frame frames[NMSG],
                         const int *order, int expect_fail) {
    EchoSessionDecoder d;
    echo_session_dec_init(&d, wire);
    EchoBuf out; echo_buf_init(&out);
    uint16_t stream = 0;
    int decoded = 0;

    for (int i = 0; i < NMSG; i++) {
        int idx = order[i];
        EchoStatus st = echo_session_recv(&d, frames[idx].f, frames[idx].n,
                                          &out, &stream);
        CHECK((st == ECHO_OK || st == ECHO_ERR_WAIT) || expect_fail, "recv status");
        if (st == ECHO_OK) decoded++;

        /* release any frames that became decodable */
        EchoStatus fs;
        while ((fs = echo_session_flush(&d, &out, &stream)) == ECHO_OK) decoded++;
        CHECK(fs == ECHO_ERR_WAIT || expect_fail, "flush status");
    }

    if (!expect_fail) {
        CHECK(decoded == NMSG, "decoded all frames");
        CHECK(out.len == (size_t)NMSG * MSGLEN, "output length");
        if (out.len == (size_t)NMSG * MSGLEN)
            CHECK(memcmp(out.data, msgs, (size_t)NMSG * MSGLEN) == 0,
                  "global ordering / payload");
    }
    size_t total_out = out.len;
    echo_buf_free(&out);
    echo_session_dec_free(&d);
    printf("%-24s decoded=%d out=%zu\n", name, decoded, total_out);
}

/* ---- FEC parity helpers ---- */
typedef struct { uint8_t f[1024]; size_t n; uint32_t seq; int parity; } FecFrame;

static int fec_encode(EchoProfile wire, uint32_t sync_iv, uint32_t fec,
                      uint8_t (*msgs)[MSGLEN], int nmsg,
                      FecFrame *fr, int maxfr) {
    EchoSessionEncoder e;
    echo_session_enc_init(&e, wire, ECHO_PROFILE_MAX, sync_iv, 0);
    echo_session_enc_set_fec(&e, fec);
    EchoBuf out; echo_buf_init(&out);
    for (int i = 0; i < nmsg; i++)
        CHECK(echo_session_send(&e, (uint16_t)(i % 7), msgs[i], MSGLEN, &out) == ECHO_OK,
              "fec send");
    CHECK(echo_session_enc_flush_parity(&e, &out) == ECHO_OK, "fec flush parity");
    echo_session_enc_free(&e);
    int nf = 0; size_t off = 0;
    while (off < out.len && nf < maxfr) {
        size_t fl = 0;
        CHECK(echo_session_frame_length(out.data + off, out.len - off, &fl) == ECHO_OK && fl > 0,
              "fec frame length");
        if (!fl || fl > sizeof(fr[nf].f)) break;
        memcpy(fr[nf].f, out.data + off, fl);
        fr[nf].n = fl;
        fr[nf].parity = fr[nf].f[ECHO_SPROFILE_OFF] == ECHO_SPROFILE_PARITY;
        fr[nf].seq = ((uint32_t)fr[nf].f[2] << 24) | ((uint32_t)fr[nf].f[3] << 16) |
                     ((uint32_t)fr[nf].f[4] << 8) | fr[nf].f[5];
        nf++;
        off += fl;
    }
    echo_buf_free(&out);
    return nf;
}

static void fec_decode(EchoProfile wire, FecFrame *fr, int nf,
                       int drop0, int drop1, int dup_parity_group,
                       EchoBuf *dec) {
    EchoSessionDecoder d;
    echo_session_dec_init(&d, wire);
    for (int i = 0; i < nf; i++) {
        if (!fr[i].parity && ((int)fr[i].seq == drop0 || (int)fr[i].seq == drop1))
            continue;
        EchoStatus st = echo_session_recv(&d, fr[i].f, fr[i].n, dec, NULL);
        CHECK(st == ECHO_OK || st == ECHO_ERR_WAIT, "fec recv status");
        if (dup_parity_group >= 0 && fr[i].parity &&
            (int)fr[i].seq == dup_parity_group) {
            st = echo_session_recv(&d, fr[i].f, fr[i].n, dec, NULL);
            CHECK(st == ECHO_OK || st == ECHO_ERR_WAIT, "fec dup parity status");
        }
        EchoStatus fs;
        while ((fs = echo_session_flush(&d, dec, NULL)) == ECHO_OK) { }
        CHECK(fs == ECHO_ERR_WAIT, "fec flush status");
    }
    echo_session_dec_free(&d);
}

/* fecq decode: drop data seqs drop0/drop1, optionally all P (PARITY3)
 * or all Q (PARITY4) parity frames. */
static void fecq_decode(EchoProfile wire, FecFrame *fr, int nf,
                        int drop0, int drop1, int dropP, int dropQ,
                        EchoBuf *dec) {
    EchoSessionDecoder d;
    echo_session_dec_init(&d, wire);
    for (int i = 0; i < nf; i++) {
        uint8_t prof = fr[i].f[ECHO_SPROFILE_OFF];
        if (!fr[i].parity && ((int)fr[i].seq == drop0 || (int)fr[i].seq == drop1))
            continue;
        if (dropP && prof == ECHO_SPROFILE_PARITY3) continue;
        if (dropQ && prof == ECHO_SPROFILE_PARITY4) continue;
        EchoStatus st = echo_session_recv(&d, fr[i].f, fr[i].n, dec, NULL);
        CHECK(st == ECHO_OK || st == ECHO_ERR_WAIT, "fecq recv status");
        EchoStatus fs;
        while ((fs = echo_session_flush(&d, dec, NULL)) == ECHO_OK) { }
        CHECK(fs == ECHO_ERR_WAIT, "fecq flush status");
    }
    echo_session_dec_free(&d);
}

int main(void) {
    static uint8_t msgs[NMSG][MSGLEN];
    static Frame frames[NMSG];
    static int order[NMSG];
    make_messages(msgs);
    for (int i = 0; i < NMSG; i++) order[i] = i;

    /* 1. clean in-order, compact and robust */
    for (int w = 0; w < 2; w++) {
        EchoSessionEncoder e;
        echo_session_enc_init(&e, (EchoProfile)w, ECHO_PROFILE_MAX, 0, 64);
        encode_all(&e, (EchoProfile)w, msgs, frames);
        echo_session_enc_free(&e);
        char name[64];
        snprintf(name, sizeof(name), "in-order %s", w ? "robust" : "compact");
        decode_order(name, (EchoProfile)w, msgs, frames, order, 0);
    }

    /* 2. reversed chunks: exercise the reorder buffer, for every header
     * version (v2/v3/v4); each buffered frame must stay self-describing. */
    for (int chdr = 0; chdr < 3; chdr++) {
        EchoSessionEncoder e;
        echo_session_enc_init(&e, ECHO_PROFILE_ROBUST, ECHO_PROFILE_MAX, 0, 64);
        e.chdr = (uint32_t)chdr;
        encode_all(&e, ECHO_PROFILE_ROBUST, msgs, frames);
        echo_session_enc_free(&e);
        int k = 0;
        for (int base = 0; base < NMSG; base += 8)
            for (int j = 7; j >= 0 && base + j < NMSG; j--) order[k++] = base + j;
        char name[64];
        snprintf(name, sizeof(name), "reversed chunks chdr=%d", chdr);
        decode_order(name, ECHO_PROFILE_ROBUST, msgs, frames, order, 0);
    }

    /* 3. stream ids are carried correctly */
    {
        EchoSessionEncoder e;
        echo_session_enc_init(&e, ECHO_PROFILE_COMPACT, ECHO_PROFILE_FAST, 0, 0);
        EchoBuf out; echo_buf_init(&out);
        uint8_t m[16] = "hello stream 42!";
        CHECK(echo_session_send(&e, 42, m, sizeof(m), &out) == ECHO_OK, "send stream 42");
        echo_session_enc_free(&e);

        EchoSessionDecoder d;
        echo_session_dec_init(&d, ECHO_PROFILE_COMPACT);
        EchoBuf dec; echo_buf_init(&dec);
        uint16_t sid = 0;
        CHECK(echo_session_recv(&d, out.data, out.len, &dec, &sid) == ECHO_OK, "recv stream 42");
        CHECK(sid == 42, "stream id preserved");
        CHECK(dec.len == sizeof(m) && memcmp(dec.data, m, sizeof(m)) == 0, "stream payload");
        echo_buf_free(&dec); echo_session_dec_free(&d); echo_buf_free(&out);
    }

    /* 4. CRC detects payload corruption */
    {
        EchoSessionEncoder e;
        echo_session_enc_init(&e, ECHO_PROFILE_ROBUST, ECHO_PROFILE_MAX, 0, 0);
        EchoBuf out; echo_buf_init(&out);
        uint8_t m[64]; memset(m, 'A', sizeof(m));
        CHECK(echo_session_send(&e, 1, m, sizeof(m), &out) == ECHO_OK, "send crc");
        echo_session_enc_free(&e);
        /* Flip the last payload byte (just before the 4-byte CRC), not a
         * position derived from the frame length: the length varints move
         * when the compressor improves, and corrupting a length field
         * surfaces as TRUNCATED before the CRC is ever checked. */
        out.data[out.len - 5] ^= 0x20;
        EchoSessionDecoder d; echo_session_dec_init(&d, ECHO_PROFILE_ROBUST);
        EchoBuf dec; echo_buf_init(&dec);
        EchoStatus st = echo_session_recv(&d, out.data, out.len, &dec, NULL);
        CHECK(st == ECHO_ERR_CRC, "crc mismatch reported");
        echo_buf_free(&dec); echo_session_dec_free(&d); echo_buf_free(&out);
    }

    /* 5. digest detects silent divergence (undetected by CRC in compact) */
    {
        EchoSessionEncoder e;
        echo_session_enc_init(&e, ECHO_PROFILE_COMPACT, ECHO_PROFILE_MAX, 0, 1);
        EchoBuf out; echo_buf_init(&out);
        uint8_t m[64]; memset(m, 'B', sizeof(m));
        CHECK(echo_session_send(&e, 1, m, sizeof(m), &out) == ECHO_OK, "send digest");
        echo_session_enc_free(&e);
        /* flip a payload byte: compact has no CRC, only the digest can catch it */
        out.data[12] ^= 0x08;
        EchoSessionDecoder d; echo_session_dec_init(&d, ECHO_PROFILE_COMPACT);
        EchoBuf dec; echo_buf_init(&dec);
        EchoStatus st = echo_session_recv(&d, out.data, out.len, &dec, NULL);
        CHECK(st == ECHO_ERR_DESYNC, "digest mismatch reported");
        echo_buf_free(&dec); echo_session_dec_free(&d); echo_buf_free(&out);
    }

    /* 6. SYNC recovers after an induced gap */
    {
        EchoSessionEncoder e;
        echo_session_enc_init(&e, ECHO_PROFILE_ROBUST, ECHO_PROFILE_MAX, 5, 0);
        EchoBuf out; echo_buf_init(&out);
        for (int i = 0; i < 12; i++) {
            uint8_t m[8] = { (uint8_t)i, 0 };
            echo_session_send(&e, 0, m, sizeof(m), &out);
        }
        echo_session_enc_free(&e);

        size_t offs[13]; int n = 0;
        offs[0] = 0;
        while (offs[n] < out.len) {
            size_t fl = 0;
            CHECK(echo_session_frame_length(out.data + offs[n], out.len - offs[n], &fl) == ECHO_OK,
                  "frame length");
            offs[n + 1] = offs[n] + fl;
            n++;
        }
        EchoSessionDecoder d; echo_session_dec_init(&d, ECHO_PROFILE_ROBUST);
        EchoBuf dec; echo_buf_init(&dec);
        int recovered = 0;
        for (int i = 0; i < n; i++) {
            if (i == 2) continue;
            EchoStatus st = echo_session_recv(&d, out.data + offs[i], offs[i+1]-offs[i], &dec, NULL);
            EchoStatus fs;
            while ((fs = echo_session_flush(&d, &dec, NULL)) == ECHO_OK) { }
            (void)fs;
            if (i >= 5 && st == ECHO_OK) recovered = 1;
        }
        /* A gap is buffered rather than rejected immediately; a link timeout
         * must turn it into DESYNC. */
        CHECK(recovered, "recovered after SYNC");
        echo_session_timeout(&d);
        echo_buf_free(&dec); echo_session_dec_free(&d); echo_buf_free(&out);
    }

    /* 6b. a late duplicate SYNC must not reset a live session */
    {
        EchoSessionEncoder e;
        echo_session_enc_init(&e, ECHO_PROFILE_ROBUST, ECHO_PROFILE_MAX, 3, 0);
        EchoBuf out; echo_buf_init(&out);
        for (int i = 0; i < 8; i++) {
            uint8_t m[16];
            for (int j = 0; j < 16; j++) m[j] = (uint8_t)(i * 17 + j);
            echo_session_send(&e, (uint16_t)i, m, sizeof(m), &out);
        }
        echo_session_enc_free(&e);
        size_t offs[9]; int n = 0; offs[0] = 0;
        while (offs[n] < out.len) {
            size_t fl = 0;
            CHECK(echo_session_frame_length(out.data + offs[n], out.len - offs[n], &fl) == ECHO_OK,
                  "dup frame length");
            offs[n + 1] = offs[n] + fl; n++;
        }
        EchoSessionDecoder d; echo_session_dec_init(&d, ECHO_PROFILE_ROBUST);
        EchoBuf dec; echo_buf_init(&dec);
        EchoStatus st;
        st = echo_session_recv(&d, out.data + offs[0], offs[1]-offs[0], &dec, NULL);
        CHECK(st == ECHO_OK, "SYNC frame 0");
        st = echo_session_recv(&d, out.data + offs[1], offs[2]-offs[1], &dec, NULL);
        CHECK(st == ECHO_OK, "frame 1");
        st = echo_session_recv(&d, out.data + offs[0], offs[1]-offs[0], &dec, NULL);
        CHECK(st == ECHO_ERR_SEQ_OLD, "duplicate SYNC ignored");
        for (int i = 2; i < n; i++) {
            st = echo_session_recv(&d, out.data + offs[i], offs[i+1]-offs[i], &dec, NULL);
            CHECK(st == ECHO_OK, "post-duplicate frame");
            EchoStatus fs;
            while ((fs = echo_session_flush(&d, &dec, NULL)) == ECHO_OK) { }
        }
        CHECK(dec.len == (size_t)n * 16, "duplicate SYNC did not corrupt output");
        if (dec.len == (size_t)n * 16) {
            int ok = 1;
            for (int i = 0; i < n; i++)
                for (int j = 0; j < 16; j++)
                    if (dec.data[i*16+j] != (uint8_t)(i*17+j)) ok = 0;
            CHECK(ok, "post-duplicate payload exact");
        }
        echo_buf_free(&dec); echo_session_dec_free(&d); echo_buf_free(&out);
        printf("late duplicate SYNC: ignored, stream intact\n");
    }

    /* 6c. a SYNC arriving ahead of earlier frames resyncs immediately */
    {
        EchoSessionEncoder e;
        echo_session_enc_init(&e, ECHO_PROFILE_ROBUST, ECHO_PROFILE_MAX, 3, 0);
        EchoBuf out; echo_buf_init(&out);
        for (int i = 0; i < 8; i++) {
            uint8_t m[16];
            for (int j = 0; j < 16; j++) m[j] = (uint8_t)(i * 29 + j);
            echo_session_send(&e, (uint16_t)i, m, sizeof(m), &out);
        }
        echo_session_enc_free(&e);
        size_t offs[9]; int n = 0; offs[0] = 0;
        while (offs[n] < out.len) {
            size_t fl = 0;
            CHECK(echo_session_frame_length(out.data + offs[n], out.len - offs[n], &fl) == ECHO_OK,
                  "early SYNC frame length");
            offs[n + 1] = offs[n] + fl; n++;
        }
        EchoSessionDecoder d; echo_session_dec_init(&d, ECHO_PROFILE_ROBUST);
        EchoBuf dec; echo_buf_init(&dec);
        EchoStatus st = echo_session_recv(&d, out.data + offs[3], offs[4]-offs[3], &dec, NULL);
        CHECK(st == ECHO_OK, "early SYNC accepted");
        for (int i = 4; i < n; i++) {
            st = echo_session_recv(&d, out.data + offs[i], offs[i+1]-offs[i], &dec, NULL);
            CHECK(st == ECHO_OK, "frame after early SYNC");
        }
        CHECK(dec.len == (size_t)(n-3) * 16, "early SYNC output length");
        if (dec.len == (size_t)(n-3)*16) {
            int ok = 1;
            for (int i = 3; i < n; i++)
                for (int j = 0; j < 16; j++)
                    if (dec.data[(i-3)*16+j] != (uint8_t)(i*29+j)) ok = 0;
            CHECK(ok, "early SYNC payload exact");
        }
        echo_buf_free(&dec); echo_session_dec_free(&d); echo_buf_free(&out);
        printf("early SYNC: resynced, tail exact\n");
    }

    /* 6d. 32-bit sequence wraparound */
    {
        EchoSessionEncoder e;
        echo_session_enc_init(&e, ECHO_PROFILE_ROBUST, ECHO_PROFILE_MAX, 0, 0);
        EchoBuf out; echo_buf_init(&out);
        for (int i = 0; i < 4; i++) {
            uint8_t m[12];
            for (int j = 0; j < 12; j++) m[j] = (uint8_t)(i + j);
            echo_session_send(&e, (uint16_t)i, m, sizeof(m), &out);
        }
        echo_session_enc_free(&e);
        size_t offs[5]; int n = 0; offs[0] = 0;
        while (offs[n] < out.len) {
            size_t fl = 0;
            CHECK(echo_session_frame_length(out.data + offs[n], out.len - offs[n], &fl) == ECHO_OK,
                  "wrap frame length");
            offs[n + 1] = offs[n] + fl; n++;
        }
        EchoSessionDecoder d; echo_session_dec_init(&d, ECHO_PROFILE_ROBUST);
        d.expect_seq = 0xFFFFFFFFu;   /* simulate being one frame before wrap */
        EchoBuf dec; echo_buf_init(&dec);
        for (int i = 0; i < n; i++) {
            EchoStatus st = echo_session_recv(&d, out.data + offs[i], offs[i+1]-offs[i], &dec, NULL);
            CHECK(st == ECHO_OK, "frame across 32-bit wrap");
        }
        CHECK(dec.len == (size_t)n * 12, "wrap output length");
        if (dec.len == (size_t)n * 12) {
            int ok = 1;
            for (int i = 0; i < n; i++)
                for (int j = 0; j < 12; j++)
                    if (dec.data[i*12+j] != (uint8_t)(i+j)) ok = 0;
            CHECK(ok, "wrap payload exact");
        }
        echo_buf_free(&dec); echo_session_dec_free(&d); echo_buf_free(&out);
        printf("32-bit seq wrap: decoded across 0xFFFFFFFF -> 0\n");
    }

    /* 6e. first SYNC lost with a non-MAX profile must not wedge the decoder */
    {
        EchoSessionEncoder e;
        echo_session_enc_init(&e, ECHO_PROFILE_ROBUST, ECHO_PROFILE_FAST, 2, 0);
        EchoBuf out; echo_buf_init(&out);
        for (int i = 0; i < 8; i++) {
            uint8_t m[16];
            for (int j = 0; j < 16; j++) m[j] = (uint8_t)(i * 19 + j);
            echo_session_send(&e, (uint16_t)i, m, sizeof(m), &out);
        }
        echo_session_enc_free(&e);
        size_t offs[9]; int n = 0; offs[0] = 0;
        while (offs[n] < out.len) {
            size_t fl = 0;
            CHECK(echo_session_frame_length(out.data + offs[n], out.len - offs[n], &fl) == ECHO_OK,
                  "profile loss frame length");
            offs[n + 1] = offs[n] + fl; n++;
        }
        EchoSessionDecoder d; echo_session_dec_init(&d, ECHO_PROFILE_ROBUST);
        EchoBuf dec; echo_buf_init(&dec);
        /* drop frame 0 (the first SYNC) */
        EchoStatus st = echo_session_recv(&d, out.data + offs[1], offs[2]-offs[1], &dec, NULL);
        CHECK(st == ECHO_ERR_WAIT, "non-MAX future frame buffered, not rejected");
        echo_session_timeout(&d);
        CHECK(d.lost == 1, "lost gap with non-MAX profile");
        int resumed = 0;
        for (int i = 2; i < n; i++) {
            st = echo_session_recv(&d, out.data + offs[i], offs[i+1]-offs[i], &dec, NULL);
            if (st == ECHO_OK) resumed = 1;
        }
        CHECK(resumed, "recovered after next SYNC with non-MAX profile");
        echo_buf_free(&dec); echo_session_dec_free(&d); echo_buf_free(&out);
        printf("lost first SYNC + FAST profile: recovered\n");
    }

    /* 6f. invalid profile is sanitised, never written to the wire */
    {
        EchoSessionEncoder e;
        echo_session_enc_init(&e, ECHO_PROFILE_ROBUST, 99, 0, 0);
        CHECK(e.profile == ECHO_PROFILE_MAX, "invalid profile falls back");
        EchoBuf out; echo_buf_init(&out);
        uint8_t m[4] = {1,2,3,4};
        echo_session_send(&e, 0, m, sizeof(m), &out);
        CHECK(out.data[ECHO_SPROFILE_OFF] == ECHO_PROFILE_MAX,
              "sanitised profile on wire");
        echo_buf_free(&out); echo_session_enc_free(&e);
    }

    /* 6f2. AUTO is a selector, never a wire profile: a frame claiming it
     * must be rejected cleanly, not dispatched to an uninitialised CM. */
    {
        EchoSessionEncoder e;
        echo_session_enc_init(&e, ECHO_PROFILE_ROBUST, ECHO_PROFILE_MAX, 0, 0);
        EchoBuf out; echo_buf_init(&out);
        uint8_t m[4] = {1,2,3,4};
        echo_session_send(&e, 0, m, sizeof(m), &out);
        echo_session_enc_free(&e);
        out.data[ECHO_SPROFILE_OFF] = ECHO_PROFILE_AUTO;
        EchoSessionDecoder d; echo_session_dec_init(&d, ECHO_PROFILE_ROBUST);
        EchoBuf dec; echo_buf_init(&dec);
        EchoStatus st = echo_session_recv(&d, out.data, out.len, &dec, NULL);
        CHECK(st == ECHO_ERR_PROFILE, "AUTO profile rejected");
        CHECK(dec.len == 0, "AUTO profile produces no output");
        echo_buf_free(&dec); echo_session_dec_free(&d); echo_buf_free(&out);
    }

    /* 6g. stale buffered duplicate must not fake a desync on timeout */
    {
        EchoSessionEncoder e;
        echo_session_enc_init(&e, ECHO_PROFILE_COMPACT, ECHO_PROFILE_MAX, 0, 0);
        EchoBuf out; echo_buf_init(&out);
        uint8_t m[4];
        for (int i = 0; i < 3; i++) {
            m[0] = (uint8_t)i; m[1]=2; m[2]=3; m[3]=4;
            echo_session_send(&e, 0, m, sizeof(m), &out);
        }
        echo_session_enc_free(&e);
        size_t offs[4]; int n = 0; offs[0] = 0;
        while (offs[n] < out.len) {
            size_t fl = 0;
            CHECK(echo_session_frame_length(out.data + offs[n], out.len - offs[n], &fl) == ECHO_OK,
                  "stale frame length");
            offs[n + 1] = offs[n] + fl; n++;
        }
        EchoSessionDecoder d; echo_session_dec_init(&d, ECHO_PROFILE_COMPACT);
        EchoBuf dec; echo_buf_init(&dec);
        CHECK(echo_session_recv(&d, out.data + offs[1], offs[2]-offs[1], &dec, NULL)
              == ECHO_ERR_WAIT, "frame 1 buffered");
        CHECK(echo_session_recv(&d, out.data + offs[0], offs[1]-offs[0], &dec, NULL)
              == ECHO_OK, "frame 0 decoded");
        CHECK(echo_session_recv(&d, out.data + offs[1], offs[2]-offs[1], &dec, NULL)
              == ECHO_OK, "duplicate frame 1 decoded in order");
        echo_session_timeout(&d);
        CHECK(d.lost == 0, "stale buffered duplicate did not fake desync");
        echo_buf_free(&dec); echo_session_dec_free(&d); echo_buf_free(&out);
        printf("stale buffered duplicate: no false desync\n");
    }

    /* 6h. late duplicate SYNC across the 32-bit wrap */
    {
        EchoSessionEncoder e;
        echo_session_enc_init(&e, ECHO_PROFILE_ROBUST, ECHO_PROFILE_MAX, 0, 0);
        EchoBuf out; echo_buf_init(&out);
        uint8_t m[8] = {9,8,7,6,5,4,3,2};
        echo_session_send(&e, 0, m, sizeof(m), &out);   /* seq 0, SYNC */
        echo_session_send(&e, 0, m, sizeof(m), &out);   /* seq 1 */
        echo_session_enc_free(&e);
        size_t fl = 0;
        CHECK(echo_session_frame_length(out.data, out.len, &fl) == ECHO_OK, "wrap dup length");
        EchoSessionDecoder d; echo_session_dec_init(&d, ECHO_PROFILE_ROBUST);
        d.expect_seq = 1;   /* wrapped past seq 0 */
        EchoBuf dec; echo_buf_init(&dec);
        CHECK(echo_session_recv(&d, out.data, fl, &dec, NULL) == ECHO_ERR_SEQ_OLD,
              "late SYNC across wrap ignored");
        CHECK(d.lost == 0, "late SYNC across wrap did not disturb state");
        echo_buf_free(&dec); echo_session_dec_free(&d); echo_buf_free(&out);
        printf("late SYNC across 32-bit wrap: ignored\n");
    }

    /* 6i. numeric profile through ESP/2 framing */
    {
        FILE *f = fopen("tests/data/num_walk_pm1.bin", "rb");
        if (f) {
            static uint8_t data[400000];
            size_t n = fread(data, 1, sizeof(data), f);
            fclose(f);
            EchoSessionEncoder e;
            echo_session_enc_init(&e, ECHO_PROFILE_COMPACT,
                                  ECHO_PROFILE_NUMERIC, 0, 0);
            EchoBuf out; echo_buf_init(&out);
            size_t off = 0;
            for (uint32_t i = 0; off < n; i++) {
                size_t m = n - off; if (m > 512) m = 512;
                CHECK(echo_session_send(&e, (uint16_t)i, data + off, m, &out) == ECHO_OK,
                      "numeric session send");
                off += m;
            }
            echo_session_enc_free(&e);
            EchoSessionDecoder d; echo_session_dec_init(&d, ECHO_PROFILE_COMPACT);
            EchoBuf dec; echo_buf_init(&dec);
            off = 0;
            while (off < out.len) {
                size_t fl = 0;
                CHECK(echo_session_frame_length(out.data + off, out.len - off, &fl) == ECHO_OK,
                      "numeric frame length");
                if (!fl) break;
                CHECK(echo_session_recv(&d, out.data + off, fl, &dec, NULL) == ECHO_OK,
                      "numeric frame recv");
                off += fl;
            }
            CHECK(dec.len == n, "numeric session length");
            CHECK(dec.len == n && memcmp(dec.data, data, n) == 0,
                  "numeric session payload");
            echo_buf_free(&dec); echo_session_dec_free(&d); echo_buf_free(&out);
            printf("numeric profile in ESP/2 session: %zu bytes exact\n", n);
        }
    }

    /* 6j. FEC parity: clean, single-drop repair, double-drop SYNC recovery,
     * duplicate parity, partial-group flush, compact wire */
    {
        static FecFrame fr[64];
        EchoBuf dec;
        int nf = fec_encode(ECHO_PROFILE_ROBUST, 0, 8, msgs, 40, fr, 64);
        int npar = 0;
        for (int i = 0; i < nf; i++) npar += fr[i].parity;
        CHECK(nf == 45 && npar == 5, "fec clean frame/parity count");

        echo_buf_init(&dec);
        fec_decode(ECHO_PROFILE_ROBUST, fr, nf, -1, -1, -1, &dec);
        CHECK(dec.len == (size_t)40 * MSGLEN &&
              memcmp(dec.data, msgs, dec.len) == 0, "fec clean payload");
        echo_buf_free(&dec);

        echo_buf_init(&dec);
        fec_decode(ECHO_PROFILE_ROBUST, fr, nf, 3, 20, -1, &dec);
        CHECK(dec.len == (size_t)40 * MSGLEN &&
              memcmp(dec.data, msgs, dec.len) == 0, "fec single-drop repair");
        echo_buf_free(&dec);

        echo_buf_init(&dec);
        fec_decode(ECHO_PROFILE_ROBUST, fr, nf, 5, -1, 0, &dec);
        CHECK(dec.len == (size_t)40 * MSGLEN &&
              memcmp(dec.data, msgs, dec.len) == 0, "fec duplicate parity harmless");
        echo_buf_free(&dec);

        /* compact wire (no per-frame CRC): parity has no CRC either */
        nf = fec_encode(ECHO_PROFILE_COMPACT, 0, 8, msgs, 40, fr, 64);
        echo_buf_init(&dec);
        fec_decode(ECHO_PROFILE_COMPACT, fr, nf, 7, -1, -1, &dec);
        CHECK(dec.len == (size_t)40 * MSGLEN &&
              memcmp(dec.data, msgs, dec.len) == 0, "fec compact repair");
        echo_buf_free(&dec);

        /* two losses in one group: no repair; SYNC at 25 recovers the tail */
        nf = fec_encode(ECHO_PROFILE_ROBUST, 25, 8, msgs, 40, fr, 64);
        echo_buf_init(&dec);
        fec_decode(ECHO_PROFILE_ROBUST, fr, nf, 10, 11, -1, &dec);
        CHECK(dec.len == (size_t)25 * MSGLEN, "fec double-drop length");
        if (dec.len == (size_t)25 * MSGLEN) {
            CHECK(memcmp(dec.data, msgs, (size_t)10 * MSGLEN) == 0,
                  "fec double-drop prefix");
            CHECK(memcmp(dec.data + (size_t)10 * MSGLEN, msgs[25],
                         (size_t)15 * MSGLEN) == 0, "fec double-drop SYNC tail");
        }
        echo_buf_free(&dec);

        /* partial final group: flush_parity emits its parity frame */
        nf = fec_encode(ECHO_PROFILE_ROBUST, 0, 8, msgs, 13, fr, 64);
        npar = 0;
        for (int i = 0; i < nf; i++) npar += fr[i].parity;
        CHECK(nf == 15 && npar == 2, "fec partial group count");
        echo_buf_init(&dec);
        fec_decode(ECHO_PROFILE_ROBUST, fr, nf, 12, -1, -1, &dec);
        CHECK(dec.len == (size_t)13 * MSGLEN &&
              memcmp(dec.data, msgs, dec.len) == 0, "fec partial group repair");
        echo_buf_free(&dec);
        printf("FEC parity: clean/repair/double-drop/flush ok\n");
    }

    /* 6j3. compact-metadata parity (fecm): clean + single-drop repair */
    {
        static FecFrame fr3[64];
        EchoSessionEncoder e;
        echo_session_enc_init(&e, ECHO_PROFILE_ROBUST, ECHO_PROFILE_MAX, 25, 0);
        echo_session_enc_set_fec(&e, 8);
        echo_session_enc_set_fec_compact(&e, 1);
        EchoBuf out; echo_buf_init(&out);
        for (int i = 0; i < 40; i++)
            CHECK(echo_session_send(&e, (uint16_t)(i % 7), msgs[i], MSGLEN, &out) == ECHO_OK,
                  "fecm send");
        CHECK(echo_session_enc_flush_parity(&e, &out) == ECHO_OK, "fecm flush");
        echo_session_enc_free(&e);
        int nf = 0; size_t off = 0;
        while (off < out.len && nf < 64) {
            size_t fl = 0;
            CHECK(echo_session_frame_length(out.data + off, out.len - off, &fl) == ECHO_OK && fl > 0,
                  "fecm frame length");
            if (!fl || fl > sizeof(fr3[nf].f)) break;
            memcpy(fr3[nf].f, out.data + off, fl);
            fr3[nf].n = fl;
            fr3[nf].parity = fr3[nf].f[ECHO_SPROFILE_OFF] == ECHO_SPROFILE_PARITY3;
            fr3[nf].seq = ((uint32_t)fr3[nf].f[2] << 24) | ((uint32_t)fr3[nf].f[3] << 16) |
                          ((uint32_t)fr3[nf].f[4] << 8) | fr3[nf].f[5];
            nf++;
            off += fl;
        }
        echo_buf_free(&out);
        int npar = 0;
        for (int i = 0; i < nf; i++) npar += fr3[i].parity;
        CHECK(nf == 45 && npar == 5, "fecm frame/parity count");

        EchoBuf dec; echo_buf_init(&dec);
        fec_decode(ECHO_PROFILE_ROBUST, fr3, nf, -1, -1, -1, &dec);
        CHECK(dec.len == (size_t)40 * MSGLEN &&
              memcmp(dec.data, msgs, dec.len) == 0, "fecm clean payload");
        echo_buf_free(&dec);

        echo_buf_init(&dec);
        fec_decode(ECHO_PROFILE_ROBUST, fr3, nf, 3, 20, -1, &dec);
        CHECK(dec.len == (size_t)40 * MSGLEN &&
              memcmp(dec.data, msgs, dec.len) == 0, "fecm single-drop repair");
        echo_buf_free(&dec);
        printf("FEC compact-metadata: clean/repair ok\n");
    }

    /* 6j4. two-parity fecq (compact P + GF Q): clean, 1-loss, Q-only,
     * 2-loss same-group repair, and Q-dropped graceful SYNC recovery */
    {
        static FecFrame fr4[64];
        EchoSessionEncoder e;
        echo_session_enc_init(&e, ECHO_PROFILE_ROBUST, ECHO_PROFILE_MAX, 25, 0);
        echo_session_enc_set_fec(&e, 8);
        echo_session_enc_set_fec_q(&e, 1);
        EchoBuf out; echo_buf_init(&out);
        for (int i = 0; i < 40; i++)
            CHECK(echo_session_send(&e, (uint16_t)(i % 7), msgs[i], MSGLEN, &out) == ECHO_OK,
                  "fecq send");
        CHECK(echo_session_enc_flush_parity(&e, &out) == ECHO_OK, "fecq flush");
        echo_session_enc_free(&e);
        int nf = 0; size_t off = 0;
        while (off < out.len && nf < 64) {
            size_t fl = 0;
            CHECK(echo_session_frame_length(out.data + off, out.len - off, &fl) == ECHO_OK && fl > 0,
                  "fecq frame length");
            if (!fl || fl > sizeof(fr4[nf].f)) break;
            memcpy(fr4[nf].f, out.data + off, fl);
            fr4[nf].n = fl;
            fr4[nf].parity = fr4[nf].f[ECHO_SPROFILE_OFF] == ECHO_SPROFILE_PARITY3 ||
                             fr4[nf].f[ECHO_SPROFILE_OFF] == ECHO_SPROFILE_PARITY4;
            fr4[nf].seq = ((uint32_t)fr4[nf].f[2] << 24) | ((uint32_t)fr4[nf].f[3] << 16) |
                          ((uint32_t)fr4[nf].f[4] << 8) | fr4[nf].f[5];
            nf++;
            off += fl;
        }
        echo_buf_free(&out);
        int npar = 0;
        for (int i = 0; i < nf; i++) npar += fr4[i].parity;
        CHECK(nf == 50 && npar == 10, "fecq frame/parity count");

        EchoBuf dec; echo_buf_init(&dec);
        fecq_decode(ECHO_PROFILE_ROBUST, fr4, nf, -1, -1, 0, 0, &dec);
        CHECK(dec.len == (size_t)40 * MSGLEN &&
              memcmp(dec.data, msgs, dec.len) == 0, "fecq clean payload");
        echo_buf_free(&dec);

        echo_buf_init(&dec);
        fecq_decode(ECHO_PROFILE_ROBUST, fr4, nf, 3, 20, 0, 0, &dec);
        CHECK(dec.len == (size_t)40 * MSGLEN &&
              memcmp(dec.data, msgs, dec.len) == 0, "fecq single-drop repair");
        echo_buf_free(&dec);

        echo_buf_init(&dec);
        fecq_decode(ECHO_PROFILE_ROBUST, fr4, nf, 3, -1, 1, 0, &dec);
        CHECK(dec.len == (size_t)40 * MSGLEN &&
              memcmp(dec.data, msgs, dec.len) == 0, "fecq Q-only repair");
        echo_buf_free(&dec);

        echo_buf_init(&dec);
        fecq_decode(ECHO_PROFILE_ROBUST, fr4, nf, 3, 5, 0, 0, &dec);
        CHECK(dec.len == (size_t)40 * MSGLEN &&
              memcmp(dec.data, msgs, dec.len) == 0, "fecq two-loss repair");
        echo_buf_free(&dec);

        echo_buf_init(&dec);
        fecq_decode(ECHO_PROFILE_ROBUST, fr4, nf, 3, 5, 0, 1, &dec);
        CHECK(dec.len == (size_t)18 * MSGLEN, "fecq two-loss Q-dropped length");
        if (dec.len == (size_t)18 * MSGLEN) {
            CHECK(memcmp(dec.data, msgs, (size_t)3 * MSGLEN) == 0,
                  "fecq two-loss Q-dropped prefix");
            CHECK(memcmp(dec.data + (size_t)3 * MSGLEN, msgs[25],
                         (size_t)15 * MSGLEN) == 0, "fecq two-loss Q-dropped SYNC tail");
        }
        echo_buf_free(&dec);
        printf("FEC two-parity: clean/1-loss/Q-only/2-loss/Q-dropped ok\n");
    }

    /* 6k. a lost frame before a SYNC must not desync the model: reset
     * restores fresh table geometry on both sides (scale-gated tables) */
    {
        const size_t big = (4u << 20) + 1024;   /* > ECHO_SCALE_MIN */
        const size_t tail = 200u << 10;         /* < ECHO_SCALE_MIN */
        uint8_t *m0 = malloc(big), *m1 = malloc(big), *m2 = malloc(tail);
        uint32_t lcg = 12345;
        CHECK(m0 && m1 && m2, "reset-desync buffers");
        if (m0 && m1 && m2) {
            static const char *pa = "the quick brown fox jumps over the lazy dog. ";
            static const char *pb = "pack my box with five dozen liquor jugs!! ";
            for (size_t j = 0; j < big; j++) {
                m0[j] = (uint8_t)pa[j % 45];
                m1[j] = (uint8_t)pb[j % 40];
            }
            for (size_t j = 0; j < tail; j++) {
                /* pseudo-random tail: the model must carry the decode,
                 * a geometry mismatch desyncs immediately */
                lcg = lcg * 1664525u + 1013904223u;
                m2[j] = (uint8_t)(lcg >> 24);
            }
            EchoSessionEncoder e;
            echo_session_enc_init(&e, ECHO_PROFILE_COMPACT, ECHO_PROFILE_LITE, 2, 0);
            EchoBuf out; echo_buf_init(&out);
            CHECK(echo_session_send(&e, 0, m0, big, &out) == ECHO_OK, "reset-desync send 0");
            CHECK(echo_session_send(&e, 0, m1, big, &out) == ECHO_OK, "reset-desync send 1");
            CHECK(echo_session_send(&e, 0, m2, tail, &out) == ECHO_OK, "reset-desync send 2");
            echo_session_enc_free(&e);
            size_t offs[4]; int n = 0; offs[0] = 0;
            while (offs[n] < out.len && n < 3) {
                size_t fl = 0;
                CHECK(echo_session_frame_length(out.data + offs[n], out.len - offs[n], &fl) == ECHO_OK,
                      "reset-desync frame length");
                if (!fl) break;
                offs[n + 1] = offs[n] + fl; n++;
            }
            CHECK(n == 3, "reset-desync frame count");
            if (n == 3) {
                EchoSessionDecoder d; echo_session_dec_init(&d, ECHO_PROFILE_COMPACT);
                EchoBuf dec; echo_buf_init(&dec);
                (void)echo_session_recv(&d, out.data + offs[1], offs[2] - offs[1], &dec, NULL);
                EchoStatus st = echo_session_recv(&d, out.data + offs[2], offs[3] - offs[2], &dec, NULL);
                CHECK(st == ECHO_OK, "reset-desync SYNC accepted");
                EchoStatus fs;
                while ((fs = echo_session_flush(&d, &dec, NULL)) == ECHO_OK) { }
                CHECK(dec.len == tail, "reset-desync tail length");
                CHECK(dec.len == tail && memcmp(dec.data, m2, tail) == 0,
                      "reset-desync tail exact");
                echo_buf_free(&dec); echo_session_dec_free(&d);
            }
            echo_buf_free(&out);
        }
        free(m0); free(m1); free(m2);
        printf("lost frame + SYNC: model resync exact\n");
    }

    /* 7. all three profiles round-trip through the session layer */
    for (unsigned pr = 0; pr <= ECHO_PROFILE_LITE; pr++) {
        EchoSessionEncoder e;
        echo_session_enc_init(&e, ECHO_PROFILE_ROBUST, pr, 0, 0);
        EchoBuf out; echo_buf_init(&out);
        for (int i = 0; i < 40; i++)
            CHECK(echo_session_send(&e, (uint16_t)i, msgs[i], MSGLEN, &out) == ECHO_OK,
                  "profile send");
        echo_session_enc_free(&e);
        EchoSessionDecoder d; echo_session_dec_init(&d, ECHO_PROFILE_ROBUST);
        EchoBuf dec; echo_buf_init(&dec);
        size_t off = 0;
        while (off < out.len) {
            size_t fl = 0;
            EchoStatus ls = echo_session_frame_length(out.data + off, out.len - off, &fl);
            CHECK(ls == ECHO_OK && fl > 0, "profile frame length");
            if (ls != ECHO_OK || fl == 0) break;
            EchoStatus st = echo_session_recv(&d, out.data + off, fl, &dec, NULL);
            CHECK(st == ECHO_OK, "profile recv");
            off += fl;
        }
        CHECK(dec.len == (size_t)40 * MSGLEN, "profile output length");
        CHECK(dec.len == (size_t)40 * MSGLEN &&
              memcmp(dec.data, msgs, (size_t)40 * MSGLEN) == 0, "profile payload");
        echo_buf_free(&dec); echo_session_dec_free(&d); echo_buf_free(&out);
    }

    /* 8. opt-in CM profiles (bin 25, long 30, nci 31) through the session
     * layer: the header parsers and cm_profile must carry them, and the
     * payload must round-trip exactly - both the v2 and the v3 compact
     * header forms. */
    {
        static const unsigned optin[] = { ECHO_PROFILE_BIN, ECHO_PROFILE_LONG, ECHO_PROFILE_NCI };
        for (int o = 0; o < 3; o++) {
          for (int chdr = 0; chdr < 3; chdr++) {
            EchoSessionEncoder e;
            echo_session_enc_init(&e, ECHO_PROFILE_COMPACT, optin[o], 0, 0);
            e.chdr = (uint32_t)chdr;
            EchoBuf out; echo_buf_init(&out);
            uint8_t msg[4096];
            for (int i = 0; i < 4096; i++) msg[i] = (uint8_t)(i * 7 + 3);
            CHECK(echo_session_send(&e, 0, msg, sizeof msg, &out) == ECHO_OK,
                  "opt-in profile send");
            echo_session_enc_free(&e);
            EchoSessionDecoder d; echo_session_dec_init(&d, ECHO_PROFILE_COMPACT);
            EchoBuf dec; echo_buf_init(&dec);
            size_t off = 0; int ok = 1;
            while (off < out.len) {
                size_t fl = 0;
                if (echo_session_frame_length(out.data + off, out.len - off, &fl) != ECHO_OK || !fl) { ok = 0; break; }
                if (echo_session_recv(&d, out.data + off, fl, &dec, NULL) != ECHO_OK) { ok = 0; break; }
                off += fl;
            }
            EchoStatus fs;
            while ((fs = echo_session_flush(&d, &dec, NULL)) == ECHO_OK) { }
            CHECK(ok && dec.len == sizeof msg && memcmp(dec.data, msg, sizeof msg) == 0,
                  "opt-in profile session roundtrip");
            echo_buf_free(&dec); echo_session_dec_free(&d); echo_buf_free(&out);
          }
        }
        printf("opt-in profiles (bin, long, nci) in ESP/2 session, v2+v3+v4: exact\n");
    }

    /* 9. reset must equal a fresh init (geometry contract): a profile that
     * resized a table (BIN grows M_RUN) must not leak that size across a
     * reset, or a session that loses a frame can silently desync. */
    {
        EchoPredictor a, b;
        echo_predictor_init(&a);
        echo_predictor_init(&b);
        echo_predictor_set_profile(&a, ECHO_PROFILE_BIN);
        CHECK(a.et[12].bits > b.et[12].bits, "BIN widened M_RUN before reset");
        echo_predictor_reset(&a);
        echo_predictor_set_profile(&a, ECHO_PROFILE_MAX);
        CHECK(a.et[12].bits == b.et[12].bits && a.et[12].mask == b.et[12].mask,
              "reset restores fresh table geometry");
        echo_predictor_free(&a);
        echo_predictor_free(&b);
        printf("reset geometry: fresh-init contract holds\n");
    }

    /* 10. header versions mix freely in one session: a frame never
     * depends on the header form of its neighbours (v2/v3/v4 alternate,
     * with SYNC, DIGEST and a non-MAX profile in play). */
    {
        EchoSessionEncoder e;
        echo_session_enc_init(&e, ECHO_PROFILE_ROBUST, ECHO_PROFILE_FAST, 7, 3);
        EchoBuf out; echo_buf_init(&out);
        static uint8_t m[NMSG][MSGLEN];
        make_messages(m);
        for (int i = 0; i < 60; i++) {
            e.chdr = (uint32_t)(i % 3);
            CHECK(echo_session_send(&e, (uint16_t)(i % 5), m[i], MSGLEN, &out)
                  == ECHO_OK, "mixed-header send");
        }
        echo_session_enc_free(&e);
        size_t off = 0; int ok = 1, nv4 = 0, nframes = 0;
        while (off < out.len) {
            size_t fl = 0;
            if (echo_session_frame_length(out.data + off, out.len - off, &fl) != ECHO_OK || !fl) { ok = 0; break; }
            nv4 += (out.data[off] & 0xF0) == 0xC0 || (out.data[off] & 0xF0) == 0xD0;
            nframes++;
            off += fl;
        }
        CHECK(ok && nframes == 60, "mixed-header frame count");
        CHECK(nv4 == 20, "v4 frames present in the mix");
        EchoSessionDecoder d; echo_session_dec_init(&d, ECHO_PROFILE_ROBUST);
        EchoBuf dec; echo_buf_init(&dec);
        off = 0;
        while (off < out.len) {
            size_t fl = 0;
            if (echo_session_frame_length(out.data + off, out.len - off, &fl) != ECHO_OK || !fl) { ok = 0; break; }
            if (echo_session_recv(&d, out.data + off, fl, &dec, NULL) != ECHO_OK) { ok = 0; break; }
            off += fl;
        }
        EchoStatus fs;
        while ((fs = echo_session_flush(&d, &dec, NULL)) == ECHO_OK) { }
        CHECK(ok && dec.len == 60 * MSGLEN && memcmp(dec.data, m, dec.len) == 0,
              "mixed-header payload exact");
        echo_buf_free(&dec); echo_session_dec_free(&d); echo_buf_free(&out);
        printf("mixed v2/v3/v4 headers: %d v4 frames, exact\n", nv4);
    }

    /* 11. FEC repair of a v4 data frame: parity stays v2, the repaired
     * wire frame is re-parsed as v4 and must decode exactly. */
    {
        EchoSessionEncoder e;
        echo_session_enc_init(&e, ECHO_PROFILE_COMPACT, ECHO_PROFILE_MAX, 0, 0);
        echo_session_enc_set_fec(&e, 4);
        echo_session_enc_set_compact_hdr(&e, 2);
        EchoBuf out; echo_buf_init(&out);
        static uint8_t m[NMSG][MSGLEN];
        make_messages(m);
        for (int i = 0; i < 12; i++)
            CHECK(echo_session_send(&e, (uint16_t)(i % 3), m[i], MSGLEN, &out) == ECHO_OK,
                  "v4 fec send");
        CHECK(echo_session_enc_flush_parity(&e, &out) == ECHO_OK, "v4 fec flush");
        echo_session_enc_free(&e);
        EchoSessionDecoder d; echo_session_dec_init(&d, ECHO_PROFILE_COMPACT);
        EchoBuf dec; echo_buf_init(&dec);
        size_t off = 0; int idx = 0;
        while (off < out.len) {
            size_t fl = 0;
            CHECK(echo_session_frame_length(out.data + off, out.len - off, &fl) == ECHO_OK && fl,
                  "v4 fec frame length");
            if (idx != 2) {   /* lose the third data frame of the first group */
                EchoStatus st = echo_session_recv(&d, out.data + off, fl, &dec, NULL);
                CHECK(st == ECHO_OK || st == ECHO_ERR_WAIT, "v4 fec recv");
                EchoStatus fs;
                while ((fs = echo_session_flush(&d, &dec, NULL)) == ECHO_OK) { }
                CHECK(fs == ECHO_ERR_WAIT, "v4 fec flush");
            }
            off += fl; idx++;
        }
        CHECK(dec.len == 12 * MSGLEN && memcmp(dec.data, m, dec.len) == 0,
              "v4 fec repair exact");
        echo_buf_free(&dec); echo_session_dec_free(&d); echo_buf_free(&out);
        printf("FEC repair of a v4 frame: exact\n");
    }

    /* 12. v5 opt-in session header: preamble + short/extended frames,
     * compact and robust wire, implicit round-robin streams. */
    {
        static const unsigned profs[] = { ECHO_PROFILE_FAST, ECHO_PROFILE_MAX };
        static uint8_t m[NMSG][MSGLEN];
        make_messages(m);
        for (int p = 0; p < 2; p++) {
            for (int w = 0; w < 2; w++) {
                EchoSessionEncoder e;
                echo_session_enc_init(&e, (EchoProfile)w, profs[p], 0, 0);
                echo_session_enc_set_v5(&e, 4);
                EchoBuf out; echo_buf_init(&out);
                for (int i = 0; i < NMSG; i++)
                    CHECK(echo_session_send(&e, (uint16_t)(i % 4), m[i], MSGLEN, &out) == ECHO_OK,
                          "v5 send");
                echo_session_enc_free(&e);
                CHECK(out.len > 0 && out.data[0] == ECHO_SESSION_V5_MAGIC, "v5 preamble marker");
                EchoSessionDecoder d; echo_session_dec_init(&d, (EchoProfile)w);
                EchoBuf dec; echo_buf_init(&dec);
                size_t off = 0; int ok = 1, nshort = 0, npre = 0;
                while (off < out.len) {
                    size_t fl = 0;
                    if (echo_session_frame_length(out.data + off, out.len - off, &fl) != ECHO_OK || !fl) { ok = 0; break; }
                    if (out.data[off] == ECHO_SESSION_V5_MAGIC) npre++;
                    else if (out.data[off] <= 0x7F) nshort++;
                    if (echo_session_recv(&d, out.data + off, fl, &dec, NULL) != ECHO_OK) { ok = 0; break; }
                    off += fl;
                }
                EchoStatus fs;
                while ((fs = echo_session_flush(&d, &dec, NULL)) == ECHO_OK) { }
                CHECK(ok && npre == 1, "v5 preamble count");
                CHECK(w ? nshort == 0 : nshort == NMSG, "v5 short frame count");
                CHECK(dec.len == (size_t)NMSG * MSGLEN && memcmp(dec.data, m, dec.len) == 0,
                      "v5 payload exact");
                echo_buf_free(&dec); echo_session_dec_free(&d); echo_buf_free(&out);
            }
        }
        printf("v5 session header: preamble + short/extended frames, compact/robust exact\n");
    }

    /* 13. v5 variable lengths, explicit stream ids, smart per-frame
     * profile override, sync and digest flags. */
    {
        EchoSessionEncoder e;
        echo_session_enc_init(&e, ECHO_PROFILE_COMPACT, ECHO_PROFILE_MAX, 5, 3);
        echo_session_enc_set_v5(&e, 3);
        echo_session_enc_set_perframe(&e, 1);
        EchoBuf out; echo_buf_init(&out);
        static uint8_t m[NMSG][MSGLEN];
        make_messages(m);
        uint8_t rnd[MSGLEN];
        for (int j = 0; j < MSGLEN; j++) rnd[j] = (uint8_t)(j * 131 + 17);
        size_t total = 0;
        for (int i = 0; i < 60; i++) {
            size_t len = (size_t)(1 + (i * 37) % MSGLEN);
            const uint8_t *src = m[i];
            if (i == 1) { src = rnd; len = sizeof rnd; }
            uint16_t sid = (i == 0) ? 42 : (uint16_t)(i % 3);
            CHECK(echo_session_send(&e, sid, src, len, &out) == ECHO_OK, "v5 var send");
            total += len;
        }
        echo_session_enc_free(&e);
        EchoSessionDecoder d; echo_session_dec_init(&d, ECHO_PROFILE_COMPACT);
        EchoBuf dec; echo_buf_init(&dec);
        size_t off = 0; int ok = 1;
        while (off < out.len) {
            size_t fl = 0;
            if (echo_session_frame_length(out.data + off, out.len - off, &fl) != ECHO_OK || !fl) { ok = 0; break; }
            if (echo_session_recv(&d, out.data + off, fl, &dec, NULL) != ECHO_OK) { ok = 0; break; }
            off += fl;
        }
        EchoStatus fs;
        while ((fs = echo_session_flush(&d, &dec, NULL)) == ECHO_OK) { }
        CHECK(ok && dec.len == total, "v5 var/smart/sync/digest length");
        size_t pos = 0; int exact = 1;
        for (int i = 0; i < 60; i++) {
            size_t len = (size_t)(1 + (i * 37) % MSGLEN);
            const uint8_t *src = m[i];
            if (i == 1) { src = rnd; len = sizeof rnd; }
            if (memcmp(dec.data + pos, src, len) != 0) { exact = 0; break; }
            pos += len;
        }
        CHECK(exact, "v5 var/smart/sync/digest exact");
        echo_buf_free(&dec); echo_session_dec_free(&d); echo_buf_free(&out);
        printf("v5 variable lengths + explicit stream + smart + sync/digest: exact\n");
    }

    /* 14. FEC repair of a v5 data frame (parity stays v2; repaired v5
     * frame re-parsed with explicit seq and decoded exactly). */
    {
        EchoSessionEncoder e;
        echo_session_enc_init(&e, ECHO_PROFILE_COMPACT, ECHO_PROFILE_FAST, 0, 0);
        echo_session_enc_set_fec(&e, 4);
        echo_session_enc_set_v5(&e, 3);
        EchoBuf out; echo_buf_init(&out);
        static uint8_t m[NMSG][MSGLEN];
        make_messages(m);
        for (int i = 0; i < 12; i++)
            CHECK(echo_session_send(&e, (uint16_t)(i % 3), m[i], MSGLEN, &out) == ECHO_OK,
                  "v5 fec send");
        CHECK(echo_session_enc_flush_parity(&e, &out) == ECHO_OK, "v5 fec flush");
        echo_session_enc_free(&e);
        EchoSessionDecoder d; echo_session_dec_init(&d, ECHO_PROFILE_COMPACT);
        EchoBuf dec; echo_buf_init(&dec);
        size_t off = 0; int idx = 0;
        while (off < out.len) {
            size_t fl = 0;
            CHECK(echo_session_frame_length(out.data + off, out.len - off, &fl) == ECHO_OK && fl,
                  "v5 fec frame length");
            if (idx != 2) {   /* lose the second data frame of the first group */
                EchoStatus st = echo_session_recv(&d, out.data + off, fl, &dec, NULL);
                CHECK(st == ECHO_OK || st == ECHO_ERR_WAIT, "v5 fec recv");
                EchoStatus fs;
                while ((fs = echo_session_flush(&d, &dec, NULL)) == ECHO_OK) { }
                CHECK(fs == ECHO_ERR_WAIT, "v5 fec flush");
            }
            off += fl; idx++;
        }
        CHECK(dec.len == 12 * MSGLEN && memcmp(dec.data, m, dec.len) == 0,
              "v5 fec repair exact");
        echo_buf_free(&dec); echo_session_dec_free(&d); echo_buf_free(&out);
        printf("FEC repair of a v5 frame: exact\n");
    }

    /* 15. v5 CRC mode carries explicit seq and detects payload corruption. */
    {
        EchoSessionEncoder e;
        echo_session_enc_init(&e, ECHO_PROFILE_ROBUST, ECHO_PROFILE_FAST, 0, 0);
        echo_session_enc_set_v5(&e, 1);
        EchoBuf out; echo_buf_init(&out);
        uint8_t m[64];
        for (int j = 0; j < 64; j++) m[j] = (uint8_t)(j * 37 + 11);
        CHECK(echo_session_send(&e, 0, m, sizeof m, &out) == ECHO_OK, "v5 crc send");
        echo_session_enc_free(&e);
        size_t off = 0, fl = 0;
        CHECK(echo_session_frame_length(out.data, out.len, &fl) == ECHO_OK && fl > 0,
              "v5 crc preamble length");
        off = fl;
        CHECK(echo_session_frame_length(out.data + off, out.len - off, &fl) == ECHO_OK && fl > 5,
              "v5 crc frame length");
        /* extended header: 0x8A | varint seq(1) | varint clen(1) | payload */
        out.data[off + 3] ^= 0x20;
        EchoSessionDecoder d; echo_session_dec_init(&d, ECHO_PROFILE_ROBUST);
        EchoBuf dec; echo_buf_init(&dec);
        CHECK(echo_session_recv(&d, out.data, off, &dec, NULL) == ECHO_OK, "v5 crc preamble recv");
        EchoStatus st = echo_session_recv(&d, out.data + off, fl, &dec, NULL);
        CHECK(st == ECHO_ERR_CRC, "v5 crc detects corruption");
        echo_buf_free(&dec); echo_session_dec_free(&d); echo_buf_free(&out);
        printf("v5 CRC corruption detection: ok\n");
    }

    /* 16. v6 full-profile preamble (profile 55 FASTREC): 0xE7 preamble,
     * short frames, compact and robust wire, implicit round-robin streams. */
    {
        static const unsigned profs[] = { ECHO_PROFILE_FASTREC };
        static uint8_t m[NMSG][MSGLEN];
        make_messages(m);
        for (int p = 0; p < 1; p++) {
            for (int w = 0; w < 2; w++) {
                EchoSessionEncoder e;
                echo_session_enc_init(&e, (EchoProfile)w, profs[p], 0, 0);
                echo_session_enc_set_v5(&e, 4);
                EchoBuf out; echo_buf_init(&out);
                for (int i = 0; i < NMSG; i++)
                    CHECK(echo_session_send(&e, (uint16_t)(i % 4), m[i], MSGLEN, &out) == ECHO_OK,
                          "v6 send");
                echo_session_enc_free(&e);
                CHECK(out.len > 0 && out.data[0] == ECHO_SESSION_V6_MAGIC, "v6 preamble marker");
                CHECK(out.data[1] == ECHO_PROFILE_FASTREC, "v6 preamble profile");
                EchoSessionDecoder d; echo_session_dec_init(&d, (EchoProfile)w);
                EchoBuf dec; echo_buf_init(&dec);
                size_t off = 0; int ok = 1, nshort = 0, npre = 0;
                while (off < out.len) {
                    size_t fl = 0;
                    if (echo_session_frame_length(out.data + off, out.len - off, &fl) != ECHO_OK || !fl) { ok = 0; break; }
                    if (out.data[off] == ECHO_SESSION_V6_MAGIC) npre++;
                    else if (out.data[off] <= 0x7F) nshort++;
                    if (echo_session_recv(&d, out.data + off, fl, &dec, NULL) != ECHO_OK) { ok = 0; break; }
                    off += fl;
                }
                EchoStatus fs;
                while ((fs = echo_session_flush(&d, &dec, NULL)) == ECHO_OK) { }
                CHECK(ok && npre == 1, "v6 preamble count");
                CHECK(w ? nshort == 0 : nshort == NMSG, "v6 short frame count");
                CHECK(dec.len == (size_t)NMSG * MSGLEN && memcmp(dec.data, m, dec.len) == 0,
                      "v6 payload exact");
                echo_buf_free(&dec); echo_session_dec_free(&d); echo_buf_free(&out);
            }
        }
        /* Invalid full-profile preamble is rejected. */
        uint8_t bad[8] = { ECHO_SESSION_V6_MAGIC, 57, ECHO_SESSION_V5_F_FIXED, 48, 0, 0, 0, 0 };
        size_t fl = 0;
        CHECK(echo_session_frame_length(bad, sizeof bad, &fl) == ECHO_ERR_PROFILE,
              "v6 invalid profile rejected");
        printf("v6 full-profile preamble: 0xE7 + short frames, compact/robust exact\n");
    }

    /* 17. v6 variable lengths, explicit stream ids, smart per-frame
     * profile override, sync and digest flags with profile 55. */
    {
        EchoSessionEncoder e;
        echo_session_enc_init(&e, ECHO_PROFILE_COMPACT, ECHO_PROFILE_FASTREC, 5, 3);
        echo_session_enc_set_v5(&e, 3);
        echo_session_enc_set_perframe(&e, 1);
        EchoBuf out; echo_buf_init(&out);
        static uint8_t m[NMSG][MSGLEN];
        make_messages(m);
        uint8_t rnd[MSGLEN];
        for (int j = 0; j < MSGLEN; j++) rnd[j] = (uint8_t)(j * 131 + 17);
        size_t total = 0;
        for (int i = 0; i < 60; i++) {
            size_t len = (size_t)(1 + (i * 37) % MSGLEN);
            const uint8_t *src = m[i];
            if (i == 1) { src = rnd; len = sizeof rnd; }
            uint16_t sid = (i == 0) ? 42 : (uint16_t)(i % 3);
            CHECK(echo_session_send(&e, sid, src, len, &out) == ECHO_OK, "v6 var send");
            total += len;
        }
        echo_session_enc_free(&e);
        CHECK(out.len > 0 && out.data[0] == ECHO_SESSION_V6_MAGIC, "v6 var preamble");
        EchoSessionDecoder d; echo_session_dec_init(&d, ECHO_PROFILE_COMPACT);
        EchoBuf dec; echo_buf_init(&dec);
        size_t off = 0; int ok = 1;
        while (off < out.len) {
            size_t fl = 0;
            if (echo_session_frame_length(out.data + off, out.len - off, &fl) != ECHO_OK || !fl) { ok = 0; break; }
            if (echo_session_recv(&d, out.data + off, fl, &dec, NULL) != ECHO_OK) { ok = 0; break; }
            off += fl;
        }
        EchoStatus fs;
        while ((fs = echo_session_flush(&d, &dec, NULL)) == ECHO_OK) { }
        CHECK(ok && dec.len == total, "v6 var/smart/sync/digest length");
        size_t pos = 0; int exact = 1;
        for (int i = 0; i < 60; i++) {
            size_t len = (size_t)(1 + (i * 37) % MSGLEN);
            const uint8_t *src = m[i];
            if (i == 1) { src = rnd; len = sizeof rnd; }
            if (memcmp(dec.data + pos, src, len) != 0) { exact = 0; break; }
            pos += len;
        }
        CHECK(exact, "v6 var/smart/sync/digest exact");
        echo_buf_free(&dec); echo_session_dec_free(&d); echo_buf_free(&out);
        printf("v6 variable lengths + explicit stream + smart + sync/digest: exact\n");
    }

    /* 18. v6 full-profile override (0xE8) and CRC corruption detection. */
    {
        EchoSessionEncoder e;
        echo_session_enc_init(&e, ECHO_PROFILE_ROBUST, ECHO_PROFILE_FASTREC, 0, 0);
        echo_session_enc_set_v5(&e, 1);
        EchoBuf out; echo_buf_init(&out);
        uint8_t m[64];
        for (int j = 0; j < 64; j++) m[j] = (uint8_t)(j * 37 + 11);
        CHECK(echo_session_send(&e, 0, m, sizeof m, &out) == ECHO_OK, "v6 crc send");
        echo_session_enc_free(&e);
        size_t off = 0, fl = 0;
        CHECK(echo_session_frame_length(out.data, out.len, &fl) == ECHO_OK && fl > 0,
              "v6 crc preamble length");
        off = fl;
        CHECK(echo_session_frame_length(out.data + off, out.len - off, &fl) == ECHO_OK && fl > 5,
              "v6 crc frame length");
        /* Insert a full-profile override (0xE8 profile 55 lanes 1) before
         * the extended frame and verify the decoder accepts it. */
        EchoBuf ov; echo_buf_init(&ov);
        uint8_t hdr[3] = { ECHO_SESSION_V6_OVR, ECHO_PROFILE_FASTREC, 0 };
        echo_buf_append(&ov, out.data, off);
        echo_buf_append(&ov, hdr, 3);
        echo_buf_append(&ov, out.data + off, out.len - off);
        EchoSessionDecoder d; echo_session_dec_init(&d, ECHO_PROFILE_ROBUST);
        EchoBuf dec; echo_buf_init(&dec);
        CHECK(echo_session_recv(&d, ov.data, off, &dec, NULL) == ECHO_OK, "v6 crc preamble recv");
        size_t fl2 = 0;
        CHECK(echo_session_frame_length(ov.data + off, ov.len - off, &fl2) == ECHO_OK && fl2 == fl + 3,
              "v6 override frame length");
        CHECK(echo_session_recv(&d, ov.data + off, fl2, &dec, NULL) == ECHO_OK, "v6 override recv");
        CHECK(dec.len == sizeof m && memcmp(dec.data, m, sizeof m) == 0, "v6 override exact");
        echo_buf_free(&dec); echo_session_dec_free(&d); echo_buf_free(&ov);
        /* Corrupt the payload of the original stream: CRC must fail. */
        out.data[off + 4] ^= 0x20;
        EchoSessionDecoder d2; echo_session_dec_init(&d2, ECHO_PROFILE_ROBUST);
        EchoBuf dec2; echo_buf_init(&dec2);
        CHECK(echo_session_recv(&d2, out.data, off, &dec2, NULL) == ECHO_OK, "v6 crc preamble recv 2");
        EchoStatus st = echo_session_recv(&d2, out.data + off, fl, &dec2, NULL);
        CHECK(st == ECHO_ERR_CRC, "v6 crc detects corruption");
        echo_buf_free(&dec2); echo_session_dec_free(&d2); echo_buf_free(&out);
        printf("v6 full-profile override + CRC corruption detection: ok\n");
    }

    /* 19. fastrec sparse-map cap: a 64 KiB line-oriented stream in 64 B
     * messages fills the capped M_SPARSE/M_IND maps (8,192 entries) and
     * must still roundtrip exactly. */
    {
        const size_t nmsg = 1024, ms = 64;
        uint8_t *raw = malloc(nmsg * ms);
        CHECK(raw != NULL, "fastrec cap alloc");
        if (raw) {
            for (size_t i = 0; i < nmsg * ms; i++) {
                size_t col = i % 37;
                raw[i] = (uint8_t)(col == 36 ? '\n' : (col % 5 == 0 ? ',' : 'a' + (int)((i * 7 + col * 3) % 26)));
            }
            EchoSessionEncoder e;
            echo_session_enc_init(&e, ECHO_PROFILE_COMPACT, ECHO_PROFILE_FASTREC, 0, 0);
            echo_session_enc_set_v5(&e, 4);
            EchoBuf out; echo_buf_init(&out);
            for (size_t i = 0; i < nmsg; i++)
                CHECK(echo_session_send(&e, (uint16_t)(i % 4), raw + i * ms, ms, &out) == ECHO_OK,
                      "fastrec cap send");
            echo_session_enc_free(&e);
            EchoSessionDecoder d; echo_session_dec_init(&d, ECHO_PROFILE_COMPACT);
            EchoBuf dec; echo_buf_init(&dec);
            size_t off = 0; int ok = 1;
            while (off < out.len) {
                size_t fl = 0;
                if (echo_session_frame_length(out.data + off, out.len - off, &fl) != ECHO_OK || !fl) { ok = 0; break; }
                if (echo_session_recv(&d, out.data + off, fl, &dec, NULL) != ECHO_OK) { ok = 0; break; }
                off += fl;
            }
            EchoStatus fs;
            while ((fs = echo_session_flush(&d, &dec, NULL)) == ECHO_OK) { }
            CHECK(ok && dec.len == nmsg * ms && memcmp(dec.data, raw, nmsg * ms) == 0,
                  "fastrec cap roundtrip exact");
            echo_buf_free(&dec); echo_session_dec_free(&d); echo_buf_free(&out);
            free(raw);
        }
        printf("fastrec sparse-map cap (8,192 entries) roundtrip: exact\n");
    }

    /* 20. fastrec2 (profile 56): same-key residual transform roundtrip on
     * telemetry records split across 64 B frames, edge-case numeric fields,
     * long lines and random bytes. */
    {
        static const char *lines[] = {
            "sensor,0,temp=22.24,hum=43.83,ok=1\n",
            "sensor,0,temp=22.26,hum=43.82,ok=1\n",
            "sensor,1,temp=22.47,hum=44.23,ok=1\n",
            "sensor,1,temp=22.49,hum=44.21,ok=1\n",
            "sensor,15,temp=21.99,hum=45.00,ok=0\n",
            "sensor,15,temp=22.01,hum=44.98,ok=0\n",
            "a,b,.5,.5,22.,22.,x,y\n",
            "a,b,.5,.6,22.,23.,x,y\n",
            "k,1,99999999999999999999,1,2,3,4,5\n",
            "k,1,99999999999999999998,1,2,3,4,5\n",
        };
        const size_t nlines = sizeof lines / sizeof lines[0];
        const size_t ms = 64, nmsg = 256;
        uint8_t *raw = malloc(nmsg * ms);
        CHECK(raw != NULL, "fastrec2 alloc");
        if (raw) {
            for (size_t i = 0; i < nmsg * ms; i++) {
                const char *l = lines[(i / 37) % nlines];
                size_t ll = strlen(l);
                raw[i] = (uint8_t)l[(i % 37) % ll];
            }
            /* A long line (> 255 bytes) and a random tail. */
            for (size_t i = 0; i < 512; i++) raw[i] = (uint8_t)('a' + (i % 26));
            raw[512] = '\n';
            uint32_t rng = 0x12345678u;
            for (size_t i = 513; i < nmsg * ms; i++) {
                rng = rng * 1664525u + 1013904223u;
                raw[i] = (uint8_t)(rng >> 24);
            }
            EchoSessionEncoder e;
            echo_session_enc_init(&e, ECHO_PROFILE_COMPACT, ECHO_PROFILE_FASTREC2, 0, 0);
            echo_session_enc_set_v5(&e, 4);
            EchoBuf out; echo_buf_init(&out);
            for (size_t i = 0; i < nmsg; i++)
                CHECK(echo_session_send(&e, (uint16_t)(i % 4), raw + i * ms, ms, &out) == ECHO_OK,
                      "fastrec2 send");
            echo_session_enc_free(&e);
            CHECK(out.len > 0 && out.data[0] == ECHO_SESSION_V6_MAGIC, "fastrec2 v6 preamble");
            CHECK(out.data[1] == ECHO_PROFILE_FASTREC2, "fastrec2 v6 profile");
            EchoSessionDecoder d; echo_session_dec_init(&d, ECHO_PROFILE_COMPACT);
            EchoBuf dec; echo_buf_init(&dec);
            size_t off = 0; int ok = 1;
            while (off < out.len) {
                size_t fl = 0;
                if (echo_session_frame_length(out.data + off, out.len - off, &fl) != ECHO_OK || !fl) { ok = 0; break; }
                if (echo_session_recv(&d, out.data + off, fl, &dec, NULL) != ECHO_OK) { ok = 0; break; }
                off += fl;
            }
            EchoStatus fs;
            while ((fs = echo_session_flush(&d, &dec, NULL)) == ECHO_OK) { }
            CHECK(ok && dec.len == nmsg * ms && memcmp(dec.data, raw, nmsg * ms) == 0,
                  "fastrec2 roundtrip exact");
            echo_buf_free(&dec); echo_session_dec_free(&d); echo_buf_free(&out);
            free(raw);
        }
        printf("fastrec2 (profile 56) residual transform roundtrip: exact\n");
    }

    printf(fails ? "%d FAILURE(S)\n" : "session tests passed\n", fails);
    return fails ? 1 : 0;
}
