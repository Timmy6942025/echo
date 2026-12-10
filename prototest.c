#include "proto.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures = 0;
#define CHECK(cond, msg) do { if(!(cond)){ printf("FAIL: %s\n", msg); failures++; } } while(0)

int main(void){
    enum { NMSG = 40, MSG = 64 };
    uint8_t msgs[NMSG][MSG];
    srand(7);
    for(int i=0;i<NMSG;i++) for(int j=0;j<MSG;j++) msgs[i][j]=(uint8_t)(rand()%16 + 'a');

    /* ---- 1. clean round trip, robust profile ---- */
    EchoStreamEncoder e; echo_stream_enc_init(&e, ECHO_PROFILE_ROBUST, 5);
    EchoBuf frames; echo_buf_init(&frames);
    size_t offs[NMSG+1];
    for(int i=0;i<NMSG;i++){
        offs[i]=frames.len;
        EchoStatus st = echo_stream_encode(&e, msgs[i], MSG, &frames);
        CHECK(st==ECHO_OK, "encode");
    }
    offs[NMSG]=frames.len;
    echo_stream_enc_free(&e);

    EchoStreamDecoder d; echo_stream_dec_init(&d, ECHO_PROFILE_ROBUST);
    EchoBuf out; echo_buf_init(&out);
    for(int i=0;i<NMSG;i++){
        size_t used=0;
        EchoStatus st = echo_stream_decode(&d, frames.data+offs[i], offs[i+1]-offs[i], &out, &used);
        CHECK(st==ECHO_OK, "clean decode");
        CHECK(used==offs[i+1]-offs[i], "consumed length");
    }
    CHECK(out.len==(size_t)NMSG*MSG, "clean total length");
    CHECK(memcmp(out.data, msgs, sizeof(msgs))==0, "clean payload");
    echo_buf_free(&out); echo_stream_dec_free(&d);

    /* ---- 2. drop frame 3: expect DESYNC, then recovery at next SYNC ---- */
    echo_stream_dec_init(&d, ECHO_PROFILE_ROBUST);
    echo_buf_init(&out);
    int desync_seen=0, recovered=-1;
    for(int i=0;i<NMSG;i++){
        if(i==3) continue;               /* simulate loss */
        size_t used=0;
        EchoStatus st = echo_stream_decode(&d, frames.data+offs[i], offs[i+1]-offs[i], &out, &used);
        if(st==ECHO_ERR_DESYNC) desync_seen=1;
        if(desync_seen && st==ECHO_OK && recovered<0) recovered=i;
    }
    CHECK(desync_seen, "loss detected as DESYNC");
    CHECK(recovered>0, "decoder recovered after SYNC");
    /* after recovery the tail must be byte-exact */
    size_t tail_off = out.len - (size_t)(NMSG - recovered)*MSG;
    CHECK(memcmp(out.data+tail_off, msgs[recovered], (size_t)(NMSG-recovered)*MSG)==0,
          "payload correct after recovery");
    printf("recovered at frame %d (sync interval 5)\n", recovered);
    echo_buf_free(&out); echo_stream_dec_free(&d);

    /* ---- 3. corrupt a payload byte: expect CRC error ---- */
    echo_stream_dec_init(&d, ECHO_PROFILE_ROBUST);
    echo_buf_init(&out);
    int corrupt_seen=0;
    for(int i=0;i<8;i++){
        uint8_t *f = frames.data+offs[i];
        size_t flen = offs[i+1]-offs[i];
        if(i==2) f[flen/2] ^= 0x40;      /* flip a bit */
        size_t used=0;
        EchoStatus st2 = echo_stream_decode(&d, f, flen, &out, &used);
        if(st2==ECHO_ERR_CRC || st2==ECHO_ERR_DESYNC) corrupt_seen=1;
    }
    CHECK(corrupt_seen, "corruption detected");
    echo_buf_free(&out); echo_stream_dec_free(&d);

    /* ---- 4. compact profile round trip ---- */
    echo_stream_enc_init(&e, ECHO_PROFILE_COMPACT, 0);
    echo_buf_clear(&frames);
    for(int i=0;i<NMSG;i++) echo_stream_encode(&e, msgs[i], MSG, &frames);
    echo_stream_enc_free(&e);
    echo_stream_dec_init(&d, ECHO_PROFILE_COMPACT);
    echo_buf_init(&out);
    size_t pos=0; int ok=0;
    while(pos<frames.len){
        size_t flen=0;
        EchoStatus s2 = echo_frame_length(frames.data+pos, frames.len-pos, ECHO_PROFILE_COMPACT, &flen);
        CHECK(s2==ECHO_OK, "frame_length");
        size_t used=0;
        s2 = echo_stream_decode(&d, frames.data+pos, flen, &out, &used);
        if(s2==ECHO_OK) ok++;
        pos += flen;
    }
    CHECK(ok==NMSG, "compact frame count");
    CHECK(out.len==(size_t)NMSG*MSG && memcmp(out.data, msgs, sizeof(msgs))==0, "compact payload");
    echo_buf_free(&out); echo_stream_dec_free(&d);

    /* ---- 5a. frame_length must reject a frame longer than the buffer ---- */
    {
        EchoStreamEncoder fe;
        echo_stream_enc_init(&fe, ECHO_PROFILE_ROBUST, 0);
        EchoBuf ff; echo_buf_init(&ff);
        echo_stream_encode(&fe, msgs[0], MSG, &ff);
        echo_stream_enc_free(&fe);
        size_t full = 0;
        CHECK(echo_frame_length(ff.data, ff.len, ECHO_PROFILE_ROBUST,
                                &full) == ECHO_OK, "full frame length");
        CHECK(full == ff.len, "full frame length value");
        int cuts = 0;
        for (size_t cut = 0; cut + 1 < ff.len; cut++) {
            size_t reported = 12345;
            EchoStatus fs = echo_frame_length(ff.data, cut,
                                              ECHO_PROFILE_ROBUST, &reported);
            CHECK(fs != ECHO_OK, "truncated frame rejected");
            if (fs != ECHO_OK) cuts++;
        }
        printf("truncated frame_length regression: %d cuts rejected\n", cuts);
        echo_buf_free(&ff);
    }

    /* ---- 4b. duplicate / late frames are ignored, not treated as loss ---- */
    {
        EchoStreamEncoder e;
        echo_stream_enc_init(&e, ECHO_PROFILE_ROBUST, 0);
        EchoBuf ff; echo_buf_init(&ff);
        for (int i = 0; i < 4; i++) echo_stream_encode(&e, msgs[i], MSG, &ff);
        echo_stream_enc_free(&e);
        size_t offs[5]; int n = 0; offs[0] = 0;
        while (offs[n] < ff.len) {
            size_t fl = 0;
            CHECK(echo_frame_length(ff.data + offs[n], ff.len - offs[n],
                                    ECHO_PROFILE_ROBUST, &fl) == ECHO_OK, "dup fl");
            offs[n+1] = offs[n] + fl; n++;
        }
        EchoStreamDecoder dd; echo_stream_dec_init(&dd, ECHO_PROFILE_ROBUST);
        EchoBuf out2; echo_buf_init(&out2);
        CHECK(echo_stream_decode(&dd, ff.data+offs[0], offs[1]-offs[0], &out2, NULL) == ECHO_OK,
              "dup frame 0");
        CHECK(echo_stream_decode(&dd, ff.data+offs[1], offs[2]-offs[1], &out2, NULL) == ECHO_OK,
              "dup frame 1");
        CHECK(echo_stream_decode(&dd, ff.data+offs[0], offs[1]-offs[0], &out2, NULL) == ECHO_OK,
              "duplicate ignored");
        CHECK(dd.lost == 0, "duplicate did not mark lost");
        CHECK(echo_stream_decode(&dd, ff.data+offs[2], offs[3]-offs[2], &out2, NULL) == ECHO_OK,
              "frame 2 after duplicate");
        CHECK(out2.len == (size_t)3 * MSG, "duplicate payload exact");
        echo_buf_free(&out2); echo_stream_dec_free(&dd); echo_buf_free(&ff);
        printf("duplicate frame ignored: no false desync\n");
    }

    /* ---- 5. truncated / malformed frames must not crash ---- */
    echo_stream_dec_init(&d, ECHO_PROFILE_ROBUST);
    echo_buf_init(&out);
    for(size_t cut=0; cut<offs[1]; cut++){
        size_t used=0;
        echo_stream_decode(&d, frames.data, cut, &out, &used);
    }
    echo_buf_free(&out); echo_stream_dec_free(&d);
    echo_buf_free(&frames);

    printf(failures? "%d FAILURE(S)\n" : "protocol tests passed\n", failures);
    return failures?1:0;
}
