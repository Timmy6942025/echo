/* Self-test for the s49 variable-length header codec.
 * Includes cli.c with main renamed so the static codec functions are visible. */
#define main echo_cli_main
#include "cli.c"
#undef main

#include <stdio.h>

int main(void) {
    static const uint64_t lens[] = {
        0ULL, 1ULL, 127ULL, 128ULL, 16383ULL, 16384ULL,
        (1ULL << 21) - 1, 1ULL << 21, (1ULL << 22) - 1, 1ULL << 22,
        (1ULL << 28) - 1, 1ULL << 28,
        (1ULL << 57) - 1, 1ULL << 57, (1ULL << 58) - 1
    };
    size_t fails = 0, four = 0, total = 0;
    size_t maxhdr = 0;
    for (unsigned prof = 0; prof < 16; prof++) {
        for (unsigned lanes = 1; lanes <= 4; lanes++) {
            for (size_t i = 0; i < sizeof(lens) / sizeof(lens[0]); i++) {
                uint8_t buf[VHDR_MAX + 2] = {0};
                size_t n = put_vhdr(buf, lens[i], prof, lanes);
                uint64_t got_len = 0;
                unsigned got_prof = 99, got_lanes = 99;
                size_t m = get_vhdr(buf, n, &got_len, &got_prof, &got_lanes);
                total++;
                if (n == 4) four++;
                if (n > maxhdr) maxhdr = n;
                if (m != n || got_len != lens[i] || got_prof != prof || got_lanes != lanes) {
                    if (fails < 10)
                        fprintf(stderr, "FAIL prof=%u lanes=%u len=%llu n=%zu -> "
                                "m=%zu p=%u l=%u gotlen=%llu\n",
                                prof, lanes, (unsigned long long)lens[i], n,
                                m, got_prof, got_lanes, (unsigned long long)got_len);
                    fails++;
                }
            }
        }
    }
    /* Truncation / overflow rejection. */
    uint8_t bad1[1] = {0x80};
    uint8_t bad10[10];
    for (int i = 0; i < 10; i++) bad10[i] = 0x80;
    uint64_t l; unsigned p, ln;
    size_t r1 = get_vhdr(bad1, 1, &l, &p, &ln);
    size_t r2 = get_vhdr(bad10, 10, &l, &p, &ln);
    size_t r3 = get_vhdr(bad1, 0, &l, &p, &ln);
    printf("codec: cases=%zu combos=%zu four_byte=%zu max_header=%zu failures=%zu "
           "trunc1=%zu trunc10=%zu empty=%zu\n",
           total, total, four, maxhdr, fails, r1, r2, r3);
    if (fails || r1 || r2 || r3) return 1;
    /* Show exact wire bytes for a representative corpus-sized file. */
    uint8_t b[16];
    size_t n = put_vhdr(b, 400000ULL, ECHO_PROFILE_NUMERIC, 3);
    printf("sample: len=400000 prof=3 lanes=3 hdr=%zu bytes=", n);
    for (size_t i = 0; i < n; i++) printf("%02x", b[i]);
    printf("\n");
    return 0;
}
