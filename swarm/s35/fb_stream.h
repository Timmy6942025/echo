#ifndef FB_STREAM_H
#define FB_STREAM_H
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

/* s35: persistent-state chunked streaming API for the fast byte coder.
 *
 * The concatenation of all chunk payloads equals the reference fb_encode()
 * output with its 1-byte config header removed, byte for byte.  The model and
 * the range-coder carry state stay alive between chunks; only a bounded read
 * buffer is used on decode, so peak memory is independent of file size. */
typedef struct {
    uint64_t low;
    uint32_t range;
    uint8_t cache;
    unsigned cache_size;
    unsigned p1, p2, prev;
    uint8_t *op;
} FBEncStream;

typedef struct {
    uint32_t code, range;
    unsigned p1, p2, prev;
    FILE *f;
    uint8_t buf[65536];
    size_t pos, len;
    int eof;
} FBDecStream;

uint8_t fb_config_id(void);
void fb_enc_init(FBEncStream *s);
int  fb_enc_chunk(FBEncStream *s, const uint8_t *src, size_t n,
                  uint8_t *dst, size_t *dstlen);
int  fb_enc_finish(FBEncStream *s, uint8_t *dst, size_t *dstlen);
int  fb_dec_init(FBDecStream *s, FILE *fp);
int  fb_dec_chunk(FBDecStream *s, uint8_t *dst, size_t n);
size_t fb_model_bytes(void);

/* reference one-shot API (from core fb.c) */
int fb_encode(const uint8_t *src, size_t n, uint8_t *dst, size_t *dstlen);
int fb_decode(const uint8_t *src, size_t srclen, uint8_t *dst, size_t n);
const char *fb_config_name(void);

#endif
