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

    /* 2. reversed chunks: exercise the reorder buffer */
    {
        EchoSessionEncoder e;
        echo_session_enc_init(&e, ECHO_PROFILE_ROBUST, ECHO_PROFILE_MAX, 0, 64);
        encode_all(&e, ECHO_PROFILE_ROBUST, msgs, frames);
        echo_session_enc_free(&e);
        int k = 0;
        for (int base = 0; base < NMSG; base += 8)
            for (int j = 7; j >= 0 && base + j < NMSG; j--) order[k++] = base + j;
        decode_order("reversed chunks", ECHO_PROFILE_ROBUST, msgs, frames, order, 0);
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
        out.data[out.len / 2] ^= 0x20;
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
        CHECK(out.data[1] == ECHO_PROFILE_MAX,
              "sanitised profile on wire");
        echo_buf_free(&out); echo_session_enc_free(&e);
    }

    /* 6g. stale buffered duplicate must not fake a desync on timeout */
    {
        EchoSessionEncoder e;
        echo_session_enc_init(&e, ECHO_PROFILE_ROBUST, ECHO_PROFILE_MAX, 0, 0);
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
        EchoSessionDecoder d; echo_session_dec_init(&d, ECHO_PROFILE_ROBUST);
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
        FILE *f = fopen("num_walk_pm1.bin", "rb");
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


    /* ESP/3 batching: 8 messages per frame, streams and order preserved. */
    {
        EchoSessionEncoder e;
        echo_session_enc_init(&e, ECHO_PROFILE_COMPACT, ECHO_PROFILE_MAX, 0, 0);
        EchoBuf out; echo_buf_init(&out);
        EchoBatchMsg bm[8];
        int k = 0;
        for (int base = 0; base < NMSG; base += 8) {
            for (int j = 0; j < 8; j++) {
                bm[j].stream = (uint16_t)((base + j) % 7);
                bm[j].data = msgs[base + j];
                bm[j].len = MSGLEN;
            }
            size_t old = out.len;
            EchoStatus st = echo_session_send_batch(&e, bm, 8, &out);
            CHECK(st == ECHO_OK, "batch send");
            size_t fl = 0;
            CHECK(echo_session_frame_length(out.data + old, out.len - old, &fl) == ECHO_OK,
                  "batch frame length");
            CHECK(fl == out.len - old, "batch frame length exact");
            k++;
        }
        echo_session_enc_free(&e);

        EchoSessionDecoder d; echo_session_dec_init(&d, ECHO_PROFILE_COMPACT);
        EchoBuf dec; echo_buf_init(&dec);
        size_t off = 0; int frames = 0;
        while (off < out.len) {
            size_t fl = 0;
            CHECK(echo_session_frame_length(out.data + off, out.len - off, &fl) == ECHO_OK,
                  "batch split length");
            if (!fl) break;
            uint16_t sids[8];
            int n = echo_session_recv_batch(&d, out.data + off, fl, &dec, sids, 8);
            CHECK(n == 8, "batch recv count");
            for (int j = 0; j < n && j < 8; j++)
                CHECK(sids[j] == (uint16_t)((frames * 8 + j) % 7), "batch stream id");
            off += fl; frames++;
        }
        CHECK(frames == k, "batch frame count");
        CHECK(dec.len == (size_t)NMSG * MSGLEN, "batch output length");
        CHECK(dec.len == (size_t)NMSG * MSGLEN &&
              memcmp(dec.data, msgs, (size_t)NMSG * MSGLEN) == 0,
              "batch payload / global order");
        echo_buf_free(&dec); echo_buf_free(&out); echo_session_dec_free(&d);
        printf("ESP/3 batch: %d frames, %zu bytes\n", k, out.len);
    }

    /* Robust batch with CRC and reorder: one CRC per batch, exact output. */
    {
        EchoSessionEncoder e;
        echo_session_enc_init(&e, ECHO_PROFILE_ROBUST, ECHO_PROFILE_FAST, 0, 0);
        EchoBuf out; echo_buf_init(&out);
        EchoBatchMsg bm[8];
        size_t offs[64]; int nf = 0; offs[0] = 0;
        for (int base = 0; base < 64; base += 8) {
            for (int j = 0; j < 8; j++) {
                bm[j].stream = (uint16_t)((base + j) % 7);
                bm[j].data = msgs[base + j];
                bm[j].len = MSGLEN;
            }
            CHECK(echo_session_send_batch(&e, bm, 8, &out) == ECHO_OK, "robust batch send");
            size_t fl = 0;
            CHECK(echo_session_frame_length(out.data + offs[nf], out.len - offs[nf], &fl)
                  == ECHO_OK, "robust batch length");
            offs[nf + 1] = offs[nf] + fl; nf++;
        }
        echo_session_enc_free(&e);
        EchoSessionDecoder d; echo_session_dec_init(&d, ECHO_PROFILE_ROBUST);
        EchoBuf dec; echo_buf_init(&dec);
        /* deliver in reverse chunk order to exercise the reorder buffer */
        int decoded = 0;
        for (int i = nf - 1; i >= 0; i--) {
            EchoStatus st = echo_session_recv(&d, out.data + offs[i], offs[i+1]-offs[i],
                                              &dec, NULL);
            CHECK(st == ECHO_OK || st == ECHO_ERR_WAIT, "robust batch recv");
            EchoStatus fs;
            while ((fs = echo_session_flush(&d, &dec, NULL)) == ECHO_OK) decoded += 8;
            CHECK(fs == ECHO_ERR_WAIT, "robust batch flush");
        }
        CHECK(decoded == 64, "robust reorder batch decoded");
        CHECK(dec.len == (size_t)64 * MSGLEN, "robust batch out len");
        CHECK(dec.len == (size_t)64 * MSGLEN &&
              memcmp(dec.data, msgs, (size_t)64 * MSGLEN) == 0,
              "robust batch payload order");
        echo_buf_free(&dec); echo_buf_free(&out); echo_session_dec_free(&d);
        printf("ESP/3 robust batch reorder: %d messages\n", decoded);
    }

    printf(fails ? "%d FAILURE(S)\n" : "session tests passed\n", fails);
    return fails ? 1 : 0;
}
