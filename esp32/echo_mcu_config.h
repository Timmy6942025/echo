/*
 * echo_mcu_config.h -- documented ESP32-S3 configuration for Echo.
 *
 * HOW TO USE
 * ----------
 * This header is both documentation and an optional single-include config.
 * The supplied build.sh/bench.sh pass the same values as explicit -D flags,
 * so you do NOT have to include this file to reproduce their measurements.
 * Every macro below is #ifndef-guarded: a -D flag always wins.
 *
 * TWO HARDWARE FACTS THAT DRIVE EVERY CHOICE HERE
 * ----------------------------------------------
 *  1. ESP32-S3 has 512 KiB internal SRAM and 8 MiB PSRAM on "Plus" modules.
 *     Echo's tables are random-access, so they belong in PSRAM, not flash.
 *  2. Echo's reference profile needs ~22.7 MiB of tables per predictor.
 *     It does not fit. There is no flag that makes 22.7 MiB fit in 8 MiB.
 *
 * IMPORTANT: in the upstream echo.h (as of this port) ECHO_MATCH_BITS and
 * ECHO_HIST_MAX are defined unconditionally. Passing -DECHO_MATCH_BITS=13
 * alone is SILENTLY OVERRIDDEN by that header. build.sh generates a guarded
 * copy of echo.h in esp32/build/<profile>/ ; a real firmware fork should
 * change those two lines in echo.h to #ifndef/#endif instead.
 *
 * MEMORY FORMULAS (bytes, per predictor/session)
 * ----------------------------------------------
 *   entry_big    = 6 * 2^ECHO_HIBITS     * 32   (EchoEntry: 16+8+4+4)
 *   entry_small  = 6 * 2^ECHO_HIBITS_HI  * 32
 *   match        = 5 * 2^ECHO_MATCH_BITS * 4
 *   flat         = (2^3 + 2^11 + 2^11 + 2^12 + 2^12) * 8   (fixed, 98,368)
 *   apm1         = (2048 >> ECHO_APM1_SHIFT) * 33 * 2
 *   apm2         = 64 * 33 * 2                             (fixed, 4,224)
 *   ind          = 65536                                   (fixed, 64 KiB)
 *   lut_ram      = 4096*2 + 4096*2 + 1024*2                 (18,432)
 *   mixer        = 32 * 18 * 4                              (2,304)
 *   hist         = up to ECHO_HIST_MAX (dynamic, grows by doubling)
 *   output buf   = up to one compressed message
 *
 * ECHO_DROP does NOT reduce any of the allocations above in the current
 * echo.c: init() calloc()s every table unconditionally. It only removes
 * models from predict()/update(), which saves CPU and costs ratio.
 */
#ifndef ECHO_MCU_CONFIG_H
#define ECHO_MCU_CONFIG_H

/* 0 = tiny, 1 = balanced (recommended), 2 = max, 3 = host reference. */
#ifndef ECHO_MCU_PROFILE
#define ECHO_MCU_PROFILE 1
#endif

#if ECHO_MCU_PROFILE == 0
/* TINY: ~0.78 MiB of tables. Fits one session comfortably; two are tight. */
#ifndef ECHO_HIBITS
#define ECHO_HIBITS 11          /* 6 * 2^11 * 32 = 393,216 B  */
#endif
#ifndef ECHO_HIBITS_HI
#define ECHO_HIBITS_HI 8        /* 6 * 2^8  * 32 =  49,152 B  */
#endif
#ifndef ECHO_MATCH_BITS
#define ECHO_MATCH_BITS 13      /* 5 * 2^13 * 4  = 163,840 B  */
#endif
#ifndef ECHO_MATCH_CANDS
#define ECHO_MATCH_CANDS 2      /* shorter candidate scan, ~linear saving */
#endif
#ifndef ECHO_MATCH_VMAX
#define ECHO_MATCH_VMAX 32      /* match-length bucket saturates at 31 */
#endif
#ifndef ECHO_APM1_SHIFT
#define ECHO_APM1_SHIFT 5       /* 2048 -> 64 APM contexts: 4,224 B */
#endif
#ifndef ECHO_HIST_MAX
#define ECHO_HIST_MAX (1u << 20) /* 1 MiB history cap, NOT the default 64 MiB */
#endif
#ifndef ECHO_DROP
#define ECHO_DROP ECHO_DROP_LITE /* 6 active models; big ratio loss, fast */
#endif

#elif ECHO_MCU_PROFILE == 1
/* BALANCED: ~1.66 MiB of tables. Recommended starting point for PSRAM. */
#ifndef ECHO_HIBITS
#define ECHO_HIBITS 12          /* 6 * 2^12 * 32 = 786,432 B  */
#endif
#ifndef ECHO_HIBITS_HI
#define ECHO_HIBITS_HI 9        /* 6 * 2^9  * 32 =  98,304 B  */
#endif
#ifndef ECHO_MATCH_BITS
#define ECHO_MATCH_BITS 15      /* 5 * 2^15 * 4  = 655,360 B  */
#endif
#ifndef ECHO_MATCH_CANDS
#define ECHO_MATCH_CANDS 3
#endif
#ifndef ECHO_MATCH_VMAX
#define ECHO_MATCH_VMAX 64
#endif
#ifndef ECHO_APM1_SHIFT
#define ECHO_APM1_SHIFT 4       /* 128 APM contexts: 8,448 B */
#endif
#ifndef ECHO_HIST_MAX
#define ECHO_HIST_MAX (1u << 20)
#endif
#ifndef ECHO_DROP
#define ECHO_DROP ECHO_DROP_FAST /* 11 active models; moderate ratio loss */
#endif

#elif ECHO_MCU_PROFILE == 2
/* MAX: ~3.15 MiB of tables. One session only, best ratio that still fits. */
#ifndef ECHO_HIBITS
#define ECHO_HIBITS 13          /* 6 * 2^13 * 32 = 1,572,864 B */
#endif
#ifndef ECHO_HIBITS_HI
#define ECHO_HIBITS_HI 10       /* 6 * 2^10 * 32 =   196,608 B */
#endif
#ifndef ECHO_MATCH_BITS
#define ECHO_MATCH_BITS 16      /* 5 * 2^16 * 4  = 1,310,720 B */
#endif
#ifndef ECHO_MATCH_CANDS
#define ECHO_MATCH_CANDS 4
#endif
#ifndef ECHO_MATCH_VMAX
#define ECHO_MATCH_VMAX 64
#endif
#ifndef ECHO_APM1_SHIFT
#define ECHO_APM1_SHIFT 2       /* 512 APM contexts: 33,792 B */
#endif
#ifndef ECHO_HIST_MAX
#define ECHO_HIST_MAX (1u << 20)
#endif
#ifndef ECHO_DROP
#define ECHO_DROP 0u            /* all 17 models */
#endif

#else
/* HOST REFERENCE: the upstream defaults. Does NOT fit MCU memory. */
#ifndef ECHO_HIBITS
#define ECHO_HIBITS 16
#endif
#ifndef ECHO_HIBITS_HI
#define ECHO_HIBITS_HI 11
#endif
#ifndef ECHO_MATCH_BITS
#define ECHO_MATCH_BITS 19
#endif
#ifndef ECHO_MATCH_CANDS
#define ECHO_MATCH_CANDS 4
#endif
#ifndef ECHO_MATCH_VMAX
#define ECHO_MATCH_VMAX 64
#endif
#ifndef ECHO_APM1_SHIFT
#define ECHO_APM1_SHIFT 0
#endif
#ifndef ECHO_HIST_MAX
#define ECHO_HIST_MAX (1u << 26) /* 64 MiB -- will exhaust PSRAM */
#endif
#ifndef ECHO_DROP
#define ECHO_DROP 0u
#endif
#endif

/* ------------------------------------------------------------------ */
/* Knobs deliberately left at their defaults                           */
/* ------------------------------------------------------------------ */
/* ECHO_MIX_SHIFT 12  : mixer learning rate; changing it changes ratio.  */
/* ECHO_APM_SHIFT 11  : APM adaptation rate.                             */
/* ECHO_COUNT_LIMIT 1023 / ECHO_ECOUNT_LIMIT 12: counter saturation.     */
/* ECHO_WCLAMP (1<<20): mixer weight clamp, int32_t arithmetic.          */
/*                                                                       */
/* Do NOT change ECHO_NENTRY / ECHO_NFLAT / ECHO_MIXCTX / ECHO_APM_KNOTS */
/* without editing echo.c, proto.c and the frozen LUT generator together. */

#endif /* ECHO_MCU_CONFIG_H */
