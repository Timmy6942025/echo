#include "proto.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

int main(void) {
    echo_init_tables();
    FILE *f = fopen("corpus/tiny_iot.bin", "rb");
    if (!f) return 1;
    fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *buf = malloc(sz); fread(buf, 1, sz, f); fclose(f);
    size_t pos = 0;
    enum { N = 64 };
    uint8_t *m[N]; size_t ml[N];
    for (int i = 0; i < N; i++) {
        uint32_t n = buf[pos] | (buf[pos+1]<<8) | (buf[pos+2]<<16) | ((uint32_t)buf[pos+3]<<24);
        pos += 4; m[i] = buf+pos; ml[i] = n; pos += n;
    }
    EchoPredictor e; echo_predictor_init(&e);
    uint8_t *pay[N]; size_t cl[N];
    for (int i = 0; i < N; i++) {
        size_t ol; pay[i] = echo_encode(m[i], ml[i], &ol, &e); cl[i] = ol;
    }
    EchoBuf w; echo_buf_init(&w);
    const uint8_t *pv[N]; size_t pc[N], pp[N];
    for (int i = 0; i < N; i++) { pv[i]=pay[i]; pc[i]=cl[i]; pp[i]=ml[i]; }
    EchoStatus s = echo_lite_batch_frame(pv, pc, pp, N, 0, 0, &w);
    printf("frame st=%d len=%zu hdr=%02x\n", s, w.len, w.data[0]);
    printf("first 24:"); for (int i=0;i<24;i++) printf(" %02x", w.data[i]); printf("\n");
    const uint8_t *q[N]; size_t qc[N], qp[N], k=0, used=0;
    s = echo_lite_batch_unframe(w.data, w.len, q, qc, qp, &k, &used);
    printf("unframe st=%d k=%zu used=%zu\n", s, k, used);
    printf("first lens:"); for (int i=0;i<8;i++) printf(" %zu/%zu",qp[i],qc[i]); printf("\n");
    return 0;
}
