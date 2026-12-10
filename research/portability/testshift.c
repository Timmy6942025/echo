/* Standalone check for portable_shift.h; not part of Echo. */
#include <stdint.h>
#include <stdio.h>
#include "portable_shift.h"

int main(void) {
    int64_t vals[] = {0, 1, -1, 65535, -65535, INT64_MIN, INT64_MAX,
                      -32769, 32767};
    for (unsigned n = 1; n <= 62; n++) {
        for (unsigned i = 0; i < sizeof(vals) / sizeof(vals[0]); i++) {
            int64_t v = vals[i];
            int64_t a = v >> n;              /* GCC arithmetic shift */
            int64_t b = portable_ashr64(v, n);
            if (a != b) {
                printf("MISMATCH v=%lld n=%u a=%lld b=%lld\n",
                       (long long)v, n, (long long)a, (long long)b);
                return 1;
            }
        }
    }
    puts("portable_ashr64 matches GCC arithmetic shift on all test values");
    return 0;
}
