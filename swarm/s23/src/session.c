#include "session.h"
#include "numeric.h"
#include "fb.h"
#include "fastlz.h"

#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------ */
/* Helpers                                                             */
/* ------------------------------------------------------------------ */

static void put_varint(EchoBuf *b, uint64_t v) {
    uint8_t tmp[10];
    int n = 0;
    do {
        uint8_t x = (uint8_t)(v & 0x7F);
        v >>= 7;
        if (v) x |= 0x80;
        tmp[n++] = x;
    } while (v);
    echo_buf_append(b, tmp, (size_t)n);
}

static int get_varint(const uint8_t *p, size_t len, uint64_t *out, size_t *used) {
    uint64_t v = 0;
    int shift = 0;
    size_t i = 0;
    while (i < len && i < 10) {
        uint8_t x = p[i++];
        v |= (uint64_t)(x & 0x7F) << shift;
        if (v > (1u << 28)) return -1;
        if (!(x & 0x80)) { *out = v; *used = i; return 0; }
        shift += 7;
    }
    return -1;
}

static void put_u32be(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);  p[3] = (uint8_t)v;
}
static uint32_t get_u32be(const uint8_t *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}
static void put_u16be(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v;
}
static uint16_t get_u16be(const uint8_t *p) {
    return (uint16_t)((uint16_t)p[0] << 8 | p[1]);
}

/* Modular sequence comparison: correct across the uint32 wrap at 2^32.
 * The reorder window is 64, so a signed 32-bit delta is always unambiguous. */
static int seq_cmp(uint32_t a, uint32_t b) {
    uint32_t d = a - b;
    if (d == 0) return 0;
    return (d & 0x80000000u) ? -1 : 1;   /* no signed conversion needed */
}

static size_t trailer_len(unsigned flags) {
    size_t n = 0;
    if (flags & ECHO_SFLAG_CRC) n += 4;
    if (flags & ECHO_SFLAG_DIGEST) n += 8;
    return n;
}

/* ------------------------------------------------------------------ */
/* Parsing                                                             */
/* ------------------------------------------------------------------ */

typedef struct {
    uint32_t seq;
    uint16_t stream;
    unsigned lanes;
    unsigned flags;
    unsigned profile;
    uint64_t plain_len, clen;
    size_t payload_off;
} SessionHeader;

static EchoStatus parse_header(const uint8_t *buf, size_t len,
                               SessionHeader *h) {
    if (len < ECHO_SLanes_OFF + 1) return ECHO_ERR_TRUNCATED;
    if (buf[0] != ECHO_SESSION_MAGIC) return ECHO_ERR_MAGIC;
    if ((buf[1] >> 4) != ECHO_SESSION_VERSION) return ECHO_ERR_VERSION;

    h->flags = buf[1] & 0x0F;
    h->seq = get_u32be(buf + 2);
    h->stream = get_u16be(buf + 6);
    h->profile = buf[ECHO_SPROFILE_OFF];
    if (h->profile > ECHO_PROFILE_LZ) return ECHO_ERR_PROFILE;
    h->lanes = (unsigned)(buf[ECHO_SLanes_OFF] & 3) + 1;

    size_t pos = ECHO_SLanes_OFF + 1, used = 0;
    if (get_varint(buf + pos, len - pos, &h->plain_len, &used)) return ECHO_ERR_TRUNCATED;
    pos += used;
    if (get_varint(buf + pos, len - pos, &h->clen, &used)) return ECHO_ERR_TRUNCATED;
    pos += used;
    if (h->plain_len > (1u << 28) || h->clen > (1u << 28)) return ECHO_ERR_RANGE;
    if (len < pos + (size_t)h->clen + trailer_len(h->flags)) return ECHO_ERR_TRUNCATED;
    h->payload_off = pos;
    return ECHO_OK;
}

EchoStatus echo_session_frame_length(const uint8_t *buf, size_t len,
                                     size_t *frame_len) {
    SessionHeader h;
    EchoStatus st = parse_header(buf, len, &h);
    if (st != ECHO_OK) return st;
    *frame_len = h.payload_off + (size_t)h.clen + trailer_len(h.flags);
    return ECHO_OK;
}

/* ------------------------------------------------------------------ */
/* Encoder                                                             */
/* ------------------------------------------------------------------ */

void echo_session_enc_init(EchoSessionEncoder *s, EchoProfile wire,
                           unsigned profile, uint32_t sync_interval,
                           uint32_t digest_interval) {
    echo_init_tables();
    echo_predictor_init(&s->pred);
    if (profile != ECHO_PROFILE_NUMERIC && profile != ECHO_PROFILE_BYTE &&
        profile != ECHO_PROFILE_LZ &&
        echo_predictor_set_profile(&s->pred, profile) != 0) {
        echo_predictor_set_profile(&s->pred, ECHO_PROFILE_MAX);
        profile = ECHO_PROFILE_MAX;
    }
    s->wire = wire;
    s->profile = profile;
    s->lanes = 1;
    s->seq = 0;
    s->frames = 0;
    s->since_sync = 0;
    s->sync_interval = sync_interval;
    s->digest_interval = digest_interval;
}

void echo_session_enc_free(EchoSessionEncoder *s) { echo_predictor_free(&s->pred); }

EchoStatus echo_session_send(EchoSessionEncoder *s, uint16_t stream,
                             const uint8_t *msg, size_t len, EchoBuf *out) {
    if (len > (1u << 28)) return ECHO_ERR_RANGE;

    int sync = (s->frames == 0) ||
               (s->sync_interval && s->since_sync >= s->sync_interval);
    if (sync) {
        echo_predictor_free(&s->pred);
        echo_predictor_init(&s->pred);
        if (echo_predictor_set_profile(&s->pred, s->profile) != 0)
            echo_predictor_set_profile(&s->pred, ECHO_PROFILE_MAX);
        s->since_sync = 0;
    }

    size_t clen = 0;
    unsigned lanes = 1;
    uint8_t *comp;
    if (s->profile == ECHO_PROFILE_LZ) {
        FLZParams fp; FLZ_defaults(&fp);
        fp.hashBits = 11; fp.candidates = 4; fp.minMatch = 5;
        fp.lazy = 2; fp.reps = 8; fp.insLimit = 4; fp.hashBytes = 8;
        fp.ofExact = 2;
        comp = malloc(FLZ_compressBound(len));
        clen = FLZ_compress(msg, len, comp, FLZ_compressBound(len), &fp);
        if (!clen) { free(comp); return ECHO_ERR_RANGE; }
    } else if (s->profile == ECHO_PROFILE_BYTE) {
        comp = malloc(len + 16);
        if (!comp || fb_encode(msg, len, comp, &clen) != 0) {
            free(comp); return ECHO_ERR_RANGE;
        }
    } else if (s->profile == ECHO_PROFILE_NUMERIC) {
        comp = echo_encode_numeric_auto(msg, len, &clen, &lanes);
    } else {
        comp = echo_encode(msg, len, &clen, &s->pred);
    }
    if (!comp) return ECHO_ERR_RANGE;

    unsigned flags = 0;
    if (sync) flags |= ECHO_SFLAG_SYNC;
    if (s->wire == ECHO_PROFILE_ROBUST) flags |= ECHO_SFLAG_CRC;
    int digest = s->digest_interval && (s->frames % s->digest_interval == 0);
    if (digest) flags |= ECHO_SFLAG_DIGEST;

    uint8_t hdr[ECHO_SLanes_OFF + 1];
    hdr[0] = ECHO_SESSION_MAGIC;
    hdr[1] = (uint8_t)((ECHO_SESSION_VERSION << 4) | flags);
    put_u32be(hdr + 2, s->seq);
    put_u16be(hdr + 6, stream);
    hdr[ECHO_SPROFILE_OFF] = (uint8_t)s->profile;
    hdr[ECHO_SLanes_OFF] = (uint8_t)(lanes - 1);
    echo_buf_append(out, hdr, sizeof(hdr));
    put_varint(out, len);
    put_varint(out, clen);
    echo_buf_append(out, comp, clen);

    if (s->wire == ECHO_PROFILE_ROBUST) {
        uint32_t crc = echo_crc32c(msg, len);
        uint8_t t[4]; put_u32be(t, crc);
        echo_buf_append(out, t, 4);
    }
    if (digest) {
        uint64_t d = echo_predictor_digest(&s->pred);
        uint8_t t[8];
        for (int i = 0; i < 8; i++) t[i] = (uint8_t)(d >> (56 - 8 * i));
        echo_buf_append(out, t, 8);
    }

    free(comp);
    s->seq++;
    s->frames++;
    s->since_sync++;
    return ECHO_OK;
}

/* ------------------------------------------------------------------ */
/* Decoder                                                             */
/* ------------------------------------------------------------------ */

void echo_session_dec_init(EchoSessionDecoder *s, EchoProfile wire) {
    echo_init_tables();
    echo_predictor_init(&s->pred);
    s->wire = wire;
    s->expect_seq = 0;
    s->frames = 0;
    s->lost = 0;
    s->profile = ECHO_PROFILE_MAX;
    s->lanes = 1;
    memset(s->pending, 0, sizeof(s->pending));
}

void echo_session_dec_free(EchoSessionDecoder *s) {
    for (int i = 0; i < ECHO_SESSION_WINDOW; i++) free(s->pending[i].frame);
    echo_predictor_free(&s->pred);
}

static void clear_pending(EchoSessionDecoder *s) {
    for (int i = 0; i < ECHO_SESSION_WINDOW; i++) {
        free(s->pending[i].frame);
        s->pending[i].frame = NULL;
    }
}

static void reset_model(EchoSessionDecoder *s, unsigned profile) {
    echo_predictor_free(&s->pred);
    echo_predictor_init(&s->pred);
    if (profile != ECHO_PROFILE_NUMERIC && profile != ECHO_PROFILE_BYTE &&
        profile != ECHO_PROFILE_LZ)
        echo_predictor_set_profile(&s->pred, profile);
    s->profile = profile;
    s->lost = 0;
}

/* Decode one already-parsed frame. Returns the status and appends output. */
static EchoStatus decode_one(EchoSessionDecoder *s, const uint8_t *buf,
                             const SessionHeader *h, EchoBuf *out) {
    if (h->flags & ECHO_SFLAG_SYNC) {
        int was_lost = s->lost;
        reset_model(s, h->profile);
        if (was_lost) clear_pending(s);
    }
    if (h->profile != s->profile) { s->lost = 1; return ECHO_ERR_PROFILE; }
    size_t pos = h->payload_off;
    size_t olen = 0;
    uint8_t *plain;
    if (h->profile == ECHO_PROFILE_LZ) {
        olen = (size_t)h->plain_len;
        plain = malloc(olen ? olen : 1);
        if (!plain || FLZ_decompress(buf + pos, (size_t)h->clen, plain, olen) != olen) {
            free(plain); s->lost = 1; return ECHO_ERR_RANGE;
        }
    } else if (h->profile == ECHO_PROFILE_BYTE) {
        olen = (size_t)h->plain_len;
        plain = malloc(olen ? olen : 1);
        if (!plain || fb_decode(buf + pos, (size_t)h->clen, plain, olen) != 0) {
            free(plain); s->lost = 1; return ECHO_ERR_RANGE;
        }
    } else if (h->profile == ECHO_PROFILE_NUMERIC) {
        plain = echo_decode_numeric(buf + pos, (size_t)h->clen, &olen,
                                    (size_t)h->plain_len, h->lanes);
    } else {
        plain = echo_decode(buf + pos, (size_t)h->clen, &olen,
                            &s->pred, (size_t)h->plain_len);
    }
    if (!plain) { s->lost = 1; return ECHO_ERR_RANGE; }

    if (h->flags & ECHO_SFLAG_CRC) {
        size_t tp = pos + (size_t)h->clen;
        uint32_t want = get_u32be(buf + tp);
        if (echo_crc32c(plain, olen) != want) {
            free(plain); s->lost = 1; return ECHO_ERR_CRC;
        }
    }
    if (h->flags & ECHO_SFLAG_DIGEST) {
        size_t tp = pos + (size_t)h->clen + ((h->flags & ECHO_SFLAG_CRC) ? 4 : 0);
        uint64_t want = 0;
        for (int i = 0; i < 8; i++) want = (want << 8) | buf[tp + (size_t)i];
        if (echo_predictor_digest(&s->pred) != want) {
            free(plain); s->lost = 1; return ECHO_ERR_DESYNC;
        }
    }

    if (echo_buf_append(out, plain, olen) != 0) {
        free(plain); return ECHO_ERR_RANGE;
    }
    free(plain);
    s->frames++;
    s->expect_seq++;
    return ECHO_OK;
}

EchoStatus echo_session_recv(EchoSessionDecoder *s,
                             const uint8_t *frame, size_t len,
                             EchoBuf *out, uint16_t *stream) {
    SessionHeader h;
    EchoStatus st = parse_header(frame, len, &h);
    if (st != ECHO_OK) return st;

    /* Reject late/duplicate frames BEFORE touching model state. A duplicate
     * SYNC must not reset a session that has already moved past it. */
    int sc = seq_cmp(h.seq, s->expect_seq);
    if (sc < 0) return ECHO_ERR_SEQ_OLD;

    if (((h.flags & ECHO_SFLAG_CRC) != 0) != (s->wire == ECHO_PROFILE_ROBUST))
        return ECHO_ERR_PROFILE;
    if (s->lost && !(h.flags & ECHO_SFLAG_SYNC)) return ECHO_ERR_DESYNC;

    if (sc > 0) {
        if (h.flags & ECHO_SFLAG_SYNC) {
            /* A SYNC ahead of the expected seq starts a new model generation;
             * anything buffered before it was coded with the old model. */
            reset_model(s, h.profile);
            clear_pending(s);
            s->expect_seq = h.seq;
            SessionHeader dh = h;
            dh.flags &= ~ECHO_SFLAG_SYNC;   /* already reset above */
            if (stream) *stream = h.stream;
            return decode_one(s, frame, &dh, out);
        } else {
            uint32_t delta = (uint32_t)(h.seq - s->expect_seq);
            if (delta >= ECHO_SESSION_WINDOW) { s->lost = 1; return ECHO_ERR_SEQ_JUMP; }
            size_t slot = h.seq % ECHO_SESSION_WINDOW;
            free(s->pending[slot].frame);
            s->pending[slot].frame = malloc(len);
            if (!s->pending[slot].frame) return ECHO_ERR_RANGE;
            memcpy(s->pending[slot].frame, frame, len);
            s->pending[slot].len = len;
            s->pending[slot].seq = h.seq;
            s->pending[slot].stream = h.stream;
            return ECHO_ERR_WAIT;
        }
    }

    /* In-order frame: decode exactly one. Drop any stale buffered copy of
     * the same seq (a duplicate that arrived out of order earlier). */
    size_t slot = h.seq % ECHO_SESSION_WINDOW;
    if (s->pending[slot].frame && s->pending[slot].seq == h.seq) {
        free(s->pending[slot].frame);
        s->pending[slot].frame = NULL;
    }
    st = decode_one(s, frame, &h, out);
    if (st == ECHO_OK && stream) *stream = h.stream;
    return st;
}

void echo_session_timeout(EchoSessionDecoder *s) {
    for (int i = 0; i < ECHO_SESSION_WINDOW; i++) {
        EchoPendingFrame *p = &s->pending[i];
        if (p->frame && seq_cmp(p->seq, s->expect_seq) > 0) {
            s->lost = 1;   /* a future frame is stuck behind an unfilled gap */
            return;
        }
    }
}

EchoStatus echo_session_flush(EchoSessionDecoder *s, EchoBuf *out,
                              uint16_t *stream) {
    if (s->lost) return ECHO_ERR_DESYNC;
    size_t slot = s->expect_seq % ECHO_SESSION_WINDOW;
    EchoPendingFrame *p = &s->pending[slot];
    if (!p->frame || p->seq != s->expect_seq) return ECHO_ERR_WAIT;

    SessionHeader h;
    if (parse_header(p->frame, p->len, &h) != ECHO_OK) {
        free(p->frame); p->frame = NULL; s->lost = 1;
        return ECHO_ERR_DESYNC;
    }
    EchoStatus st = decode_one(s, p->frame, &h, out);
    if (st == ECHO_OK && stream) *stream = h.stream;
    free(p->frame);
    p->frame = NULL;
    return st;
}
