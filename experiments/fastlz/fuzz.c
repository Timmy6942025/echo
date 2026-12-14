/* Deterministic fuzz/edge-case round-trip test. */
#include "fastlz.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint32_t rng = 0x12345678u;
static uint32_t rnd(void) { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng; }

int main(void) {
    const int cfgs[][9] = {
        {11,1,4,1,4,0,4,0,0},
        {11,4,5,2,8,4,8,2,0},
        {13,4,5,2,12,4,8,3,0},
        {15,2,4,1,4,32,4,0,0},
        {15,8,3,2,16,8,8,1,0},
    };
    size_t lens[] = {0,1,2,3,4,5,7,16,31,32,33,100,255,256,1000,4096,10000};
    int fails = 0, total = 0;
    uint8_t buf[10000], dec[10100], comp[20000];
    for (unsigned ci = 0; ci < sizeof(cfgs)/sizeof(cfgs[0]); ci++) {
        FLZParams p; FLZ_defaults(&p);
        p.hashBits=cfgs[ci][0]; p.candidates=cfgs[ci][1]; p.minMatch=cfgs[ci][2];
        p.lazy=cfgs[ci][3]; p.reps=cfgs[ci][4]; p.insLimit=cfgs[ci][5];
        p.hashBytes=cfgs[ci][6]; p.ofExact=cfgs[ci][7]; p.nearRep=cfgs[ci][8];
        for (unsigned li = 0; li < sizeof(lens)/sizeof(lens[0]); li++) {
            size_t n = lens[li];
            for (int mode = 0; mode < 4; mode++) {
                for (size_t i = 0; i < n; i++) {
                    if (mode == 0) buf[i] = (uint8_t)rnd();
                    else if (mode == 1) buf[i] = (uint8_t)('a' + (rnd() % 5));
                    else if (mode == 2) buf[i] = (uint8_t)(i & 3);
                    else buf[i] = 0x41;
                }
                size_t cs = FLZ_compress(buf, n, comp, sizeof(comp), &p);
                total++;
                if (!cs || cs > sizeof(comp)) { fprintf(stderr, "enc fail c=%u n=%zu\n", ci, n); fails++; continue; }
                size_t ds = FLZ_decompress(comp, cs, dec, sizeof(dec));
                if (ds != n || (n && memcmp(buf, dec, n))) {
                    fprintf(stderr, "FAIL cfg=%u n=%zu mode=%d ds=%zu err=%s\n", ci, n, mode, ds, FLZ_error());
                    fails++;
                }
            }
        }
    }
    printf("fuzz: %d cases, %d failures\n", total, fails);
    return fails ? 1 : 0;
}
