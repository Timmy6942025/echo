# Swarm 06 — Faster Huffman encode in `fastlz.c` (byte-identical output)

## Goal

Make the Huffman/LZ77 **encode** path in `fastlz.c` faster while keeping the
compressed output **byte-for-byte identical** to the baseline. Focus areas:
`bw_sym`/`bw_put` (bit writer), `huff_enc_init` packed representation, and the
`ll_code`/`ml_code` linear scans.

All work was confined to `/home/timmy/echo/swarm/s06/`. The pristine baseline
lives in `base/fastlz.c`; the optimized file is `fastlz.c`. No core files were
touched.

## What changed

1. **`ll_code` / `ml_code` → compile-time lookup tables.** The old code did a
   linear scan of `LL_BASE[49]` / `ML_BASE[40]` on every symbol. Added two
   `static const uint8_t[1024]` tables (`LL_CODE`, `ML_CODE`), run-length
   expanded at compile time from the same base arrays. Values ≥1024 fall back
   to the original scan, so semantics are unchanged for all inputs. Verified
   exhaustively against the old scan for every `l` in `0..524288` (LL) and
   `0..65535` (ML) — `verify_tables.c` prints `tables OK`.

2. **Bit writer flushes 32-bit words, not single bytes.** `bw_put` now accumulates
   into the 64-bit buffer and emits a single 32-bit store (`st32`) when ≥32 bits
   are pending, instead of a per-byte loop. `bw_flush` emits the remaining
   `ceil(n/8)` bytes. The bounds-limited slow path reproduces the original
   "drop bytes once `p == end`" behaviour, so output bytes are identical even
   on a tight destination buffer.

3. **`huff_enc_init` packed representation.** Removed the write-only `code[256]`
   and `len[256]` mirrors from `HuffEnc`; only `packed[256] = (len<<16) |
   revbits(code,len)` remains. `bw_sym` already loaded only `packed`, so this
   removes ~2560 dead stores per compress with no effect on the bitstream.

## Size + byte-exactness

Profile: `lz` (`hashBits=11 candidates=4 minMatch=5 lazy=2 reps=8 insLimit=4
hashBytes=8 ofExact=2`), exactly as in `cli.c`.

| file | bytes | compressed size (base = opt) | compressed MD5 (base = opt) |
|---|---:|---:|---|
| telemetry.txt | 177,500 | 32,017 | `8ba748ce5dabd70c9836b20fffeda5fc` |
| tele2.txt | 373,835 | 96,764 | `bdd461d1178772b43ebd6957d7e9645e` |
| text.txt | 400,000 | 70,719 | `a275a9c27bd4a1a1ec55185b8b91446f` |
| binary.bin | 300,000 | 165,788 | `bab9ddd327ff7975181e9321840cb56f` |

All four compressed outputs are **byte-identical** (`cmp -s` and MD5 match).
Round trips were verified byte-exact (`FLZ_decompress` output == input) on
every run.

## Encoding speed — deterministic instruction counts

Wall-clock timing is unreliable here (the machine is shared with other swarm
agents; load average 9–14 on a 4-core Pi 4B, schedutil governor). The primary
metric is therefore **dynamic retired-instruction count** measured with
`valgrind --tool=callgrind` (`summary: Ir`) for one `FLZ_compress` call per
file. Both versions are linked into the same `onecomp` binary; only the public
symbols of the baseline are renamed (`-DFLZ_*=base_*`). Counts are reproducible
to ±5 instructions out of 24–63 million.

| file | base instructions | opt instructions | speedup |
|---|---:|---:|---:|
| telemetry.txt | 24,032,821 | 21,412,298 | **1.1224×** |
| tele2.txt | 53,861,127 | 47,858,110 | **1.1254×** |
| text.txt | 32,454,436 | 29,990,896 | **1.0821×** |
| binary.bin | 62,993,881 | 59,162,865 | **1.0648×** |

Instruction reduction: **8.9%–12.5%** depending on input.

For attribution, measured incrementally:
- bit-writer change alone: 1.008×–1.018×
- adding `ll_code`/`ml_code` tables: 1.061×–1.121× (the dominant win)
- `huff_enc_init` cleanup: ~+0.004×

## Encoding speed — wall-clock MB/s (noisy)

Measured with a paired A/B harness (`dual_wall.c`), interleaving base and opt
batches, median of 9 pairs × 4 compressions each. These numbers are affected by
the heavy shared-machine load and should be read as indicative only; the
instruction-count table above is the reliable comparison.

| file | base MB/s | opt MB/s | ratio |
|---|---:|---:|---:|
| telemetry.txt | 3.551 | 3.880 | 1.093× |
| tele2.txt | 4.245 | 3.977 | 0.937× |
| text.txt | 6.971 | 8.796 | 1.262× |
| binary.bin | 3.253 | 3.789 | 1.165× |

(An earlier, less-loaded run of the standalone bench gave baseline
telemetry ≈ 12.1 MB/s, text ≈ 21.3 MB/s; absolute MB/s varies strongly with
machine load.)

## Patch

Full unified diff is in `fastlz_optimization.patch` (145 lines). Applied against
`base/fastlz.c` it produces `fastlz.c`. Summary:

```diff
+/* compile-time lookup tables */
+#define LT_SIZE 1024
+static const uint8_t LL_CODE[LT_SIZE] = { 0,1,...,R256(32) };
+static const uint8_t ML_CODE[LT_SIZE] = { R4(1),2,...,R256(24) };
 static inline int ll_code(uint32_t l) {
-    int hi = NLL - 1;
-    if (l >= LL_BASE[NLL]) return NLL - 1;
-    for (int i = 0; i < NLL; i++) if (l < LL_BASE[i + 1]) return i;
+    if (l < LT_SIZE) return LL_CODE[l];
+    if (l >= LL_BASE[NLL]) return NLL - 1;
+    for (int i = 0; i < NLL; i++) if (l < LL_BASE[i + 1]) return i;
 }
 static inline int ml_code(uint32_t l) {
+    if (l < LT_SIZE) return ML_CODE[l];
     ...
 }

 typedef struct {
-    uint16_t code[256];
-    uint8_t  len[256];
-    uint32_t packed[256];
+    uint32_t packed[256];   /* (len<<16)|revbits(code,len) */
 } HuffEnc;

 static void huff_enc_init(HuffEnc *h, const uint8_t *len, int nsym) {
-    memset(h->code, 0, sizeof(h->code));
-    memset(h->len, 0, sizeof(h->len));
     ...
-        h->code[s] = c; h->len[s] = len[s];
 }

+static inline void bw_store32(BitW *b, uint32_t v) { /* 1 store or byte-fallback */ }
 static inline void bw_put(BitW *b, uint32_t v, int n) {
-    b->buf |= (uint64_t)v << b->n;
-    b->n += n;
-    while (b->n >= 8) { if (b->p < b->end) *b->p++ = (uint8_t)b->buf;
-                        b->buf >>= 8; b->n -= 8; }
+    uint64_t buf = b->buf | ((uint64_t)v << b->n);
+    int nb = b->n + n;
+    if (nb >= 32) { bw_store32(b, (uint32_t)buf); buf >>= 32; nb -= 32; }
+    b->buf = buf; b->n = nb;
 }
 static void bw_flush(BitW *b) {
-    if (b->n > 0) { if (b->p < b->end) *b->p++ = (uint8_t)b->buf;
-                    b->buf = 0; b->n = 0; }
+    /* emit ceil(n/8) remaining bytes */
 }
```

## Reproduction

```sh
cd /home/timmy/echo/swarm/s06
make base-run opt-run compare   # wall-clock + byte comparison
./final.sh                      # writes final-results.txt (build + md5 + callgrind + dual)
./wall.sh                       # writes wall-results.txt
./verify_tables                 # "tables OK"
diff -u base/fastlz.c fastlz.c  # the patch
```

Files: `fastlz.c` (optimized), `base/fastlz.c` (pristine),
`fastlz_optimization.patch`, `RESULTS.md`, `bench.c`, `dual.c`, `dual_wall.c`,
`onecomp.c`, `verify_tables.c`, `Makefile`, `final.sh`, `wall.sh`,
`final-results.txt`, `wall-results.txt`, `icount_rest.txt`.
