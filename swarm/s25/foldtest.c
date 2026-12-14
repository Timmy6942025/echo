/* Verify a PMULL-based CRC32C fold against the hardware CRC instruction.
 *
 * fold(c, n) := CRC(zeros_n, c) == CRC(zeros_n,0) XOR effect(c) == effect(c)
 * because CRC(zeros,0)==0.  We test gf_mul(c,K_n) == fold(c,n).
 */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <arm_acle.h>
#include <arm_neon.h>

static const uint32_t POLY = 0x82F63B78u; /* reflected Castagnoli */

/* carry-less multiply of two 32-bit values, reduced mod POLY */
static inline uint32_t gf_mul(uint32_t a, uint32_t b) {
    uint64_t p = (uint64_t)vmull_p64((poly64_t)a, (poly64_t)b);
    uint32_t lo = (uint32_t)p;
    uint32_t hi = (uint32_t)(p >> 32);
    uint64_t q = (uint64_t)vmull_p64((poly64_t)hi, (poly64_t)POLY);
    return lo ^ (uint32_t)q ^ (uint32_t)(q >> 32);
}

/* reference: hardware CRC of n zero bytes starting from c */
static uint32_t fold_ref(uint32_t c, size_t n) {
    static uint8_t zeros[4096] = {0};
    while (n >= 8) { c = __crc32cd(c, 0); n -= 8; }
    while (n--) c = __crc32cb(c, 0);
    return c;
}

int main(void) {
    uint32_t K[16];
    K[0] = gf_mul(1, 1);            /* should be 1 (x^0) */
    printf("K0=1 expected 1 -> %08x\n", K[0]);
    /* K for x^(8n) with n a power of two, starting from n=1 byte:
       find K1 such that gf_mul(c,K1)==fold_ref(c,1) for all c.
       Since gf_mul(1,K)=K, K1 = fold_ref(1,1). */
    uint32_t K1 = fold_ref(1, 1);
    printf("K1 (x^8) = %08x\n", K1);
    K[1] = K1;
    for (int i = 2; i < 16; i++) K[i] = gf_mul(K[i-1], K[i-1]); /* x^(8*2^(i-1)) */

    uint32_t testc[] = {0, 1, 2, 0xffffffffu, 0x12345678u, 0xdeadbeefu, 0x82F63B78u};
    int fails = 0;
    for (unsigned ci = 0; ci < sizeof(testc)/sizeof(testc[0]); ci++) {
        uint32_t c = testc[ci];
        for (size_t n = 1; n <= 4096; n++) {
            /* compute fold(c,n) via gf_mul using binary decomposition of n */
            uint32_t f = 0; /* multiplicative identity: gf_mul(x,1)=x */
            uint32_t kk = K1;
            size_t nn = n;
            int bit = 0;
            while (nn) {
                if (nn & 1) f = gf_mul(f, kk);
                nn >>= 1;
                if (nn) kk = gf_mul(kk, kk);
                bit++;
            }
            uint32_t ref = fold_ref(c, n);
            if (f != ref) {
                if (fails < 12)
                    printf("MISMATCH c=%08x n=%zu got=%08x want=%08x\n", c, n, f, ref);
                fails++;
            }
        }
    }
    printf("fails=%d\n", fails);
    /* Also verify the affine identity itself with non-zero data */
    uint8_t buf[1024];
    for (int i = 0; i < 1024; i++) buf[i] = (uint8_t)(i*7+3);
    for (size_t n = 1; n <= 1024; n += 7) {
        uint32_t c0 = 0x12345678u;
        uint32_t a = 0, b = c0;
        for (size_t i = 0; i < n; i++) { a = __crc32cb(a, buf[i]); b = __crc32cb(b, buf[i]); }
        uint32_t want = a ^ fold_ref(c0, n);
        if (b != want) { printf("AFFINE FAIL n=%zu got=%08x want=%08x\n", n, b, want); fails++; }
    }
    printf("total fails=%d\n", fails);
    return fails != 0;
}
