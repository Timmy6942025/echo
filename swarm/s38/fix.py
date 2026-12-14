import re
p = '/home/timmy/echo/swarm/s38/session.c'
s = open(p).read()

def rep(old, new, cnt=1):
    global s
    n = s.count(old)
    assert n == cnt, (n, cnt, old[:70])
    s = s.replace(old, new)

# 1. stateless frame_length: decide profile from magic once
rep('''    SessionHeader h;
    EchoStatus st = parse_header(buf, len, 0, &h);
    /* Determine robust profile from magic byte. */
    if (st == ECHO_OK && len && buf[0] == ECHO_SESSION_MAGIC)
        st = parse_header(buf, len, 1, &h);
    if (st != ECHO_OK) return st;''',
'''    SessionHeader h;
    int robust = (len > 0 && buf[0] == ECHO_SESSION_MAGIC);
    EchoStatus st = parse_header(buf, len, robust, &h);
    if (st != ECHO_OK) return st;''')

# 2. walk_batch: bounds guard + lanes byte included in size check
rep('''        if (m & ECHO_BMSG_STREAM) {
            uint64_t v; size_t u;''',
'''        if (pos > len) return ECHO_ERR_TRUNCATED;
        if (m & ECHO_BMSG_STREAM) {
            uint64_t v; size_t u;''')
rep('''        if (m & ECHO_BMSG_PLEN) {
            uint64_t v; size_t u;''',
'''        if (pos > len) return ECHO_ERR_TRUNCATED;
        if (m & ECHO_BMSG_PLEN) {
            uint64_t v; size_t u;''')
rep('''        if (m & ECHO_BMSG_CLENVAR) {
            uint64_t v; size_t u;''',
'''        if (pos > len) return ECHO_ERR_TRUNCATED;
        if (m & ECHO_BMSG_CLENVAR) {
            uint64_t v; size_t u;''')
rep('''        if (plen > (1u << 28) || clen > (1u << 28)) return ECHO_ERR_RANGE;
        if (len < pos + (size_t)clen + trailer_len(h->flags)) return ECHO_ERR_TRUNCATED;''',
'''        if (plen > (1u << 28) || clen > (1u << 28)) return ECHO_ERR_RANGE;
        size_t lane_bytes = (h->profile == ECHO_PROFILE_NUMERIC) ? 1u : 0u;
        if (pos > len || len < pos + lane_bytes + (size_t)clen + trailer_len(h->flags))
            return ECHO_ERR_TRUNCATED;''')
rep('''        } else {
            if (h->profile == ECHO_PROFILE_NUMERIC) pos += 1; /* lanes byte */
            pos += (size_t)clen;
        }''',
'''        } else {
            pos += lane_bytes + (size_t)clen;
        }''')

# 3. put_prefix: take with_lanes flag; batch gets no header lanes byte
rep('''static void put_prefix(EchoSessionEncoder *s, EchoBuf *out, unsigned flags) {''',
'''static void put_prefix(EchoSessionEncoder *s, EchoBuf *out, unsigned flags,
                       int with_lanes) {''')
rep('''        if (s->profile == ECHO_PROFILE_NUMERIC) {
            uint8_t l = (uint8_t)(s->lanes - 1);
            echo_buf_append(out, &l, 1);
        }
    }
}''',
'''        if (with_lanes && s->profile == ECHO_PROFILE_NUMERIC) {
            uint8_t l = (uint8_t)(s->lanes - 1);
            echo_buf_append(out, &l, 1);
        }
    }
}''')
rep('''    put_prefix(s, out, flags);
    if (flags & ECHO_SFLAG_STREAM) put_varint(out, stream);''',
'''    put_prefix(s, out, flags, 1);
    if (flags & ECHO_SFLAG_STREAM) put_varint(out, stream);''')
rep('''    put_prefix(s, out, flags);
    put_varint(out, n);''',
'''    put_prefix(s, out, flags, 0);
    put_varint(out, n);''')

# 4. batch numeric: one lanes byte per message record, full comp
rep('''        if (s->profile == ECHO_PROFILE_NUMERIC && sync && i == 0) {
            /* lanes byte was already written by put_prefix */
        } else if (s->profile == ECHO_PROFILE_NUMERIC) {
            uint8_t l = (uint8_t)(lanes - 1);
            echo_buf_append(out, &l, 1);
            echo_buf_append(out, comp, clen ? clen - 1 : 0);
        } else {
            echo_buf_append(out, comp, clen);
        }''',
'''        if (s->profile == ECHO_PROFILE_NUMERIC) {
            uint8_t l = (uint8_t)(lanes - 1);
            echo_buf_append(out, &l, 1);
        }
        echo_buf_append(out, comp, clen);''')

# 5. decode_body takes frame_len and uses it for walk_batch
rep('''static EchoStatus decode_body(EchoSessionDecoder *s, const uint8_t *buf,
                              const SessionHeader *h, EchoBuf *out,
                              uint16_t *streams, size_t max_streams,
                              size_t *ndecoded) {''',
'''static EchoStatus decode_body(EchoSessionDecoder *s, const uint8_t *buf,
                              size_t frame_len, const SessionHeader *h,
                              EchoBuf *out, uint16_t *streams,
                              size_t max_streams, size_t *ndecoded) {''')
rep('''        EchoStatus st = walk_batch(buf, (size_t)(pos + (size_t)h->plain_len + 16384),
                                   (SessionHeader *)h, 1, &plain_all, streams,
                                   max_streams, &p, s);''',
'''        EchoStatus st = walk_batch(buf, frame_len, (SessionHeader *)h, 1,
                                   &plain_all, streams, max_streams, &p, s);''')
rep('''        nmsg = (size_t)h->count;
    } else {''',
'''        nmsg = (size_t)h->count;
        if (p + trailer_len(h->flags) > frame_len) {
            echo_buf_free(&plain_all); return ECHO_ERR_TRUNCATED;
        }
    } else {''')
rep('''        } else if (h->profile == ECHO_PROFILE_NUMERIC) {
            plain = echo_decode_numeric(buf + pos + 1, (size_t)h->clen - 1, &olen,
                                         (size_t)h->plain_len, h->lanes);
        } else {''',
'''        } else if (h->profile == ECHO_PROFILE_NUMERIC) {
            plain = echo_decode_numeric(buf + pos, (size_t)h->clen, &olen,
                                         (size_t)h->plain_len, h->lanes);
        } else {''')

# 6. call sites of decode_body
rep('''            st = decode_body(s, frame, &dh, out, streams, max_streams, &n);''',
'''            st = decode_body(s, frame, len, &dh, out, streams, max_streams, &n);''')
rep('''    st = decode_body(s, frame, &h, out, streams, max_streams, &n);''',
'''    st = decode_body(s, frame, len, &h, out, streams, max_streams, &n);''')
rep('''    EchoStatus st = decode_body(s, p->frame, &h, out, stream, stream ? 1 : 0, &n);''',
'''    EchoStatus st = decode_body(s, p->frame, p->len, &h, out, stream,
                                 stream ? 1 : 0, &n);''')

# 7. varint bounds guards in parse_header
rep('''        uint64_t z; size_t u;
        if (get_varint(buf + pos, len - pos, &z, &u)) return ECHO_ERR_TRUNCATED;''',
'''        uint64_t z; size_t u;
        if (pos > len || get_varint(buf + pos, len - pos, &z, &u)) return ECHO_ERR_TRUNCATED;''')
rep('''        uint64_t v; size_t u;
        if (get_varint(buf + pos, len - pos, &v, &u)) return ECHO_ERR_TRUNCATED;
        if (v > 0xFFFF) return ECHO_ERR_RANGE;''',
'''        uint64_t v; size_t u;
        if (pos > len || get_varint(buf + pos, len - pos, &v, &u)) return ECHO_ERR_TRUNCATED;
        if (v > 0xFFFF) return ECHO_ERR_RANGE;''')
rep('''    uint64_t v; size_t u;
    if (get_varint(buf + pos, len - pos, &v, &u)) return ECHO_ERR_TRUNCATED;
    h->plain_len = v >> 1;''',
'''    uint64_t v; size_t u;
    if (pos > len || get_varint(buf + pos, len - pos, &v, &u)) return ECHO_ERR_TRUNCATED;
    h->plain_len = v >> 1;''')
rep('''        if (get_varint(buf + pos, len - pos, &h->clen, &u)) return ECHO_ERR_TRUNCATED;''',
'''        if (pos > len || get_varint(buf + pos, len - pos, &h->clen, &u)) return ECHO_ERR_TRUNCATED;''')
rep('''        if (get_varint(buf + pos, len - pos, &h->count, &u)) return ECHO_ERR_TRUNCATED;''',
'''        if (pos > len || get_varint(buf + pos, len - pos, &h->count, &u)) return ECHO_ERR_TRUNCATED;''')

open(p, 'w').write(s)
print('fixes applied', len(s))
