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
    unsigned shift = 0;
    size_t i = 0;
    while (i < len && i < 10) {
        uint8_t x = p[i++];
        if (shift >= 64) return -1;
        v |= (uint64_t)(x & 0x7F) << shift;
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

static int seq_cmp(uint32_t a, uint32_t b) {
    uint32_t d = a - b;
    if (d == 0) return 0;
    return (d & 0x80000000u) ? -1 : 1;
}

static size_t trailer_len(unsigned flags) {
    size_t n = 0;
    if (flags & ECHO_SFLAG_CRC) n += 4;
    if (flags & ECHO_SFLAG_DIGEST) n += 8;
    return n;
}

/* Zigzag-encode a signed delta into an unsigned varint payload. */
static uint64_t zz_encode(int32_t d) {
    return ((uint64_t)(uint32_t)d << 1) ^ (uint64_t)(d < 0 ? 0xFFFFFFFFu : 0u);
}
static int32_t zz_decode(uint64_t v) {
    return (int32_t)((v >> 1) ^ (uint64_t)(-(int64_t)(v & 1)));
}

/* ------------------------------------------------------------------ */
/* Parsing                                                             */
/* ------------------------------------------------------------------ */

typedef struct {
    uint32_t seq;
    int32_t  seq_delta;
    uint16_t stream;
    unsigned flags;
    unsigned profile;
    int      profile_present;
    unsigned lanes;
    uint64_t plain_len, clen;
    size_t   payload_off;
    int      batch;
    uint64_t count;
} SessionHeader;

/* Parse the framing only. For robust frames seq is stored as a delta;
 * the caller adds it to expect_seq. profile defaults to MAX when absent. */
static EchoStatus parse_header(const uint8_t *buf, size_t len, int robust,
                               SessionHeader *h) {
    memset(h, 0, sizeof(*h));
    size_t pos;
    if (robust) {
        if (len < 2) return ECHO_ERR_TRUNCATED;
        if (buf[0] != ECHO_SESSION_MAGIC) return ECHO_ERR_MAGIC;
        h->flags = buf[1];
        pos = 2;
        uint64_t z; size_t u;
        if (pos > len || get_varint(buf + pos, len - pos, &z, &u)) return ECHO_ERR_TRUNCATED;
        h->seq_delta = zz_decode(z);
        pos += u;
    } else {
        if (len < 1) return ECHO_ERR_TRUNCATED;
        h->flags = buf[0];
        pos = 1;
    }
    if ((h->flags & 0xC0) != 0) return ECHO_ERR_VERSION;

    h->profile = ECHO_PROFILE_MAX;
    if (h->flags & ECHO_SFLAG_PROFILE) {
        if (pos >= len) return ECHO_ERR_TRUNCATED;
        h->profile = buf[pos++];
        if (h->profile > ECHO_PROFILE_LZ) return ECHO_ERR_PROFILE;
        h->profile_present = 1;
        if (h->profile == ECHO_PROFILE_NUMERIC &&
            !(h->flags & ECHO_SFLAG_BATCH)) {
            if (pos >= len) return ECHO_ERR_TRUNCATED;
            h->lanes = (unsigned)(buf[pos++] & 3) + 1;
        } else h->lanes = 1; /* batches carry lanes per message */
    }

    h->stream = 0;
    if (h->flags & ECHO_SFLAG_STREAM) {
        uint64_t v; size_t u;
        if (pos > len || get_varint(buf + pos, len - pos, &v, &u)) return ECHO_ERR_TRUNCATED;
        if (v > 0xFFFF) return ECHO_ERR_RANGE;
        h->stream = (uint16_t)v;
        pos += u;
    }

    uint64_t v; size_t u;
    if (pos > len || get_varint(buf + pos, len - pos, &v, &u)) return ECHO_ERR_TRUNCATED;
    h->plain_len = v >> 1;
    pos += u;
    if (v & 1) {
        if (pos > len || get_varint(buf + pos, len - pos, &h->clen, &u)) return ECHO_ERR_TRUNCATED;
        pos += u;
    } else h->clen = h->plain_len;
    if (h->plain_len > (1u << 28) || h->clen > (1u << 28)) return ECHO_ERR_RANGE;

    h->batch = (h->flags & ECHO_SFLAG_BATCH) != 0;
    if (h->batch) {
        if (pos > len || get_varint(buf + pos, len - pos, &h->count, &u)) return ECHO_ERR_TRUNCATED;
        pos += u;
        if (h->count == 0 || h->count > (1u << 20)) return ECHO_ERR_RANGE;
    } else {
        if (len < pos + (size_t)h->clen + trailer_len(h->flags))
            return ECHO_ERR_TRUNCATED;
    }
    h->payload_off = pos;
    return ECHO_OK;
}

/* Walk a batch's message records; `decode` == 0 only computes total length. */
static EchoStatus walk_batch(const uint8_t *buf, size_t len, SessionHeader *h,
                             int decode, EchoBuf *out, uint16_t *streams,
                             size_t max_streams, size_t *pos_inout,
                             EchoSessionDecoder *s) {
    size_t pos = *pos_inout;
    uint16_t prev_stream = 0;
    size_t   prev_plen = 0;
    for (uint64_t i = 0; i < h->count; i++) {
        if (pos >= len) return ECHO_ERR_TRUNCATED;
        uint8_t m = buf[pos++];
        uint64_t plen, clen;
        uint16_t stream = prev_stream;
        if (pos > len) return ECHO_ERR_TRUNCATED;
        if (m & ECHO_BMSG_STREAM) {
            uint64_t v; size_t u;
            if (get_varint(buf + pos, len - pos, &v, &u)) return ECHO_ERR_TRUNCATED;
            stream = (uint16_t)v; pos += u;
        }
        if (pos > len) return ECHO_ERR_TRUNCATED;
        if (m & ECHO_BMSG_PLEN) {
            uint64_t v; size_t u;
            if (get_varint(buf + pos, len - pos, &v, &u)) return ECHO_ERR_TRUNCATED;
            prev_plen = (size_t)v; pos += u;
        }
        plen = prev_plen;
        if (pos > len) return ECHO_ERR_TRUNCATED;
        if (m & ECHO_BMSG_CLENVAR) {
            uint64_t v; size_t u;
            if (get_varint(buf + pos, len - pos, &v, &u)) return ECHO_ERR_TRUNCATED;
            clen = v; pos += u;
        } else clen = (uint64_t)(m >> 3);
        if (plen > (1u << 28) || clen > (1u << 28)) return ECHO_ERR_RANGE;
        size_t lane_bytes = (h->profile == ECHO_PROFILE_NUMERIC) ? 1u : 0u;
        if (pos > len || len < pos + lane_bytes + (size_t)clen + trailer_len(h->flags))
            return ECHO_ERR_TRUNCATED;
        if (decode) {
            uint8_t *plain;
            size_t olen = 0;
            if (h->profile == ECHO_PROFILE_LZ) {
                olen = (size_t)plen;
                plain = malloc(olen ? olen : 1);
                if (!plain || FLZ_decompress(buf + pos, (size_t)clen, plain, olen) != olen) {
                    free(plain); s->lost = 1; return ECHO_ERR_RANGE;
                }
            } else if (h->profile == ECHO_PROFILE_BYTE) {
                olen = (size_t)plen;
                plain = malloc(olen ? olen : 1);
                if (!plain || fb_decode(buf + pos, (size_t)clen, plain, olen) != 0) {
                    free(plain); s->lost = 1; return ECHO_ERR_RANGE;
                }
            } else if (h->profile == ECHO_PROFILE_NUMERIC) {
                if (pos + 1 > len) return ECHO_ERR_TRUNCATED;
                unsigned lanes = (unsigned)(buf[pos++] & 3) + 1;
                plain = echo_decode_numeric(buf + pos, (size_t)clen, &olen,
                                             (size_t)plen, lanes);
                pos += (size_t)clen;
                if (!plain) { s->lost = 1; return ECHO_ERR_RANGE; }
                goto decoded_msg;
            } else {
                plain = echo_decode(buf + pos, (size_t)clen, &olen, &s->pred, (size_t)plen);
            }
            pos += (size_t)clen;
            if (!plain) { s->lost = 1; return ECHO_ERR_RANGE; }
        decoded_msg:
            if (echo_buf_append(out, plain, olen) != 0) {
                free(plain); return ECHO_ERR_RANGE;
            }
            free(plain);
            if (streams && i < max_streams) streams[i] = stream;
        } else {
            pos += lane_bytes + (size_t)clen;
        }
        prev_stream = stream;
    }
    *pos_inout = pos;
    return ECHO_OK;
}

EchoStatus echo_session_frame_length(const uint8_t *buf, size_t len,
                                     size_t *frame_len) {
    SessionHeader h;
    int robust = (len > 0 && buf[0] == ECHO_SESSION_MAGIC);
    EchoStatus st = parse_header(buf, len, robust, &h);
    if (st != ECHO_OK) return st;
    size_t pos = h.payload_off;
    if (h.batch) {
        /* A dummy decoder is not needed: decode=0 path ignores it. */
        st = walk_batch(buf, len, &h, 0, NULL, NULL, 0, &pos, NULL);
        if (st != ECHO_OK) return st;
    } else pos += (size_t)h.clen;
    if (len < pos + trailer_len(h.flags)) return ECHO_ERR_TRUNCATED;
    *frame_len = pos + trailer_len(h.flags);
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

static int enc_sync(EchoSessionEncoder *s) {
    int sync = (s->frames == 0) ||
               (s->sync_interval && s->since_sync >= s->sync_interval);
    if (sync) {
        echo_predictor_free(&s->pred);
        echo_predictor_init(&s->pred);
        if (echo_predictor_set_profile(&s->pred, s->profile) != 0)
            echo_predictor_set_profile(&s->pred, ECHO_PROFILE_MAX);
        s->since_sync = 0;
    }
    return sync;
}

static uint8_t *compress_msg(EchoSessionEncoder *s, const uint8_t *msg,
                             size_t len, size_t *clen, unsigned *lanes) {
    *lanes = 1;
    if (s->profile == ECHO_PROFILE_LZ) {
        FLZParams fp; FLZ_defaults(&fp);
        fp.hashBits = 11; fp.candidates = 4; fp.minMatch = 5;
        fp.lazy = 2; fp.reps = 8; fp.insLimit = 4; fp.hashBytes = 8;
        fp.ofExact = 2;
        uint8_t *comp = malloc(FLZ_compressBound(len));
        if (!comp) return NULL;
        *clen = FLZ_compress(msg, len, comp, FLZ_compressBound(len), &fp);
        if (!*clen) { free(comp); return NULL; }
        return comp;
    } else if (s->profile == ECHO_PROFILE_BYTE) {
        uint8_t *comp = malloc(len + 16);
        if (!comp || fb_encode(msg, len, comp, clen) != 0) { free(comp); return NULL; }
        return comp;
    } else if (s->profile == ECHO_PROFILE_NUMERIC) {
        return echo_encode_numeric_auto(msg, len, clen, lanes);
    }
    return echo_encode(msg, len, clen, &s->pred);
}

static unsigned enc_flags(EchoSessionEncoder *s, int sync, int digest,
                          int force_profile) {
    unsigned flags = 0;
    if (sync) flags |= ECHO_SFLAG_SYNC;
    if (s->wire == ECHO_PROFILE_ROBUST) flags |= ECHO_SFLAG_CRC;
    if (digest) flags |= ECHO_SFLAG_DIGEST;
    if (sync || force_profile) flags |= ECHO_SFLAG_PROFILE;
    return flags;
}

static void put_prefix(EchoSessionEncoder *s, EchoBuf *out, unsigned flags,
                       int with_lanes) {
    if (s->wire == ECHO_PROFILE_ROBUST) {
        uint8_t m = ECHO_SESSION_MAGIC;
        echo_buf_append(out, &m, 1);
    }
    uint8_t f = (uint8_t)flags;
    echo_buf_append(out, &f, 1);
    if (s->wire == ECHO_PROFILE_ROBUST) {
        put_varint(out, zz_encode(1));  /* implicit seq: next expected frame */
    }
    if (flags & ECHO_SFLAG_PROFILE) {
        uint8_t p = (uint8_t)s->profile;
        echo_buf_append(out, &p, 1);
        if (with_lanes && s->profile == ECHO_PROFILE_NUMERIC) {
            uint8_t l = (uint8_t)(s->lanes - 1);
            echo_buf_append(out, &l, 1);
        }
    }
}

static void put_trailers(EchoSessionEncoder *s, EchoBuf *out, unsigned flags,
                         const uint8_t *msg, size_t len, int digest) {
    if (s->wire == ECHO_PROFILE_ROBUST) {
        uint8_t t[4]; put_u32be(t, echo_crc32c(msg, len));
        echo_buf_append(out, t, 4);
    }
    if (digest) {
        uint64_t d = echo_predictor_digest(&s->pred);
        uint8_t t[8];
        for (int i = 0; i < 8; i++) t[i] = (uint8_t)(d >> (56 - 8 * i));
        echo_buf_append(out, t, 8);
    }
    (void)flags;
}

EchoStatus echo_session_send(EchoSessionEncoder *s, uint16_t stream,
                             const uint8_t *msg, size_t len, EchoBuf *out) {
    if (len > (1u << 28)) return ECHO_ERR_RANGE;
    int sync = enc_sync(s);
    size_t clen = 0; unsigned lanes = 1;
    uint8_t *comp = compress_msg(s, msg, len, &clen, &lanes);
    if (!comp) return ECHO_ERR_RANGE;
    s->lanes = lanes;
    int digest = s->digest_interval && (s->frames % s->digest_interval == 0);
    unsigned flags = enc_flags(s, sync, digest, s->profile == ECHO_PROFILE_NUMERIC);
    if (stream != 0) flags |= ECHO_SFLAG_STREAM;   /* stream 0 is the default */
    put_prefix(s, out, flags, 1);
    if (flags & ECHO_SFLAG_STREAM) put_varint(out, stream);
    put_varint(out, ((uint64_t)len << 1) | (clen != len));
    if (clen != len) put_varint(out, clen);
    echo_buf_append(out, comp, clen);
    put_trailers(s, out, flags, msg, len, digest);
    free(comp);
    s->seq++; s->frames++; s->since_sync++;
    return ECHO_OK;
}

EchoStatus echo_session_send_batch(EchoSessionEncoder *s,
                                   const EchoBatchMsg *msgs, size_t n,
                                   EchoBuf *out) {
    if (!n || n > (1u << 20)) return ECHO_ERR_RANGE;
    int sync = enc_sync(s);
    int digest = s->digest_interval && (s->frames % s->digest_interval == 0);
    unsigned flags = enc_flags(s, sync, digest, s->profile == ECHO_PROFILE_NUMERIC);
    flags |= ECHO_SFLAG_BATCH;
    put_prefix(s, out, flags, 0);
    put_varint(out, n);

    /* Concatenated plaintext is needed for the batch CRC. */
    EchoBuf plain_all; echo_buf_init(&plain_all);
    uint16_t prev_stream = 0;
    size_t   prev_plen = 0;
    for (size_t i = 0; i < n; i++) {
        const uint8_t *msg = msgs[i].data;
        size_t len = msgs[i].len;
        if (len > (1u << 28)) { echo_buf_free(&plain_all); return ECHO_ERR_RANGE; }
        size_t clen = 0; unsigned lanes = 1;
        uint8_t *comp = compress_msg(s, msg, len, &clen, &lanes);
        if (!comp) { echo_buf_free(&plain_all); return ECHO_ERR_RANGE; }
        uint8_t m = 0;
        if (msgs[i].stream != prev_stream) m |= ECHO_BMSG_STREAM;
        if (len != prev_plen) m |= ECHO_BMSG_PLEN;
        if (clen < 32) m |= (uint8_t)(clen << 3);
        else m |= ECHO_BMSG_CLENVAR;
        uint8_t mb = m;
        echo_buf_append(out, &mb, 1);
        if (m & ECHO_BMSG_STREAM) put_varint(out, msgs[i].stream);
        if (m & ECHO_BMSG_PLEN) put_varint(out, len);
        if (m & ECHO_BMSG_CLENVAR) put_varint(out, clen);
        if (s->profile == ECHO_PROFILE_NUMERIC) {
            uint8_t l = (uint8_t)(lanes - 1);
            echo_buf_append(out, &l, 1);
        }
        echo_buf_append(out, comp, clen);
        echo_buf_append(&plain_all, msg, len);
        free(comp);
        prev_stream = msgs[i].stream;
        prev_plen = len;
    }
    put_trailers(s, out, flags, plain_all.data, plain_all.len, digest);
    echo_buf_free(&plain_all);
    s->seq++; s->frames++; s->since_sync++;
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

static int check_trailer_crc(const uint8_t *buf, size_t pos, const uint8_t *plain,
                             size_t olen) {
    uint32_t want = get_u32be(buf + pos);
    return echo_crc32c(plain, olen) == want;
}

static EchoStatus decode_body(EchoSessionDecoder *s, const uint8_t *buf,
                              size_t frame_len, const SessionHeader *h,
                              EchoBuf *out, uint16_t *streams,
                              size_t max_streams, size_t *ndecoded) {
    if (h->flags & ECHO_SFLAG_SYNC) {
        int was_lost = s->lost;
        reset_model(s, h->profile_present ? h->profile : s->profile);
        if (was_lost) clear_pending(s);
    }
    if (h->profile_present) s->profile = h->profile;
    if (h->profile != s->profile) { s->lost = 1; return ECHO_ERR_PROFILE; }

    size_t pos = h->payload_off;
    EchoBuf plain_all; echo_buf_init(&plain_all);
    size_t nmsg = 0;
    if (h->batch) {
        size_t p = pos;
        EchoStatus st = walk_batch(buf, frame_len, (SessionHeader *)h, 1,
                                   &plain_all, streams, max_streams, &p, s);
        if (st != ECHO_OK) { echo_buf_free(&plain_all); return st; }
        pos = p;
        nmsg = (size_t)h->count;
        if (p + trailer_len(h->flags) > frame_len) {
            echo_buf_free(&plain_all); return ECHO_ERR_TRUNCATED;
        }
    } else {
        uint8_t *plain; size_t olen = 0;
        if (h->profile == ECHO_PROFILE_LZ) {
            olen = (size_t)h->plain_len;
            plain = malloc(olen ? olen : 1);
            if (!plain || FLZ_decompress(buf + pos, (size_t)h->clen, plain, olen) != olen) {
                free(plain); s->lost = 1; echo_buf_free(&plain_all); return ECHO_ERR_RANGE;
            }
        } else if (h->profile == ECHO_PROFILE_BYTE) {
            olen = (size_t)h->plain_len;
            plain = malloc(olen ? olen : 1);
            if (!plain || fb_decode(buf + pos, (size_t)h->clen, plain, olen) != 0) {
                free(plain); s->lost = 1; echo_buf_free(&plain_all); return ECHO_ERR_RANGE;
            }
        } else if (h->profile == ECHO_PROFILE_NUMERIC) {
            plain = echo_decode_numeric(buf + pos, (size_t)h->clen, &olen,
                                         (size_t)h->plain_len, h->lanes);
        } else {
            plain = echo_decode(buf + pos, (size_t)h->clen, &olen,
                                &s->pred, (size_t)h->plain_len);
        }
        if (!plain) { s->lost = 1; echo_buf_free(&plain_all); return ECHO_ERR_RANGE; }
        if (echo_buf_append(&plain_all, plain, olen) != 0) {
            free(plain); echo_buf_free(&plain_all); return ECHO_ERR_RANGE;
        }
        free(plain);
        pos += (size_t)h->clen;
        nmsg = 1;
        if (streams && max_streams) streams[0] = h->stream;
    }

    if (h->flags & ECHO_SFLAG_CRC) {
        if (!check_trailer_crc(buf, pos, plain_all.data, plain_all.len)) {
            s->lost = 1; echo_buf_free(&plain_all); return ECHO_ERR_CRC;
        }
        pos += 4;
    }
    if (h->flags & ECHO_SFLAG_DIGEST) {
        uint64_t want = 0;
        for (int i = 0; i < 8; i++) want = (want << 8) | buf[pos + (size_t)i];
        if (echo_predictor_digest(&s->pred) != want) {
            s->lost = 1; echo_buf_free(&plain_all); return ECHO_ERR_DESYNC;
        }
        pos += 8;
    }
    if (echo_buf_append(out, plain_all.data, plain_all.len) != 0) {
        echo_buf_free(&plain_all); return ECHO_ERR_RANGE;
    }
    echo_buf_free(&plain_all);
    s->frames++;
    s->expect_seq++;
    if (ndecoded) *ndecoded = nmsg;
    return ECHO_OK;
}

/* Common recv implementation. `streams` may be NULL. */
static EchoStatus recv_common(EchoSessionDecoder *s, const uint8_t *frame,
                              size_t len, EchoBuf *out, uint16_t *streams,
                              size_t max_streams, int *nmsgs) {
    int robust = (s->wire == ECHO_PROFILE_ROBUST);
    SessionHeader h;
    EchoStatus st = parse_header(frame, len, robust, &h);
    if (st != ECHO_OK) return st;
    if (robust) {
        h.seq = s->expect_seq + (uint32_t)h.seq_delta;
    } else {
        h.seq = s->expect_seq;   /* implicit */
    }

    int sc = seq_cmp(h.seq, s->expect_seq);
    if (sc < 0) return ECHO_ERR_SEQ_OLD;

    if (((h.flags & ECHO_SFLAG_CRC) != 0) != robust) return ECHO_ERR_PROFILE;
    if (s->lost && !(h.flags & ECHO_SFLAG_SYNC)) return ECHO_ERR_DESYNC;

    if (sc > 0) {
        if (h.flags & ECHO_SFLAG_SYNC) {
            reset_model(s, h.profile_present ? h.profile : s->profile);
            clear_pending(s);
            s->expect_seq = h.seq;
            SessionHeader dh = h;
            dh.flags &= ~ECHO_SFLAG_SYNC;
            size_t n = 0;
            st = decode_body(s, frame, len, &dh, out, streams, max_streams, &n);
            if (nmsgs) *nmsgs = (int)n;
            return st;
        }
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

    size_t slot = h.seq % ECHO_SESSION_WINDOW;
    if (s->pending[slot].frame && s->pending[slot].seq == h.seq) {
        free(s->pending[slot].frame);
        s->pending[slot].frame = NULL;
    }
    size_t n = 0;
    st = decode_body(s, frame, len, &h, out, streams, max_streams, &n);
    if (nmsgs) *nmsgs = (int)n;
    return st;
}

EchoStatus echo_session_recv(EchoSessionDecoder *s, const uint8_t *frame,
                             size_t len, EchoBuf *out, uint16_t *stream) {
    int n = 0;
    EchoStatus st = recv_common(s, frame, len, out, stream, stream ? 1 : 0, &n);
    return st;
}

int echo_session_recv_batch(EchoSessionDecoder *s, const uint8_t *frame,
                            size_t len, EchoBuf *out, uint16_t *streams,
                            size_t max_streams) {
    int n = 0;
    EchoStatus st = recv_common(s, frame, len, out, streams, max_streams, &n);
    if (st != ECHO_OK) return -((int)st);
    return n;
}

void echo_session_timeout(EchoSessionDecoder *s) {
    for (int i = 0; i < ECHO_SESSION_WINDOW; i++) {
        EchoPendingFrame *p = &s->pending[i];
        if (p->frame && seq_cmp(p->seq, s->expect_seq) > 0) { s->lost = 1; return; }
    }
}

EchoStatus echo_session_flush(EchoSessionDecoder *s, EchoBuf *out,
                              uint16_t *stream) {
    if (s->lost) return ECHO_ERR_DESYNC;
    size_t slot = s->expect_seq % ECHO_SESSION_WINDOW;
    EchoPendingFrame *p = &s->pending[slot];
    if (!p->frame || p->seq != s->expect_seq) return ECHO_ERR_WAIT;
    SessionHeader h;
    if (parse_header(p->frame, p->len, s->wire == ECHO_PROFILE_ROBUST, &h) != ECHO_OK) {
        free(p->frame); p->frame = NULL; s->lost = 1; return ECHO_ERR_DESYNC;
    }
    size_t n = 0;
    EchoStatus st = decode_body(s, p->frame, p->len, &h, out, stream,
                                 stream ? 1 : 0, &n);
    free(p->frame); p->frame = NULL;
    return st;
}
