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

/* ------------------------------------------------------------------ */
/* Buffer                                                              */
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
/* CRC32C (Castagnoli)                                                 */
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
/* Varints (LEB128)                                                    */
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
        if (!(byte & 0x80)) {
            *out = v;
            *used = i;
            return 0;
        }
        shift += 7;
    }
    return -1;
}

/* ------------------------------------------------------------------ */
/* Encoder                                                             */
/* ------------------------------------------------------------------ */

#define ECHO_MAX_MSG (1u << 28)

void echo_stream_enc_init(EchoStreamEncoder *e, EchoProfile profile,
                          uint32_t sync_interval) {
    echo_init_tables();
    echo_predictor_init(&e->pred);
    e->profile = profile;
    e->seq = 0;
    e->since_sync = 0;
    e->sync_interval = sync_interval;
    e->frames = 0;
}

void echo_stream_enc_free(EchoStreamEncoder *e) {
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

    int flags = 0;
    if (sync) flags |= ECHO_FLAG_SYNC;
    if (e->profile == ECHO_PROFILE_ROBUST) flags |= ECHO_FLAG_CRC;

    if (e->profile == ECHO_PROFILE_ROBUST) {
        uint8_t hdr[4];
        hdr[0] = ECHO_MAGIC;
        hdr[1] = (uint8_t)((ECHO_VERSION << 4) | (flags & 0x0F));
        hdr[2] = (uint8_t)(e->seq >> 8);
        hdr[3] = (uint8_t)(e->seq & 0xFF);
        echo_buf_append(out, hdr, 4);
    }
    put_varint(out, len);
    put_varint(out, clen);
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
    return ECHO_OK;
}

/* ------------------------------------------------------------------ */
/* Decoder                                                             */
/* ------------------------------------------------------------------ */

void echo_stream_dec_init(EchoStreamDecoder *d, EchoProfile profile) {
    echo_init_tables();
    echo_predictor_init(&d->pred);
    d->profile = profile;
    d->seq = 0;
    d->lost = 0;
    d->frames = 0;
}

void echo_stream_dec_free(EchoStreamDecoder *d) {
    echo_predictor_free(&d->pred);
}

EchoStatus echo_stream_decode(EchoStreamDecoder *d,
                              const uint8_t *frame, size_t len,
                              EchoBuf *out, size_t *consumed) {
    size_t pos = 0;
    int flags = 0;
    uint16_t seq = 0;

    if (d->profile == ECHO_PROFILE_ROBUST) {
        if (len < 4) return ECHO_ERR_TRUNCATED;
        if (frame[0] != ECHO_MAGIC) return ECHO_ERR_MAGIC;
        int ver = frame[1] >> 4;
        if (ver != ECHO_VERSION) return ECHO_ERR_VERSION;
        flags = frame[1] & 0x0F;
        seq = (uint16_t)((frame[2] << 8) | frame[3]);
        pos = 4;
    }

    uint64_t plen = 0, clen = 0;
    size_t used = 0;
    if (get_varint(frame + pos, len - pos, &plen, &used)) return ECHO_ERR_TRUNCATED;
    pos += used;
    if (get_varint(frame + pos, len - pos, &clen, &used)) return ECHO_ERR_TRUNCATED;
    pos += used;

    if (plen > ECHO_MAX_MSG || clen > ECHO_MAX_MSG) return ECHO_ERR_RANGE;
    size_t crc_len = (flags & ECHO_FLAG_CRC) ? 4 : 0;
    size_t total = pos + (size_t)clen + crc_len;
    if (len < total) return ECHO_ERR_TRUNCATED;
    if (consumed) *consumed = total;

    /* A late/duplicate frame must be ignored BEFORE any model state changes.
     * Otherwise duplicates would reset the model and desynchronise the pipe. */
    if (d->profile == ECHO_PROFILE_ROBUST) {
        uint16_t diff = (uint16_t)(seq - d->seq);
        if (diff & 0x8000u) return ECHO_OK;
    }

    /* A SYNC frame re-establishes a shared model from scratch. */
    if (flags & ECHO_FLAG_SYNC) {
        echo_predictor_free(&d->pred);
        echo_predictor_init(&d->pred);
        d->lost = 0;
        d->seq = seq;
    }

    if (d->lost) return ECHO_ERR_DESYNC;

    if (d->profile == ECHO_PROFILE_ROBUST && seq != d->seq) {
        d->lost = 1;
        return ECHO_ERR_DESYNC;
    }

    size_t outlen = 0;
    uint8_t *plain = echo_decode(frame + pos, (size_t)clen, &outlen, &d->pred,
                                 (size_t)plen);
    if (!plain) return ECHO_ERR_RANGE;

    if (crc_len) {
        const uint8_t *t = frame + pos + clen;
        uint32_t want = ((uint32_t)t[0] << 24) | ((uint32_t)t[1] << 16) |
                        ((uint32_t)t[2] << 8) | (uint32_t)t[3];
        uint32_t got = echo_crc32c(plain, outlen);
        if (want != got) {
            free(plain);
            d->lost = 1;
            return ECHO_ERR_CRC;
        }
    }

    if (echo_buf_append(out, plain, outlen) != 0) {
        free(plain);
        return ECHO_ERR_RANGE;
    }
    free(plain);

    d->seq++;
    d->frames++;
    return ECHO_OK;
}

/* ------------------------------------------------------------------ */
/* Frame length probing (for stream transports)                        */
/* ------------------------------------------------------------------ */

EchoStatus echo_frame_length(const uint8_t *buf, size_t len,
                             EchoProfile profile, size_t *frame_len) {
    size_t pos = 0;
    int flags = 0;

    if (profile == ECHO_PROFILE_ROBUST) {
        if (len < 4) return ECHO_ERR_TRUNCATED;
        if (buf[0] != ECHO_MAGIC) return ECHO_ERR_MAGIC;
        if ((buf[1] >> 4) != ECHO_VERSION) return ECHO_ERR_VERSION;
        flags = buf[1] & 0x0F;
        pos = 4;
    }

    uint64_t plen = 0, clen = 0;
    size_t used = 0;
    if (get_varint(buf + pos, len - pos, &plen, &used)) return ECHO_ERR_TRUNCATED;
    pos += used;
    if (get_varint(buf + pos, len - pos, &clen, &used)) return ECHO_ERR_TRUNCATED;
    pos += used;

    if (plen > ECHO_MAX_MSG || clen > ECHO_MAX_MSG) return ECHO_ERR_RANGE;
    size_t crc_len = (flags & ECHO_FLAG_CRC) ? 4 : 0;
    size_t total = pos + (size_t)clen + crc_len;
    /* The caller sizes its buffer from this value, so never report a frame
     * longer than the bytes actually available. */
    if (total > len) return ECHO_ERR_TRUNCATED;
    *frame_len = total;
    return ECHO_OK;
}
