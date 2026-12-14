# Echo

Predictive-residual compressor for machine-generated traffic: a context-mixing predictor plus fast codecs, with a session transport layer (multi-stream framing, loss repair, digests).

Both endpoints run the same fixed-point model, so **no model, dictionary or statistics are ever transmitted** - only the residual bits. One predictor persists across all messages and streams of a session.

## Results vs zstd 1.5.7

Measured on a Raspberry Pi 4B (Cortex-A72, 4 cores). Full tables in [PERFORMANCE.md](docs/PERFORMANCE.md); every experiment is in [SPEC.md](docs/SPEC.md).

| dimension | Echo | zstd | |
|---|---|---|---|
| enwik8 (100 MB) `auto` | **24,283,695 B** | 25,272,471 B (-22) | 3.9% smaller |
| enwik8 8 MB slice `auto` | **2,115,606 B** | 2,365,824 B (-22) | 10.6% smaller |
| enwik8 8 MB `elzai` (high-ratio speed) | **2,363,346 B @ 24 MB/s** | 2,365,824 B (-19) @ 85 MB/s | zstd-class size, ~20x faster than PPM |
| enwik9 1 GB `long` | **202,611,221 B** | 213,721,214 B (-22) | 5.2% smaller |
| Canterbury (11 files), best point | wins 11/11 | | 20.8% smaller aggregate |
| Calgary (18 files), best point | wins 16/18 | | 12.8% smaller aggregate |
| Silesia (12 files), best point | wins 9/12 | | 8.7% smaller aggregate |
| fast tier vs zstd -1 | **3.2-7.1% smaller** | | Canterbury+Calgary / Silesia / enwik8 |
| parallel decode, 4 threads | **1,093 MB/s** | 388 MB/s | |
| numeric streams `auto` | **285,435 B** | 588,193 B (-19) | 2.06x smaller |
| scorecard | **16 wins, 1 tie** | | 17 dimensions, `bench/bench_scorecard.py`; no remaining loss |

**Limitations, plainly:** the CM/PPM profiles decode roughly 100x slower than zstd (0.3-0.7 MB/s vs hundreds; the opt-in `long` profile decodes 1 GB at 0.88 MB/s), though the new `elza` coder (`elzai:KB`) reaches zstd -19-class size at 24 MB/s single-thread / 59 MB/s on 4 threads; peak memory is higher than zstd for small inputs (512 B - 1 MiB: 3.7-9.6 MB vs 2.5-3.9 MB after the 2026-12-12 memory integration), lower at large ones; on Silesia `auto` still loses nci (+19.2%), ooffice (+5.6%) and samba (+0.8%), though the opt-in `nci`/`bin`/`long` profiles now beat zstd -22 on all three. Echo targets low-bandwidth links and storage where ratio matters more than decode CPU - or use the fast tier (`zfast`/`zf4`) when it doesn't.

## Build and test

```sh
make            # build ./echo (and ./echo_text)
make test       # coder, protocol, session, round-trip/fuzz, parallel, corruption suites
make tear-test  # Tear property tests (needs bun; see tests/tear/README.md)
make socks-test # SOCKS5 end-to-end cases
```

## Use

```sh
./echo enc INPUT OUT            # auto: smallest of all modes
./echo enc INPUT OUT max        # context-mixing predictor, full model
./echo enc INPUT OUT bin        # binary/executable CM (opt-in; below zstd -22 on ooffice)
./echo enc INPUT OUT long       # long-range CM for big text (opt-in; never worse than auto)
./echo enc INPUT OUT nci        # fixed-column records (opt-in; below zstd -22 on nci)
./echo enc INPUT OUT elzai:1024 # LZ+CM fast-decode coder (codec 3 in the block container)
./echo enc INPUT OUT elzaf:1024 # same stream, fast encode (+1-2% size)
./echo enc INPUT OUT fast       # reduced model set
./echo enc INPUT OUT numeric    # 16-bit sensor streams
./echo enc INPUT OUT zfast      # fast sequence+rANS codec
./echo enc INPUT OUT zf4        # shared-window tANS codec (faster decode)
./echo enc INPUT OUT turbo      # LZ speed profile
./echo enc INPUT OUT local      # block-structured near-uniform data
./echo dec OUT RESTORED
./echo encpt IN OUT 4          # parallel turbo, 4 threads
./echo decpt IN OUT
```

Which profile for what (all figures measured - see [PERFORMANCE.md](docs/PERFORMANCE.md)):

| data | goal | profile |
|---|---|---|
| anything under ~64 KB | smallest | `auto` |
| text up to ~1 MB | smallest | `auto` (elza's model starts cold, PPM wins) |
| large text/binary | high ratio, 20-60 MB/s decode | `elzai:2048` (use `elzai:8192` on 100 MB+ for better ratio at the same speed class) |
| large data, faster encode | | `elzaf:2048` (5.8x faster encode than `elzai`, +1.4% size) |
| maximum ratio, time no object | | `long` (big text), `bin` (executables), `nci` (record data) |
| throughput | | `zfast`/`zf4`; `pturbo` decodes over 1 GB/s in parallel |

Sessions (ESP/2 framing, per-frame profiles, reorder window, optional FEC):

```sh
./echo senc2 512 fast streams 4 digest 20 < IN > S
./echo sdec2 < S > OUT
./echo senc2 512 fast sync 50 fecq 8 < IN > S   # 2-loss repair per group
./echo senc2 512 smart < IN > S                 # per-message codec choice
```

## Layout

| Path | Purpose |
|---|---|
| `src/` | Codec sources: predictor, codecs, session layer, CLI |
| `tests/` | C test programs, Python suites, Tear property tests |
| `bench/` | Benchmark and corpus-generation scripts |
| `tools/` | Table generator and debug programs |
| `docs/` | [SPEC.md](docs/SPEC.md) (design + full experiment ledger), [PERFORMANCE.md](docs/PERFORMANCE.md), [STRESS_RESULTS.md](docs/STRESS_RESULTS.md) |
| `corpora/` | Standard benchmark corpora (not bundled; see corpora/README.md) |
| `esp32/` | ESP32-S3 porting guide and measured MCU profiles |

## License

MIT - see [LICENSE](LICENSE).
