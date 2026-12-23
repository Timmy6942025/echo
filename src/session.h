#ifndef ECHO_SESSION_H
#define ECHO_SESSION_H

#include "echo.h"
#include "proto.h"
#include "numeric.h"
#include "fb.h"
#include "fastlz.h"

/* ------------------------------------------------------------------ */
/* ESP/2 — multi-stream session framing                                */
/*                                                                     */
/* One session has ONE predictor shared by every logical stream. Each   */
/* frame carries a global sequence number, so the receiver can process  */
/* all streams in exactly the sender's order. That ordering is what     */
/* makes cross-stream learning deterministic.                           */
/*                                                                     */
/* Frame layout (all integers big-endian, varints are LEB128):          */
/*                                                                     */
/*   magic(8) | ver(4)|flags(4) | seq(32) | stream(16) | profile(8) |   */
/*   lanes(8) = numeric lane count - 1 (0 for other profiles)           */
/*   varint plain_len | varint clen | payload | [crc32c(32)]            */
/*   [digest(64)]                                                       */
/*                                                                     */
/* flags bit 0 SYNC, bit 1 CRC, bit 2 FIN (reserved, not yet emitted),   */
/* bit 3 DIGEST.                                                        */
/* The profile lives in its own byte: bits 4-7 of byte 1 hold the        */
/* version, so profile bits cannot be packed there.                      */
/*                                                                     */
/* Version 4 (lean header, opt-in `chdr4`): the 0xEC magic/version byte  */
/* is replaced by a single marker carrying the flags:                    */
/*   0xC0|flags  compact: profile MAX and 1 lane are implied             */
/*   0xD0|flags  extended: one byte profile(5) | (lanes-1)(2) follows    */
/* then varint seq | varint stream | varint plain_len | varint clen |    */
/* payload | [crc32c(32)] | [digest(64)].  Old decoders reject the       */
/* marker with ECHO_ERR_MAGIC; the v2/v3 forms still parse unchanged.    */
/* Every v4 frame carries every field it needs, so a frame stays         */
/* self-describing and independently decodable.                         */
/*                                                                     */
/* Optional XOR parity (FEC): when enabled on the encoder, every group   */
/* of K data frames is followed by one parity frame (stream 0xFFFF,      */
/* profile ECHO_SPROFILE_PARITY, plain_len == clen, stored raw):         */
/*   u32 count | u32 maxlen | count x {u32 seq, u32 len} | xor bytes     */
/* where xor is the byte-wise XOR of the group's complete wire frames    */
/* zero-padded to maxlen.  A receiver missing exactly one frame of a     */
/* group reconstructs its exact wire bytes and feeds them through the    */
/* normal path, resynchronising without waiting for the next SYNC.       */
/* Stream id 0xFFFF is reserved while FEC is in use.  Compact-metadata    */
/* parity (profile 0xFC) carries u32 group_start | u8 count | u32 maxlen  */
/* | varint lens[] instead of per-frame seq/len pairs.                     */
/* ------------------------------------------------------------------ */

#define ECHO_SESSION_MAGIC   0xEC
#define ECHO_SESSION_VERSION 2
#define ECHO_SESSION_V4_MARK 0xC0   /* high nibble; low nibble = flags */
#define ECHO_SESSION_V4_EXT  0xD0   /* high nibble; profile byte follows */

#define ECHO_SFLAG_SYNC      0x01
#define ECHO_SFLAG_CRC       0x02
#define ECHO_SFLAG_FIN       0x04
#define ECHO_SFLAG_DIGEST    0x08
#define ECHO_SPROFILE_OFF    8
#define ECHO_SLanes_OFF      9

#define ECHO_SESSION_WINDOW  64

#define ECHO_SPROFILE_PARITY 0xFEu   /* FEC parity frame profile sentinel */
#define ECHO_SPROFILE_PARITY3 0xFCu  /* compact-metadata wire parity */
#define ECHO_SPROFILE_PARITY4 0xFB   /* GF(256)-weighted Q parity (fecq) */
#define ECHO_FEC_MAX_GROUP   16      /* largest FEC group (frames)        */

/* Additional status codes, numbered past the proto.h errors. */
#define ECHO_ERR_SEQ_OLD     100   /* duplicate or late frame; ignore    */
#define ECHO_ERR_WAIT        101   /* buffered; waiting for earlier seq   */
#define ECHO_ERR_SEQ_JUMP    102   /* gap larger than reorder window      */
#define ECHO_ERR_PROFILE     103   /* bad profile bits in frame           */

typedef struct {
    uint32_t seq;
    uint16_t stream;
    uint8_t *frame;
    size_t len;
} EchoPendingFrame;

typedef struct {
    EchoPredictor pred;
    int pred_ready;             /* predictor initialised on first message */
    /* Per-frame selection estimator: a second CM model that sees every
     * message (trial only) so the persistent `pred` is never mutated by
     * a losing trial.  Allocated lazily by ..._set_perframe(). */
    EchoPredictor trial;
    int trial_init;
    int perframe;               /* 1 = per-message codec selection       */
    uint32_t pf_cm, pf_zf, pf_raw;
    uint64_t pf_regret;         /* bytes where chosen CM > best non-CM   */
    EchoProfile wire;
    unsigned profile;
    unsigned lanes;
    uint32_t seq;
    uint32_t frames;
    uint32_t since_sync;
    uint32_t sync_interval;     /* frames between model resets; 0 = never */
    uint32_t digest_interval;   /* frames between digests; 0 = never      */
    uint32_t fec_group;         /* parity every fec_group frames; 0 = off */
    uint32_t chdr;              /* 1 = version-3 compact frame headers */
    uint32_t fec_compact;       /* 1 = compact-metadata parity emission   */
    uint32_t fec_q;             /* 1 = also emit GF-weighted Q parity (fecq) */
    int fec_q_ok;               /* Q accumulator healthy for current group */
    uint8_t *fec_qxor;          /* Q accumulator: sum c_i * wire_i, c_i=i+1 */
    size_t fec_qxor_cap;
    size_t fec_qxor_used;
    uint32_t fec_count;         /* data frames in the current FEC group   */
    uint32_t fec_group_start;   /* seq of the group's first frame         */
    uint32_t fec_seqs[ECHO_FEC_MAX_GROUP];
    uint32_t fec_lens[ECHO_FEC_MAX_GROUP];
    uint8_t *fec_xor;           /* XOR accumulator (zero-padded)          */
    size_t fec_xor_cap;
    size_t fec_xor_used;        /* max frame len in current group         */
} EchoSessionEncoder;

typedef struct {
    EchoPredictor pred;
    int pred_ready;             /* predictor initialised on first CM frame */
    EchoProfile wire;
    uint32_t expect_seq;
    uint32_t frames;
    int lost;                   /* divergence detected; awaiting SYNC     */
    unsigned profile;
    unsigned lanes;
    EchoPendingFrame pending[ECHO_SESSION_WINDOW];
    /* FEC repair ring: wire copies of the last ECHO_FEC_MAX_GROUP data
     * frames, indexed by seq % ECHO_FEC_MAX_GROUP and tagged by seq. */
    uint8_t *fec_wire[ECHO_FEC_MAX_GROUP];
    size_t fec_wire_len[ECHO_FEC_MAX_GROUP];
    size_t fec_wire_cap[ECHO_FEC_MAX_GROUP];
    uint32_t fec_wire_seq[ECHO_FEC_MAX_GROUP];
    int fec_wire_ok[ECHO_FEC_MAX_GROUP];
    /* Most recent P (compact) and Q payloads, retained so a two-loss
     * group can be solved when the second parity frame arrives. */
    uint8_t *fec_pend_p; size_t fec_pend_p_len; uint32_t fec_pend_gs;
    uint32_t fec_pend_count; uint32_t fec_pend_maxlen;
    uint32_t fec_pend_lens[ECHO_FEC_MAX_GROUP]; int fec_pend_valid;
    uint8_t *fec_pend_q; size_t fec_pend_q_len; uint32_t fec_pend_gsq;
    uint32_t fec_pend_countq; uint32_t fec_pend_maxlenq;
    uint32_t fec_pend_lensq[ECHO_FEC_MAX_GROUP]; int fec_pend_q_valid;
} EchoSessionDecoder;

void echo_session_enc_init(EchoSessionEncoder *s, EchoProfile wire,
                           unsigned profile, uint32_t sync_interval,
                           uint32_t digest_interval);
void echo_session_enc_free(EchoSessionEncoder *s);

/* Enable XOR parity every `group` data frames (0 = off, clamped to
 * 2..ECHO_FEC_MAX_GROUP).  Default is off: streams are then unchanged. */
void echo_session_enc_set_fec(EchoSessionEncoder *s, uint32_t group);

/* Emit the parity frame for a partial group, if any.  Callers should
 * invoke this when the session goes idle / ends. */
EchoStatus echo_session_enc_flush_parity(EchoSessionEncoder *s, EchoBuf *out);

/* Emit parity in compact-metadata form (group_start + varint lens
 * instead of per-frame seq/len pairs; profile ECHO_SPROFILE_PARITY3).
 * Opt-in: receivers need a decoder that understands the format. */
void echo_session_enc_set_fec_compact(EchoSessionEncoder *s, int on);

/* Opt-in per-message codec selection.  For every message the encoder
 * trials the session's CM profile, ZFAST and RAW and emits the smallest
 * (ties prefer the faster decoder: RAW > ZFAST > CM).  The persistent CM
 * predictor is only advanced by frames actually emitted as CM, so the
 * decoder mirrors it exactly; trials run on a separate estimator model.
 * Only meaningful with a CM base profile (MAX/FAST/LITE). */
void echo_session_enc_set_perframe(EchoSessionEncoder *s, int on);

/* Emit compact data-frame headers instead of the fixed 10-byte one.
 * level 1 = version 3 (varint seq/stream + packed profile/lanes byte),
 * level 2 = version 4 (single marker|flags byte, profile/lanes byte
 * only when not the implied MAX/1-lane default, then varint
 * seq/stream).  Opt-in: receivers need the matching decoder version
 * (older decoders reject with ECHO_ERR_VERSION or ECHO_ERR_MAGIC).
 * Parity frames keep the version-2 fixed header. */
void echo_session_enc_set_compact_hdr(EchoSessionEncoder *s, int level);

/* Emit a second, GF(256)-weighted parity frame (profile
 * ECHO_SPROFILE_PARITY4) before each compact P frame, enabling
 * recovery of up to two losses per group.  Opt-in: receivers need
 * a decoder that understands the Q format. */
void echo_session_enc_set_fec_q(EchoSessionEncoder *s, int on);

/* Encode one message on `stream` and append a complete frame to `out`. */
EchoStatus echo_session_send(EchoSessionEncoder *s, uint16_t stream,
                             const uint8_t *msg, size_t len, EchoBuf *out);

void echo_session_dec_init(EchoSessionDecoder *s, EchoProfile wire);
void echo_session_dec_free(EchoSessionDecoder *s);

/* Decode one frame. On success, `stream` receives the stream id and decoded
 * bytes are appended to `out`. ECHO_ERR_WAIT means the frame was buffered. */
EchoStatus echo_session_recv(EchoSessionDecoder *s,
                             const uint8_t *frame, size_t len,
                             EchoBuf *out, uint16_t *stream);

/* Release the next buffered in-order frame, one at a time. Call this after
 * every recv until it returns ECHO_ERR_WAIT; each success corresponds to one
 * stream id in `stream` and one appended chunk in `out`. */
EchoStatus echo_session_flush(EchoSessionDecoder *s, EchoBuf *out,
                              uint16_t *stream);

/* Call when a link-level timeout expires with buffered frames still waiting
 * for a missing sequence number. Marks the session as desynchronised so the
 * next SYNC frame can restart it. */
void echo_session_timeout(EchoSessionDecoder *s);

/* Parse the total length of one frame from its header. */
EchoStatus echo_session_frame_length(const uint8_t *buf, size_t len,
                                     size_t *frame_len);

#endif
