#ifndef ECHO_SESSION_H
#define ECHO_SESSION_H

/* ESP/3 — optimised session framing (Agent 38 proposal).
 * Patched copy of core session.h; see patch.diff for the exact delta.
 * Core files under /home/timmy/echo were NOT modified. */

#include "echo.h"
#include "proto.h"
#include "numeric.h"
#include "fb.h"
#include "fastlz.h"

/* ------------------------------------------------------------------ */
/* ESP/3 wire format                                                    */
/*                                                                     */
/* A FULL 1-byte flags/descriptor byte replaces the 4-bit nibble that    */
/* ESP/2 packed into the version byte. Bits:                             */
/*                                                                     */
/*   bit 0 SYNC      reset predictor before payload                      */
/*   bit 1 CRC       CRC32C trailer present (robust only)                 */
/*   bit 2 DIGEST    predictor-digest trailer present                    */
/*   bit 3 PROFILE   profile byte follows flags                          */
/*   bit 4 STREAM    stream varint follows                               */
/*   bit 5 BATCH     frame carries N messages                            */
/*   bits 6-7 reserved (0)                                               */
/*                                                                     */
/* Length fields are COMBINED into one varint plus an optional tail:     */
/*   v = (plain_len << 1) | (clen != plain_len)                          */
/*   if v is odd, a second varint carries clen.                          */
/* Equal lengths cost one byte; unequal lengths cost two (the same as    */
/* ESP/2) but no separate flag bit is needed.                            */
/*                                                                     */
/* COMPACT (reliable, ordered):                                         */
/*   flags | [profile] | [stream] | varint(plen<<1|neq) [| varint(clen)] */
/*   | payload | [digest]                                                */
/*   Sequence numbers are IMPLICIT: both sides advance by one per frame. */
/*                                                                     */
/* ROBUST (lossy/unordered):                                            */
/*   magic(0xE3) | flags | varint zigzag(seq - expect) | [profile] |     */
/*   [stream] | combined-len | payload | crc32c | [digest]              */
/*   The fixed 4-byte seq is now a 1-byte delta for consecutive frames.  */
/*                                                                     */
/* BATCH frames (either profile) amortise the descriptor:               */
/*   flags(BATCH) | varint count | [profile] | per message:              */
/*     m: bit0 stream-delta varint, bit1 plain_len varint,               */
/*        bit2 clen varint, bits3-7 inline clen (0..31)                  */
/*     [varints] | payload                                               */
/*   | [crc32c over all plaintext] | [digest]                            */
/*   Stream and plain_len persist across messages, so steady state is   */
/*   ONE byte per message.                                               */
/* ------------------------------------------------------------------ */

#define ECHO_SESSION_MAGIC   0xE3   /* 0xE0 family, ESP/3 version        */
#define ECHO_SESSION_VERSION 3

#define ECHO_SFLAG_SYNC     0x01
#define ECHO_SFLAG_CRC      0x02
#define ECHO_SFLAG_DIGEST   0x04
#define ECHO_SFLAG_PROFILE  0x08
#define ECHO_SFLAG_STREAM   0x10
#define ECHO_SFLAG_BATCH    0x20

/* batch per-message descriptor bits */
#define ECHO_BMSG_STREAM    0x01
#define ECHO_BMSG_PLEN      0x02
#define ECHO_BMSG_CLENVAR   0x04

#define ECHO_SESSION_WINDOW  64

#define ECHO_ERR_SEQ_OLD     100
#define ECHO_ERR_WAIT        101
#define ECHO_ERR_SEQ_JUMP    102
#define ECHO_ERR_PROFILE     103

typedef struct {
    uint32_t seq;
    uint16_t stream;
    uint8_t *frame;
    size_t len;
} EchoPendingFrame;

typedef struct {
    EchoPredictor pred;
    EchoProfile wire;
    unsigned profile;
    unsigned lanes;
    uint32_t seq;
    uint32_t frames;
    uint32_t since_sync;
    uint32_t sync_interval;
    uint32_t digest_interval;
} EchoSessionEncoder;

typedef struct {
    EchoPredictor pred;
    EchoProfile wire;
    uint32_t expect_seq;
    uint32_t frames;
    int lost;
    unsigned profile;
    unsigned lanes;
    EchoPendingFrame pending[ECHO_SESSION_WINDOW];
} EchoSessionDecoder;

/* One message in a batch; payload must stay valid until send returns. */
typedef struct {
    uint16_t stream;
    const uint8_t *data;
    size_t len;
} EchoBatchMsg;

void echo_session_enc_init(EchoSessionEncoder *s, EchoProfile wire,
                           unsigned profile, uint32_t sync_interval,
                           uint32_t digest_interval);
void echo_session_enc_free(EchoSessionEncoder *s);

EchoStatus echo_session_send(EchoSessionEncoder *s, uint16_t stream,
                             const uint8_t *msg, size_t len, EchoBuf *out);

/* ESP/3 extension: encode `n` messages as ONE batch frame. */
EchoStatus echo_session_send_batch(EchoSessionEncoder *s,
                                   const EchoBatchMsg *msgs, size_t n,
                                   EchoBuf *out);

void echo_session_dec_init(EchoSessionDecoder *s, EchoProfile wire);
void echo_session_dec_free(EchoSessionDecoder *s);

EchoStatus echo_session_recv(EchoSessionDecoder *s,
                             const uint8_t *frame, size_t len,
                             EchoBuf *out, uint16_t *stream);

/* Returns number of messages decoded (0 = WAIT, negative = -status). */
int echo_session_recv_batch(EchoSessionDecoder *s,
                            const uint8_t *frame, size_t len,
                            EchoBuf *out, uint16_t *streams, size_t max_streams);

EchoStatus echo_session_flush(EchoSessionDecoder *s, EchoBuf *out,
                              uint16_t *stream);

void echo_session_timeout(EchoSessionDecoder *s);

EchoStatus echo_session_frame_length(const uint8_t *buf, size_t len,
                                     size_t *frame_len);

#endif
