/* Microbenchmark: cost of a full model reset (free+init) vs the experimental
 * in-place reset.  Compile once against src/ (no SOFT) and once against
 * src_imp/ with -DSOFT. */
#include "echo.h"
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#define N 200

int main(void) {
    echo_init_tables();
    EchoPredictor p;
    echo_predictor_init(&p);
    echo_predictor_set_profile(&p, ECHO_PROFILE_MAX);
    clock_t t0 = clock();
    for (int i = 0; i < N; i++) {
        echo_predictor_free(&p);
        echo_predictor_init(&p);
        echo_predictor_set_profile(&p, ECHO_PROFILE_MAX);
    }
    double full = (double)(clock() - t0) / CLOCKS_PER_SEC;
#ifdef SOFT
    t0 = clock();
    for (int i = 0; i < N; i++) echo_predictor_soft_reset(&p);
    double soft = (double)(clock() - t0) / CLOCKS_PER_SEC;
    printf("full_us=%.1f soft_us=%.1f speedup=%.2fx\n",
           full / N * 1e6, soft / N * 1e6, full / soft);
#else
    printf("full_us=%.1f\n", full / N * 1e6);
#endif
    echo_predictor_free(&p);
    return 0;
}
