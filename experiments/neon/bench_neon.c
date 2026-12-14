/* bench_neon.c - microbenchmarks of NEON-vectorisable Echo kernels.
 * All work is accumulated in a volatile sink so nothing is dead-code removed. */
#define _POSIX_C_SOURCE 200809L
#include "echo.h"
#include <arm_neon.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static double now(void) {
    struct timespec ts; clock_gettime(CLOCK_MONOTONIC_RAW, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}
static volatile uint64_t sink;
static uint64_t rng = 0x123456789abcdefULL;
static uint64_t rnd(void) { rng ^= rng<<13; rng ^= rng>>7; rng ^= rng<<17; return rng; }
#define REPS 7

/* ---------- 1. mixer dot product: 18 int32 weights x 18 int16 st ---------- */
#define NM 18
static int32_t w[NM]; static int16_t stv[NM];
static int64_t dot_scalar(void) {
    int64_t acc = (int64_t)w[NM - 1] * 256;
    for (int k = 0; k < NM; k++) acc += (int64_t)w[k] * stv[k];
    return acc >> 16;
}
static int64_t dot_neon(void) {
    int64x2_t sum = vmovq_n_s64(0);
    for (int k = 0; k < 16; k += 4) {
        int32x4_t wv = vld1q_s32(w + k);
        int32x4_t sv = vmovl_s16(vld1_s16(stv + k));
        int32x2_t wl = vget_low_s32(wv), wh = vget_high_s32(wv);
        int32x2_t sl = vget_low_s32(sv), sh = vget_high_s32(sv);
        sum = vaddq_s64(sum, vmull_s32(wl, sl));
        sum = vaddq_s64(sum, vmull_s32(wh, sh));
    }
    int64_t t = vgetq_lane_s64(sum, 0) + vgetq_lane_s64(sum, 1);
    t += (int64_t)w[16] * stv[16] + (int64_t)w[17] * stv[17];
    t += (int64_t)w[NM - 1] * 256;
    return t >> 16;
}

/* ---------- 2. mixer weight update: 16 int32 weights ---------- */
static int32_t wu[16];
static void wu_scalar(int32_t err, const int16_t *s) {
    for (int k = 0; k < 16; k++) {
        int64_t d = ((int64_t)err * s[k]) >> 11;
        int32_t v = wu[k] + (int32_t)d;
        if (v > 1048576) v = 1048576;
        if (v < -1048576) v = -1048576;
        wu[k] = v;
    }
}
static void wu_neon(int32_t err, const int16_t *s) {
    int32x4_t e = vmovq_n_s32(err), hi = vmovq_n_s32(1048576), lo = vmovq_n_s32(-1048576);
    int32x4_t shift = vmovq_n_s32(-11);
    for (int k = 0; k < 16; k += 4) {
        int32x4_t wv = vld1q_s32(wu + k);
        int32x4_t sv = vmovl_s16(vld1_s16(s + k));
        int32x4_t d = vshlq_s32(vmulq_s32(e, sv), shift);
        wv = vaddq_s32(wv, d);
        wv = vminq_s32(vmaxq_s32(wv, lo), hi);
        vst1q_s32(wu + k, wv);
    }
}

/* ---------- 3. entry-model update across 16 models (transposed) ---------- */
/* p[j*16+m], n[j*16+m]: all 16 models for one bit position in one 32-B line. */
static uint16_t ep[16 * 16];
static uint8_t en[16 * 16];
static uint16_t rate_lut16[16];
static uint8_t rt_lo[16], rt_hi[16];
static int32_t entry_scalar(int j, int x) {
    int32_t target = x ? 4095 : 0, acc = 0;
    for (int m = 0; m < 16; m++) {
        uint32_t n = en[j*16+m];
        int32_t pv = ep[j*16+m];
        pv += ((target - pv) * (int32_t)rate_lut16[n & 15]) >> 16;
        if (pv < 0) pv = 0;
        if (pv > 4095) pv = 4095;
        ep[j*16+m] = (uint16_t)pv;
        if (n < 12) en[j*16+m] = (uint8_t)(n+1);
        acc += pv;
    }
    return acc;
}
static int32_t entry_neon(int j, int x) {
    uint16_t *p = ep + j*16; uint8_t *n = en + j*16;
    uint8x16_t nv = vld1q_u8(n);
    /* gather 16 16-bit rate values via two 8-bit TBL lookups, then
     * de-interleave the low/high byte streams into 8 lanes each. */
    uint8x16_t lo_bytes = vqtbl1q_u8(vld1q_u8(rt_lo), nv);
    uint8x16_t hi_bytes = vqtbl1q_u8(vld1q_u8(rt_hi), nv);
    uint16x8_t rates_lo8 = vreinterpretq_u16_u8(vzip1q_u8(lo_bytes, hi_bytes));
    uint16x8_t rates_hi8 = vreinterpretq_u16_u8(vzip2q_u8(lo_bytes, hi_bytes));
    int32x4_t r0 = vreinterpretq_s32_u32(vmovl_u16(vget_low_u16(rates_lo8)));
    int32x4_t r1 = vreinterpretq_s32_u32(vmovl_u16(vget_high_u16(rates_lo8)));
    int32x4_t r2 = vreinterpretq_s32_u32(vmovl_u16(vget_low_u16(rates_hi8)));
    int32x4_t r3 = vreinterpretq_s32_u32(vmovl_u16(vget_high_u16(rates_hi8)));
    int32x4_t tgt = vmovq_n_s32(x ? 4095 : 0);
    int32x4_t z = vmovq_n_s32(0), maxv = vmovq_n_s32(4095);
    int32x4_t accv = z;
    uint16x8_t pv0 = vld1q_u16(p), pv1 = vld1q_u16(p + 8);
    int32x4_t p0 = vreinterpretq_s32_u32(vmovl_u16(vget_low_u16(pv0)));
    int32x4_t p1 = vreinterpretq_s32_u32(vmovl_u16(vget_high_u16(pv0)));
    int32x4_t p2 = vreinterpretq_s32_u32(vmovl_u16(vget_low_u16(pv1)));
    int32x4_t p3 = vreinterpretq_s32_u32(vmovl_u16(vget_high_u16(pv1)));
    int32x4_t d0 = vshrq_n_s32(vmulq_s32(vsubq_s32(tgt,p0),r0),16);
    int32x4_t d1 = vshrq_n_s32(vmulq_s32(vsubq_s32(tgt,p1),r1),16);
    int32x4_t d2 = vshrq_n_s32(vmulq_s32(vsubq_s32(tgt,p2),r2),16);
    int32x4_t d3 = vshrq_n_s32(vmulq_s32(vsubq_s32(tgt,p3),r3),16);
    p0 = vminq_s32(vmaxq_s32(vaddq_s32(p0,d0),z),maxv);
    p1 = vminq_s32(vmaxq_s32(vaddq_s32(p1,d1),z),maxv);
    p2 = vminq_s32(vmaxq_s32(vaddq_s32(p2,d2),z),maxv);
    p3 = vminq_s32(vmaxq_s32(vaddq_s32(p3,d3),z),maxv);
    vst1q_u16(p, vcombine_u16(vqmovun_s32(p0),vqmovun_s32(p1)));
    vst1q_u16(p+8, vcombine_u16(vqmovun_s32(p2),vqmovun_s32(p3)));
    accv = vaddq_s32(accv, vaddq_s32(vaddq_s32(p0,p1),vaddq_s32(p2,p3)));
    /* Count: 0..12, increment with NEON. */
    uint8x16_t lt = vcltq_u8(nv, vdupq_n_u8(12));
    vst1q_u8(n, vaddq_u8(nv, vandq_u8(lt, vdupq_n_u8(1))));
    return vgetq_lane_s32(accv,0)+vgetq_lane_s32(accv,1)+
           vgetq_lane_s32(accv,2)+vgetq_lane_s32(accv,3);
}

/* ---------- 4. hashing: four 64-bit multiplies vs NEON 32-bit hash ---------- */
static uint64_t scalar_hash4(uint64_t k0, uint64_t k1, uint64_t k2, uint64_t k3) {
    uint64_t k[4] = {k0,k1,k2,k3}, r = 0;
    for (int i=0;i<4;i++) { k[i] *= 0x9E3779B97F4A7C15ULL; k[i] ^= k[i] >> 29; r ^= k[i]; }
    return r;
}
static uint64_t neon_hash4(uint32_t k0, uint32_t k1, uint32_t k2, uint32_t k3) {
    uint32x4_t k = {k0,k1,k2,k3};
    uint32x4_t c = {0x9E3779B9u,0x85EBCA6Bu,0xC2B2AE35u,0x27D4EB2Fu};
    uint64x2_t lo = vmull_u32(vget_low_u32(k), vget_low_u32(c));
    uint64x2_t hi = vmull_u32(vget_high_u32(k), vget_high_u32(c));
    uint32x4_t h = vcombine_u32(vshrn_n_u64(lo,32), vshrn_n_u64(hi,32));
    h = veorq_u32(h, vshrq_n_u32(h,15));
    return vgetq_lane_u32(h,0)^vgetq_lane_u32(h,1)^vgetq_lane_u32(h,2)^vgetq_lane_u32(h,3);
}

/* ---------- 5. prefix sums of 8 uint16 frequencies ---------- */
static uint16_t pref8[8];
static uint32_t prefix_scalar(void) { uint32_t s=0; for(int i=0;i<8;i++) s+=pref8[i]; return s; }
static uint32_t prefix_neon(void) {
    uint16x8_t v = vld1q_u16(pref8);
    uint16x8_t p = vaddq_u16(v, vextq_u16(v,v,1));
    p = vaddq_u16(p, vextq_u16(p,p,2));
    p = vaddq_u16(p, vextq_u16(p,p,4));
    return vgetq_lane_u16(p,7);
}

#define BENCH(name, fn, N) do { \
    double best = 1e30; \
    for (int r = 0; r < REPS; r++) { \
        double t0 = now(); \
        for (uint64_t i = 0; i < (uint64_t)(N); i++) sink += (uint64_t)(fn); \
        double dt = now()-t0; if (dt < best) best = dt; \
    } \
    printf("%-38s %8.4f s  %10.2f Mops/s\n", name, best, (double)(N)/best/1e6); \
} while (0)

int main(void) {
    echo_init_tables();
    for (int i=0;i<NM;i++) { w[i]=(int32_t)(rnd()%2000001)-1000000; stv[i]=(int16_t)(rnd()%8192)-4096; }
    for (int i=0;i<256;i++) { ep[i]=(uint16_t)(rnd()&4095); en[i]=(uint8_t)(rnd()%13); }
    for (int i=0;i<16;i++) { rate_lut16[i]=(uint16_t)(echo_rate_lut[i]); rt_lo[i]=(uint8_t)(rate_lut16[i]&255); rt_hi[i]=(uint8_t)(rate_lut16[i]>>8); }
    for (int i=0;i<16;i++) wu[i]=(int32_t)(rnd()%2000001)-1000000;
    for (int i=0;i<8;i++) pref8[i]=(uint16_t)(rnd()&1023);

    uint32_t k0=(uint32_t)rnd(),k1=(uint32_t)rnd(),k2=(uint32_t)rnd(),k3=(uint32_t)rnd();
    uint64_t h0=(uint64_t)rnd(),h1=(uint64_t)rnd(),h2=(uint64_t)rnd(),h3=(uint64_t)rnd();

    /* Cross-check the vector kernels against scalar reference first. */
    int64_t ds=0,dn=0; for(int i=0;i<100;i++){ ds+=dot_scalar(); dn+=dot_neon(); }
    printf("dot cross-check scalar=%lld neon=%lld %s\n",(long long)ds,(long long)dn,ds==dn?"OK":"MISMATCH");
    int32_t es=0, ens=0;
    for(int j=0;j<8;j++) for(int x=0;x<2;x++){
        /* restore input before each trial */
        for(int i=0;i<256;i++){ ep[i]=(uint16_t)(rnd()&4095); en[i]=(uint8_t)(rnd()%13); }
        uint16_t cp[256]; uint8_t cn[256]; memcpy(cp,ep,sizeof cp); memcpy(cn,en,sizeof cn);
        es+=entry_scalar(j,x); memcpy(ep,cp,sizeof ep); memcpy(en,cn,sizeof en);
        ens+=entry_neon(j,x);
    }
    printf("entry cross-check scalar=%d neon=%d %s\n",es,ens,es==ens?"OK":"MISMATCH");
    if (es != ens) {
        for (int i=0;i<256;i++){ ep[i]=(uint16_t)(rnd()&4095); en[i]=(uint8_t)(rnd()%13); }
        uint16_t cp[256]; uint8_t cn[256]; memcpy(cp,ep,sizeof cp); memcpy(cn,en,sizeof cn);
        entry_scalar(3,1);
        uint16_t sp[256]; uint8_t sn[256]; memcpy(sp,ep,sizeof sp); memcpy(sn,en,sizeof sn);
        memcpy(ep,cp,sizeof ep); memcpy(en,cn,sizeof en);
        entry_neon(3,1);
        for (int i=0;i<256;i++) if (sp[i]!=ep[i] || sn[i]!=en[i]) {
            printf("first entry mismatch i=%d orig p=%u n=%u scalar p=%u neon p=%u rate=%u\n",
                   i, cp[i],cn[i],sp[i],ep[i], rate_lut16[cn[i]&15]); break;
        }
    }

    const uint64_t N = 10000000;
    BENCH("mixer dot x18 scalar", dot_scalar(), N);
    BENCH("mixer dot x18 NEON", dot_neon(), N);
    BENCH("mixer weight update x16 scalar", (wu_scalar(1234,stv), wu[0]), N);
    BENCH("mixer weight update x16 NEON", (wu_neon(1234,stv), wu[0]), N);
    BENCH("entry update x16 scalar", entry_scalar(3,1), N);
    BENCH("entry update x16 NEON", entry_neon(3,1), N);
    BENCH("hash x4 scalar (64-bit mul)", scalar_hash4(h0,h1,h2,h3), N);
    BENCH("hash x4 NEON (32-bit mul)", neon_hash4(k0,k1,k2,k3), N);
    BENCH("prefix sum x8 scalar", prefix_scalar(), N);
    BENCH("prefix sum x8 NEON", prefix_neon(), N);
    (void)sink;
    return 0;
}
