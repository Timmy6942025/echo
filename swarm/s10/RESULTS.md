# Swarm s10 — CLI overhead reduction in `cli.c`

Workspace: `/home/timmy/echo/swarm/s10/` (all edits confined here; no core file was touched).

## Goal

Make small/medium `echo enc` invocations faster by removing fixed CLI overhead:
`read_file`, `write_file`, the 8-byte header assembly, `clock()` timing, and
`fprintf(stderr, ...)` float formatting. The zstd comparison in the parent
project pays the same process-startup cost, so only the work *inside* our CLI
is attributable to us.

## What changed (all in `cli.c`)

1. **Lazy predictor/LUT init** — the old code called `echo_init_tables()` and
   `echo_predictor_init()` unconditionally at the top of `main`, even for
   `raw`, `byte`, `lz` and `numeric`, which never touch the entropy predictor.
   `echo_predictor_init()` allocates ~5 MB (several `calloc`/`mmap` regions;
   see the 4 × 1 MB + 4 × 256 KB + 139 KB `mmap` burst in the baseline
   `strace`). It is now brought up only on paths that call `echo_encode()` /
   `echo_decode()`. `echo_predictor_free()` is likewise skipped.
2. **`read_file`** — `open` + one `fstat` + `read` loop instead of
   `fopen` + `fseek(END)` + `ftell` + `fseek(SET)` + `fread` + `fclose`
   (6 syscalls → 4, and no stdio buffer).
3. **`write_file`** — `open` + `write` loop + `close` instead of
   `fopen`/`fwrite`/`fclose`.
4. **Header + payload** — the old code allocated `enc_len + 8`, copied the
   whole encoded block, then wrote it. Now an 8-byte stack header and the
   encoder output are emitted by a single `writev` (`write_file2`): no extra
   allocation, no full-size `memcpy`, one write syscall for the file.
5. **Timing** — `clock()` (2 × `clock_gettime(CLOCK_PROCESS_CPUTIME_ID)`) is
   replaced by `clock_gettime(CLOCK_MONOTONIC, ...)`, a vDSO read with no
   kernel entry. Applied to `enc`, `dec`, `senc`, `sdec`, `senc2`, `sdec2`.
6. **Diagnostics** — `fprintf(stderr, ... "%.3f"/"%.2f" ...)` replaced with
   integer fixed-point formatting into a stack buffer and one `write(2, ...)`.
   Output format (`in=… enc=… ratio=… time=… (… MB/s)`) is preserved.

### Things tried and rejected

* **mmap input** (`cli_mmap.c` / `echo_mmap`, threshold 32 KiB): removes the
  bulk copy but adds demand page faults. Interleaved A/B (40 pairs,
  `bench_mmap_result.txt`) gave at best +10.0% child CPU at 400 KB `raw`
  (12.113 → 10.899 ms) and +7.9% at 400 KB `autofast` (13.838 → 12.747 ms),
  but was neutral or negative at 64/177 KB (e.g. 64 KB `raw`
  9.949 → 10.109 ms CPU) and added global release state. Not adopted for the
  main patch; the variant and its measurements are kept in the workspace.
* **User-space output buffering / stdio tuning**: the baseline `fwrite` was
  already buffered (one `write` at `fclose`), so adding another buffer would
  only add a copy. Bypassing stdio with `writev` is strictly better. `stdout`
  of the streaming commands is left unchanged.

## Measurement method

* Host: 4 × Cortex-A72 @ 1.8 GHz, gcc 14.2, `-O3 -march=native -flto`.
* Inputs (copied from the project's own corpora):
  `in_1k.bin` (1024 B, english.txt), `in_16k.bin` (16384 B),
  `in_64k.bin` (65536 B), `in_177k.bin` (177500 B, telemetry.txt),
  `in_400k.bin` (400000 B, bitstream.bin).
* `bench_pair.py`: 8 warm-up pairs, then 60 interleaved A/B pairs per
  (size, profile), pinned with `taskset -c 0`, stderr to `/dev/null`.
  For each run it records **external wall time** (`perf_counter_ns` around
  fork/exec/`wait4`) and **child CPU time** (`wait4` rusage). Wall time is the
  requested metric; child CPU time is a noise-free cross-check because the
  box was heavily loaded by other swarm agents (load average 8–15 on 4 CPUs;
  even `/bin/true` measured ~5.5 ms child CPU). Raw per-run data:
  `bench_pair_final.txt`.
* A/B order alternates every iteration to cancel drift.

## Before / after — exact ms (median of 60 pairs)

`wall` = CLI wall time; `cpu` = child CPU time via `wait4`. Improvement is
`(before − after) / before`.

| input | profile | wall before (ms) | wall after (ms) | wall gain | cpu before (ms) | cpu after (ms) | cpu gain |
|---|---|---:|---:|---:|---:|---:|---:|
| 1 KB  | byte     | 12.846 | 11.414 | +11.1% | 11.144 | 9.181  | +17.6% |
| 1 KB  | lz       | 13.851 | 9.629  | +30.5% | 9.383  | 7.450  | +20.6% |
| 1 KB  | raw      | 15.607 | 11.606 | +25.6% | 9.135  | 6.977  | +23.6% |
| 1 KB  | autofast | 12.924 | 10.631 | +17.7% | 10.520 | 8.623  | +18.0% |
| 16 KB | byte     | 51.375 | 46.455 |  +9.6% | 23.087 | 20.715 | +10.3% |
| 16 KB | lz       | 13.780 | 11.049 | +19.8% | 11.886 | 9.806  | +17.5% |
| 16 KB | raw      | 13.692 | 12.088 | +11.7% | 10.056 | 7.540  | +25.0% |
| 16 KB | autofast | 11.420 | 8.366  | +26.7% | 9.857  | 7.555  | +23.4% |
| 64 KB | byte     | 94.935 | 85.956 |  +9.5% | 51.263 | 49.106 |  +4.2% |
| 64 KB | lz       | 26.955 | 21.636 | +19.7% | 17.347 | 15.842 |  +8.7% |
| 64 KB | raw      | 14.858 | 13.568 |  +8.7% | 10.786 | 8.598  | +20.3% |
| 64 KB | autofast | 15.368 | 13.103 | +14.7% | 12.066 | 9.366  | +22.4% |
| 177 KB| byte     | 30.120 | 27.838 |  +7.6% | 22.236 | 20.505 |  +7.8% |
| 177 KB| lz       | 31.228 | 28.342 |  +9.2% | 26.517 | 23.955 |  +9.7% |
| 177 KB| raw      | 209.818| 202.890|  +3.3% | 11.039 | 9.070  | +17.8% |
| 177 KB| autofast | 144.330| 120.616| +16.4% | 25.113 | 23.845 |  +5.0% |
| 400 KB| byte     | 701.393| 705.594|  −0.6% | 167.817| 166.727|  +0.6% |
| 400 KB| lz       | 121.736| 110.654|  +9.1% | 53.191 | 49.365 |  +7.2% |
| 400 KB| raw      | 37.720 | 29.809 | +21.0% | 15.256 | 12.217 | +19.9% |
| 400 KB| autofast | 36.377 | 31.967 | +12.1% | 14.944 | 11.816 | +20.9% |

Notes on outliers: the 177 KB `raw`/`autofast` wall medians (209/144 ms) were
distorted by a noisy window — their CPU medians (17.8% / 5.0% gain) are the
reliable figures. At 400 KB `byte`, `fb_encode` dominates (167 ms CPU), so
there is essentially no overhead left to remove (−0.6% wall, +0.6% CPU).

Headline: for the latency-sensitive small/medium cases the CLI saves roughly
**2–4 ms wall and 1.5–2.5 ms CPU per invocation**, with `raw`/`autofast` at
1–16 KB improving 12–27% wall and 18–25% CPU.

## Correctness

`verify.py`: 5 sizes × 9 profiles (`byte`, `lz`, `raw`, `autofast`, `auto`,
`numeric`, `max`, `fast`, `lite`), each:
* optimized encoded file **byte-identical** to the baseline encoded file,
* decode of that file with **both** binaries yields the original input
  byte-for-byte.

Result: `checks=135 failures=0` (`verify_final.txt`).

## Syscall evidence (1 KB `raw`, `strace -f -c`, `strace_compare.txt`)

| | baseline | optimized |
|---|---:|---:|
| total syscalls | 70 | 39 |
| `mmap` | 18 | 7 |
| `munmap` | 14 | 3 |
| `lseek` | 2 | 0 |
| `clock_gettime` | 2 | 2 (vDSO, no kernel time) |
| file+stderr writes | 2 `write` | 1 `writev` + 1 `write` |

## Patch

Applied to `cli.c` in this workspace; `cli_base.c` is the pristine copy.
Full patch (also stored as `cli.patch`):

```diff
--- cli_base.c	2026-11-29 18:32:36.349414056 +0000
+++ cli.c	2026-11-29 19:51:47.529240303 +0000
@@ -1,3 +1,5 @@
+#define _GNU_SOURCE 1   /* O_CLOEXEC */
+
 #include "echo.h"
 #include "proto.h"
 #include "session.h"
@@ -10,26 +12,118 @@
 #include <stdlib.h>
 #include <string.h>
 #include <time.h>
+#include <fcntl.h>
+#include <unistd.h>
+#include <errno.h>
+#include <sys/stat.h>
+#include <sys/uio.h>
+
+/* CLI-overhead optimisations (all local to cli.c):
+ *  - read_file    : open/fstat/read instead of fopen+fseek+ftell+fread
+ *  - write_file   : open/write/close instead of fopen+fwrite+fclose
+ *  - write_file2  : writev(header, payload): no malloc+memcpy of whole output
+ *  - lazy init    : echo_init_tables() + echo_predictor_init() only on paths
+ *                   that actually use the entropy encoder (byte/lz/raw/numeric
+ *                   need neither)
+ *  - timing       : CLOCK_MONOTONIC vDSO read instead of clock()
+ *  - reporting    : integer-only formatting, one write(2) instead of fprintf
+ */
 
 static uint8_t *read_file(const char *path, size_t *len) {
-    FILE *f = fopen(path, "rb");
-    if (!f) { perror("fopen"); exit(1); }
-    fseek(f, 0, SEEK_END);
-    long n = ftell(f);
-    fseek(f, 0, SEEK_SET);
-    uint8_t *buf = malloc(n ? (size_t)n : 1);
+    int fd = open(path, O_RDONLY | O_CLOEXEC);
+    if (fd < 0) { perror("open"); exit(1); }
+    struct stat st;
+    if (fstat(fd, &st) != 0) { perror("fstat"); exit(1); }
+    size_t n = (size_t)st.st_size;
+    uint8_t *buf = malloc(n ? n : 1);
     if (!buf) abort();
-    if (fread(buf, 1, (size_t)n, f) != (size_t)n) { perror("fread"); exit(1); }
-    fclose(f);
-    *len = (size_t)n;
+    size_t done = 0;
+    while (done < n) {
+        ssize_t r = read(fd, buf + done, n - done);
+        if (r <= 0) { perror("read"); exit(1); }
+        done += (size_t)r;
+    }
+    close(fd);
+    *len = n;
     return buf;
 }
 
 static void write_file(const char *path, const uint8_t *buf, size_t len) {
-    FILE *f = fopen(path, "wb");
-    if (!f) { perror("fopen"); exit(1); }
-    if (fwrite(buf, 1, len, f) != len) { perror("fwrite"); exit(1); }
-    fclose(f);
+    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0666);
+    if (fd < 0) { perror("open"); exit(1); }
+    size_t done = 0;
+    while (done < len) {
+        ssize_t w = write(fd, buf + done, len - done);
+        if (w <= 0) { perror("write"); exit(1); }
+        done += (size_t)w;
+    }
+    close(fd);
+}
+
+/* One syscall for an 8-byte header followed by the encoded payload. */
+static void write_file2(const char *path, const uint8_t *hdr, size_t hlen,
+                        const uint8_t *buf, size_t len) {
+    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0666);
+    if (fd < 0) { perror("open"); exit(1); }
+    size_t want = hlen + len, off = 0;
+    while (off < want) {
+        struct iovec iov[2];
+        iov[0].iov_base = off < hlen ? (void *)(hdr + off) : (void *)hdr;
+        iov[0].iov_len  = off < hlen ? hlen - off : 0;
+        iov[1].iov_base = (void *)(buf + (off > hlen ? off - hlen : 0));
+        iov[1].iov_len  = off > hlen ? len - (off - hlen) : len;
+        ssize_t w = writev(fd, iov, 2);
+        if (w <= 0) { perror("writev"); exit(1); }
+        off += (size_t)w;
+    }
+    close(fd);
+}
+
+static uint64_t now_ns(void) {
+    struct timespec ts;
+    clock_gettime(CLOCK_MONOTONIC, &ts);
+    return (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
+}
+
+static void report_enc(size_t inlen, size_t outlen, uint64_t ns) {
+    uint64_t ratio_x1000 = inlen ? (uint64_t)outlen * 1000 / inlen : 0;
+    uint64_t t_x1000 = ns / 1000000ULL;                 /* ms * 1000 */
+    uint64_t mb_x100 = ns ? (uint64_t)inlen * 100000ULL / ns : 0;
+    char line[160];
+    int k = snprintf(line, sizeof(line),
+        "in=%zu enc=%zu ratio=%llu.%03llu time=%llu.%03llus (%llu.%02llu MB/s)\n",
+        inlen, outlen,
+        (unsigned long long)(ratio_x1000 / 1000), (unsigned long long)(ratio_x1000 % 1000),
+        (unsigned long long)(t_x1000 / 1000), (unsigned long long)(t_x1000 % 1000),
+        (unsigned long long)(mb_x100 / 100), (unsigned long long)(mb_x100 % 100));
+    if (k > 0) {
+        ssize_t ignored = write(2, line, (size_t)k);
+        (void)ignored;
+    }
+}
+
+static void report_dec(size_t outlen, uint64_t ns) {
+    uint64_t t_x1000 = ns / 1000000ULL;
+    uint64_t mb_x100 = ns ? (uint64_t)outlen * 100000ULL / ns : 0;
+    char line[128];
+    int k = snprintf(line, sizeof(line),
+        "out=%zu time=%llu.%03llus (%llu.%02llu MB/s)\n",
+        outlen,
+        (unsigned long long)(t_x1000 / 1000), (unsigned long long)(t_x1000 % 1000),
+        (unsigned long long)(mb_x100 / 100), (unsigned long long)(mb_x100 % 100));
+    if (k > 0) { ssize_t ignored = write(2, line, (size_t)k); (void)ignored; }
+}
+
+static void fmt_time(uint64_t ns, char *dst, size_t cap) {
+    uint64_t t = ns / 1000000ULL;
+    snprintf(dst, cap, "%llu.%03llu", (unsigned long long)(t / 1000),
+             (unsigned long long)(t % 1000));
+}
+
+static void fmt_ratio(size_t num, size_t den, char *dst, size_t cap) {
+    uint64_t r = den ? (uint64_t)num * 1000 / den : 0;
+    snprintf(dst, cap, "%llu.%03llu", (unsigned long long)(r / 1000),
+             (unsigned long long)(r % 1000));
 }
 
 /* 8-byte big-endian header: bits 60-63 = profile, bits 58-59 = lanes,
@@ -45,8 +139,6 @@
 }
 
 int main(int argc, char **argv) {
-    echo_init_tables();
-
     if (argc >= 4 && argc <= 5 && strcmp(argv[1], "enc") == 0) {
         unsigned profile = 0, lanes = 1;
         if (argc == 5) {
@@ -64,17 +156,28 @@
         }
         size_t inlen;
         uint8_t *in = read_file(argv[2], &inlen);
+        /* EchoPredictor init allocates ~5 MB of tables. byte/lz/raw/numeric
+         * never touch it, so bring it up only on paths that need echo_encode. */
         EchoPredictor p;
-        echo_predictor_init(&p);
-        if (profile != ECHO_PROFILE_NUMERIC && profile != ECHO_PROFILE_RAW &&
-            profile != ECHO_PROFILE_AUTO && profile != ECHO_PROFILE_BYTE &&
-            profile != ECHO_PROFILE_LZ && profile != ECHO_PROFILE_LZS && profile != ECHO_PROFILE_AUTOFAST &&
-            profile != ECHO_PROFILE_LZS &&
-            echo_predictor_set_profile(&p, profile) != 0) {
-            fprintf(stderr, "unknown profile %u\n", profile);
-            return 1;
-        }
-        clock_t t0 = clock();
+        int pred_ready = 0;
+#define ENSURE_PRED() do {                                            \
+            if (!pred_ready) {                                        \
+                echo_init_tables();                                   \
+                echo_predictor_init(&p);                              \
+                /* Original code only applied set_profile to MAX/FAST/LITE;  \
+                 * AUTO/AUTOFAST fall back to the ECHO_DROP default mask. */ \
+                if (profile == ECHO_PROFILE_MAX ||                    \
+                    profile == ECHO_PROFILE_FAST ||                   \
+                    profile == ECHO_PROFILE_LITE) {                   \
+                    if (echo_predictor_set_profile(&p, profile) != 0) { \
+                        fprintf(stderr, "unknown profile %u\n", profile); \
+                        return 1;                                     \
+                    }                                                 \
+                }                                                     \
+                pred_ready = 1;                                       \
+            }                                                         \
+        } while (0)
+        uint64_t t0 = now_ns();
         size_t enc_len = 0;
         uint8_t *enc = NULL;
         if (profile == ECHO_PROFILE_LZS) {
@@ -191,6 +294,7 @@
                     }
                 }
                 size_t l = 0;
+                ENSURE_PRED();
                 uint8_t *c = echo_encode(in, inlen, &l, &p);
                 enc = c; enc_len = l; profile = ECHO_PROFILE_MAX;
                 size_t nl = 0; unsigned nlanes = 1;
@@ -208,20 +312,17 @@
         } else if (profile == ECHO_PROFILE_NUMERIC) {
             enc = echo_encode_numeric_auto(in, inlen, &enc_len, &lanes);
         } else {
+            ENSURE_PRED();
             enc = echo_encode(in, inlen, &enc_len, &p);
         }
-        double secs = (double)(clock() - t0) / CLOCKS_PER_SEC;
-        uint8_t *out = malloc(enc_len + 8);
-        put_u64be(out, (uint64_t)inlen | ((uint64_t)(profile & 15) << 60) |
-                      ((uint64_t)(lanes - 1) << 58));
-        memcpy(out + 8, enc, enc_len);
-        write_file(argv[3], out, enc_len + 8);
-        fprintf(stderr, "in=%zu enc=%zu ratio=%.3f time=%.3fs (%.2f MB/s)\n",
-                inlen, enc_len + 8,
-                inlen ? (double)(enc_len + 8) / inlen : 0.0,
-                secs, inlen && secs ? inlen / secs / 1e6 : 0.0);
-        free(out); free(enc); free(in);
-        echo_predictor_free(&p);
+        uint64_t ns = now_ns() - t0;
+        uint8_t hdr[8];
+        put_u64be(hdr, (uint64_t)inlen | ((uint64_t)(profile & 15) << 60) |
+                       ((uint64_t)(lanes - 1) << 58));
+        write_file2(argv[3], hdr, sizeof(hdr), enc, enc_len);
+        report_enc(inlen, enc_len + 8, ns);
+        free(enc); free(in);
+        if (pred_ready) echo_predictor_free(&p);
         return 0;
     }
 
@@ -245,7 +346,7 @@
         EchoStreamEncoder enc;
         echo_stream_enc_init(&enc, prof, sync);
         EchoBuf out; echo_buf_init(&out);
-        clock_t t0 = clock();
+        uint64_t t0 = now_ns();
         if (in.len == 0) {
             echo_stream_encode(&enc, (const uint8_t *)"", 0, &out);
         } else {
@@ -255,11 +356,12 @@
                 echo_stream_encode(&enc, in.data + off, m, &out);
             }
         }
-        double secs = (double)(clock() - t0) / CLOCKS_PER_SEC;
+        char tbuf[24], rbuf[24];
+        fmt_time(now_ns() - t0, tbuf, sizeof(tbuf));
+        fmt_ratio(out.len, in.len, rbuf, sizeof(rbuf));
         fwrite(out.data, 1, out.len, stdout);
         fprintf(stderr, "stream: %zu bytes in %u frames -> %zu bytes "
-                "(%.3f) time=%.3fs\n", in.len, enc.frames, out.len,
-                in.len ? (double)out.len / in.len : 0.0, secs);
+                "(%s) time=%ss\n", in.len, enc.frames, out.len, rbuf, tbuf);
         echo_buf_free(&in); echo_buf_free(&out);
         echo_stream_enc_free(&enc);
         return 0;
@@ -280,7 +382,7 @@
         EchoBuf out; echo_buf_init(&out);
         size_t off = 0;
         unsigned ok = 0, bad = 0;
-        clock_t t0 = clock();
+        uint64_t t0 = now_ns();
         while (off < in.len) {
             size_t flen = 0;
             EchoStatus st = echo_frame_length(in.data + off, in.len - off, prof, &flen);
@@ -290,10 +392,11 @@
             if (st == ECHO_OK) ok++; else bad++;
             off += flen;
         }
-        double secs = (double)(clock() - t0) / CLOCKS_PER_SEC;
+        char tbuf[24];
+        fmt_time(now_ns() - t0, tbuf, sizeof(tbuf));
         fwrite(out.data, 1, out.len, stdout);
-        fprintf(stderr, "stream: %u frames ok, %u bad -> %zu bytes time=%.3fs\n",
-                ok, bad, out.len, secs);
+        fprintf(stderr, "stream: %u frames ok, %u bad -> %zu bytes time=%ss\n",
+                ok, bad, out.len, tbuf);
         echo_buf_free(&in); echo_buf_free(&out);
         echo_stream_dec_free(&dec);
         return 0;
@@ -361,7 +464,7 @@
         else
             echo_session_enc_init(&s, ECHO_PROFILE_COMPACT, profile, sync, digest);
         EchoBuf out; echo_buf_init(&out);
-        clock_t t0 = clock();
+        uint64_t t0 = now_ns();
         if (in.len == 0) {
             echo_session_send(&s, 0, (const uint8_t *)"", 0, &out);
         } else {
@@ -374,12 +477,13 @@
                 off += m;
             }
         }
-        double secs = (double)(clock() - t0) / CLOCKS_PER_SEC;
+        char tbuf[24], rbuf[24];
+        fmt_time(now_ns() - t0, tbuf, sizeof(tbuf));
+        fmt_ratio(out.len, in.len, rbuf, sizeof(rbuf));
         fwrite(out.data, 1, out.len, stdout);
         fprintf(stderr, "session: %zu bytes in %u frames / %d streams -> %zu "
-                "(%.3f) profile=%u time=%.3fs\n",
-                in.len, s.frames, nstreams, out.len,
-                in.len ? (double)out.len / in.len : 0.0, profile, secs);
+                "(%s) profile=%u time=%ss\n",
+                in.len, s.frames, nstreams, out.len, rbuf, profile, tbuf);
         echo_buf_free(&in); echo_buf_free(&out); echo_session_enc_free(&s);
         return 0;
     }
@@ -395,7 +499,7 @@
         EchoBuf out; echo_buf_init(&out);
         size_t off = 0;
         unsigned ok = 0, bad = 0;
-        clock_t t0 = clock();
+        uint64_t t0 = now_ns();
         while (off < in.len) {
             size_t flen = 0;
             EchoStatus st = echo_session_frame_length(in.data + off, in.len - off, &flen);
@@ -407,10 +511,11 @@
             if (fs != ECHO_OK && fs != ECHO_ERR_WAIT) bad++;
             off += flen;
         }
-        double secs = (double)(clock() - t0) / CLOCKS_PER_SEC;
+        char tbuf[24];
+        fmt_time(now_ns() - t0, tbuf, sizeof(tbuf));
         fwrite(out.data, 1, out.len, stdout);
-        fprintf(stderr, "session: %u frames ok, %u bad -> %zu bytes time=%.3fs\n",
-                ok, bad, out.len, secs);
+        fprintf(stderr, "session: %u frames ok, %u bad -> %zu bytes time=%ss\n",
+                ok, bad, out.len, tbuf);
         echo_buf_free(&in); echo_buf_free(&out); echo_session_dec_free(&s);
         return 0;
     }
@@ -423,17 +528,9 @@
         uint64_t orig = hdr & ((1ULL << 58) - 1);
         unsigned profile = (unsigned)((hdr >> 60) & 15);
         unsigned lanes = (unsigned)((hdr >> 58) & 3) + 1;
-        EchoPredictor p;
-        echo_predictor_init(&p);
-        if (profile != ECHO_PROFILE_NUMERIC && profile != ECHO_PROFILE_RAW &&
-            profile != ECHO_PROFILE_AUTO && profile != ECHO_PROFILE_BYTE &&
-            profile != ECHO_PROFILE_LZ && profile != ECHO_PROFILE_LZS && profile != ECHO_PROFILE_AUTOFAST &&
-            profile != ECHO_PROFILE_LZS &&
-            echo_predictor_set_profile(&p, profile) != 0) {
-            fprintf(stderr, "unknown profile %u\n", profile);
-            return 1;
-        }
-        clock_t t0 = clock();
+        EchoPredictor p;   /* lazily initialised only for echo_decode() */
+        int pred_ready = 0;
+        uint64_t t0 = now_ns();
         size_t outlen;
         uint8_t *out;
         if (profile == ECHO_PROFILE_LZ || profile == ECHO_PROFILE_LZS) {
@@ -457,14 +554,23 @@
         } else if (profile == ECHO_PROFILE_NUMERIC) {
             out = echo_decode_numeric(in + 8, inlen - 8, &outlen, (size_t)orig, lanes);
         } else {
+            echo_init_tables();
+            echo_predictor_init(&p);
+            if (profile == ECHO_PROFILE_MAX || profile == ECHO_PROFILE_FAST ||
+                profile == ECHO_PROFILE_LITE) {
+                if (echo_predictor_set_profile(&p, profile) != 0) {
+                    fprintf(stderr, "unknown profile %u\n", profile);
+                    return 1;
+                }
+            }
+            pred_ready = 1;
             out = echo_decode(in + 8, inlen - 8, &outlen, &p, (size_t)orig);
         }
-        double secs = (double)(clock() - t0) / CLOCKS_PER_SEC;
+        uint64_t ns = now_ns() - t0;
         write_file(argv[3], out, outlen);
-        fprintf(stderr, "out=%zu time=%.3fs (%.2f MB/s)\n",
-                outlen, secs, outlen && secs ? outlen / secs / 1e6 : 0.0);
+        report_dec(outlen, ns);
         free(out); free(in);
-        echo_predictor_free(&p);
+        if (pred_ready) echo_predictor_free(&p);
         return 0;
     }
 

```

## Reproduce

```sh
cd /home/timmy/echo/swarm/s10
make                                  # echo_base, echo_opt, echo_mmap
python3 verify.py                     # 135 checks, 0 failures
taskset -c 0 python3 bench_pair.py 60 8   # interleaved wall + CPU A/B
taskset -c 0 python3 bench_ab.py echo_opt echo_mmap 40 6  # mmap experiment
```

Baseline binary: `echo_base` (built from untouched `cli_base.c`).
Optimized binary: `echo_opt` (built from patched `cli.c`).
mmap experiment binary: `echo_mmap` (built from `cli_mmap.c`).
Raw timing logs: `bench_pair_final.txt`, `bench_mmap_result.txt`,
`verify_final.txt`, `strace_compare.txt`.
