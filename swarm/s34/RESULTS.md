# Agent 34 — ARMv8-A NEON survey for `fastlz.c` / `fb.c`

Target: native ARMv8-A (Cortex-A72, `aarch64`, `+asimd +crc32`, gcc 14.2).
All work is confined to `/home/timmy/echo/swarm/s34/`; core files were only read,
never edited. `core/` holds pristine copies, `neon/` holds the modified copies.

## 1. Survey of candidate intrinsics

| Intrinsic / feature | Where it could apply | Assessment |
|---|---|---|
| `vld1q_u8` / 128-bit loads | `fastlz.c:match_len` (two 64-bit loads + `ctzll` per 8 bytes), literal-copy loop, `mc_insert` slot shifts; `fb.c` count halving on rescale | `match_len` is the only hot, vector-shaped loop. Literal copy is dwarfed by frequency counting + bit packing. Rescale runs once per 8192 symbols. |
| `vceqq_u8` + `vminvq_u8` + `vbslq_u8` | first-mismatch search in `match_len`: equality mask, then horizontal min of `vbsl(neq, lane_idx, 255)` gives the exact first differing lane | Single 16-byte block per iteration and one reduction; preserves byte-exact length. **Chosen.** |
| `vqtbl1q_u8` (table lookup) | `revbits` (Huffman table build, init only); Huffman decode `table[idx]` (2048 entries, too large for a 16-byte table); `fb` `invt`/`invd` (32-bit random lookups) | No hot-path target. Huffman decode lookup is scalar and inherently random. |
| `vcntq_u8` / `vaddvq_u8` (population count) | Could form a movemask for `match_len` (slower than `vminvq_u8` here); no popcount in the fb hot loop (`of_code` uses `__builtin_clz`, rare) | Redundant with the min-reduction approach. |
| `vaddvq_u16` (horizontal sum) | `fb.c` group-sum recompute (16 × uint16) after rescale | Rescale is ~1/8192 symbols; negligible. |
| `__builtin_prefetch` / `prfm` | `fastlz` hash table (32 KB for `lzs`, 256 KB for `lz`, both within the 1 MB L2); `fb` order-3 `cnt[c]` rows (512 B) | Next match position depends on the just-computed hash; next fb context depends on the just-decoded symbol. Too little lead time to be useful. |

**Top idea:** replace the 64-bit `match_len` inner loop with a 128-bit NEON block
compare (`vld1q_u8` × 2, `vceqq_u8`, `vminvq_u8`) plus a `vbslq_u8`+`vminvq_u8`
first-lane refinement, keeping the original scalar tail for byte-exactness.

## 2. Implementation

`neon/fastlz.c` differs from `core/fastlz.c` only in `match_len()` and the
`<arm_neon.h>` include. Both variants are compiled with the same flags:
`-O3 -march=native -funroll-loops -std=gnu11`. `fb.c` is identical in both
builds and serves as a control.

```c
while (i + 16 <= max) {
    uint8x16_t eq = vceqq_u8(vld1q_u8(a + i), vld1q_u8(b + i));
    if (vminvq_u8(eq) == 0xff) { i += 16; continue; }
    uint8_t first = vminvq_u8(vbslq_u8(vmvnq_u8(eq), lane_idx, allff));
    return i + first;
}
```

## 3. Measurements

(Filled in below by `run_all.sh`; see `results/measurements.log` for raw output.)

## 4. Verdict

(Pending.)
