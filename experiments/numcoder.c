/* Experimental: byte-level delta coder for smooth numeric telemetry.
 * Standalone proof-of-concept; not integrated into Echo core yet.
 */
#include "echo.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    uint32_t cnt_minus, cnt_plus, cnt_other;
    uint16_t prev;
} NumState;

static void ns_init(NumState *s) {
    s->cnt_minus = 1; s->cnt_plus = 1; s->cnt_other = 1; s->prev = 0;
}

static uint16_t prob16(uint32_t a, uint32_t b) {
    uint64_t t = (uint64_t)a + b;
    if (!t) return 32768;
    uint64_t v = ((uint64_t)a * 65536u) / t;
    if (v < 1) v = 1;
    if (v > 65535) v = 65535;
    return (uint16_t)v;
}

static uint8_t *enc(const uint8_t *in, size_t inlen, size_t *outlen) {
    EchoEncoder e; echo_enc_init(&e);
    NumState s; ns_init(&s);
    for (size_t i = 0; i + 1 < inlen; i += 2) {
        uint16_t v = (uint16_t)(in[i] | ((uint16_t)in[i+1] << 8));
        int d = (int)(int16_t)(v - s.prev);
        int other = (d != 1 && d != -1);
        /* bit 1: is-other; p1 = P(other) */
        echo_enc_bit(&e, prob16(s.cnt_other, s.cnt_minus + s.cnt_plus), other);
        if (other) {
            uint32_t raw = (uint32_t)v;
            for (int b = 15; b >= 0; b--) echo_enc_bit(&e, 32768, (int)((raw >> b) & 1));
            s.cnt_other++;
        } else {
            echo_enc_bit(&e, prob16(s.cnt_plus, s.cnt_minus), d == 1);
            if (d == 1) s.cnt_plus++; else s.cnt_minus++;
        }
        s.prev = v;
    }
    echo_enc_flush(&e);
    *outlen = e.bw.len;
    uint8_t *out = e.bw.data; e.bw.data = NULL; echo_enc_free(&e);
    return out;
}

static uint8_t *dec(const uint8_t *in, size_t inlen, size_t *outlen, size_t expected) {
    EchoDecoder d; echo_dec_init(&d, in, inlen);
    NumState s; ns_init(&s);
    uint8_t *out = malloc(expected ? expected : 1);
    size_t o = 0;
    while (o + 1 < expected) {
        int other = echo_dec_bit(&d, prob16(s.cnt_other, s.cnt_minus + s.cnt_plus));
        uint16_t v;
        if (other) {
            uint32_t raw = 0;
            for (int b = 15; b >= 0; b--) raw = (raw << 1) | (uint32_t)echo_dec_bit(&d, 32768);
            v = (uint16_t)raw;
            s.cnt_other++;
        } else {
            int plus = echo_dec_bit(&d, prob16(s.cnt_plus, s.cnt_minus));
            v = (uint16_t)(s.prev + (plus ? 1 : -1));
            if (plus) s.cnt_plus++; else s.cnt_minus++;
        }
        out[o++] = (uint8_t)v;
        out[o++] = (uint8_t)(v >> 8);
        s.prev = v;
    }
    *outlen = o;
    echo_dec_free(&d);
    return out;
}

int main(int argc, char **argv) {
    echo_init_tables();
    if (argc < 4) { printf("numenc <in> <out> | numdec <in> <out> <expected>\n"); return 1; }
    if (!strcmp(argv[1], "numenc")) {
        FILE *f = fopen(argv[2], "rb"); fseek(f, 0, SEEK_END);
        long n = ftell(f); fseek(f, 0, SEEK_SET);
        uint8_t *buf = malloc(n ? n : 1);
        if (fread(buf, 1, n, f) != (size_t)n) return 1;
        fclose(f);
        size_t ol; uint8_t *out = enc(buf, n, &ol);
        f = fopen(argv[3], "wb"); fwrite(out, 1, ol, f); fclose(f);
        printf("numenc: %ld -> %zu\n", n, ol);
        return 0;
    }
    if (!strcmp(argv[1], "numdec")) {
        FILE *f = fopen(argv[2], "rb"); fseek(f, 0, SEEK_END);
        long n = ftell(f); fseek(f, 0, SEEK_SET);
        uint8_t *buf = malloc(n ? n : 1);
        if (fread(buf, 1, n, f) != (size_t)n) return 1;
        fclose(f);
        size_t ol; uint8_t *out = dec(buf, n, &ol, (size_t)strtoul(argv[4], NULL, 10));
        f = fopen(argv[3], "wb"); fwrite(out, 1, ol, f); fclose(f);
        printf("numdec: %ld -> %zu\n", n, ol);
        return 0;
    }
    return 1;
}
