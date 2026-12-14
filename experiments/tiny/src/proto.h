#ifndef ECHO_PROTO_H
#define ECHO_PROTO_H

#include "echo.h"

/* ------------------------------------------------------------------ */
/* Echo Session Protocol (ESP/1)                                       */
/*                                                                     */
/* Both endpoints run an identical predictor. Nothing about the model  */
/* is ever transmitted: a frame carries only the arithmetic-coded       */
/* payload plus a minimal header. Model state persists across frames,  */
/* so the effective context is the whole session, not one message.     */
/*                                                                     */
/* Two profiles:                                                       */
/*   ECHO_PROFILE_COMPACT  reliable, ordered transport (TCP/QUIC/pipe) */
/*                         frame = varint plain_len, varint comp_len,  */
/*                                 payload                             */
/*   ECHO_PROFILE_ROBUST   lossy/unordered transport (UDP)             */
/*                         frame = magic, ver|flags, seq16, varint     */
/*                                 plain_len, varint comp_len, payload, */
/*                                 crc32c(plaintext)                   */
/*                                                                     */
/* Because the model is stateful, losing a frame desynchronises the    */
/* decoder permanently. The protocol therefore defines SYNC frames:    */
/* the encoder resets its model and sets FLAG_SYNC; the decoder resets */
/* when it sees FLAG_SYNC. A decoder that detects a gap discards       */
/* frames until the next SYNC.                                         */
/* ------------------------------------------------------------------ */

#define ECHO_MAGIC 0xEC
#define ECHO_VERSION 1

#define ECHO_FLAG_SYNC 0x01   /* reset model state before this frame      */
#define ECHO_FLAG_CRC  0x02   /* CRC32C trailer present (robust profile)  */
#define ECHO_FLAG_FIN  0x04   /* reserved; not emitted by this reference   */

typedef enum {
    ECHO_PROFILE_COMPACT = 0,
    ECHO_PROFILE_ROBUST = 1
} EchoProfile;

typedef enum {
    ECHO_OK = 0,
    ECHO_ERR_TRUNCATED,   /* frame ended early                          */
    ECHO_ERR_MAGIC,       /* bad magic byte                             */
    ECHO_ERR_VERSION,     /* unsupported protocol version               */
    ECHO_ERR_CRC,         /* plaintext checksum mismatch                */
    ECHO_ERR_DESYNC,      /* decoder needs a SYNC frame                 */
    ECHO_ERR_RANGE        /* implausible length field                   */
} EchoStatus;

typedef struct {
    uint8_t *data;
    size_t len, cap;
} EchoBuf;

void echo_buf_init(EchoBuf *b);
void echo_buf_free(EchoBuf *b);
void echo_buf_clear(EchoBuf *b);
int echo_buf_append(EchoBuf *b, const void *p, size_t n);

typedef struct {
    EchoPredictor pred;
    EchoProfile profile;
    uint16_t seq;
    uint32_t since_sync;
    uint32_t sync_interval;   /* frames between SYNCs; 0 = never */
    uint32_t frames;

    /* Tiny-framing batching state (compact profile). batch==0 disables. */
    size_t batch;
    uint8_t *batch_buf;
    size_t batch_len;
    size_t batch_n;
    size_t batch_mlen;
    uint32_t pending_total;   /* messages accepted, including unflushed */
} EchoStreamEncoder;

typedef struct {
    EchoPredictor pred;
    EchoProfile profile;
    uint16_t seq;
    int lost;                 /* a gap was detected; awaiting SYNC */
    uint32_t frames;
} EchoStreamDecoder;

void echo_stream_enc_init(EchoStreamEncoder *e, EchoProfile profile,
                          uint32_t sync_interval);

/* As above, but accept `batch` equal-length messages per frame. A batch of
 * 1 is identical to encoding one message per frame. */
void echo_stream_enc_init_tiny(EchoStreamEncoder *e, EchoProfile profile,
                               uint32_t sync_interval, size_t batch);
void echo_stream_enc_free(EchoStreamEncoder *e);

/* Encode one message into a complete frame appended to `out`. */
EchoStatus echo_stream_encode(EchoStreamEncoder *e,
                              const uint8_t *msg, size_t len,
                              EchoBuf *out);

/* Batch-aware encode: buffers equal-length messages and emits one frame
 * every `batch` messages. `echo_stream_flush` emits a partial batch. */
EchoStatus echo_stream_encode_batch(EchoStreamEncoder *e,
                                    const uint8_t *msg, size_t len,
                                    EchoBuf *out, size_t batch);
EchoStatus echo_stream_flush(EchoStreamEncoder *e, EchoBuf *out);

void echo_stream_dec_init(EchoStreamDecoder *d, EchoProfile profile);
void echo_stream_dec_free(EchoStreamDecoder *d);

/* Decode one complete frame. `consumed` receives the bytes used. */
EchoStatus echo_stream_decode(EchoStreamDecoder *d,
                              const uint8_t *frame, size_t len,
                              EchoBuf *out, size_t *consumed);

/* Parse only the frame length, for incremental stream reading. */
EchoStatus echo_frame_length(const uint8_t *buf, size_t len,
                             EchoProfile profile, size_t *frame_len);

uint32_t echo_crc32c(const uint8_t *data, size_t len);

#endif
