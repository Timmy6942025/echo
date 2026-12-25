#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <inttypes.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "sdkconfig.h"
#include "esp_chip_info.h"
#include "esp_cpu.h"
#include "esp_heap_caps.h"
#include "esp_psram.h"
#include "esp_system.h"
#include "esp_timer.h"

#include "echo_profiles.h"
#include "zstd.h"

extern const uint8_t _binary_telemetry_txt_start[];
extern const uint8_t _binary_telemetry_txt_end[];
extern const uint8_t _binary_tele2_txt_start[];
extern const uint8_t _binary_tele2_txt_end[];
extern const uint8_t _binary_json_txt_start[];
extern const uint8_t _binary_json_txt_end[];

typedef struct {
    const char *name;
    const uint8_t *data;
    size_t len;
} Corpus;

typedef struct {
    int64_t us;
    uint64_t cycles;
} Timing;

static Timing timing_end(int64_t t0, uint32_t c0) {
    uint32_t c1 = esp_cpu_get_cycle_count();
    int64_t t1 = esp_timer_get_time();
    uint64_t cycles = (uint32_t)(c1 - c0);
    uint64_t exp = (uint64_t)(t1 - t0) * (uint64_t)CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ;
    while (exp > cycles + 0x80000000ULL) cycles += 0x100000000ULL;
    Timing r = { t1 - t0, cycles };
    return r;
}

static double mbps_from_cycles(size_t bytes, uint64_t cycles) {
    if (!cycles) return 0.0;
    return (double)bytes * (double)CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ / (double)cycles;
}

static double cyc_per_byte(size_t bytes, uint64_t cycles) {
    if (!bytes) return 0.0;
    return (double)cycles / (double)bytes;
}

static int parse_frame_header(const uint8_t *p, size_t len,
                              uint64_t *plen, uint64_t *clen) {
    size_t i = 0;
    int shift = 0;
    uint64_t v = 0;
    while (i < len && i < 10) {
        uint8_t b = p[i++];
        v |= (uint64_t)(b & 0x7F) << shift;
        if (!(b & 0x80)) break;
        shift += 7;
    }
    *plen = v;
    v = 0;
    shift = 0;
    while (i < len && i < 10) {
        uint8_t b = p[i++];
        v |= (uint64_t)(b & 0x7F) << shift;
        if (!(b & 0x80)) break;
        shift += 7;
    }
    *clen = v;
    return 0;
}

static void run_echo_profile(const EchoProfileApi *api, const Corpus *c) {
    printf("ECHO_START profile=%s corpus=%s\n", api->name, c->name);
    size_t psram_before = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
    size_t sram_before = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);

    EchoStreamEncoder *enc = heap_caps_calloc(1, sizeof(*enc), MALLOC_CAP_SPIRAM);
    if (!enc) {
        printf("ECHO_RESULT profile=%s corpus=%s ERROR=enc_alloc\n", api->name, c->name);
        return;
    }
    int64_t ti0 = esp_timer_get_time();
    api->stream_enc_init(enc, ECHO_PROFILE_COMPACT, 0);
    int64_t ti1 = esp_timer_get_time();
    size_t psram_after_init = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
    size_t sram_after_init = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);

    EchoBuf frame;
    api->buf_init(&frame);

    int64_t t0 = esp_timer_get_time();
    uint32_t c0 = esp_cpu_get_cycle_count();
    EchoStatus est = api->stream_encode(enc, c->data, c->len, &frame);
    Timing te = timing_end(t0, c0);

    size_t psram_after_enc = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
    uint64_t plen = 0, clen = 0;
    if (est == ECHO_OK && frame.len >= 2)
        parse_frame_header(frame.data, frame.len, &plen, &clen);

    api->stream_enc_free(enc);
    heap_caps_free(enc);
    size_t psram_after_enc_free = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);

    EchoStreamDecoder *dec = heap_caps_calloc(1, sizeof(*dec), MALLOC_CAP_SPIRAM);
    if (!dec) {
        printf("ECHO_RESULT profile=%s corpus=%s ERROR=dec_alloc\n", api->name, c->name);
        api->buf_free(&frame);
        return;
    }
    int64_t di0 = esp_timer_get_time();
    api->stream_dec_init(dec, ECHO_PROFILE_COMPACT);
    int64_t di1 = esp_timer_get_time();
    size_t psram_after_dec_init = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);

    EchoBuf plain;
    api->buf_init(&plain);
    size_t consumed = 0;
    int64_t d0 = esp_timer_get_time();
    uint32_t dc0 = esp_cpu_get_cycle_count();
    EchoStatus dst = api->stream_decode(dec, frame.data, frame.len, &plain, &consumed);
    Timing td = timing_end(d0, dc0);

    size_t psram_after_dec = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
    int pass = (est == ECHO_OK && dst == ECHO_OK && consumed == frame.len &&
                plain.len == c->len &&
                (c->len == 0 || memcmp(plain.data, c->data, c->len) == 0));

    api->stream_dec_free(dec);
    heap_caps_free(dec);
    api->buf_free(&plain);
    api->buf_free(&frame);
    size_t psram_final = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
    size_t sram_final = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);

    printf("ECHO_RESULT profile=%s corpus=%s raw=%zu frame=%zu payload=%" PRIu64
           " ratio=%.5f enc_us=%" PRId64 " enc_cycles=%" PRIu64
           " enc_MBps=%.3f enc_cyc_b=%.3f dec_us=%" PRId64 " dec_cycles=%" PRIu64
           " dec_MBps=%.3f dec_cyc_b=%.3f enc_init_us=%" PRId64
           " dec_init_us=%" PRId64 " psram_pred=%zu sram_pred=%zu"
           " psram_enc=%zu psram_dec=%zu psram_leak=%zu sram_leak=%zu"
           " roundtrip=%s\n",
           api->name, c->name, c->len, frame.len, clen,
           c->len ? (double)clen / (double)c->len : 0.0,
           te.us, te.cycles, mbps_from_cycles(c->len, te.cycles),
           cyc_per_byte(c->len, te.cycles),
           td.us, td.cycles, mbps_from_cycles(c->len, td.cycles),
           cyc_per_byte(c->len, td.cycles),
           ti1 - ti0, di1 - di0,
           psram_before - psram_after_init,
           sram_before - sram_after_init,
           psram_before - psram_after_enc,
           psram_before - psram_after_dec,
           psram_before > psram_final ? psram_before - psram_final : 0,
           sram_before > sram_final ? sram_before - sram_final : 0,
           pass ? "PASS" : "FAIL");
    (void)psram_after_enc_free;
    (void)psram_after_dec_init;
}

static int run_zstd_level(const Corpus *c, int level, int capped) {
    printf("ZSTD_START level=%d%s corpus=%s\n", level, capped ? "c" : "", c->name);
    size_t psram_before = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
    size_t cap = ZSTD_compressBound(c->len);
    uint8_t *comp = heap_caps_malloc(cap, MALLOC_CAP_SPIRAM);
    uint8_t *plain = heap_caps_malloc(c->len ? c->len : 1, MALLOC_CAP_SPIRAM);
    if (!comp || !plain) {
        printf("ZSTD_RESULT level=%d%s corpus=%s ERROR=buf_alloc\n",
               level, capped ? "c" : "", c->name);
        if (comp) heap_caps_free(comp);
        if (plain) heap_caps_free(plain);
        return 0;
    }

    ZSTD_CCtx *cctx = ZSTD_createCCtx();
    if (!cctx) {
        printf("ZSTD_RESULT level=%d%s corpus=%s ERROR=cctx_alloc\n",
               level, capped ? "c" : "", c->name);
        heap_caps_free(comp);
        heap_caps_free(plain);
        return 0;
    }
    size_t psram_after_cctx = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);

    int64_t t0 = esp_timer_get_time();
    uint32_t c0 = esp_cpu_get_cycle_count();
    size_t clen;
    if (!capped) {
        clen = ZSTD_compressCCtx(cctx, comp, cap, c->data, c->len, level);
    } else {
        ZSTD_CCtx_reset(cctx, ZSTD_reset_session_and_parameters);
        ZSTD_CCtx_setParameter(cctx, ZSTD_c_compressionLevel, level);
        ZSTD_CCtx_setParameter(cctx, ZSTD_c_windowLog, 19);
        ZSTD_CCtx_setParameter(cctx, ZSTD_c_chainLog, 18);
        ZSTD_CCtx_setParameter(cctx, ZSTD_c_hashLog, 18);
        clen = ZSTD_compress2(cctx, comp, cap, c->data, c->len);
    }
    Timing te = timing_end(t0, c0);
    size_t psram_after_comp = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);

    if (ZSTD_isError(clen)) {
        printf("ZSTD_RESULT level=%d%s corpus=%s raw=%zu FAILED err=%s\n",
               level, capped ? "c" : "", c->name, c->len,
               ZSTD_getErrorName(clen));
        ZSTD_freeCCtx(cctx);
        heap_caps_free(comp);
        heap_caps_free(plain);
        return 0;
    }

    ZSTD_DCtx *dctx = ZSTD_createDCtx();
    if (!dctx) {
        printf("ZSTD_RESULT level=%d%s corpus=%s ERROR=dctx_alloc\n",
               level, capped ? "c" : "", c->name);
        ZSTD_freeCCtx(cctx);
        heap_caps_free(comp);
        heap_caps_free(plain);
        return 0;
    }
    int64_t d0 = esp_timer_get_time();
    uint32_t dc0 = esp_cpu_get_cycle_count();
    size_t dlen = ZSTD_decompressDCtx(dctx, plain, c->len, comp, clen);
    Timing td = timing_end(d0, dc0);

    int pass = (!ZSTD_isError(dlen) && dlen == c->len &&
                (c->len == 0 || memcmp(plain, c->data, c->len) == 0));

    ZSTD_freeDCtx(dctx);
    ZSTD_freeCCtx(cctx);
    heap_caps_free(comp);
    heap_caps_free(plain);
    size_t psram_final = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);

    printf("ZSTD_RESULT level=%d%s corpus=%s raw=%zu comp=%zu ratio=%.5f"
           " enc_us=%" PRId64 " enc_cycles=%" PRIu64 " enc_MBps=%.3f"
           " enc_cyc_b=%.3f dec_us=%" PRId64 " dec_cycles=%" PRIu64
           " dec_MBps=%.3f dec_cyc_b=%.3f psram_ctx=%zu psram_work=%zu"
           " psram_leak=%zu roundtrip=%s\n",
           level, capped ? "c" : "", c->name, c->len, clen,
           c->len ? (double)clen / (double)c->len : 0.0,
           te.us, te.cycles, mbps_from_cycles(c->len, te.cycles),
           cyc_per_byte(c->len, te.cycles),
           td.us, td.cycles, mbps_from_cycles(c->len, td.cycles),
           cyc_per_byte(c->len, td.cycles),
           psram_before - psram_after_cctx,
           psram_after_cctx - psram_after_comp,
           psram_before > psram_final ? psram_before - psram_final : 0,
           pass ? "PASS" : "FAIL");
    return pass;
}

void app_main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    printf("ECHO_ESP32S3_BOOT\n");
    vTaskDelay(pdMS_TO_TICKS(3000));

    esp_chip_info_t chip;
    esp_chip_info(&chip);
    printf("ECHO_ESP32S3_INFO chip=ESP32-S3 cores=%d rev=%d.%d cpu_mhz=%d"
           " psram_bytes=%zu psram_total=%zu psram_free=%zu"
           " sram_total=%zu sram_free=%zu\n",
           chip.cores, chip.revision / 100, chip.revision % 100,
           CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ,
           esp_psram_get_size(),
           heap_caps_get_total_size(MALLOC_CAP_SPIRAM),
           heap_caps_get_free_size(MALLOC_CAP_SPIRAM),
           heap_caps_get_total_size(MALLOC_CAP_INTERNAL),
           heap_caps_get_free_size(MALLOC_CAP_INTERNAL));

    Corpus corpora[3];
    corpora[0].name = "telemetry.txt";
    corpora[0].data = _binary_telemetry_txt_start;
    corpora[0].len = (size_t)(_binary_telemetry_txt_end - _binary_telemetry_txt_start);
    corpora[1].name = "tele2.txt";
    corpora[1].data = _binary_tele2_txt_start;
    corpora[1].len = (size_t)(_binary_tele2_txt_end - _binary_tele2_txt_start);
    corpora[2].name = "json.txt";
    corpora[2].data = _binary_json_txt_start;
    corpora[2].len = (size_t)(_binary_json_txt_end - _binary_json_txt_start);

    int nprof = echo_profile_count();
    for (int p = 0; p < nprof; p++) {
        const EchoProfileApi *api = echo_profile_api(p);
        for (int i = 0; i < 3; i++) {
            run_echo_profile(api, &corpora[i]);
        }
    }

    for (int i = 0; i < 3; i++) {
        run_zstd_level(&corpora[i], 1, 0);
        run_zstd_level(&corpora[i], 3, 0);
        if (!run_zstd_level(&corpora[i], 19, 0))
            run_zstd_level(&corpora[i], 19, 1);
    }

    printf("ECHO_DONE\n");
}
