#include "echo.h"
#include "fb.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void hwm(const char *tag) {
    FILE *f = fopen("/proc/self/status", "r");
    char line[256];
    printf("%-24s", tag);
    while (f && fgets(line, sizeof line, f))
        if (!strncmp(line, "VmHWM:", 6) || !strncmp(line, "VmRSS:", 6)) printf(" %s", line);
    printf("\n");
    if (f) fclose(f);
}

int main(void) {
    hwm("start");
    echo_init_tables(); hwm("after echo_init_tables");
    EchoPredictor p;
    echo_predictor_init(&p); hwm("after predictor_init");
    echo_predictor_free(&p); hwm("after predictor_free");
    static uint8_t out[4096];
    size_t dl;
    uint8_t tiny[1000]; memset(tiny, 0x61, sizeof tiny);
    fb_encode(tiny, sizeof tiny, out, &dl); hwm("after tiny fb_encode");
    return 0;
}
