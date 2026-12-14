/* ESP/1 compact framing with tiny-message experiments.
 *
 * Copied from the core proto.c; only the compact-profile framing is changed.
 * The wire format is chosen at compile time with -DTINY_MODE=N:
 *
 *   0  baseline:     varint plain_len | varint clen | payload
 *   1  omit clen:    byte {plen:6, same:1, 0} (+ varint clen only if needed)
 *   2  packed varint: byte {plen:4, clen-plen+8:4} for plen<=7, else escape
 *   3  one-byte hdr: byte {plen:5, code:2, 0}, code = same/+1/-1/varint-clen
 *   4  v3 + batch:    FF FE | varint count | varint msglen | varint clen |
 *                     payload (K messages arithmetic-coded in ONE block)
 *
 * Escape (modes 1-4): a first byte with bit 7 set, followed by the ordinary
 * two varints. For plen < 128 an extra 0x00 continuation byte is forced so
 * the first byte always has bit 7 set (this costs 1 B for plen 32..127).
 * Batch marker FF FE is never emitted by the escape encoder (checked when
 * building the header).
 *
 * Every mode implements echo_frame_length() and byte-exact round trips.
 */
#include "proto.h"

#include <stdlib.h>
#include <string.h>

#if defined(__ARM_FEATURE_CRC32) && defined(__BYTE_ORDER__) && \
    __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
#define ECHO_HAVE_HW_CRC 1
#include <arm_acle.h>
#else
#define ECHO_HAVE_HW_CRC 0
#endif

#ifndef TINY_MODE
#define TINY_MODE 0
#endif

#define TINY_BASELINE  0
#define TINY_OMIT_CLEN 1
#define TINY_PACKED    2
#define TINY_ONE_BYTE  3
#define TINY_BATCH     4

/* ------------------------------------------------------------------ */
/* Buffer                                                             */
/* ------------------------------------------------------------------ */

void echo_buf_init(EchoBuf *b) { b->data = NULL; b->len = 0; b->cap = 0; }
void echo_buf_free(EchoBuf *b) { free(b->data); b->data = NULL; b->len = b->cap = 0; }
void echo_buf_clear(EchoBuf *b) { b->len = 0; }

int echo_buf_append(EchoBuf *b, const void *p, size_t n) {
    if (b->len + n > b->cap) {
        size_t nc = b->cap ? b->cap : 256;
        while (nc < b->len + n) nc *= 2;
        uint8_t *nd = realloc(b->data, nc);
        if (!nd) abort();
        b->data = nd;
        b->cap = nc;
    }
    if (n) memcpy(b->data + b->len, p, n);
    b->len += n;
    return 0;
}

/* ------------------------------------------------------------------ */
/* CRC32C (unchanged from core)                                       */
/* ------------------------------------------------------------------ */

static uint32_t crc_table[256];
static int crc_ready = 0;

__attribute__((unused)) static void crc_init(void) {
    for (uint32_t i = 0; i < 256; i++) {
        uint32_t c = i;
        for (int k = 0; k < 8; k++)
            c = (c & 1) ? (0x82F63B78u ^ (c >> 1)) : (c >> 1);
        crc_table[i] = c;
    }
    crc_ready = 1;
}

uint32_t echo_crc32c(const uint8_t *data, size_t len) {
    uint32_t c = 0xFFFFFFFFu;
#if ECHO_HAVE_HW_CRC
    while (len >= 8) {
        uint64_t v;
        memcpy(&v, data, 8);
        c = (uint32_t)__crc32cd(c, v);
        data += 8;
        len -= 8;
    }
    while (len--) c = __crc32cb(c, *data++);
#else
    if (!crc_ready) crc_init();
    while (len--) c = crc_table[(c ^ *data++) & 0xFF] ^ (c >> 8);
#endif
    return c ^ 0xFFFFFFFFu;
}

/* ------------------------------------------------------------------ */
/* Varints                                                            */
/* ------------------------------------------------------------------ */

static size_t put_varint_raw(uint8_t *p, uint64_t v) {
    size_t n = 0;
    do {
        uint8_t x = (uint8_t)(v & 0x7F);
        v >>= 7;
        if (v) x |= 0x80;
        p[n++] = x;
    } while (v);
    return n;
}

static int get_varint(const uint8_t *p, size_t len, uint64_t *out, size_t *used) {
    uint64_t v = 0;
    int shift = 0;
    size_t i = 0;
    while (i < len && i < 10) {
        uint8_t byte = p[i++];
        v |= (uint64_t)(byte & 0x7F) << shift;
        if (!(byte & 0x80)) {
            *out = v;
            *used = i;
            return 0;
        }
        shift += 7;
    }
    return -1;
}

/* Forced escape: standard varint whose first byte has bit 7 set. */
static size_t put_escape_varint_raw(uint8_t *p, uint64_t v) {
    if (v < 128) {
        p[0] = (uint8_t)(0x80u | v);
        p[1] = 0;
        return 2;
    }
    return put_varint_raw(p, v);
}

/* ------------------------------------------------------------------ */
/* Compact header construction / parsing                              */
/* ------------------------------------------------------------------ */

#define ECHO_MAX_MSG (1u << 28)

/* Returns header length, or 0 on failure. */
static size_t build_compact_header(uint8_t *h, uint64_t plen, uint64_t clen) {
    size_t n = 0;
#if TINY_MODE == TINY_BASELINE
    n = put_varint_raw(h, plen);
    n += put_varint_raw(h + n, clen);
#else
    if (plen <= 31 && TINY_MODE >= TINY_ONE_BYTE) {
        unsigned code;
        if (clen == plen) code = 0;
        else if (clen == plen + 1) code = 1;
        else if (plen > 0 && clen == plen - 1) code = 2;
        else code = 3;                 /* clen varint follows */
        h[n++] = (uint8_t)(plen | (code << 5));
        if (code == 3) n += put_varint_raw(h + n, clen);
    } else if (plen <= 7 && TINY_MODE == TINY_PACKED) {
        long d = (long)clen - (long)plen;
        if (d >= -8 && d <= 7) h[n++] = (uint8_t)((plen << 4) | (unsigned)(d + 8));
        else { n = put_escape_varint_raw(h, plen); n += put_varint_raw(h + n, clen); }
    } else if (plen <= 63 && TINY_MODE == TINY_OMIT_CLEN) {
        h[n++] = (uint8_t)(plen | (clen == plen ? 0x40u : 0u));
        if (clen != plen) n += put_varint_raw(h + n, clen);
    } else {
        n = put_escape_varint_raw(h, plen);
        n += put_varint_raw(h + n, clen);
    }
#endif
#if TINY_MODE >= TINY_BATCH
    /* Never collide with the two-byte batch marker. */
    if (n >= 2 && h[0] == 0xFF && h[1] == 0xFE) return 0;
#endif
    return n;
}

typedef struct {
    uint32_t plen, clen;
    size_t payload_off;
    unsigned flags;
    uint16_t seq;
    int is_batch;
    uint32_t count, mlen;
} SessionHeader;

static EchoStatus parse_header(const uint8_t *buf, size_t len,
                               EchoProfile profile, SessionHeader *h) {
    memset(h, 0, sizeof(*h));
    size_t pos = 0;
    if (profile == ECHO_PROFILE_ROBUST) {
        if (len < 4) return ECHO_ERR_TRUNCATED;
        if (buf[0] != ECHO_MAGIC) return ECHO_ERR_MAGIC;
        if ((buf[1] >> 4) != ECHO_VERSION) return ECHO_ERR_VERSION;
        h->flags = buf[1] & 0x0F;
        h->seq = (uint16_t)((buf[2] << 8) | buf[3]);
        pos = 4;
    }

    uint64_t plen = 0, clen = 0;
    size_t used = 0;

    if (profile == ECHO_PROFILE_COMPACT && TINY_MODE >= TINY_BATCH &&
        len >= 2 && buf[0] == 0xFF && buf[1] == 0xFE) {
        pos = 2;
        uint64_t count = 0, mlen = 0;
        if (get_varint(buf + pos, len - pos, &count, &used)) return ECHO_ERR_TRUNCATED;
        pos += used;
        if (get_varint(buf + pos, len - pos, &mlen, &used)) return ECHO_ERR_TRUNCATED;
        pos += used;
        if (get_varint(buf + pos, len - pos, &clen, &used)) return ECHO_ERR_TRUNCATED;
        pos += used;
        if (!count || count > (1u << 20) || mlen > ECHO_MAX_MSG ||
            count * mlen > ECHO_MAX_MSG) return ECHO_ERR_RANGE;
        h->is_batch = 1;
        h->count = (uint32_t)count;
        h->mlen = (uint32_t)mlen;
        plen = count * mlen;
    } else if (profile == ECHO_PROFILE_COMPACT && TINY_MODE >= TINY_OMIT_CLEN &&
               len >= 1 && !(buf[0] & 0x80)) {
        uint8_t h0 = buf[0];
        pos = 1;
#if TINY_MODE == TINY_OMIT_CLEN
        plen = h0 & 0x3Fu;
        if (h0 & 0x40u) clen = plen;
        else if (get_varint(buf + pos, len - pos, &clen, &used)) return ECHO_ERR_TRUNCATED;
        else pos += used;
#elif TINY_MODE == TINY_PACKED
        plen = h0 >> 4;
        clen = plen + (uint64_t)((h0 & 0x0Fu) - 8u);
        if (clen > ECHO_MAX_MSG) return ECHO_ERR_RANGE;
#else  /* ONE_BYTE or BATCH */
        plen = h0 & 0x1Fu;
        unsigned code = (unsigned)(h0 >> 5);
        if (code == 0) clen = plen;
        else if (code == 1) clen = plen + 1;
        else if (code == 2) {
            if (plen == 0) return ECHO_ERR_RANGE;
            clen = plen - 1;
        } else if (get_varint(buf + pos, len - pos, &clen, &used)) return ECHO_ERR_TRUNCATED;
        else pos += used;
#endif
    } else {
        if (get_varint(buf + pos, len - pos, &plen, &used)) return ECHO_ERR_TRUNCATED;
        pos += used;
        if (get_varint(buf + pos, len - pos, &clen, &used)) return ECHO_ERR_TRUNCATED;
        pos += used;
    }

    if (plen > ECHO_MAX_MSG || clen > ECHO_MAX_MSG) return ECHO_ERR_RANGE;
    size_t crc_len = (h->flags & ECHO_FLAG_CRC) ? 4 : 0;
    if (len < pos + (size_t)clen + crc_len) return ECHO_ERR_TRUNCATED;
    h->plen = (uint32_t)plen;
    h->clen = (uint32_t)clen;
    h->payload_off = pos;
    return ECHO_OK;
}

EchoStatus echo_frame_length(const uint8_t *buf, size_t len,
                             EchoProfile profile, size_t *frame_len) {
    SessionHeader h;
    EchoStatus st = parse_header(buf, len, profile, &h);
    if (st != ECHO_OK) return st;
    size_t crc_len = (h.flags & ECHO_FLAG_CRC) ? 4 : 0;
    size_t total = h.payload_off + (size_t)h.clen + crc_len;
    if (total > len) return ECHO_ERR_TRUNCATED;
    *frame_len = total;
    return ECHO_OK;
}

/* ------------------------------------------------------------------ */
/* Encoder                                                            */
/* ------------------------------------------------------------------ */

void echo_stream_enc_init(EchoStreamEncoder *e, EchoProfile profile,
                          uint32_t sync_interval) {
    echo_stream_enc_init_tiny(e, profile, sync_interval, 0);
}

void echo_stream_enc_init_tiny(EchoStreamEncoder *e, EchoProfile profile,
                               uint32_t sync_interval, size_t batch) {
    echo_init_tables();
    echo_predictor_init(&e->pred);
    e->profile = profile;
    e->seq = 0;
    e->since_sync = 0;
    e->sync_interval = sync_interval;
    e->frames = 0;
    e->batch = batch;
    e->batch_buf = NULL;
    e->batch_len = 0;
    e->batch_n = 0;
    e->batch_mlen = 0;
    e->pending_total = 0;
}

void echo_stream_enc_free(EchoStreamEncoder *e) {
    free(e->batch_buf);
    e->batch_buf = NULL;
    echo_predictor_free(&e->pred);
}

EchoStatus echo_stream_encode(EchoStreamEncoder *e,
                              const uint8_t *msg, size_t len,
                              EchoBuf *out) {
    if (len > ECHO_MAX_MSG) return ECHO_ERR_RANGE;

    int sync = 0;
    if (e->sync_interval && e->since_sync >= e->sync_interval) sync = 1;
    if (sync) {
        echo_predictor_free(&e->pred);
        echo_predictor_init(&e->pred);
        e->since_sync = 0;
    }

    size_t clen = 0;
    uint8_t *comp = echo_encode(msg, len, &clen, &e->pred);
    if (!comp) return ECHO_ERR_RANGE;

    if (e->profile == ECHO_PROFILE_ROBUST) {
        uint8_t hdr[4];
        hdr[0] = ECHO_MAGIC;
        hdr[1] = (uint8_t)((ECHO_VERSION << 4) | (sync ? ECHO_FLAG_SYNC : 0) |
                           ECHO_FLAG_CRC);
        hdr[2] = (uint8_t)(e->seq >> 8);
        hdr[3] = (uint8_t)(e->seq & 0xFF);
        echo_buf_append(out, hdr, 4);
    }

    uint8_t hdr[32];
    size_t n = 0;
    if (e->profile == ECHO_PROFILE_ROBUST || TINY_MODE == TINY_BASELINE) {
        n = (size_t)put_varint_raw(hdr, len);
        n += (size_t)put_varint_raw(hdr + n, clen);
    } else {
        n = build_compact_header(hdr, len, clen);
        if (!n) { free(comp); return ECHO_ERR_RANGE; }
    }
    echo_buf_append(out, hdr, n);
    echo_buf_append(out, comp, clen);

    if (e->profile == ECHO_PROFILE_ROBUST) {
        uint32_t crc = echo_crc32c(msg, len);
        uint8_t t[4] = { (uint8_t)(crc >> 24), (uint8_t)(crc >> 16),
                         (uint8_t)(crc >> 8), (uint8_t)crc };
        echo_buf_append(out, t, 4);
    }

    free(comp);
    e->seq++;
    e->frames++;
    e->since_sync++;
    e->pending_total++;
    return ECHO_OK;
}

/* Emit a batch frame for the buffered equal-length messages. */
static EchoStatus emit_batch(EchoStreamEncoder *e, EchoBuf *out) {
#if TINY_MODE >= TINY_BATCH
    if (!e->batch_n) return ECHO_OK;
    size_t clen = 0;
    uint8_t *comp = echo_encode(e->batch_buf, e->batch_len, &clen, &e->pred);
    if (!comp) return ECHO_ERR_RANGE;
    uint8_t hdr[32];
    size_t n = 0;
    hdr[n++] = 0xFF;
    hdr[n++] = 0xFE;
    n += (size_t)put_varint_raw(hdr + n, e->batch_n);
    n += (size_t)put_varint_raw(hdr + n, e->batch_mlen);
    n += (size_t)put_varint_raw(hdr + n, clen);
    echo_buf_append(out, hdr, n);
    echo_buf_append(out, comp, clen);
    free(comp);
    e->seq++;
    e->frames++;
    e->since_sync++;
    e->batch_n = 0;
    e->batch_len = 0;
    return ECHO_OK;
#else
    (void)e; (void)out;
    return ECHO_OK;
#endif
}

EchoStatus echo_stream_encode_batch(EchoStreamEncoder *e,
                                    const uint8_t *msg, size_t len,
                                    EchoBuf *out, size_t batch) {
#if TINY_MODE >= TINY_BATCH
    if (batch > 1 && e->profile == ECHO_PROFILE_COMPACT) {
        if (e->batch_n && len != e->batch_mlen) {
            EchoStatus st = emit_batch(e, out);
            if (st != ECHO_OK) return st;
        }
        if (!e->batch_buf) {
            size_t cap = len * batch;
            e->batch_buf = malloc(cap);
            if (!e->batch_buf) return ECHO_ERR_RANGE;
        }
        e->batch_mlen = len;
        memcpy(e->batch_buf + e->batch_n * len, msg, len);
        e->batch_n++;
        e->batch_len += len;
        e->pending_total++;
        if (e->batch_n == batch) return emit_batch(e, out);
        return ECHO_OK;
    }
#else
    (void)batch;
#endif
    return echo_stream_encode(e, msg, len, out);
}

EchoStatus echo_stream_flush(EchoStreamEncoder *e, EchoBuf *out) {
    return emit_batch(e, out);
}

/* ------------------------------------------------------------------ */
/* Decoder                                                            */
/* ------------------------------------------------------------------ */

void echo_stream_dec_init(EchoStreamDecoder *d, EchoProfile profile) {
    echo_init_tables();
    echo_predictor_init(&d->pred);
    d->profile = profile;
    d->seq = 0;
    d->lost = 0;
    d->frames = 0;
}

void echo_stream_dec_free(EchoStreamDecoder *d) { echo_predictor_free(&d->pred); }

EchoStatus echo_stream_decode(EchoStreamDecoder *d,
                              const uint8_t *frame, size_t len,
                              EchoBuf *out, size_t *consumed) {
    SessionHeader h;
    EchoStatus st = parse_header(frame, len, d->profile, &h);
    if (st != ECHO_OK) return st;

    size_t pos = h.payload_off;
    size_t crc_len = (h.flags & ECHO_FLAG_CRC) ? 4 : 0;
    size_t total = pos + (size_t)h.clen + crc_len;
    if (consumed) *consumed = total;

    if ((h.flags & ECHO_FLAG_SYNC) && d->profile == ECHO_PROFILE_ROBUST) {
        echo_predictor_free(&d->pred);
        echo_predictor_init(&d->pred);
        d->lost = 0;
        d->seq = h.seq;
    }
    if (d->lost) return ECHO_ERR_DESYNC;
    if (d->profile == ECHO_PROFILE_ROBUST && h.seq != d->seq) {
        d->lost = 1;
        return ECHO_ERR_DESYNC;
    }

    size_t expected = h.is_batch ? (size_t)h.count * (size_t)h.mlen
                                 : (size_t)h.plen;
    size_t outlen = 0;
    uint8_t *plain = echo_decode(frame + pos, (size_t)h.clen, &outlen,
                                 &d->pred, expected);
    if (!plain || outlen != expected) { free(plain); return ECHO_ERR_RANGE; }

    if (crc_len) {
        const uint8_t *t = frame + pos + h.clen;
        uint32_t want = ((uint32_t)t[0] << 24) | ((uint32_t)t[1] << 16) |
                        ((uint32_t)t[2] << 8) | (uint32_t)t[3];
        if (echo_crc32c(plain, outlen) != want) {
            free(plain); d->lost = 1; return ECHO_ERR_CRC;
        }
    }

    /* Preserve per-message boundaries in the output buffer. */
    if (h.is_batch) {
        for (uint32_t i = 0; i < h.count; i++) {
            if (echo_buf_append(out, plain + (size_t)i * h.mlen, h.mlen) != 0) {
                free(plain); return ECHO_ERR_RANGE;
            }
        }
    } else if (echo_buf_append(out, plain, outlen) != 0) {
        free(plain); return ECHO_ERR_RANGE;
    }
    free(plain);

    d->seq++;
    d->frames++;
    return ECHO_OK;
}
