#include "session.h"
#include "numeric.h"
#include "fb.h"
#include "fastlz.h"
#include "zfast.h"

#include <stdlib.h>
#include <string.h>

/* CM predictor profiles (MAX/FAST/LITE); everything else on the wire is a
 * non-CM codec whose frames must not touch the shared CM model. */
static int cm_profile(unsigned p) { return p <= ECHO_PROFILE_LITE || p == ECHO_PROFILE_BIN || p == ECHO_PROFILE_LONG || p == ECHO_PROFILE_NCI || p == ECHO_PROFILE_FASTREC || p == ECHO_PROFILE_FASTREC2; }
static int cm_profile_supported(unsigned p) {
    return p == ECHO_PROFILE_MAX || p == ECHO_PROFILE_FAST ||
           p == ECHO_PROFILE_LITE || p == ECHO_PROFILE_BIN ||
           p == ECHO_PROFILE_LONG || p == ECHO_PROFILE_NCI ||
           p == ECHO_PROFILE_NCI_SG || p == ECHO_PROFILE_FASTREC || p == ECHO_PROFILE_FASTREC2;
}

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

/* GF(256) arithmetic (polynomial 0x11d) for the Q parity. */
static uint8_t gf_exp_[512], gf_log_[256];
static int gf_ready_ = 0;
static void gf_init(void) {
    if (gf_ready_) return;
    uint32_t x = 1;
    for (int i = 0; i < 255; i++) {
        gf_exp_[i] = (uint8_t)x;
        gf_log_[x] = (uint8_t)i;
        x <<= 1;
        if (x & 0x100) x ^= 0x11d;
    }
    for (int i = 255; i < 512; i++) gf_exp_[i] = gf_exp_[i - 255];
    gf_ready_ = 1;
}
static inline uint8_t gf_mul(uint8_t a, uint8_t b) {
    return (a && b) ? gf_exp_[gf_log_[a] + gf_log_[b]] : 0;
}
static inline uint8_t gf_inv(uint8_t a) { return gf_exp_[255 - gf_log_[a]]; }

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
    int v5;                 /* 1 = v5 data frame                     */
    int v5_preamble;        /* 1 = v5 session preamble               */
    uint64_t v5_fixed_len;
    uint32_t v5_nstreams;
    int v5_crc;
} SessionHeader;

static int session_profile_valid(unsigned p) {
    return (p <= ECHO_PROFILE_LZ && p != ECHO_PROFILE_AUTO) ||
           p == ECHO_PROFILE_ZFAST ||
           p == ECHO_PROFILE_BIN || p == ECHO_PROFILE_LONG ||
           p == ECHO_PROFILE_NCI || p == ECHO_PROFILE_FASTREC ||
           p == ECHO_PROFILE_FASTREC2 ||
           p == ECHO_SPROFILE_PARITY ||
           p == ECHO_SPROFILE_PARITY3 || p == ECHO_SPROFILE_PARITY4;
}

/* Parse one frame header.  `s` supplies the v5 session defaults (profile,
 * lanes, fixed message size, round-robin stream count) for implicit
 * fields; pass NULL for a stateless length probe (v5 implicit fields then
 * read as zero, which is all echo_session_frame_length needs). */
static EchoStatus parse_header(const EchoSessionDecoder *s,
                               const uint8_t *buf, size_t len,
                               SessionHeader *h) {
    if (len < 1) return ECHO_ERR_TRUNCATED;
    memset(h, 0, sizeof(*h));
    h->lanes = 1;
    unsigned ver;
    size_t pos = 0, used = 0;

    if (buf[0] == ECHO_SESSION_V5_MAGIC) {
        /* v5 session preamble: 0xE5 | profile/lanes | flags [fixed] [nstreams] */
        if (len < 3) return ECHO_ERR_TRUNCATED;
        uint8_t pb = buf[1];
        h->profile = pb & 31u;
        h->lanes = (unsigned)((pb >> 5) & 3u) + 1;
        if (!session_profile_valid(h->profile)) return ECHO_ERR_PROFILE;
        uint8_t f = buf[2];
        h->v5_preamble = 1;
        h->v5_crc = (f & ECHO_SESSION_V5_F_CRC) ? 1 : 0;
        pos = 3;
        if (f & ECHO_SESSION_V5_F_FIXED) {
            uint64_t v;
            if (get_varint(buf + pos, len - pos, &v, &used)) return ECHO_ERR_TRUNCATED;
            if (v > (1u << 28)) return ECHO_ERR_RANGE;
            h->v5_fixed_len = v;
            pos += used;
        }
        if (f & ECHO_SESSION_V5_F_STREAMS) {
            uint64_t v;
            if (get_varint(buf + pos, len - pos, &v, &used)) return ECHO_ERR_TRUNCATED;
            if (v == 0 || v > 65535) return ECHO_ERR_RANGE;
            h->v5_nstreams = (uint32_t)v;
            pos += used;
        }
        h->payload_off = pos;
        return ECHO_OK;
    }

    if (buf[0] == ECHO_SESSION_V6_MAGIC) {
        /* v6 full-profile preamble: 0xE7 | profile(8) | flags(8) */
        if (len < 3) return ECHO_ERR_TRUNCATED;
        h->profile = buf[1];
        h->lanes = (unsigned)((buf[2] >> 3) & 3u) + 1;
        if (!session_profile_valid(h->profile)) return ECHO_ERR_PROFILE;
        uint8_t f = buf[2];
        h->v5_preamble = 1;
        h->v5_crc = (f & ECHO_SESSION_V5_F_CRC) ? 1 : 0;
        pos = 3;
        if (f & ECHO_SESSION_V5_F_FIXED) {
            uint64_t v;
            if (get_varint(buf + pos, len - pos, &v, &used)) return ECHO_ERR_TRUNCATED;
            if (v > (1u << 28)) return ECHO_ERR_RANGE;
            h->v5_fixed_len = v;
            pos += used;
        }
        if (f & ECHO_SESSION_V5_F_STREAMS) {
            uint64_t v;
            if (get_varint(buf + pos, len - pos, &v, &used)) return ECHO_ERR_TRUNCATED;
            if (v == 0 || v > 65535) return ECHO_ERR_RANGE;
            h->v5_nstreams = (uint32_t)v;
            pos += used;
        }
        h->payload_off = pos;
        return ECHO_OK;
    }

    if (buf[0] <= 0x7F || (buf[0] & 0xC0) == 0x80 ||
        buf[0] == ECHO_SESSION_V5_OVR || buf[0] == ECHO_SESSION_V6_OVR) {
        /* v5 data frame: short (0x00..0x7F), extended (0x80..0xBF), or
         * 0xE6 profile/lanes override followed by short/extended. */
        if (s && !s->v5) return ECHO_ERR_DESYNC;
        unsigned profile = (s && s->v5) ? s->v5_profile : ECHO_PROFILE_MAX;
        unsigned lanes = (s && s->v5) ? s->v5_lanes : 1;
        if (buf[0] == ECHO_SESSION_V5_OVR) {
            if (len < 2) return ECHO_ERR_TRUNCATED;
            uint8_t pb = buf[1];
            profile = pb & 31u;
            lanes = (unsigned)((pb >> 5) & 3u) + 1;
            if (!session_profile_valid(profile)) return ECHO_ERR_PROFILE;
            pos = 2;
            if (len < 3) return ECHO_ERR_TRUNCATED;
        } else if (buf[0] == ECHO_SESSION_V6_OVR) {
            if (len < 3) return ECHO_ERR_TRUNCATED;
            profile = buf[1];
            lanes = (unsigned)buf[2] + 1;
            if (!session_profile_valid(profile)) return ECHO_ERR_PROFILE;
            pos = 3;
            if (len < 4) return ECHO_ERR_TRUNCATED;
        }
        uint8_t b0 = buf[pos];
        int ex_seq = 0, ex_stream = 0, ex_plain = 0;
        h->v5 = 1;
        h->profile = profile;
        h->lanes = lanes;
        if (b0 <= 0x7F) {
            h->clen = b0;
            h->payload_off = pos + 1;
            if (len < h->payload_off + (size_t)h->clen) return ECHO_ERR_TRUNCATED;
        } else if ((b0 & 0xC0) == 0x80) {
            unsigned vf = b0 & 7u;
            ex_plain = (b0 >> 5) & 1;
            ex_stream = (b0 >> 4) & 1;
            ex_seq = (b0 >> 3) & 1;
            h->flags = ((vf & 1) ? ECHO_SFLAG_SYNC : 0) |
                       ((vf & 2) ? ECHO_SFLAG_CRC : 0) |
                       ((vf & 4) ? ECHO_SFLAG_DIGEST : 0);
            pos++;
            uint64_t v;
            if (ex_seq) {
                if (get_varint(buf + pos, len - pos, &v, &used)) return ECHO_ERR_TRUNCATED;
                if (v > 0xFFFFFFFFu) return ECHO_ERR_RANGE;
                h->seq = (uint32_t)v;
                pos += used;
            }
            if (ex_stream) {
                if (get_varint(buf + pos, len - pos, &v, &used)) return ECHO_ERR_TRUNCATED;
                if (v > 0xFFFFu) return ECHO_ERR_RANGE;
                h->stream = (uint16_t)v;
                pos += used;
            }
            if (ex_plain) {
                if (get_varint(buf + pos, len - pos, &v, &used)) return ECHO_ERR_TRUNCATED;
                if (v > (1u << 28)) return ECHO_ERR_RANGE;
                h->plain_len = v;
                pos += used;
            }
            if (get_varint(buf + pos, len - pos, &h->clen, &used)) return ECHO_ERR_TRUNCATED;
            pos += used;
            if (h->clen > (1u << 28)) return ECHO_ERR_RANGE;
            h->payload_off = pos;
            if (len < pos + (size_t)h->clen + trailer_len(h->flags))
                return ECHO_ERR_TRUNCATED;
        } else {
            return ECHO_ERR_MAGIC;
        }
        if (s && s->v5) {
            if (!ex_seq) h->seq = s->expect_seq;
            if (!ex_stream)
                h->stream = s->v5_nstreams > 1
                    ? (uint16_t)(h->seq % s->v5_nstreams) : 0;
            if (!ex_plain) h->plain_len = s->v5_fixed_len;
        }
        return ECHO_OK;
    }

    if (buf[0] == ECHO_SESSION_MAGIC) {
        if (len < 2) return ECHO_ERR_TRUNCATED;
        ver = buf[1] >> 4;
        if (ver != ECHO_SESSION_VERSION && ver != 3) return ECHO_ERR_VERSION;
        h->flags = buf[1] & 0x0F;
        pos = 2;
    } else if ((buf[0] & 0xF0) == ECHO_SESSION_V4_MARK ||
               (buf[0] & 0xF0) == ECHO_SESSION_V4_EXT) {
        /* Version 4: the marker byte itself carries the flags. */
        ver = 4;
        h->flags = buf[0] & 0x0F;
        pos = 1;
    } else {
        return ECHO_ERR_MAGIC;
    }

    if (ver == ECHO_SESSION_VERSION) {
        if (len < ECHO_SLanes_OFF + 1) return ECHO_ERR_TRUNCATED;
        h->seq = get_u32be(buf + 2);
        h->stream = get_u16be(buf + 6);
        h->profile = buf[ECHO_SPROFILE_OFF];
        if (!session_profile_valid(h->profile)) return ECHO_ERR_PROFILE;
        h->lanes = (unsigned)(buf[ECHO_SLanes_OFF] & 3) + 1;
        pos = ECHO_SLanes_OFF + 1;
    } else if (ver == 3) {
        /* version 3 (compact header): varint seq | varint stream |
         * 1 byte: profile(5 bits) | (lanes-1)<<5.  Data frames only;
         * parity frames remain version 2. */
        uint64_t sv, tv;
        if (get_varint(buf + pos, len - pos, &sv, &used)) return ECHO_ERR_TRUNCATED;
        pos += used;
        if (get_varint(buf + pos, len - pos, &tv, &used)) return ECHO_ERR_TRUNCATED;
        pos += used;
        if (sv > 0xFFFFFFFFu || tv > 0xFFFFu) return ECHO_ERR_RANGE;
        if (len < pos + 1) return ECHO_ERR_TRUNCATED;
        h->seq = (uint32_t)sv;
        h->stream = (uint16_t)tv;
        uint8_t pb2 = buf[pos++];
        h->profile = pb2 & 31u;
        if (!session_profile_valid(h->profile)) return ECHO_ERR_PROFILE;
        h->lanes = (unsigned)((pb2 >> 5) & 3u) + 1;
    } else {
        /* version 4 (lean header): [marker|flags] [profile|lanes]
         * varint seq | varint stream | varint plain_len | varint clen */
        uint64_t sv, tv;
        if ((buf[0] & 0xF0) == ECHO_SESSION_V4_EXT) {
            if (len < pos + 1) return ECHO_ERR_TRUNCATED;
            uint8_t pb = buf[pos++];
            h->profile = pb & 31u;
            h->lanes = (unsigned)((pb >> 5) & 3u) + 1;
            if (!session_profile_valid(h->profile)) return ECHO_ERR_PROFILE;
        } else {
            h->profile = ECHO_PROFILE_MAX;
            h->lanes = 1;
        }
        if (get_varint(buf + pos, len - pos, &sv, &used)) return ECHO_ERR_TRUNCATED;
        pos += used;
        if (get_varint(buf + pos, len - pos, &tv, &used)) return ECHO_ERR_TRUNCATED;
        pos += used;
        if (sv > 0xFFFFFFFFu || tv > 0xFFFFu) return ECHO_ERR_RANGE;
        h->seq = (uint32_t)sv;
        h->stream = (uint16_t)tv;
    }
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
    EchoStatus st = parse_header(NULL, buf, len, &h);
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
    if (profile != ECHO_PROFILE_NUMERIC && profile != ECHO_PROFILE_BYTE &&
        profile != ECHO_PROFILE_LZ) {
        if (!cm_profile_supported(profile)) profile = ECHO_PROFILE_MAX;
        if (cm_profile(profile)) {
            s->pred_ready = 0;
        } else {
            echo_predictor_init(&s->pred);
            if (echo_predictor_set_profile(&s->pred, profile) != 0) {
                echo_predictor_set_profile(&s->pred, ECHO_PROFILE_MAX);
                profile = ECHO_PROFILE_MAX;
            }
            s->pred_ready = 1;
        }
    } else {
        echo_predictor_init(&s->pred);
        s->pred_ready = 1;
    }
    s->trial_init = 0;
    s->perframe = 0;
    s->pf_cm = s->pf_zf = s->pf_raw = 0;
    s->pf_regret = 0;
    s->wire = wire;
    s->profile = profile;
    s->lanes = 1;
    s->seq = 0;
    s->frames = 0;
    s->since_sync = 0;
    s->sync_interval = sync_interval;
    s->digest_interval = digest_interval;
    s->fec_group = 0;
    s->fec_compact = 0;
    s->fec_q = 0;
    s->chdr = 0;
    s->v5 = 0;
    s->v5_nstreams = 1;
    s->v5_preamble_sent = 0;
    s->v5_fixed_len = 0;
    s->v5_lanes = 1;
    s->fec_q_ok = 1;
    s->fec_qxor = NULL;
    s->fec_qxor_cap = 0;
    s->fec_qxor_used = 0;
    s->fec_count = 0;
    s->fec_group_start = 0;
    s->fec_xor = NULL;
    s->fec_xor_cap = 0;
    s->fec_xor_used = 0;
}

void echo_session_enc_free(EchoSessionEncoder *s) {
    if (s->pred_ready) {
        echo_predictor_free(&s->pred);
        s->pred_ready = 0;
    }
    if (s->trial_init) {
        echo_predictor_free(&s->trial);
        s->trial_init = 0;
    }
    free(s->fec_xor);
    s->fec_xor = NULL;
    free(s->fec_qxor);
    s->fec_qxor = NULL;
}

void echo_session_enc_set_fec(EchoSessionEncoder *s, uint32_t group) {
    if (group < 2) group = 0;
    if (group > ECHO_FEC_MAX_GROUP) group = ECHO_FEC_MAX_GROUP;
    s->fec_group = group;
    s->fec_count = 0;
    s->fec_xor_used = 0;
    s->fec_q_ok = 1;
    s->fec_qxor_used = 0;
}

/* Emit the parity frame for the accumulated group, if any. */
static EchoStatus fec_emit_parity(EchoSessionEncoder *s, EchoBuf *out) {
    if (!s->fec_count) return ECHO_OK;
    uint32_t maxlen = 0;
    for (uint32_t i = 0; i < s->fec_count; i++)
        if (s->fec_lens[i] > maxlen) maxlen = s->fec_lens[i];

    EchoBuf pb; echo_buf_init(&pb);
    uint8_t t[4];
    put_u32be(t, s->fec_count); echo_buf_append(&pb, t, 4);
    put_u32be(t, maxlen);       echo_buf_append(&pb, t, 4);
    for (uint32_t i = 0; i < s->fec_count; i++) {
        put_u32be(t, s->fec_seqs[i]); echo_buf_append(&pb, t, 4);
        put_u32be(t, s->fec_lens[i]); echo_buf_append(&pb, t, 4);
    }
    echo_buf_append(&pb, s->fec_xor, maxlen);

    unsigned flags = (s->wire == ECHO_PROFILE_ROBUST) ? ECHO_SFLAG_CRC : 0;
    uint8_t hdr[ECHO_SLanes_OFF + 1];
    hdr[0] = ECHO_SESSION_MAGIC;
    hdr[1] = (uint8_t)((ECHO_SESSION_VERSION << 4) | flags);
    put_u32be(hdr + 2, s->fec_group_start);
    put_u16be(hdr + 6, 0xFFFFu);
    hdr[ECHO_SPROFILE_OFF] = (uint8_t)ECHO_SPROFILE_PARITY;
    hdr[ECHO_SLanes_OFF] = 0;
    echo_buf_append(out, hdr, sizeof(hdr));
    put_varint(out, pb.len);
    put_varint(out, pb.len);
    echo_buf_append(out, pb.data, pb.len);
    if (s->wire == ECHO_PROFILE_ROBUST) {
        put_u32be(t, echo_crc32c(pb.data, pb.len));
        echo_buf_append(out, t, 4);
    }
    echo_buf_free(&pb);

    if (s->fec_xor && s->fec_xor_used) memset(s->fec_xor, 0, s->fec_xor_used);
    s->fec_xor_used = 0;
    s->fec_count = 0;
    return ECHO_OK;
}

void echo_session_enc_set_fec_compact(EchoSessionEncoder *s, int on) {
    s->fec_compact = on ? 1 : 0;
}

void echo_session_enc_set_compact_hdr(EchoSessionEncoder *s, int level) {
    /* 0 = v2 fixed header, 1 = v3 compact, 2 = v4 lean (marker + flags). */
    if (level < 0) level = 0;
    if (level > 2) level = 2;
    s->chdr = (uint32_t)level;
    s->v5 = 0;
}

void echo_session_enc_set_v5(EchoSessionEncoder *s, uint32_t nstreams) {
    if (nstreams < 1) nstreams = 1;
    if (nstreams > 65535) nstreams = 65535;
    s->v5_nstreams = nstreams;
    s->v5 = 1;
    s->v5_preamble_sent = 0;
    s->v5_fixed_len = 0;
    s->v5_lanes = 1;
}

/* Compact-metadata variant: u32 group_start | u8 count | u32 maxlen |
 * varint lens[] | xor bytes.  Seqs are consecutive by construction. */
static EchoStatus fec_emit_compact(EchoSessionEncoder *s, EchoBuf *out) {
    if (!s->fec_count) return ECHO_OK;
    uint32_t maxlen = 0;
    for (uint32_t i = 0; i < s->fec_count; i++)
        if (s->fec_lens[i] > maxlen) maxlen = s->fec_lens[i];
    EchoBuf pb; echo_buf_init(&pb);
    uint8_t t[4];
    put_u32be(t, s->fec_group_start); echo_buf_append(&pb, t, 4);
    echo_buf_append(&pb, (uint8_t[]){(uint8_t)s->fec_count}, 1);
    put_u32be(t, maxlen); echo_buf_append(&pb, t, 4);
    for (uint32_t i = 0; i < s->fec_count; i++) put_varint(&pb, s->fec_lens[i]);
    echo_buf_append(&pb, s->fec_xor, maxlen);
    unsigned flags = (s->wire == ECHO_PROFILE_ROBUST) ? ECHO_SFLAG_CRC : 0;
    uint8_t hdr[ECHO_SLanes_OFF + 1];
    hdr[0] = ECHO_SESSION_MAGIC;
    hdr[1] = (uint8_t)((ECHO_SESSION_VERSION << 4) | flags);
    put_u32be(hdr + 2, s->fec_group_start);
    put_u16be(hdr + 6, 0xFFFFu);
    hdr[ECHO_SPROFILE_OFF] = (uint8_t)ECHO_SPROFILE_PARITY3;
    hdr[ECHO_SLanes_OFF] = 0;
    echo_buf_append(out, hdr, sizeof(hdr));
    put_varint(out, pb.len);
    put_varint(out, pb.len);
    echo_buf_append(out, pb.data, pb.len);
    if (s->wire == ECHO_PROFILE_ROBUST) {
        put_u32be(t, echo_crc32c(pb.data, pb.len));
        echo_buf_append(out, t, 4);
    }
    echo_buf_free(&pb);
    if (s->fec_xor && s->fec_xor_used) memset(s->fec_xor, 0, s->fec_xor_used);
    s->fec_xor_used = 0;
    s->fec_count = 0;
    return ECHO_OK;
}

void echo_session_enc_set_fec_q(EchoSessionEncoder *s, int on) {
    s->fec_q = on ? 1 : 0;
}

void echo_session_enc_set_perframe(EchoSessionEncoder *s, int on) {
    if (on && cm_profile(s->profile)) {
        s->perframe = 1;
    } else {
        if (s->trial_init) {
            echo_predictor_free(&s->trial);
            s->trial_init = 0;
        }
        s->perframe = 0;
    }
}

/* Emit the Q parity frame for the accumulated group, if any: same
 * compact-metadata layout as P but with GF(256) weighted bytes
 * (coefficient i+1 for group member i).  Does not reset fec_count;
 * fec_emit_compact (called right after) does. */
static EchoStatus fec_emit_q(EchoSessionEncoder *s, EchoBuf *out) {
    if (s->fec_count && s->fec_q_ok) {
        uint32_t maxlen = 0;
        for (uint32_t i = 0; i < s->fec_count; i++)
            if (s->fec_lens[i] > maxlen) maxlen = s->fec_lens[i];
        EchoBuf pb; echo_buf_init(&pb);
        uint8_t t[4];
        put_u32be(t, s->fec_group_start); echo_buf_append(&pb, t, 4);
        echo_buf_append(&pb, (uint8_t[]){(uint8_t)s->fec_count}, 1);
        put_u32be(t, maxlen); echo_buf_append(&pb, t, 4);
        for (uint32_t i = 0; i < s->fec_count; i++) put_varint(&pb, s->fec_lens[i]);
        echo_buf_append(&pb, s->fec_qxor, maxlen);
        unsigned flags = (s->wire == ECHO_PROFILE_ROBUST) ? ECHO_SFLAG_CRC : 0;
        uint8_t hdr[ECHO_SLanes_OFF + 1];
        hdr[0] = ECHO_SESSION_MAGIC;
        hdr[1] = (uint8_t)((ECHO_SESSION_VERSION << 4) | flags);
        put_u32be(hdr + 2, s->fec_group_start);
        put_u16be(hdr + 6, 0xFFFFu);
        hdr[ECHO_SPROFILE_OFF] = (uint8_t)ECHO_SPROFILE_PARITY4;
        hdr[ECHO_SLanes_OFF] = 0;
        echo_buf_append(out, hdr, sizeof(hdr));
        put_varint(out, pb.len);
        put_varint(out, pb.len);
        echo_buf_append(out, pb.data, pb.len);
        if (s->wire == ECHO_PROFILE_ROBUST) {
            put_u32be(t, echo_crc32c(pb.data, pb.len));
            echo_buf_append(out, t, 4);
        }
        echo_buf_free(&pb);
    }
    if (s->fec_qxor && s->fec_qxor_used)
        memset(s->fec_qxor, 0, s->fec_qxor_used);
    s->fec_qxor_used = 0;
    s->fec_q_ok = 1;
    return ECHO_OK;
}

EchoStatus echo_session_enc_flush_parity(EchoSessionEncoder *s, EchoBuf *out) {
    if (!s->fec_group) return ECHO_OK;
    if (s->fec_q) {
        EchoStatus st = fec_emit_q(s, out);
        if (st == ECHO_OK && s->fec_count) st = fec_emit_compact(s, out);
        return st;
    }
    if (s->fec_compact) return fec_emit_compact(s, out);
    return fec_emit_parity(s, out);
}

EchoStatus echo_session_send(EchoSessionEncoder *s, uint16_t stream,
                             const uint8_t *msg, size_t len, EchoBuf *out) {
    if (len > (1u << 28)) return ECHO_ERR_RANGE;
    size_t frame_start = out->len;
    uint32_t this_seq = s->seq;

    int sync = (s->frames == 0) ||
               (s->sync_interval && s->since_sync >= s->sync_interval);
    if (s->v5 && s->frames == 0) sync = 0;   /* preamble replaces initial SYNC */
    if (cm_profile(s->profile) && !s->perframe && !s->pred_ready) {
        echo_predictor_init_hint(&s->pred, len);
        if (echo_predictor_set_profile(&s->pred, s->profile) != 0)
            echo_predictor_set_profile(&s->pred, ECHO_PROFILE_MAX);
        s->pred_ready = 1;
        s->since_sync = 0;
    } else if (sync && s->pred_ready) {
        echo_predictor_reset(&s->pred);
        if (echo_predictor_set_profile(&s->pred, s->profile) != 0)
            echo_predictor_set_profile(&s->pred, ECHO_PROFILE_MAX);
        if (s->trial_init) {
            echo_predictor_reset(&s->trial);
            echo_predictor_set_profile(&s->trial, s->profile);
        }
        s->since_sync = 0;
    } else if (sync) {
        if (s->trial_init) {
            echo_predictor_reset(&s->trial);
            echo_predictor_set_profile(&s->trial, s->profile);
        }
        s->since_sync = 0;
    }

    size_t clen = 0;
    unsigned lanes = 1;
    unsigned frame_profile = s->profile;
    uint8_t *comp;
    if (s->perframe && cm_profile(s->profile)) {
        if (!s->trial_init) {
            echo_predictor_init_hint(&s->trial, len);
            echo_predictor_set_profile(&s->trial, s->profile);
            s->trial_init = 1;
        }
        /* Smallest of CM / ZFAST / RAW; ties prefer the faster decoder
         * (RAW, then ZFAST, then CM).  The CM trial runs on `trial` so the
         * persistent model is only advanced by CM frames we actually
         * emit, exactly mirroring the decoder. */
        size_t best = len;
        int kind = 0;              /* 0 = RAW, 1 = ZFAST, 2 = CM */
        uint8_t *zbuf = NULL;
        size_t zlen = 0;
        if (len) {
            size_t cap = ZF_compressBound(len);
            zbuf = malloc(cap);
            if (zbuf) {
                zlen = ZF_compress(msg, len, zbuf, cap);
                if (!zlen) { free(zbuf); zbuf = NULL; }
            }
            if (zbuf && zlen < best) { best = zlen; kind = 1; }
        }
        if (best > 0) {
            size_t tlen = 0;
            uint8_t *tbuf = echo_encode_limit(msg, len, &tlen,
                                              &s->trial, best - 1);
            if (tbuf) {
                size_t cl = 0;
                uint8_t *cbuf;
                free(tbuf);
                if (!s->pred_ready) {
                    echo_predictor_init_hint(&s->pred, len);
                    if (echo_predictor_set_profile(&s->pred, s->profile) != 0)
                        echo_predictor_set_profile(&s->pred, ECHO_PROFILE_MAX);
                    s->pred_ready = 1;
                }
                cbuf = echo_encode(msg, len, &cl, &s->pred);
                if (!cbuf) { free(zbuf); return ECHO_ERR_RANGE; }
                if (cl > best) s->pf_regret += cl - best;
                comp = cbuf;
                clen = cl;
                kind = 2;
            }
        }
        if (kind == 2) {
            frame_profile = s->profile;
            s->pf_cm++;
        } else if (kind == 1) {
            comp = zbuf;
            clen = zlen;
            zbuf = NULL;
            frame_profile = ECHO_PROFILE_ZFAST;
            s->pf_zf++;
        } else {
            comp = malloc(len ? len : 1);
            if (!comp) { free(zbuf); return ECHO_ERR_RANGE; }
            if (len) memcpy(comp, msg, len);
            clen = len;
            frame_profile = ECHO_PROFILE_RAW;
            s->pf_raw++;
        }
        free(zbuf);
    } else if (s->profile == ECHO_PROFILE_LZ) {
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

    if (s->v5) {
        if (!s->v5_preamble_sent) {
            uint8_t pre[3];
            uint8_t pf = ECHO_SESSION_V5_F_FIXED;
            if (s->v5_nstreams > 1) pf |= ECHO_SESSION_V5_F_STREAMS;
            if (s->wire == ECHO_PROFILE_ROBUST) pf |= ECHO_SESSION_V5_F_CRC;
            if (s->profile <= 31) {
                pre[0] = ECHO_SESSION_V5_MAGIC;
                pre[1] = (uint8_t)(((lanes - 1) << 5) | (s->profile & 31u));
                pre[2] = pf;
            } else {
                pre[0] = ECHO_SESSION_V6_MAGIC;
                pre[1] = (uint8_t)s->profile;
                pre[2] = (uint8_t)(pf | (((lanes - 1) & 3u) << 3));
            }
            echo_buf_append(out, pre, 3);
            put_varint(out, len);
            if (s->v5_nstreams > 1) put_varint(out, s->v5_nstreams);
            s->v5_fixed_len = (uint32_t)len;
            s->v5_lanes = lanes;
            s->v5_preamble_sent = 1;
            frame_start = out->len;   /* FEC covers data frames, not preamble */
        }
        uint16_t implicit_stream = s->v5_nstreams > 1
            ? (uint16_t)(s->seq % s->v5_nstreams) : 0;
        int explicit_seq = (flags & (ECHO_SFLAG_SYNC | ECHO_SFLAG_CRC |
                                     ECHO_SFLAG_DIGEST)) != 0 ||
                           s->fec_group != 0;
        int explicit_stream = (stream != implicit_stream);
        int explicit_plain = (len != (size_t)s->v5_fixed_len);
        int profile_override = (frame_profile != s->profile) ||
                               (lanes != s->v5_lanes);
        int short_body = !explicit_seq && !explicit_stream &&
                         !explicit_plain && flags == 0 && clen <= 127;
        if (profile_override) {
            if (frame_profile <= 31 && lanes <= 4) {
                uint8_t ov = ECHO_SESSION_V5_OVR;
                echo_buf_append(out, &ov, 1);
                uint8_t pb = (uint8_t)(((lanes - 1) << 5) | (frame_profile & 31u));
                echo_buf_append(out, &pb, 1);
            } else {
                uint8_t ov[3];
                ov[0] = ECHO_SESSION_V6_OVR;
                ov[1] = (uint8_t)frame_profile;
                ov[2] = (uint8_t)(lanes - 1);
                echo_buf_append(out, ov, 3);
            }
        }
        if (short_body) {
            uint8_t b0 = (uint8_t)clen;
            echo_buf_append(out, &b0, 1);
        } else {
            unsigned vf = ((flags & ECHO_SFLAG_SYNC) ? 1u : 0u) |
                          ((flags & ECHO_SFLAG_CRC) ? 2u : 0u) |
                          ((flags & ECHO_SFLAG_DIGEST) ? 4u : 0u);
            uint8_t b0 = (uint8_t)(ECHO_SESSION_V5_EXT |
                                   (explicit_plain ? 0x20 : 0) |
                                   (explicit_stream ? 0x10 : 0) |
                                   (explicit_seq ? 0x08 : 0) | vf);
            echo_buf_append(out, &b0, 1);
            if (explicit_seq) put_varint(out, s->seq);
            if (explicit_stream) put_varint(out, stream);
            if (explicit_plain) put_varint(out, len);
            put_varint(out, clen);
        }
    } else if (s->chdr >= 2 && frame_profile <= 31) {
        /* v4 lean header: one marker byte carries the flags; the
         * profile/lanes byte is only present when they differ from the
         * implied default (MAX, one lane). */
        int ext = !(frame_profile == ECHO_PROFILE_MAX && lanes == 1);
        uint8_t b0 = (uint8_t)((ext ? ECHO_SESSION_V4_EXT : ECHO_SESSION_V4_MARK) | flags);
        echo_buf_append(out, &b0, 1);
        if (ext) {
            uint8_t pb = (uint8_t)(((lanes - 1) << 5) | (frame_profile & 31u));
            echo_buf_append(out, &pb, 1);
        }
        put_varint(out, s->seq);
        put_varint(out, stream);
        put_varint(out, len);
        put_varint(out, clen);
    } else if (s->chdr && frame_profile <= 31) {
        uint8_t hdr2[2];
        hdr2[0] = ECHO_SESSION_MAGIC;
        hdr2[1] = (uint8_t)((3 << 4) | flags);
        echo_buf_append(out, hdr2, 2);
        put_varint(out, s->seq);
        put_varint(out, stream);
        uint8_t pb2 = (uint8_t)(((lanes - 1) << 5) | (frame_profile & 31u));
        echo_buf_append(out, &pb2, 1);
        put_varint(out, len);
        put_varint(out, clen);
    } else {
        uint8_t hdr[ECHO_SLanes_OFF + 1];
        hdr[0] = ECHO_SESSION_MAGIC;
        hdr[1] = (uint8_t)((ECHO_SESSION_VERSION << 4) | flags);
        put_u32be(hdr + 2, s->seq);
        put_u16be(hdr + 6, stream);
        hdr[ECHO_SPROFILE_OFF] = (uint8_t)frame_profile;
        hdr[ECHO_SLanes_OFF] = (uint8_t)(lanes - 1);
        echo_buf_append(out, hdr, sizeof(hdr));
        put_varint(out, len);
        put_varint(out, clen);
    }
    echo_buf_append(out, comp, clen);

    if (s->wire == ECHO_PROFILE_ROBUST) {
        uint32_t crc = echo_crc32c(msg, len);
        uint8_t t[4]; put_u32be(t, crc);
        echo_buf_append(out, t, 4);
    }
    if (digest) {
        uint64_t d = s->pred_ready ? echo_predictor_digest(&s->pred)
                                   : 0xcbf29ce484222325ULL;
        uint8_t t[8];
        for (int i = 0; i < 8; i++) t[i] = (uint8_t)(d >> (56 - 8 * i));
        echo_buf_append(out, t, 8);
    }

    if (s->fec_group) {
        size_t wire_len = out->len - frame_start;
        if (wire_len > s->fec_xor_cap) {
            size_t ncap = s->fec_xor_cap ? s->fec_xor_cap : 1024;
            while (ncap < wire_len) ncap *= 2;
            uint8_t *nb = realloc(s->fec_xor, ncap);
            if (nb) {
                memset(nb + s->fec_xor_cap, 0, ncap - s->fec_xor_cap);
                s->fec_xor = nb;
                s->fec_xor_cap = ncap;
            }
        }
        if (s->fec_xor && wire_len <= s->fec_xor_cap) {
            if (wire_len > s->fec_xor_used) {
                memset(s->fec_xor + s->fec_xor_used, 0,
                       wire_len - s->fec_xor_used);
                s->fec_xor_used = wire_len;
            }
            const uint8_t *wire = out->data + frame_start;
            for (size_t i = 0; i < wire_len; i++) s->fec_xor[i] ^= wire[i];
            if (s->fec_q) {
                gf_init();
                if (s->fec_count == 0) s->fec_q_ok = 1;
                if (wire_len > s->fec_qxor_cap) {
                    size_t ncap = s->fec_qxor_cap ? s->fec_qxor_cap : 1024;
                    while (ncap < wire_len) ncap *= 2;
                    uint8_t *nb = realloc(s->fec_qxor, ncap);
                    if (nb) {
                        memset(nb + s->fec_qxor_cap, 0, ncap - s->fec_qxor_cap);
                        s->fec_qxor = nb;
                        s->fec_qxor_cap = ncap;
                    } else s->fec_q_ok = 0;
                }
                if (s->fec_q_ok && s->fec_qxor && wire_len <= s->fec_qxor_cap) {
                    if (wire_len > s->fec_qxor_used) {
                        memset(s->fec_qxor + s->fec_qxor_used, 0,
                               wire_len - s->fec_qxor_used);
                        s->fec_qxor_used = wire_len;
                    }
                    uint8_t c = (uint8_t)(s->fec_count + 1);
                    for (size_t i = 0; i < wire_len; i++)
                        s->fec_qxor[i] ^= gf_mul(c, wire[i]);
                } else s->fec_q_ok = 0;
            }
            if (s->fec_count == 0) s->fec_group_start = this_seq;
            s->fec_seqs[s->fec_count] = this_seq;
            s->fec_lens[s->fec_count] = (uint32_t)wire_len;
            s->fec_count++;
            if (s->fec_count >= s->fec_group) {
                if (s->fec_q) {
                    fec_emit_q(s, out);
                    fec_emit_compact(s, out);
                } else if (s->fec_compact) fec_emit_compact(s, out);
                else fec_emit_parity(s, out);
            }
        } else {
            /* allocation failure: drop this group silently */
            s->fec_count = 0;
            s->fec_xor_used = 0;
            if (s->fec_xor) memset(s->fec_xor, 0, s->fec_xor_cap);
            s->fec_qxor_used = 0;
            s->fec_q_ok = 1;
            if (s->fec_qxor) memset(s->fec_qxor, 0, s->fec_qxor_cap);
        }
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
    s->pred_ready = 0;
    s->wire = wire;
    s->expect_seq = 0;
    s->frames = 0;
    s->lost = 0;
    s->profile = ECHO_PROFILE_MAX;
    s->lanes = 1;
    s->v5 = 0;
    s->v5_profile = ECHO_PROFILE_MAX;
    s->v5_lanes = 1;
    s->v5_fixed_len = 0;
    s->v5_nstreams = 0;
    s->v5_crc = 0;
    memset(s->pending, 0, sizeof(s->pending));
    memset(s->fec_wire, 0, sizeof(s->fec_wire));
    memset(s->fec_wire_len, 0, sizeof(s->fec_wire_len));
    memset(s->fec_wire_cap, 0, sizeof(s->fec_wire_cap));
    memset(s->fec_wire_seq, 0, sizeof(s->fec_wire_seq));
    memset(s->fec_wire_ok, 0, sizeof(s->fec_wire_ok));
    s->fec_pend_p = NULL; s->fec_pend_p_len = 0; s->fec_pend_gs = 0;
    s->fec_pend_count = 0; s->fec_pend_maxlen = 0; s->fec_pend_valid = 0;
    s->fec_pend_q = NULL; s->fec_pend_q_len = 0; s->fec_pend_gsq = 0;
    s->fec_pend_countq = 0; s->fec_pend_maxlenq = 0; s->fec_pend_q_valid = 0;
}

void echo_session_dec_free(EchoSessionDecoder *s) {
    for (int i = 0; i < ECHO_SESSION_WINDOW; i++) free(s->pending[i].frame);
    for (int i = 0; i < ECHO_FEC_MAX_GROUP; i++) free(s->fec_wire[i]);
    free(s->fec_pend_p);
    free(s->fec_pend_q);
    if (s->pred_ready) {
        echo_predictor_free(&s->pred);
        s->pred_ready = 0;
    }
}

static void clear_pending(EchoSessionDecoder *s) {
    for (int i = 0; i < ECHO_SESSION_WINDOW; i++) {
        free(s->pending[i].frame);
        s->pending[i].frame = NULL;
    }
}

static void reset_model(EchoSessionDecoder *s, unsigned profile) {
    if (s->pred_ready) {
        echo_predictor_reset(&s->pred);
        if (cm_profile(profile))
            echo_predictor_set_profile(&s->pred, profile);
    }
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
    /* Per-frame dispatch: the header profile selects the codec for this
     * frame.  A CM frame may switch the predictor profile only while the
     * model is fresh (nothing coded since the last reset), exactly like
     * echo_encode's own pos==0 gate; otherwise the state was built under
     * another mask and cannot be reinterpreted. */
    if (cm_profile(h->profile)) {
        if (!s->pred_ready) {
            echo_predictor_init_hint(&s->pred, (size_t)h->plain_len);
            echo_predictor_set_profile(&s->pred, h->profile);
            s->pred_ready = 1;
            s->profile = h->profile;
        } else if (h->profile != s->profile) {
            if (s->pred.pos != 0) { s->lost = 1; return ECHO_ERR_PROFILE; }
            echo_predictor_set_profile(&s->pred, h->profile);
            s->profile = h->profile;
        }
    }
    size_t pos = h->payload_off;
    size_t olen = 0;
    uint8_t *plain;
    if (h->profile == ECHO_PROFILE_RAW) {
        olen = (size_t)h->plain_len;
        if ((size_t)h->clen != olen) { s->lost = 1; return ECHO_ERR_RANGE; }
        plain = malloc(olen ? olen : 1);
        if (!plain) { s->lost = 1; return ECHO_ERR_RANGE; }
        if (olen) memcpy(plain, buf + pos, olen);
    } else if (h->profile == ECHO_PROFILE_ZFAST) {
        olen = (size_t)h->plain_len;
        plain = malloc(olen ? olen : 1);
        if (!plain || ZF_decompress(buf + pos, (size_t)h->clen, plain, olen) != olen) {
            free(plain); s->lost = 1; return ECHO_ERR_RANGE;
        }
    } else if (h->profile == ECHO_PROFILE_LZ) {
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
        uint64_t got = s->pred_ready ? echo_predictor_digest(&s->pred)
                                     : 0xcbf29ce484222325ULL;
        if (got != want) {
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

/* Retain a wire copy of every data frame for potential FEC repair.
 * Frames larger than the cap are not retained (their groups simply
 * cannot be repaired); allocation failure likewise only loses repair.
 * Geometric growth keeps realloc churn (and RSS) bounded: at most
 * ECHO_FEC_MAX_GROUP x ECHO_FEC_RETAIN_MAX bytes, typically far less. */
#define ECHO_FEC_RETAIN_MAX (1u << 16)
static void fec_retain(EchoSessionDecoder *s, uint32_t seq,
                       const uint8_t *frame, size_t len) {
    size_t slot = seq % ECHO_FEC_MAX_GROUP;
    if (len > ECHO_FEC_RETAIN_MAX) { s->fec_wire_ok[slot] = 0; return; }
    if (len > s->fec_wire_cap[slot]) {
        size_t ncap = s->fec_wire_cap[slot] ? s->fec_wire_cap[slot] * 2 : 1024;
        if (ncap < len) ncap = len;
        uint8_t *nb = realloc(s->fec_wire[slot], ncap);
        if (!nb) { s->fec_wire_ok[slot] = 0; return; }
        s->fec_wire[slot] = nb;
        s->fec_wire_cap[slot] = ncap;
    }
    memcpy(s->fec_wire[slot], frame, len);
    s->fec_wire_len[slot] = len;
    s->fec_wire_seq[slot] = seq;
    s->fec_wire_ok[slot] = 1;
}

static EchoStatus fec_recv_parity(EchoSessionDecoder *s, const uint8_t *frame,
                                  const SessionHeader *h, EchoBuf *out,
                                  uint16_t *stream);
static EchoStatus fec_recv_parity_q(EchoSessionDecoder *s, const uint8_t *frame,
                                    const SessionHeader *h, EchoBuf *out,
                                    uint16_t *stream);

EchoStatus echo_session_recv(EchoSessionDecoder *s,
                             const uint8_t *frame, size_t len,
                             EchoBuf *out, uint16_t *stream) {
    SessionHeader h;
    EchoStatus st = parse_header(s, frame, len, &h);
    if (st != ECHO_OK) return st;

    if (h.v5_preamble) {
        if (s->v5 || s->expect_seq != 0) return ECHO_ERR_PROFILE;
        s->v5 = 1;
        s->v5_profile = h.profile;
        s->v5_lanes = h.lanes;
        s->v5_fixed_len = (uint32_t)h.v5_fixed_len;
        s->v5_nstreams = h.v5_nstreams;
        s->v5_crc = (uint32_t)h.v5_crc;
        s->profile = h.profile;
        s->lanes = h.lanes;
        s->wire = h.v5_crc ? ECHO_PROFILE_ROBUST : ECHO_PROFILE_COMPACT;
        return ECHO_OK;
    }

    if (h.profile == ECHO_SPROFILE_PARITY || h.profile == ECHO_SPROFILE_PARITY3)
        return fec_recv_parity(s, frame, &h, out, stream);
    if (h.profile == ECHO_SPROFILE_PARITY4)
        return fec_recv_parity_q(s, frame, &h, out, stream);
    fec_retain(s, h.seq, frame, len);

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
    if (parse_header(s, p->frame, p->len, &h) != ECHO_OK) {
        free(p->frame); p->frame = NULL; s->lost = 1;
        return ECHO_ERR_DESYNC;
    }
    EchoStatus st = decode_one(s, p->frame, &h, out);
    if (st == ECHO_OK && stream) *stream = h.stream;
    free(p->frame);
    p->frame = NULL;
    return st;
}

/* Locate a retained wire copy of data frame `seq` (FEC ring first, then
 * the reorder buffer).  Returns 1 and sets the wire pointer/length. */
static int fec_present(EchoSessionDecoder *s, uint32_t seq,
                       const uint8_t **wire, size_t *wire_len) {
    size_t slot = seq % ECHO_FEC_MAX_GROUP;
    if (s->fec_wire_ok[slot] && s->fec_wire_seq[slot] == seq) {
        *wire = s->fec_wire[slot];
        *wire_len = s->fec_wire_len[slot];
        return 1;
    }
    EchoPendingFrame *p = &s->pending[seq % ECHO_SESSION_WINDOW];
    if (p->frame && p->seq == seq) {
        *wire = p->frame;
        *wire_len = p->len;
        return 1;
    }
    return 0;
}

/* Handle one parity frame.  Repairs the group only when exactly one of
 * its data frames is missing; the reconstructed wire frame is fed back
 * through echo_session_recv so ordering/CRC/digest checks all apply.
 * Any inconsistency (bad CRC, >1 missing, malformed metadata) simply
 * drops the parity frame and returns ECHO_ERR_WAIT: parity loss must
 * never desynchronise an otherwise healthy session. */
/* Two-loss repair via stored P+Q payloads for one group: subtract the
 * present members from both residuals, then solve the 2x2 GF system per
 * byte position (tails beyond the shorter frame come from P alone,
 * whose missing-frame contribution is zero-padded there). */
static EchoStatus fec_try_two_loss(EchoSessionDecoder *s, uint32_t gs,
                                   uint32_t count, uint32_t maxlen,
                                   const uint32_t *lens,
                                   const uint8_t *pbuf, const uint8_t *qbuf,
                                   EchoBuf *out, uint16_t *stream) {
    int missing[2]; int nmiss = 0;
    for (uint32_t i = 0; i < count; i++) {
        const uint8_t *w; size_t wl;
        if (!fec_present(s, gs + i, &w, &wl)) {
            if (nmiss < 2) missing[nmiss] = (int)i;
            nmiss++;
        }
    }
    if (nmiss != 2) return ECHO_ERR_WAIT;
    gf_init();
    int a = missing[0], b = missing[1];
    uint8_t *bufA = malloc(maxlen), *bufB = malloc(maxlen);
    if (!bufA || !bufB) { free(bufA); free(bufB); return ECHO_ERR_WAIT; }
    memcpy(bufA, pbuf, maxlen);
    memcpy(bufB, qbuf, maxlen);
    for (uint32_t i = 0; i < count; i++) {
        if ((int)i == a || (int)i == b) continue;
        const uint8_t *w; size_t wl;
        if (!fec_present(s, gs + i, &w, &wl) || wl != lens[i]) {
            free(bufA); free(bufB);
            return ECHO_ERR_WAIT;
        }
        uint8_t c = (uint8_t)(i + 1);
        for (size_t k = 0; k < wl; k++) {
            bufA[k] ^= w[k];
            bufB[k] ^= gf_mul(c, w[k]);
        }
    }
    uint32_t la = lens[a], lb = lens[b];
    uint32_t mn = la < lb ? la : lb;
    uint8_t ca = (uint8_t)(a + 1), cb = (uint8_t)(b + 1);
    uint8_t invd = gf_inv((uint8_t)(ca ^ cb));
    for (uint32_t k = 0; k < mn; k++) {
        uint8_t s1 = bufA[k];
        uint8_t fa = gf_mul((uint8_t)(bufB[k] ^ gf_mul(cb, s1)), invd);
        bufA[k] = fa;
        bufB[k] = (uint8_t)(s1 ^ fa);
    }
    if (lb > mn) for (uint32_t k = mn; k < lb; k++) bufB[k] = bufA[k];
    SessionHeader ra, rb;
    int ok = parse_header(s, bufA, la, &ra) == ECHO_OK && ra.seq == gs + (uint32_t)a &&
             parse_header(s, bufB, lb, &rb) == ECHO_OK && rb.seq == gs + (uint32_t)b &&
             ra.profile != ECHO_SPROFILE_PARITY && ra.profile != ECHO_SPROFILE_PARITY3 &&
             ra.profile != ECHO_SPROFILE_PARITY4 &&
             rb.profile != ECHO_SPROFILE_PARITY && rb.profile != ECHO_SPROFILE_PARITY3 &&
             rb.profile != ECHO_SPROFILE_PARITY4;
    if (!ok) { free(bufA); free(bufB); return ECHO_ERR_WAIT; }
    EchoStatus st = echo_session_recv(s, bufA, la, out, stream);
    if (st == ECHO_OK || st == ECHO_ERR_WAIT) {
        EchoStatus st2 = echo_session_recv(s, bufB, lb, out, stream);
        if (st == ECHO_OK) st = st2;
    }
    free(bufA); free(bufB);
    return st;
}

static EchoStatus fec_recv_parity(EchoSessionDecoder *s, const uint8_t *frame,
                                  const SessionHeader *h, EchoBuf *out,
                                  uint16_t *stream) {
    const uint8_t *pl = frame + h->payload_off;
    size_t plen = (size_t)h->clen;
    if (h->plain_len != h->clen) return ECHO_ERR_WAIT;
    if (h->flags & ECHO_SFLAG_CRC) {
        if (echo_crc32c(pl, plen) != get_u32be(pl + plen))
            return ECHO_ERR_WAIT;
    }
    if (s->lost) return ECHO_ERR_WAIT;
    uint32_t seqs[ECHO_FEC_MAX_GROUP], lens[ECHO_FEC_MAX_GROUP];
    uint32_t count, maxlen;
    const uint8_t *xorp;
    if (h->profile == ECHO_SPROFILE_PARITY3) {
        if (plen < 9) return ECHO_ERR_WAIT;
        uint32_t gs = get_u32be(pl);
        count = pl[4];
        maxlen = get_u32be(pl + 5);
        if (count < 2 || count > ECHO_FEC_MAX_GROUP) return ECHO_ERR_WAIT;
        if (maxlen == 0 || maxlen > (1u << 28)) return ECHO_ERR_WAIT;
        size_t pos = 9;
        for (uint32_t i = 0; i < count; i++) {
            uint64_t v; size_t used;
            if (get_varint(pl + pos, plen - pos, &v, &used)) return ECHO_ERR_WAIT;
            if (v == 0 || v > maxlen) return ECHO_ERR_WAIT;
            lens[i] = (uint32_t)v;
            seqs[i] = gs + i;
            pos += used;
        }
        xorp = pl + pos;
        if ((size_t)(xorp - pl) + maxlen > plen) return ECHO_ERR_WAIT;
    } else {
        if (plen < 8) return ECHO_ERR_WAIT;
        count = get_u32be(pl);
        maxlen = get_u32be(pl + 4);
        if (count < 2 || count > ECHO_FEC_MAX_GROUP) return ECHO_ERR_WAIT;
        if (maxlen == 0 || maxlen > (1u << 28)) return ECHO_ERR_WAIT;
        if (plen < 8 + (size_t)count * 8 + maxlen) return ECHO_ERR_WAIT;
        for (uint32_t i = 0; i < count; i++) {
            seqs[i] = get_u32be(pl + 8 + (size_t)i * 8);
            lens[i] = get_u32be(pl + 8 + (size_t)i * 8 + 4);
            if (lens[i] == 0 || lens[i] > maxlen) return ECHO_ERR_WAIT;
            if (i && seqs[i] != seqs[0] + i) return ECHO_ERR_WAIT;
        }
        xorp = pl + 8 + (size_t)count * 8;
    }

    /* retain P payload for possible two-loss repair via Q */
    {
        uint8_t *cp = malloc(maxlen ? maxlen : 1);
        if (cp) {
            memcpy(cp, xorp, maxlen);
            free(s->fec_pend_p);
            s->fec_pend_p = cp;
            s->fec_pend_p_len = maxlen;
            s->fec_pend_gs = seqs[0];
            s->fec_pend_count = count;
            s->fec_pend_maxlen = maxlen;
            memcpy(s->fec_pend_lens, lens, count * sizeof(uint32_t));
            s->fec_pend_valid = 1;
        }
    }

    int missing = -1, nmiss = 0;
    for (uint32_t i = 0; i < count; i++) {
        const uint8_t *w; size_t wl;
        if (!fec_present(s, seqs[i], &w, &wl)) { missing = (int)i; nmiss++; }
    }
    if (nmiss == 2 && s->fec_pend_q_valid && s->fec_pend_gsq == seqs[0] &&
        s->fec_pend_countq == count) {
        int same = 1;
        for (uint32_t i = 0; i < count; i++)
            if (s->fec_pend_lensq[i] != lens[i]) same = 0;
        if (same)
            return fec_try_two_loss(s, seqs[0], count, maxlen, lens,
                                    s->fec_pend_p, s->fec_pend_q, out, stream);
    }
    if (nmiss != 1) return ECHO_ERR_WAIT;

    uint32_t mlen = lens[missing];
    /* Recon buffer must hold the longest group frame: the XOR writes
     * min(lens[i], maxlen) bytes even though only mlen are consumed. */
    uint8_t *recon = malloc(maxlen);
    if (!recon) return ECHO_ERR_WAIT;
    memcpy(recon, xorp, mlen);
    for (uint32_t i = 0; i < count; i++) {
        if ((int)i == missing) continue;
        const uint8_t *w; size_t wl;
        if (!fec_present(s, seqs[i], &w, &wl) || wl != lens[i]) {
            free(recon);
            return ECHO_ERR_WAIT;
        }
        for (size_t k = 0; k < wl; k++) recon[k] ^= w[k];
    }

    SessionHeader rh;
    if (parse_header(s, recon, mlen, &rh) != ECHO_OK || rh.seq != seqs[missing] ||
        rh.profile == ECHO_SPROFILE_PARITY || rh.profile == ECHO_SPROFILE_PARITY3 ||
        rh.profile == ECHO_SPROFILE_PARITY4) {
        free(recon);
        return ECHO_ERR_WAIT;
    }
    EchoStatus st = echo_session_recv(s, recon, mlen, out, stream);
    free(recon);
    return st;
}

/* Handle one Q parity frame (profile ECHO_SPROFILE_PARITY4): compact
 * metadata layout identical to P, GF(256)-weighted payload.  Stores the
 * payload as pending-Q, then repairs a single loss directly (weighted
 * solve), or a two-loss group when the matching P payload is pending.
 * Any inconsistency drops the frame with ECHO_ERR_WAIT, like P. */
static EchoStatus fec_recv_parity_q(EchoSessionDecoder *s, const uint8_t *frame,
                                    const SessionHeader *h, EchoBuf *out,
                                    uint16_t *stream) {
    const uint8_t *pl = frame + h->payload_off;
    size_t plen = (size_t)h->clen;
    if (h->plain_len != h->clen) return ECHO_ERR_WAIT;
    if (h->flags & ECHO_SFLAG_CRC) {
        if (echo_crc32c(pl, plen) != get_u32be(pl + plen)) return ECHO_ERR_WAIT;
    }
    if (plen < 9) return ECHO_ERR_WAIT;
    gf_init();
    uint32_t gs = get_u32be(pl);
    uint32_t count = pl[4];
    uint32_t maxlen = get_u32be(pl + 5);
    if (count < 2 || count > ECHO_FEC_MAX_GROUP) return ECHO_ERR_WAIT;
    if (maxlen == 0 || maxlen > (1u << 28)) return ECHO_ERR_WAIT;
    uint32_t lens[ECHO_FEC_MAX_GROUP];
    size_t pos = 9;
    for (uint32_t i = 0; i < count; i++) {
        uint64_t v; size_t used;
        if (get_varint(pl + pos, plen - pos, &v, &used)) return ECHO_ERR_WAIT;
        if (v == 0 || v > maxlen) return ECHO_ERR_WAIT;
        lens[i] = (uint32_t)v;
        pos += used;
    }
    const uint8_t *xorp = pl + pos;
    if ((size_t)(xorp - pl) + maxlen > plen) return ECHO_ERR_WAIT;
    {
        uint8_t *cp = malloc(maxlen);
        if (!cp) return ECHO_ERR_WAIT;
        memcpy(cp, xorp, maxlen);
        free(s->fec_pend_q);
        s->fec_pend_q = cp;
        s->fec_pend_q_len = maxlen;
        s->fec_pend_gsq = gs;
        s->fec_pend_countq = count;
        s->fec_pend_maxlenq = maxlen;
        memcpy(s->fec_pend_lensq, lens, count * sizeof(uint32_t));
        s->fec_pend_q_valid = 1;
    }
    if (s->lost) return ECHO_ERR_WAIT;
    int missing[2]; int nmiss = 0;
    for (uint32_t i = 0; i < count; i++) {
        const uint8_t *w; size_t wl;
        if (!fec_present(s, gs + i, &w, &wl)) {
            if (nmiss < 2) missing[nmiss] = (int)i;
            nmiss++;
        }
    }
    if (nmiss == 1) {
        int a = missing[0];
        uint32_t la = lens[a];
        uint8_t *buf = malloc(maxlen);
        if (!buf) return ECHO_ERR_WAIT;
        memcpy(buf, xorp, maxlen);
        for (uint32_t i = 0; i < count; i++) {
            if ((int)i == a) continue;
            const uint8_t *w; size_t wl;
            if (!fec_present(s, gs + i, &w, &wl) || wl != lens[i]) { free(buf); return ECHO_ERR_WAIT; }
            uint8_t c = (uint8_t)(i + 1);
            for (size_t k = 0; k < wl; k++) buf[k] ^= gf_mul(c, w[k]);
        }
        uint8_t inv = gf_inv((uint8_t)(a + 1));
        for (uint32_t k = 0; k < la; k++) buf[k] = gf_mul(buf[k], inv);
        SessionHeader rh;
        if (parse_header(s, buf, la, &rh) != ECHO_OK || rh.seq != gs + (uint32_t)a ||
            rh.profile == ECHO_SPROFILE_PARITY || rh.profile == ECHO_SPROFILE_PARITY3 ||
            rh.profile == ECHO_SPROFILE_PARITY4) {
            free(buf);
            return ECHO_ERR_WAIT;
        }
        EchoStatus st = echo_session_recv(s, buf, la, out, stream);
        free(buf);
        return st;
    }
    if (nmiss == 2 && s->fec_pend_valid && s->fec_pend_gs == gs &&
        s->fec_pend_count == count && s->fec_pend_maxlen == maxlen) {
        int same = 1;
        for (uint32_t i = 0; i < count; i++)
            if (s->fec_pend_lens[i] != lens[i]) same = 0;
        if (!same) return ECHO_ERR_WAIT;
        return fec_try_two_loss(s, gs, count, maxlen, lens,
                                s->fec_pend_p, xorp, out, stream);
    }
    return ECHO_ERR_WAIT;
}
