# Echo — predictive-residual transport protocol

A stateful transport compressor for machine-generated traffic. Both endpoints
run an identical fixed-point predictor; **no model, dictionary or statistics
are ever transmitted**. One predictor persists across all messages and all
logical streams of a session.

Research prototype, developed and measured on a Raspberry Pi 4B (8 GB).
Full design, measurements and limitations: [SPEC.md](SPEC.md).

## Results in brief

| | Echo | zstd -19 | xz -9 |
|---|---:|---:|---:|
| Telemetry, 177 KB | **13,816 B** | 24,134 B | 16,824 B |
| Target domain¹, 2.44 MB | **387,565 B** | 551,031 B | 480,996 B |
| All 10 corpora, 3.75 MB | **871,199 B** | 1,045,843 B | 953,716 B |

¹ telemetry, MQTT telemetry, logs, JSON, dense CSV — 29.7 % smaller than zstd -19.

**2–3× achieved on smooth sensor streams.** Echo's numeric profile codes
16-bit value deltas instead of bytes: **2.14× smaller** than zstd -19 on a
single ±1 sensor walk and **4.60×** on four interleaved sensors, at
30–40 MB/s (`python3 bench_numeric.py`).  `auto` additionally tries a
16-bit delta transform and a zigzag-varint transform, both coded by the MAX
predictor, which handle broad or small deltas.  Across the five numeric
corpora it is **285,450 B vs 588,193 B** for zstd -19 (**2.06×**), including
noisy sine and held-value staircases. The explicit `numeric` profile itself
now beats zstd -19 on all five numeric corpora (1.61×–4.60×; 292,332 B).

On the reproducible 17-dimension scorecard (`python3 bench_scorecard.py`),
Echo wins 16 and ties 1: size (all corpora, target domain and segmented
data), numeric streams, tiny-message size and latency, peak RSS at both size
and speed profiles, binary size, shared-library dependencies, incompressible
size, bulk encode/decode, model bytes, session features, and 4-thread
throughput. The single tie is determinism — both tools are deterministic.

The `local` profile handles near-uniform data made of short blocks with
small, changing alphabets. `segments.bin` drops from a raw fallback
(400,004 B) to **163,602 B**, 48.5 % below zstd -19's 317,720 B.

`auto` now also trials LZ and (bit-entropy-gated) predictor candidates
behind the high-byte-entropy gate, with overlapping LZ matches
(`len > offset`, previously capped) in the trial. `bitstream.bin` goes
362,292 → **156,359 B** (now 1.43× smaller than zstd -19), the periodic
LFSR stream drops from a 20,000,005 B raw fallback to **923 B** (2.12×
smaller than zstd -19, in 0.05 s), tiny-alphabet grammar data codes to
**4,558 B** vs zstd -19's 4,588 B, and 30 MB of repeated source to
**66,276 B** (zstd -19: 62,826 B) with `auto` encode cut 110 s → 19 s by
running the predictor bounded by the LZ trial length. Main-corpus
outputs are unchanged. `auto` also trials the FAST drop-mask
predictor (bounded by the current best length, admitted only when
strictly smaller; prefix-gated above 16 KiB) — worth −8.4% on
smooth16 and −4.7% on numeric sensor data, where the high-order
sparse models hurt.

On the speed path, `turbo` now beats zstd -1 encode and decode on all five
bulk corpora: encode 1.32–2.02× and decode 1.52–2.91×, using a 4 KB
CRC32C-hashed match table. Its stream is larger than the size path's, as
expected for the speed profile; `auto` remains the size path.

**Universal 3× is impossible** (`python3 proof_impossible.py`): `random.bin`
has 7.999 bits/B measured entropy, so a 3× win over zstd would require
compressing 200,000 random bytes into 66,673 bytes.

**The 2–5× general aspiration is NOT met.** With zstd used optimally (one stream,
trained dictionary, every byte counted), Echo is **0.92–1.08×** its size —
roughly parity. An apparent 2.88–6.30× win only appears when zstd is forced
into per-message mode, where its per-frame overhead dominates; that comparison
was retracted. `telemetry.txt` is already at 1.028× its Shannon floor, so 2×
over zstd is mathematically impossible there. See SPEC.md §8.2.

Echo now **beats** zstd on all 10 standard corpora, including prose (+5.0 %),
source (+3.8 %), executables (+4.6 %) and random data (by 15 B, effectively
a tie), plus segmented block data via `local` (-48.5 %).
The prose/source margins are thin, and Echo is much slower per byte
(0.31–0.35 MB/s on the Pi for the size path). It targets low-bandwidth links
where airtime dominates CPU time. See SPEC.md §8.

## Build and test

```sh
make              # build ./echo
make test         # 400K coder cases + protocol + session + round-trip/fuzz + parallel container
make socks-test   # 20 SOCKS5 end-to-end cases
make tables       # regenerate frozen integer LUTs
```

## Use

```sh
# File compression (8-byte big-endian header; compact raw frames are 1–4 B)
./echo enc INPUT OUT             # auto (smallest)
./echo enc INPUT OUT fast        # ~4% faster, +0.22% size
./echo enc INPUT OUT lite        # ~1.25x faster, +14% size
./echo enc INPUT OUT numeric     # 16-bit sensor streams, 2-4.6x vs zstd
./echo enc INPUT OUT delta       # 16-bit deltas + MAX predictor (noisy sensors)
./echo enc INPUT OUT varint      # zigzag delta varints + MAX (walks, staircases)
./echo enc INPUT OUT raw         # incompressible data, no expansion
./echo enc INPUT OUT auto        # pick the best mode automatically
./echo enc INPUT OUT byte        # fast order-3 byte coder (7-15 MB/s)
./echo enc INPUT OUT lz          # LZ77 + Huffman coder (12-25 MB/s)
./echo enc INPUT OUT o5          # order-5 quantised coder, best on telemetry
./echo enc INPUT OUT turbo       # LZ4-style speed profile (no entropy stage)
./echo enc INPUT OUT zfast       # sequence+rANS codec; beats fastx on size/enc/dec (20 corpora)
./echo enc INPUT OUT local       # block-structured near-uniform data
./echo enc INPUT OUT small       # small-input tuned predictor (auto trials it <=4 KiB)
./echo encpt IN OUT 4            # parallel turbo, 4 threads (PTB1 container)
./echo decpt IN OUT              # parallel decode
./echo_text enc INPUT OUT        # text-tuned binary (beats zstd -19 on source.txt)
./echo enc IN OUT local         # native small-alphabet block mode (segments.bin)
./echo dec OUT RESTORED

# ESP/1 stream, simple framed messages
./echo senc 512 < IN > S
./echo sdec < S > OUT
./echo senc 512 robust sync 50 < IN > S
./echo sdec robust < S > OUT

# ESP/2 multi-stream session (global ordering, reorder buffer, digests)
./echo senc2 512 fast streams 4 digest 20 < IN > S
./echo sdec2 < S > OUT
# optional XOR parity repair: one parity frame per 8 data frames.
# Measured lossy-link optimum (SPEC sweep): sync 50 + fecm 8 —
# seg-eff@5% ≈2.8 vs 2.56 seed-matched for sync 25, at 11% fewer
# wire bytes; the tradeoff is a longer resync gap after an
# unrepaired loss (up to 50 frames vs 25).
./echo senc2 512 fast sync 50 fec 8 < IN > S
./echo senc2 512 fast sync 50 fecm 8 < IN > S   # compact-metadata parity
./echo senc2 512 fast sync 50 fecq 8 < IN > S   # + GF(256) Q parity: repairs 2 losses/group
# fecq wins at >=5% frame drop (seg-eff 3.06 vs fecm 2.81 measured);
# below ~3% drop fecm's lower overhead wins — pick per link quality.
# At ~1% drop sparse parity wins instead (fecm 16: seg-eff 4.20 vs
# fecm 8's 4.00 measured, at 6.5% fewer wire bytes):
./echo senc2 512 fast sync 50 fecm 16 < IN > S  # low-loss links (~1% drop)
# Or let fecma pick by expected drop rate in permille (<=10 fecm16,
# 11-24 fecm12, 25-34 fecm8, >=35 fecq8; explicit fec tokens win).
# Measured 64 B-message, 512/sync200, 4096/sync10, 4096/sync50
# (25-34 permille), 4096/sync200 (20-29 permille), and sync10
# fecm4 cells (64B >=20 permille; 128-512B >=35 permille) have
# seg-eff overrides (see SPEC.md); other combos use the base table:
./echo senc2 512 fast sync 50 fecma 10 < IN > S
# Compact version-3 frame headers (varint seq/stream + packed
# profile byte; receivers need version-3-aware decoders):
./echo senc2 64 fast chdr < IN > S              # -4 B/frame at 64 B msgs
```

## Extras

- `socks.c` / `socks_cli.c` — SOCKS5 proxy + Echo relay. Run `./socks_cli
  --relay` then `./socks_cli`, or `python3 socks_test.py`.
- `esp32/` — measured MCU profiles, porting guide, build and bench scripts.
  `balanced` fits 8 MB PSRAM and keeps 92–96 % of full compression.
- `session.h` / `session.c` — ESP/2 framing, 64-slot reorder window,
  per-frame model profile, session transcript digest, and optional
  XOR parity (`fec`) repair of single-frame losses per group.
- `tools/dumptables.c` — regenerates `tables.h` so the codec never calls
  `libm` (bit-exact across builds).

## Layout

| Path | Purpose |
|------|---------|
| `SPEC.md` | Full protocol spec, measurements, limitations, audit fixes |
| `echo.h` / `echo.c` | Predictor, match models, APM, range coder, runtime profiles |
| `proto.h` / `proto.c` | ESP/1 framing, CRC32C, SYNC/loss handling |
| `session.h` / `session.c` | ESP/2 multi-stream session layer |
| `cli.c` | File and stream CLI |
| `socks.*`, `esp32/` | Proxy and MCU profile |
| `tables.h`, `tools/` | Frozen integer LUTs |
| `test.py`, `codertest.c`, `prototest.c`, `sessiontest.c`, `socks_test.py` | Verification |
| `bench.py`, `bench_all.py`, `gen_data*.py` | Benchmarks and corpora |
| `bench_pareto.py` | Standard-corpus Pareto benchmark (size/encode/decode/RSS vs zstd levels) |
| `STRESS_RESULTS.md`, `stress.py`, `longtest.c`, `stream_fuzz.py` | Adversarial stress |

## Standard corpora

The benchmark corpora (Canterbury, Calgary, Silesia, enwik8/9) are not
included; `corpora/README.md` lists their official sources. After fetching
them, `python3 bench_pareto.py` measures every file for size, encode/decode
time and peak RSS against zstd levels 1-22 and marks the Pareto frontier.

Headline results on standardized data: Echo's best point is 11.0 % smaller
than zstd's best on Canterbury and 3.9 % on Calgary, roughly level on Silesia
aggregate (5/12 files won; zstd wins the rest), and larger than zstd -22 on
enwik8 (+17.4 %). Decode is much slower than zstd (100x+ on the predictor
profiles). The size edge that holds on the project corpora does not
generalize to large mixed-media data.

## License

MIT - see [LICENSE](LICENSE).
