# Agent 25 — CRC32C overhead in proto.c / session.c / fastlz framing

**Platform:** aarch64 Cortex-A72, 1.8 GHz, flags `fp asimd evtstrm crc32 cpuid`
(hardware CRC32C available; PMULL/`crypto` **not** available). GCC 14.2.
**Host condition:** heavily loaded (loadavg 16–18 from sibling swarm agents).
All timings therefore use `CLOCK_THREAD_CPUTIME_ID` (CPU time, immune to
descheduling), pinned with `taskset -c 0`, best of 3–5 repetitions.
Core sources were **copied** into this workspace and never edited in `/home/timmy/echo`.

## 1. Where CRC32C actually runs

| Site | When | Data covered |
|---|---|---|
| `proto.c:echo_stream_encode` / `echo_stream_decode` | `ECHO_PROFILE_ROBUST` only | plaintext `msg` / decoded `plain` (4-byte trailer) |
| `session.c:echo_session_send` / `decode_one` | `wire == ECHO_PROFILE_ROBUST` only | plaintext `msg` / decoded `plain` (4-byte trailer) |
| `fastlz.c` (FLZ_compress/FLZ_decompress) | never | no checksum of its own |
| `ECHO_PROFILE_COMPACT` | never | **CRC already skipped entirely** |

So "fastlz framing" CRC cost is entirely the `session.c` robust-wire trailer;
FLZ itself adds none. The compact profile already implements the
"skip CRC" strategy — the measurements below quantify what that saves.

The stock build (`-O3 -march=native -flto`) compiles `echo_crc32c` to
`crc32cx` (ARMv8 CRC32C) via `__crc32cd`. Verified by disassembly:
`9acd5c42 crc32cx w2, w2, x13` etc. GCC unrolls the main loop 8×, but the
accumulator is a true RAW dependency chain, so throughput is latency-bound.

## 2. Microbenchmark: `echo_crc32c` ns/byte (CPU time, best-of-5)

All four implementations were cross-checked to produce identical CRC32C on
all three sizes (`f2f88dc3`, `b55d8d18`, `303b6490`).

| implementation | 1 KB ns/B | 64 KB ns/B | 1 MB ns/B |
|---|---:|---:|---:|
| software table (portable fallback) | 4.519 | 4.638 | 4.671 |
| **hardware `crc32cx` = current core** | **0.155** | **0.145** | **0.664** |
| hardware, 2-way batch + fold table | 0.167 | 0.146 | 0.610 |
| hardware, 4-way batch + fold table | 0.178 | 0.152 | 0.584 |

Derived GB/s (hardware core): 6.45 / 6.89 / 1.51 GB/s for 1 KB / 64 KB / 1 MB.
The 1 MB drop is L2-capacity/DRAM effects (Cortex-A72 has 1 MB L2).

**Conclusion on the three candidate techniques:**

* **ARM CRC instructions:** already enabled in the core. 29–32× faster than
  the software table at 1 KB/64 KB, 7× at 1 MB. Nothing to add here.
* **Batching (2/4 independent `crc32cx` chains combined with software
  GF(2) fold tables):** 8–15% *slower* at 1 KB/64 KB (fold-table lookups cost
  more than the latency saved), ~12% *faster* at 1 MB (four chains overlap
  cache misses). Only worth it above ~512 KB, and requires 64 KB of static
  fold tables — marginal for an embedded codec. Patch provided as opt-in.
* **Skipping CRC in compact profile:** already the default; end-to-end
  savings quantified in §3.

## 3. End-to-end impact (1 KB / 64 KB / 1 MB messages)

*Filled from `e2e_out.txt` once the run completes.*

## 4. Files

* `crcbench.c` — microbenchmark + correctness cross-check of all CRC variants.
* `e2ebench.c` — end-to-end ESP/1 (proto.c) and ESP/2 LZ (session.c) harness.
* `bench_out.txt`, `e2e_out.txt` — raw outputs (timings are best-of-N CPU ns).
* `crc32c.patch` — recommended small tail fast-path.
* `crc32c_batched.patch` — experimental opt-in batching for ≥512 KB frames.
