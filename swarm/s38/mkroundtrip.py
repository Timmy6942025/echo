src = open('/home/timmy/echo/swarm/s38/core/sessiontest.c').read()

# ESP/3 has no fixed ECHO_SPROFILE_OFF; profile byte is out.data[1] on compact SYNC.
src = src.replace('CHECK(out.data[ECHO_SPROFILE_OFF] == ECHO_PROFILE_MAX,',
                  'CHECK(out.data[1] == ECHO_PROFILE_MAX,')

# Compact now has implicit seq (ordered transport only). Exercise reorder on robust.
a = src.index('/* 6g. stale buffered duplicate')
b = src.index('/* 6h.', a)
block = src[a:b].replace('ECHO_PROFILE_COMPACT', 'ECHO_PROFILE_ROBUST')
src = src[:a] + block + src[b:]

# Add batch tests before the final summary printf.
marker = '    printf(fails ? "%d FAILURE(S)\\n" : "session tests passed\\n", fails);'
assert marker in src
extra = r'''
    /* ESP/3 batching: 8 messages per frame, streams and order preserved. */
    {
        EchoSessionEncoder e;
        echo_session_enc_init(&e, ECHO_PROFILE_COMPACT, ECHO_PROFILE_MAX, 0, 0);
        EchoBuf out; echo_buf_init(&out);
        EchoBatchMsg bm[8];
        int k = 0;
        for (int base = 0; base < NMSG; base += 8) {
            for (int j = 0; j < 8; j++) {
                bm[j].stream = (uint16_t)((base + j) % 7);
                bm[j].data = msgs[base + j];
                bm[j].len = MSGLEN;
            }
            size_t old = out.len;
            EchoStatus st = echo_session_send_batch(&e, bm, 8, &out);
            CHECK(st == ECHO_OK, "batch send");
            size_t fl = 0;
            CHECK(echo_session_frame_length(out.data + old, out.len - old, &fl) == ECHO_OK,
                  "batch frame length");
            CHECK(fl == out.len - old, "batch frame length exact");
            k++;
        }
        echo_session_enc_free(&e);

        EchoSessionDecoder d; echo_session_dec_init(&d, ECHO_PROFILE_COMPACT);
        EchoBuf dec; echo_buf_init(&dec);
        size_t off = 0; int frames = 0;
        while (off < out.len) {
            size_t fl = 0;
            CHECK(echo_session_frame_length(out.data + off, out.len - off, &fl) == ECHO_OK,
                  "batch split length");
            if (!fl) break;
            uint16_t sids[8];
            int n = echo_session_recv_batch(&d, out.data + off, fl, &dec, sids, 8);
            CHECK(n == 8, "batch recv count");
            for (int j = 0; j < n && j < 8; j++)
                CHECK(sids[j] == (uint16_t)((frames * 8 + j) % 7), "batch stream id");
            off += fl; frames++;
        }
        CHECK(frames == k, "batch frame count");
        CHECK(dec.len == (size_t)NMSG * MSGLEN, "batch output length");
        CHECK(dec.len == (size_t)NMSG * MSGLEN &&
              memcmp(dec.data, msgs, (size_t)NMSG * MSGLEN) == 0,
              "batch payload / global order");
        echo_buf_free(&dec); echo_buf_free(&out); echo_session_dec_free(&d);
        printf("ESP/3 batch: %d frames, %zu bytes\n", k, out.len);
    }

    /* Robust batch with CRC and reorder: one CRC per batch, exact output. */
    {
        EchoSessionEncoder e;
        echo_session_enc_init(&e, ECHO_PROFILE_ROBUST, ECHO_PROFILE_FAST, 0, 0);
        EchoBuf out; echo_buf_init(&out);
        EchoBatchMsg bm[8];
        size_t offs[64]; int nf = 0; offs[0] = 0;
        for (int base = 0; base < 64; base += 8) {
            for (int j = 0; j < 8; j++) {
                bm[j].stream = (uint16_t)((base + j) % 7);
                bm[j].data = msgs[base + j];
                bm[j].len = MSGLEN;
            }
            CHECK(echo_session_send_batch(&e, bm, 8, &out) == ECHO_OK, "robust batch send");
            size_t fl = 0;
            CHECK(echo_session_frame_length(out.data + offs[nf], out.len - offs[nf], &fl)
                  == ECHO_OK, "robust batch length");
            offs[nf + 1] = offs[nf] + fl; nf++;
        }
        echo_session_enc_free(&e);
        EchoSessionDecoder d; echo_session_dec_init(&d, ECHO_PROFILE_ROBUST);
        EchoBuf dec; echo_buf_init(&dec);
        /* deliver in reverse chunk order to exercise the reorder buffer */
        int decoded = 0;
        for (int i = nf - 1; i >= 0; i--) {
            EchoStatus st = echo_session_recv(&d, out.data + offs[i], offs[i+1]-offs[i],
                                              &dec, NULL);
            CHECK(st == ECHO_OK || st == ECHO_ERR_WAIT, "robust batch recv");
            EchoStatus fs;
            while ((fs = echo_session_flush(&d, &dec, NULL)) == ECHO_OK) decoded += 8;
            CHECK(fs == ECHO_ERR_WAIT, "robust batch flush");
        }
        CHECK(decoded == 64, "robust reorder batch decoded");
        CHECK(dec.len == (size_t)64 * MSGLEN, "robust batch out len");
        CHECK(dec.len == (size_t)64 * MSGLEN &&
              memcmp(dec.data, msgs, (size_t)64 * MSGLEN) == 0,
              "robust batch payload order");
        echo_buf_free(&dec); echo_buf_free(&out); echo_session_dec_free(&d);
        printf("ESP/3 robust batch reorder: %d messages\n", decoded);
    }

'''
src = src.replace(marker, extra + marker)
open('/home/timmy/echo/swarm/s38/roundtrip.c', 'w').write(src)
print('roundtrip.c generated', len(src))
