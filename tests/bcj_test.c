/* BCJ self-test: encode->decode must reproduce the input for every
 * filter, including adversarial opcode runs, and detection must only
 * fire on PE/ELF images.  Lab-only test (not part of the repo). */
#include "../src/bcj.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails;
static unsigned rng = 12345;
static unsigned rnd(void) { rng = rng * 1103515245u + 12345u; return rng >> 16; }

static void roundtrip(int filter, const uint8_t *in, size_t n, const char *tag)
{
    uint8_t *a = malloc(n ? n : 1), *b = malloc(n ? n : 1);
    memcpy(a, in, n);
    bcj_encode(filter, a, n);
    memcpy(b, a, n);
    bcj_decode(filter, b, n);
    if (memcmp(in, b, n) != 0) {
        printf("FAIL filter=%d n=%zu %s\n", filter, n, tag);
        fails++;
    }
    free(a); free(b);
}

int main(void)
{
    /* Adversarial x86 patterns from the xz filter notes plus opcode runs. */
    static const uint8_t x86pat[] = {
        0xE8,0x55,0xE8,0x55,0xAA,0x55,0x00,
        0xE8,0xE8,0x55,0xE8,0x55,0xE8,0x55,0xFF,0x55,0x00,
        0xE9,0x00,0x00,0x00,0x00, 0xE8,0xFF,0xFF,0xFF,0xFF,
        0xE8,0xFF,0xFF,0xFF,0x00, 0x90,0x90,0xE9,0x01,0x02,0x03,0x00
    };
    uint8_t buf[512];
    for (int f = BCJ_FILTER_X86; f <= BCJ_FILTER_MAX; f++) {
        roundtrip(f, x86pat, sizeof(x86pat), "pattern");
        for (size_t n = 0; n <= 64; n++) roundtrip(f, x86pat, n, "prefix");
        for (int t = 0; t < 300; t++) {
            size_t n = rnd() % sizeof(buf);
            for (size_t i = 0; i < n; i++) {
                unsigned r = rnd();
                buf[i] = (r & 3) == 0 ? (uint8_t)(0xE8 + (r & 1)) : (uint8_t)r;
            }
            roundtrip(f, buf, n, "random");
        }
        /* all-E8 worst case */
        memset(buf, 0xE8, sizeof(buf));
        roundtrip(f, buf, sizeof(buf), "all-E8");
        memset(buf, 0xE9, 37);
        roundtrip(f, buf, 37, "all-E9");
    }

    /* SPARC CALL patterns: 0x40/0x7F words with in-range displacements. */
    {
        uint8_t sp[256];
        for (size_t i = 0; i < sizeof(sp); i += 4) {
            uint32_t w = 0x40000000u | (uint32_t)((i / 4) & 0x3FFFFF);
            if ((i / 4) & 1) w = 0x7FFFFFFFu - (uint32_t)((i / 4) & 0x3FFFFF);
            sp[i] = (uint8_t)(w >> 24); sp[i + 1] = (uint8_t)(w >> 16);
            sp[i + 2] = (uint8_t)(w >> 8); sp[i + 3] = (uint8_t)w;
        }
        roundtrip(BCJ_FILTER_SPARC, sp, sizeof(sp), "sparc calls");
        for (size_t n = 0; n <= sizeof(sp); n++)
            roundtrip(BCJ_FILTER_SPARC, sp, n, "sparc prefix");
    }

    /* Synthetic SPARC ELF32 with one executable section: the filter must
     * only touch the code section and roundtrip exactly. */
    {
        uint8_t elf[224];
        memset(elf, 0, sizeof(elf));
        elf[0] = 0x7F; elf[1] = 'E'; elf[2] = 'L'; elf[3] = 'F';
        elf[4] = 1; elf[5] = 2; elf[6] = 1;
        elf[18] = 0; elf[19] = 2;          /* EM_SPARC */
        elf[32] = 0; elf[33] = 0; elf[34] = 0; elf[35] = 64; /* e_shoff */
        elf[46] = 0; elf[47] = 40;         /* e_shentsize */
        elf[48] = 0; elf[49] = 2;          /* e_shnum */
        /* section 1 at offset 104: PROGBITS, SHF_ALLOC|SHF_EXECINSTR */
        elf[104 + 4] = 0; elf[104 + 5] = 0; elf[104 + 6] = 0; elf[104 + 7] = 1;
        elf[104 + 8] = 0; elf[104 + 9] = 0; elf[104 + 10] = 0; elf[104 + 11] = 6;
        elf[104 + 16] = 0; elf[104 + 17] = 0; elf[104 + 18] = 0; elf[104 + 19] = 160;
        elf[104 + 20] = 0; elf[104 + 21] = 0; elf[104 + 22] = 0; elf[104 + 23] = 64;
        for (size_t i = 0; i < 64; i += 4) {
            uint32_t w = 0x40000000u | (uint32_t)((i / 4) * 3);
            elf[160 + i] = (uint8_t)(w >> 24);
            elf[160 + i + 1] = (uint8_t)(w >> 16);
            elf[160 + i + 2] = (uint8_t)(w >> 8);
            elf[160 + i + 3] = (uint8_t)w;
        }
        uint8_t copy[224];
        memcpy(copy, elf, sizeof(elf));
        bcj_encode(BCJ_FILTER_SPARC, copy, sizeof(copy));
        if (memcmp(copy, elf, 160) != 0) { puts("FAIL sparc elf header changed"); fails++; }
        bcj_decode(BCJ_FILTER_SPARC, copy, sizeof(copy));
        if (memcmp(copy, elf, sizeof(elf)) != 0) { puts("FAIL sparc elf roundtrip"); fails++; }
        if (bcj_detect_sparc(elf, sizeof(elf)) != BCJ_FILTER_SPARC) {
            puts("FAIL sparc detect"); fails++;
        }
        if (bcj_detect(elf, sizeof(elf)) != BCJ_FILTER_NONE) {
            puts("FAIL sparc leaked into bcj_detect"); fails++;
        }
    }

    /* Detection: synthetic ELF and PE headers. */
    uint8_t h[128];
    memset(h, 0, sizeof(h));
    h[0] = 0x7F; h[1] = 'E'; h[2] = 'L'; h[3] = 'F'; h[4] = 2; h[5] = 1;
    h[18] = 62; h[19] = 0;   /* x86-64 */
    if (bcj_detect(h, sizeof(h)) != BCJ_FILTER_X86) { puts("FAIL elf x86"); fails++; }
    h[18] = 183;            /* aarch64 */
    if (bcj_detect(h, sizeof(h)) != BCJ_FILTER_ARM64) { puts("FAIL elf arm64"); fails++; }
    h[18] = 40; h[24] = 1;   /* ARM, thumb entry bit */
    if (bcj_detect(h, sizeof(h)) != BCJ_FILTER_ARMT) { puts("FAIL elf armt"); fails++; }
    h[24] = 0;
    if (bcj_detect(h, sizeof(h)) != BCJ_FILTER_ARM) { puts("FAIL elf arm"); fails++; }

    memset(h, 0, sizeof(h));
    h[0] = 'M'; h[1] = 'Z'; h[0x3C] = 64;
    memcpy(h + 64, "PE\0\0", 4);
    h[68] = 0x64; h[69] = 0x86;   /* amd64 */
    if (bcj_detect(h, sizeof(h)) != BCJ_FILTER_X86) { puts("FAIL pe x86"); fails++; }
    h[68] = 0x64; h[69] = 0xAA;   /* arm64 */
    if (bcj_detect(h, sizeof(h)) != BCJ_FILTER_ARM64) { puts("FAIL pe arm64"); fails++; }

    const char *text = "this is not an executable, just some text with E8 bytes";
    if (bcj_detect((const uint8_t *)text, strlen(text)) != BCJ_FILTER_NONE) {
        puts("FAIL text detected"); fails++;
    }
    if (bcj_detect((const uint8_t *)"MZ", 2) != BCJ_FILTER_NONE) { puts("FAIL short MZ"); fails++; }

    /* a.out VAX: ZMAGIC header (0x10b), 1024-byte header page, text=256
     * with 32 PC-relative longword operands whose targets land in range. */
    uint8_t ao[1024 + 256];
    memset(ao, 0, sizeof(ao));
    ao[0] = 0x0b; ao[1] = 0x01;
    ao[4] = 0x00; ao[5] = 0x01;   /* a_text = 256 */
    for (int i = 0; i < 32; i++) {
        size_t off = 1024 + (size_t)i * 8;
        ao[off] = 0xEF;
        int32_t d = (int32_t)(1024 - (int64_t)(off + 1));
        ao[off + 1] = (uint8_t)d;
        ao[off + 2] = (uint8_t)(d >> 8);
        ao[off + 3] = (uint8_t)(d >> 16);
        ao[off + 4] = (uint8_t)(d >> 24);
    }
    if (bcj_detect(ao, sizeof(ao)) != BCJ_FILTER_VAX) {
        puts("FAIL aout vax"); fails++;
    }
    memset(ao + 1024, 0, 256);
    if (bcj_detect(ao, sizeof(ao)) != BCJ_FILTER_NONE) {
        puts("FAIL aout non-vax"); fails++;
    }

    printf(fails ? "bcj_test: %d FAILURES\n" : "bcj_test: all pass\n", fails);
    return fails != 0;
}
