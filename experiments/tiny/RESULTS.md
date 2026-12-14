# Tiny-message framing experiment — measured results

**Scope.** Everything here lives in `experiments/tiny/`. No core file under
`/home/timmy/echo` was edited. `src/echo.c`, `src/echo.h`, `src/tables.h` and
`src/proto.c` are frozen copies of the core files taken when this experiment
started (14:43); `src/proto.c` is still byte-identical to the current core
file. The core `echo.c`/`echo.h` were modified externally at 15:14, after the
measurements below (15:08), so all numbers here describe the frozen predictor
snapshot — this keeps the experiment reproducible and independent of later
core work. Only the copied `src/proto.h`, the new `src/proto_tiny.c`, the new
harnesses and this report are new. Reproduce with:

```
cd /home/timmy/echo/experiments/tiny
make
python3 bench.py           # rebuilds, measures, writes measurements.json + bench.log
```

Environment: aarch64, gcc 14.2.0 (`-O3 -march=native -std=c11`), zstd CLI
1.5.7 / libzstd 1.5.7. All 1000-message runs were performed; nothing below is
extrapolated except where explicitly labelled.

## Data and timing method

`gen.py` produces 1000 deterministic **uniform-random** messages per size
(`random.Random(0xEC40 + size)`). Random bytes are deliberate: no codec can
compress them, so every byte difference is framing/coder overhead, not model
quality. `clen - plen` histogram for these messages: at 1/2/8/16 B roughly
83–89 % of frames have `clen = plen+1` and the rest `clen = plen`; at 64 B
82 % `+1`, 10 % `+2`, 8 % `0`; at 256 B 45 % `+3`, 42 % `+2`, 10 % `+1`.

* **Echo wall** = `perf_counter` around one `senc` subprocess + one `sdec`
  subprocess (1000 messages each). Median of 3 runs. Includes process start
  and all stdin/stdout I/O.
* **Echo core** = `clock()` *inside* the binary around the encode/decode loop
  only (input already in memory). Median of 3 runs. This is the stable CPU
  comparison; this machine has very expensive process startup, which makes
  the wall column noisy (e.g. 1–2 s per `exec` at 256 B).
* **zstd lib** = 1000 in-process `libzstd` level-19 `ZSTD_compress2` /
  `ZSTD_decompressDCtx` calls via ctypes. Median of 3 runs. This is the fair
  per-message CPU comparison against Echo core.
* **zstd CLI** = 1000 separate `zstd -q -19 -f -c` processes (+ 1000 `-d`
  processes), measured end-to-end.
* Dictionaries: `zstd --train -r --maxdict=1024|4096` on the same 1000
  messages; **dictionary bytes are included in every "zstd+dict" total**;
  best of the two sizes kept. Training time is one-time and reported in
  `measurements.json`.
* Every Echo stream is walked by `echo_frame_length()` before decoding, and
  every decode is byte-compared with the input. Every zstd frame is
  byte-compared after decompression.

## Variants

| Name | Compile | Wire change vs core compact frame |
|---|---|---|
| v0 | `-DTINY_MODE=0` | **Baseline:** `varint plen | varint clen | payload` |
| v1 | `-DTINY_MODE=1` | Omit `clen` when derivable: `{plen:6, same:1, 0}`; `clen` varint only when it differs |
| v2 | `-DTINY_MODE=2` | Combine both lengths in one varint-byte for `plen<=7`: `(plen<<4)|(clen-plen+8)` |
| v3 | `-DTINY_MODE=3` | 1-byte header for `plen<=31`: `{plen:5, code:2, 0}`; code = `clen==plen`, `+1`, `-1`, or "varint clen follows" |
| v4K*n* | `-DTINY_MODE=4` | v3 header plus batch frames: `FF FE | varint count | varint msglen | varint clen | payload`, with *n* messages arithmetic-coded in **one** block |

Escape for modes 1–4: first byte has bit 7 set, then the ordinary two
varints. For `plen < 128` a `0x00` continuation byte is forced so the first
byte always has bit 7 set; this costs 1 byte for `plen` 32..127 (explains
the v1/v2/v3 regression at 64 B). Robust (ESP/1 CRC) framing is unchanged.

## Headline: 1000 one-byte messages

| Codec | Wire bytes | Overhead vs 1000 B raw | Wall encode+decode (s) |
|---|---:|---:|---:|
| raw messages | 1,000 | — | — |
| **Echo v0 (unmodified framing)** | **3,892** | +289.2 % | 0.0960 + 0.1161 = **0.2120** |
| Echo v1 (omit clen) | 3,784 | +278.4 % | 0.1120 |
| Echo v2 (packed varint) | 2,892 | +189.2 % | 0.1007 |
| **Echo v3 (1-byte header)** | **2,892** | +189.2 % | 0.2145 |
| Echo v4, K=8 | 1,726 | +72.6 % | 0.1825 |
| Echo v4, K=32 | 1,187 | +18.7 % | 0.1029 |
| **Echo v4, K=1000 (best bytes)** | **1,014** | **+1.4 %** | 0.0511 + 0.0486 = **0.0997** |
| zstd -19 lib, per message, no dict | 10,000 | +900 % | 0.0166 + 0.0141 = **0.0307** |
| zstd -19 lib, per message, + dict | 14,135 (dict 135 B) | +1,313.5 % | 0.0325 + 0.0299 = **0.0624** |
| zstd -19 CLI, per message, no dict | 14,000 | +1,300 % | 495.4152 + 25.6763 = **521.0915** |

Ratios on 1000 one-byte messages: zstd-lib no-dict / Echo v4K1000 =
**9.86×**, / Echo v4K1 = **3.46×**; zstd-CLI / Echo v4K1000 = **13.81×**;
zstd+dict / Echo v4K1000 = **13.94×**.

The CLI time is dominated by 1000 level-19 process startups (~0.5 s each to
compress on this host) and is reported because it is the literal "zstd CLI
per message" pipeline; the in-process lib number is the meaningful CPU
comparison. A 100-message CLI study (measured, not extrapolated) gave:
no-dict 1,400 B / 32.187+1.756 s; with 135 B dict 1,800 B + 135 B /
2.463+1.933 s. The dictionary **increases** frame size by 4 B (dict-ID
header) on 1-byte messages.

## Wire bytes — 1000 messages at each size

| size | raw | v0 | v1 | v2 | v3 | v4K1 | v4K8 | v4K32 | v4K1000 | zstd lib | zstd+dict |
|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 1 | 1,000 | 3,892 | 3,784 | 2,892 | 2,892 | 2,892 | 1,726 | 1,187 | **1,014** | 10,000 | 14,135 |
| 2 | 2,000 | 4,836 | 4,672 | 3,836 | 3,836 | 3,836 | 2,725 | 2,192 | **2,022** | 11,000 | 15,135 |
| 8 | 8,000 | 10,841 | 10,682 | 11,841 | 9,841 | 9,841 | 8,754 | 8,270 | **8,068** | 17,000 | 22,024 |
| 16 | 16,000 | 18,826 | 18,652 | 19,826 | 17,826 | 17,826 | 16,938 | 16,327 | **16,124** | 25,000 | 29,531 |
| 64 | 64,000 | 67,018 | 68,018 | 68,018 | 68,018 | 68,018 | 65,283 | 64,664 | **64,464** | 73,000 | 77,291 |
| 256 | 256,000 | 262,408 | 262,408 | 262,408 | 262,408 | 262,408 | 258,782 | 258,073 | **257,842** | 266,000 | 270,307 |
| **total** | **347,000** | 367,821 | 368,216 | 368,821 | 364,821 | 364,821 | 354,208 | 350,713 | **349,534** | 402,000 | 428,423 |

zstd+dict totals include the trained dictionary (135 B at 1–2 B messages,
1,024 B at 8–256 B; the 4 KB dictionary never won on bytes).

## Wall time — 1000 encode calls + 1000 decode calls (s, median of 3)

| size | v0 | v1 | v2 | v3 | v4K1 | v4K8 | v4K32 | v4K1000 | zstd lib | zstd+dict lib |
|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 1 | 0.2120 | 0.1120 | 0.1007 | 0.2145 | 0.2017 | 0.1825 | 0.1029 | 0.0997 | 0.0307 | 0.0624 |
| 2 | 0.2917 | 0.2713 | 0.2653 | 0.3109 | 0.2522 | 0.1262 | 0.1241 | 0.1405 | 0.0622 | 0.0582 |
| 8 | 0.4545 | 0.4414 | 0.3012 | 0.4664 | 0.4445 | 0.3474 | 0.5167 | 0.4455 | 0.0890 | 0.0707 |
| 16 | 0.6602 | 0.3861 | 0.4861 | 0.4620 | 0.3705 | 0.3632 | 0.3598 | 0.3607 | 0.0344 | 0.0779 |
| 64 | 1.2019 | 1.3334 | 1.6218 | 1.2315 | 2.0441 | 1.9369 | 1.6455 | 1.5017 | 0.0556 | 0.0492 |
| 256 | 6.1966 | 6.1648 | 5.8414 | 5.4611 | 5.6586 | 5.6218 | 5.3854 | 6.5305 | 0.1632 | 0.1027 |

Per-direction times for the headline codecs (encode / decode, s):

| size | v0 | v3 | v4K32 | v4K1000 | zstd lib | zstd+dict lib |
|---:|---:|---:|---:|---:|---:|---:|
| 1 | 0.0960 / 0.1161 | 0.0982 / 0.1162 | 0.0517 / 0.0512 | 0.0511 / 0.0486 | 0.0166 / 0.0141 | 0.0325 / 0.0299 |
| 2 | 0.1472 / 0.1444 | 0.1840 / 0.1269 | 0.0631 / 0.0610 | 0.0688 / 0.0717 | 0.0307 / 0.0315 | 0.0298 / 0.0284 |
| 8 | 0.2327 / 0.2218 | 0.2346 / 0.2318 | 0.2236 / 0.2931 | 0.2326 / 0.2129 | 0.0505 / 0.0385 | 0.0446 / 0.0261 |
| 16 | 0.3002 / 0.3600 | 0.2453 / 0.2167 | 0.1860 / 0.1738 | 0.1893 / 0.1714 | 0.0206 / 0.0137 | 0.0474 / 0.0305 |
| 64 | 0.6005 / 0.6013 | 0.6505 / 0.5811 | 0.6923 / 0.9532 | 0.7230 / 0.7787 | 0.0346 / 0.0209 | 0.0288 / 0.0204 |
| 256 | 3.3210 / 2.8756 | 2.5051 / 2.9560 | 2.6325 / 2.7530 | 2.9800 / 3.5505 | 0.1301 / 0.0330 | 0.0686 / 0.0341 |

## CPU-only (Echo core `clock()`, encode+decode, s, median of 3)

| size | v0 | v1 | v2 | v3 | v4K1 | v4K8 | v4K32 | v4K1000 |
|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 1 | 0.0837 | 0.0813 | 0.0760 | 0.0704 | 0.0792 | 0.0752 | 0.0750 | 0.0722 |
| 2 | 0.1037 | 0.0946 | 0.1092 | 0.1046 | 0.0983 | 0.0976 | 0.0973 | 0.1090 |
| 8 | 0.1902 | 0.1962 | 0.2014 | 0.2027 | 0.1912 | 0.1861 | 0.2056 | 0.1875 |
| 16 | 0.3362 | 0.3416 | 0.3582 | 0.3386 | 0.3287 | 0.3320 | 0.3265 | 0.3191 |
| 64 | 1.0375 | 1.0830 | 1.0640 | 1.0639 | 1.0383 | 1.0167 | 0.9887 | 1.0161 |
| 256 | 3.6235 | 3.6749 | 3.6362 | 3.8722 | 3.7564 | 3.5688 | 3.5438 | 3.5816 |

Batching does not materially change CPU time; it removes header bytes and
per-message range-coder flushes. Echo is **not** faster than zstd on CPU here
(zstd lib 0.031–0.16 s vs Echo core 0.07–3.6 s at these sizes); its win is
wire bytes.

## What worked, what did not

* **1-byte header (v3)** saves exactly 1 byte per message for `plen<=31`:
  1,000 B at each of 1/2/8/16 B. It is a no-op at 256 B and *costs* 1,000 B
  at 64 B (the escape needs an extra continuation byte). Net across all six
  sizes: −3,000 B vs v0.
* **Omit-clen (v1)** only helps the ~10–17 % of frames where `clen==plen`
  (108–174 B at 1–16 B) and regresses 64 B by 1,000 B; net **worse** than v0.
* **Packed varint (v2)** wins at 1–2 B (1,000 B each) but loses 1,000 B at
  8/16 B because `plen>7` falls to escape; net **worse** than v0.
* **Batching (v4)** is the real win. `K=8` already removes 13,613 B overall
  vs v0; `K=1000` approaches the entropy floor (1,014 B for 1,000 random
  bytes = +1.4 %). It also removes per-message coder flushes, so the coded
  payload is one block instead of 1000 blocks.
* **Latency trade-off:** batching holds up to `K−1` messages before transmit.
  `K=8` adds ≤7 message-times of latency for 1,726 B (1-byte case);
  `K=32` ≤31 message-times for 1,187 B; `K=1000` is a whole-stream batch
  (1014 B) and is only appropriate when the traffic itself is an ACK-style
  burst. Best **per-message** variant is v3/v4K1 (2,892 B, zero added
  latency); best **bytes** variant is v4K1000.
* **Dictionaries never helped** on uniform bytes: 14-byte dict frames vs
  10-byte plain frames at 1–2 B, plus 135–1,024 B of dictionary. No
  dictionary candidate beat no-dict on total bytes at any size.

## Correctness verification

* `v0` output is **byte-identical to the unmodified core `proto.c`** for all
  six sizes (`v0_matches_core: true` in `measurements.json`).
* All 48 Echo encode/decode runs (6 sizes × 8 configurations) round-trip
  byte-exactly; all zstd runs round-trip byte-exactly.
* `echo_frame_length()` walks every frame of every stream before decode.
  The `frametest` audit additionally probes **every truncated prefix** of
  every stream and asserts the parser never reports a frame longer than the
  bytes available: `trunc_bad=0` in all 48 cases.
* Core `prototest.c` compiled against `src/proto_tiny.c` passes for **all
  five modes** (ROBUST CRC, SYNC recovery, gap/desync, compact profile,
  52-cut truncation fuzz).
* Only the copied compact framing changed; this experiment's `echo.c`/`tables.h`
  copies were never edited.

## Diff of the best variant (v4, `TINY_MODE=4`)

Best variant = `src/proto_tiny.c` compiled with `-DTINY_MODE=4` plus the
three API additions in `src/proto.h`. Full patches:
`patches/v4_vs_core.patch` (515 lines vs core `proto.c`) and
`patches/v4_proto_h.patch` (43 lines vs core `proto.h`). Below is an
illustrative v4-active excerpt (modes 0–3 branches omitted and a few
error checks elided for readability); apply the full patch for exact source.

```diff
--- src/proto.c
+++ src/proto_tiny.c
@@
+/* mode 4 compact frame:
+ *   FF FE | varint count | varint msglen | varint clen | coded payload
+ * single frames use the v3 one-byte header: plen<=31, code = same/+1/-1/varint
+ */
+#define TINY_MODE 4   /* selected on the compiler command line */
+
+static size_t put_varint_raw(uint8_t *p, uint64_t v) { /* LEB128 into p */ }
+static size_t put_escape_varint_raw(uint8_t *p, uint64_t v) {
+    if (v < 128) { p[0] = (uint8_t)(0x80u | v); p[1] = 0; return 2; }
+    return put_varint_raw(p, v);
+}
+
+/* v4 single-frame header: 1 byte for plen<=31 */
 static size_t build_compact_header(uint8_t *h, uint64_t plen, uint64_t clen) {
     size_t n = 0;
-    put_varint(out, len);
-    put_varint(out, clen);
+    if (plen <= 31) {
+        unsigned code;
+        if (clen == plen) code = 0;
+        else if (clen == plen + 1) code = 1;
+        else if (plen > 0 && clen == plen - 1) code = 2;
+        else code = 3;                    /* clen varint follows */
+        h[n++] = (uint8_t)(plen | (code << 5));
+        if (code == 3) n += put_varint_raw(h + n, clen);
+    } else {
+        n = put_escape_varint_raw(h, plen);
+        n += put_varint_raw(h + n, clen);
+    }
+    if (n >= 2 && h[0] == 0xFF && h[1] == 0xFE) return 0;  /* marker clash */
+    return n;
 }
+
+typedef struct {
+    uint32_t plen, clen; size_t payload_off; unsigned flags; uint16_t seq;
+    int is_batch; uint32_t count, mlen;
+} SessionHeader;
+
+/* Shared parser used by echo_frame_length() and echo_stream_decode(). */
+static EchoStatus parse_header(const uint8_t *buf, size_t len,
+                               EchoProfile profile, SessionHeader *h) {
+    ... robust header unchanged ...
+    if (profile == ECHO_PROFILE_COMPACT &&
+        len >= 2 && buf[0] == 0xFF && buf[1] == 0xFE) {
+        pos = 2;
+        get_varint(buf+pos, len-pos, &count, &used); pos += used;
+        get_varint(buf+pos, len-pos, &mlen,  &used); pos += used;
+        get_varint(buf+pos, len-pos, &clen,  &used); pos += used;
+        if (!count || count > (1u<<20) || count*mlen > ECHO_MAX_MSG)
+            return ECHO_ERR_RANGE;
+        h->is_batch = 1; h->count = count; h->mlen = mlen; plen = count*mlen;
+    } else if (profile == ECHO_PROFILE_COMPACT && !(buf[0] & 0x80)) {
+        plen = buf[0] & 0x1F;
+        switch (buf[0] >> 5) {
+        case 0: clen = plen; break;
+        case 1: clen = plen + 1; break;
+        case 2: if (!plen) return ECHO_ERR_RANGE; clen = plen - 1; break;
+        default: get_varint(buf+1, len-1, &clen, &used); pos = 1 + used;
+        }
+    } else { /* escape: ordinary varint plen + varint clen */ }
+    if (len < pos + clen + crc_len) return ECHO_ERR_TRUNCATED;
+    h->plen = plen; h->clen = clen; h->payload_off = pos;
+    return ECHO_OK;
+}
@@ echo_frame_length()
-EchoStatus echo_frame_length(...) { /* duplicate varint parsing */ }
+EchoStatus echo_frame_length(...) {
+    SessionHeader h;
+    EchoStatus st = parse_header(buf, len, profile, &h);
+    if (st != ECHO_OK) return st;
+    *frame_len = h.payload_off + h.clen + trailer_len;
+    return *frame_len > len ? ECHO_ERR_TRUNCATED : ECHO_OK;
+}
@@ encoder
+void echo_stream_enc_init_tiny(EchoStreamEncoder *e, EchoProfile profile,
+                               uint32_t sync_interval, size_t batch) {
+    echo_stream_enc_init(e, profile, sync_interval);
+    e->batch = batch;   /* buffers are lazy */
+}
+
+static EchoStatus emit_batch(EchoStreamEncoder *e, EchoBuf *out) {
+    if (!e->batch_n) return ECHO_OK;
+    size_t clen = 0;
+    uint8_t *comp = echo_encode(e->batch_buf, e->batch_len, &clen, &e->pred);
+    uint8_t hdr[32];
+    size_t n = 0;
+    hdr[n++] = 0xFF; hdr[n++] = 0xFE;
+    n += put_varint_raw(hdr+n, e->batch_n);
+    n += put_varint_raw(hdr+n, e->batch_mlen);
+    n += put_varint_raw(hdr+n, clen);
+    echo_buf_append(out, hdr, n);
+    echo_buf_append(out, comp, clen);
+    free(comp);
+    e->frames++; e->seq++;
+    e->batch_n = e->batch_len = 0;
+    return ECHO_OK;
+}
+
+EchoStatus echo_stream_encode_batch(EchoStreamEncoder *e, const uint8_t *msg,
+                                    size_t len, EchoBuf *out, size_t batch) {
+    if (batch <= 1) return echo_stream_encode(e, msg, len, out);
+    /* one predictor, one range coder flush for the whole batch */
+    memcpy(e->batch_buf + e->batch_n * len, msg, len);
+    e->batch_n++; e->batch_len += len;
+    if (e->batch_n == batch) return emit_batch(e, out);
+    return ECHO_OK;
+}
+EchoStatus echo_stream_flush(EchoStreamEncoder *e, EchoBuf *out) {
+    return emit_batch(e, out);
+}
@@ decoder
-    get_varint(...); get_varint(...);
+    SessionHeader h;
+    if (parse_header(frame, len, d->profile, &h) != ECHO_OK) return st;
+    size_t expected = h.is_batch ? h.count * h.mlen : h.plen;
     uint8_t *plain = echo_decode(frame + h.payload_off, h.clen, &outlen,
-                                 &d->pred, plen);
+                                 &d->pred, expected);
+    /* restore message boundaries in the output buffer */
+    if (h.is_batch)
+        for (uint32_t i = 0; i < h.count; i++)
+            echo_buf_append(out, plain + i * h.mlen, h.mlen);
+    else
+        echo_buf_append(out, plain, outlen);
```

`src/proto.h` adds the batch fields to `EchoStreamEncoder` and declares
`echo_stream_enc_init_tiny`, `echo_stream_encode_batch`, `echo_stream_flush`
(full diff in `patches/v4_proto_h.patch`).

## Files

* `src/` — exact core copies plus `proto_tiny.c`, `proto.h` (extended),
  `bench.c`, `corebench.c`.
* `Makefile` — builds `echo_core` (unmodified core framing) and `echo_v0`…
  `echo_v4` (`-DTINY_MODE=n`).
* `gen.py`, `bench.py` — corpus and full measurement harness.
* `measurements.json`, `bench.log` — raw measured bytes/times and console log.
* `patches/v4_vs_core.patch`, `patches/v4_proto_h.patch` — full diffs of the
  best variant.
