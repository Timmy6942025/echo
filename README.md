# Echo

[![License: MIT](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE)
[![Language: C11](https://img.shields.io/badge/language-C11-blue.svg)](src)
[![Platforms](https://img.shields.io/badge/platforms-Linux%20%7C%20macOS%20%7C%20ESP32--S3-lightgrey.svg)](esp32)
[![Docs](https://img.shields.io/badge/docs-SPEC.md-informational.svg)](docs/SPEC.md)

Echo is a lossless compressor built around one idea: **both ends run the same
predictor, so no model, dictionary or statistics are ever transmitted - only
the residual bits.** One fixed-point context-mixing predictor persists across
every message and stream of a session, which suits machine-generated traffic
(logs, telemetry, records, text) and makes streaming cheaper than stateless
formats: there is no model to re-learn or send per frame.

Around the predictor sit a family of codecs plus a session transport layer
(multi-stream framing, reorder buffering, loss repair, digests, SOCKS5 relay).

## Quick start

```sh
make                        # builds ./echo (and ./echo_text)
./echo enc file.txt file.echo
./echo dec file.echo file.txt
```

`auto` (the default) picks the smallest profile for the input. Explicit
profiles when you know what you want:

```sh
./echo enc in out max          # full context-mixing model, smallest
./echo enc in out elzai:2048   # LZ+CM: zstd -19-class size, 20-70 MB/s decode
./echo enc in out elzai:2048:8 # same, 8 DP passes (smaller, slower encode)
./echo enc in out aurora        # LZ77 + context-modeled static Huffman: zstd -19-class size at ~100 MB/s decode
./echo enc in out ppmv2        # PPM v2: best text ratio, table/pool scale with input
./echo enc in out elzaib:1024  # elza + executable (BCJ) filter
./echo enc in out zfast        # fast sequence + rANS tier
./echo enc in out prism        # structured records: CSV / key=value log / JSONL transform
./echo enc in out helix:1024   # v5 block container: ZF4 sub-blocks, parallel decode
```

## Results vs zstd 1.5.7

Measured on a Raspberry Pi 4B (Cortex-A72, 4 cores), single thread unless
noted. Full tables and methodology in [docs/PERFORMANCE.md](docs/PERFORMANCE.md);
every experiment is in [docs/SPEC.md](docs/SPEC.md).

| workload | Echo | zstd | |
|---|---|---|---|
| enwik8 (100 MB), `auto` | **22,670,476 B** | 25,272,471 B (-22) | 10.3% smaller |
| enwik8 8 MB, `auto` | **2,082,697 B** | 2,365,824 B (-22) | 12.0% smaller |
| enwik8 8 MB, `elzai` | **2,363,346 B @ 24 MB/s** | 2,365,824 B (-19) @ 85 MB/s | zstd-class size, ~20x faster than PPM |
| enwik8 8 MB, `aurora` | **2,368,945 B @ 94-95 MB/s** (best 105.5) | 2,365,824 B (-19) @ 85 MB/s | zstd-class size and speed, 4x faster decode than elza |
| enwik9 (1 GB), `long` | **202,611,221 B** | 213,721,214 B (-22) | 5.2% smaller |
| enwik9 (1 GB), `ppmv2` | **186,371,543 B** | 213,721,214 B (-22) | 12.8% smaller |
| Canterbury (11 files) | wins 11/11 | best point per file | 21.6% smaller aggregate |
| Calgary (18 files) | wins 16/18 | best point per file | 12.8% smaller aggregate |
| Silesia (12 files) | wins 12/12 | best point per file | 12.0% smaller aggregate |
| fast tier vs zstd -1 | **3.2-7.1% smaller** | | Canterbury+Calgary / Silesia / enwik8 |
| parallel decode, 4 threads | **1,005 MB/s** | 344 MB/s | zstd's decoder is single-threaded |
| numeric sensor streams | **285,435 B** | 588,193 B (-19) | 2.06x smaller |
| structured records, `prism` | **33,718 / 46,912 B** | 75,792 / 162,713 B (-19) | tele2 / numeric.bin: 2.25x / 3.47x smaller, -30.7% / -34.6% vs auto |
| fixed-width timestamps (1 MiB, `ts64_gaps`) | **7,983 B** | 455,207 B (-22) | 57.0x smaller |
| 12-byte telemetry records (1 MiB, `sensor_frame12`) | **6,472 B** | 124,254 B (-22) | 19.2x smaller |
| PCM audio (1 MiB, `pcm16_audio`) | **517,769 B** | 912,531 B (-22) | 1.76x smaller |
| project scorecard | **16 wins, 0 losses, 1 tie** | | 17 dimensions, `bench/bench_scorecard.py` |

## Which profile for what

| data | goal | profile |
|---|---|---|
| anything under ~64 KB | smallest | `auto` |
| text up to ~1 MB | smallest | `auto` (PPM wins while elza's model is cold) |
| large text/binary | high ratio, 20-70 MB/s decode | `elzai:2048` (bigger blocks on 100 MB+: `elzai:8192`) |
| large data, faster encode | | `elzaf:2048` (5.8x faster encode, +1.4% size) |
| high-ratio, ~100 MB/s decode | | `aurora` (8 MB blocks; `aurora:KB` for smaller blocks) |
| executables, best ratio | | `elzaib:KB` (fast decode) or `bin` (slower, CM) |
| maximum ratio, time no object | | `ppmv2` (big text), `long`, `bin` (executables), `nci` (records) |
| CSV / key=value logs / JSONL records | smallest | `auto` (prism trial) or explicit `prism` |
| fixed-width timestamps/counters, 12/16-byte records | smallest | `auto` (bounded `fwdelta` trial) |
| throughput | | `zfast` / `zf4`; `pturbo` decodes over 1 GB/s in parallel |
| parallel fast decode | | `helix:KB` (v5 ZF4 sub-blocks; 4.33x critical-path scaling at +0.34% vs zfast) |

Other profiles: `fast`, `lite`, `text`, `small`, `numeric`, `turbo`, `local`,
`byte`, `o5`, `ppm`, `delta`, `varint`, `fwdelta`, `bcj`, `zfblk:KB`, `blocki:KB` (parallel
CM blocks), `helix:KB[:zf4|elza|cm[:DICT_KB[:z]]]` (v5 block container), `prism`
(structured records), `aurora[:KB]` (LZ77 + static Huffman block codec) - see
[docs/PERFORMANCE.md](docs/PERFORMANCE.md) and `src/cli.c`.

## Sessions

The session layer is where the "predictor persists" design pays off:

```sh
./echo senc2 512 fast streams 4 digest 20 < IN > S
./echo senc2 512 fast chdr4 < IN > S             # lean v4 header, -1..-2 B/message
./echo sdec2 < S > OUT
./echo senc2 512 fast sync 50 fecq 8 < IN > S   # repair 2 losses per group
./echo senc2 512 smart < IN > S                 # per-message codec choice
```

## How it works

- **Predictor** (`src/echo.c`): a fixed-point context-mixing model (18 model
  inputs, logistic mixer, APM/SSE stages). Encoder and decoder run the exact
  same integer arithmetic, so the decoder never needs the model.
- **PPM-lite** (`src/ppm_lite.c`): order-N byte model with escape estimation;
  the ratio king on text.
- **elza** (`src/elza.c`): LZ77 with an LZMA-style binary arithmetic coder and a
  price-metered optimal parse - the speed/ratio middle tier. Ships as block
  codec 3 in the block container.
- **Aurora** (`src/aurora2.c`): LZ77 with a bt4 match finder and forward DP
  optimal parse, 4 repeat offsets, and context-modeled static Huffman tables
  (16 literal contexts, length/distance contexts) - zstd -19-class size at
  ~100 MB/s decode. Ships as block codec 5 (`aurora[:KB]`).
- **zfast** (`src/zfast.c`): LZ + canonical Huffman / rANS / tANS fast tier.
- **Session** (`src/session.c`, `src/proto.c`): ESP/2 framing, sequence numbers,
  reorder window, CRC32C + periodic digests, explicit resync, FEC.

The format is stable: old streams keep decoding, and new profiles/codecs are
added without changing existing ones. See [docs/SPEC.md](docs/SPEC.md) for the
format and the full experiment ledger.

## Build and test

```sh
make              # build ./echo and ./echo_text
make test         # coder, protocol, session, round-trip/fuzz, parallel, corruption
make tear-test    # Tear property tests (needs bun; tests/tear/README.md)
make socks-test   # SOCKS5 end-to-end cases
make pgo          # profile-guided build (the shipped binary)
```

`./echo_text` is a stdio-only build for constrained targets; `esp32/` has the
ESP32-S3 port and measured MCU profiles.

## Documentation

| file | contents |
|---|---|
| [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) | architecture audit, measured reference envelope, candidate designs and research gates |
| [docs/OBJECTIVE.md](docs/OBJECTIVE.md) | the envelope goal and the rules for what counts as progress |
| [docs/SPEC.md](docs/SPEC.md) | format design + every experiment, integrated or rejected |
| [docs/PERFORMANCE.md](docs/PERFORMANCE.md) | measured vs zstd tables, ratio/speed surface |
| [docs/STATUS.md](docs/STATUS.md) | current verified state and open items |
| [docs/STRESS_RESULTS.md](docs/STRESS_RESULTS.md) | stress and robustness results |

## Compatibility

- The container header is versioned; decoders reject unknown versions and
  unknown codecs cleanly instead of misdecoding.
- Adding a profile or block codec never changes the bytes of an existing one.
- Corrupt input is handled by explicit checks (digests, bounds checks) and is
  fuzz-tested; `make test` includes the corruption suite.

## Limitations, plainly

The CM/PPM profiles decode roughly two orders of magnitude slower than zstd
(0.3-0.9 MB/s vs 34-104 MB/s at zstd -19); `elzai` trades some of that back (24 MB/s single-thread, ~68 MB/s on
4 threads) at zstd -19-class size. Peak memory is higher than zstd on tiny
inputs (512 B: 4.8 MB vs 2.5 MB; 16 KiB: 5.9 MB vs 2.8 MB at zstd -19),
roughly matched at 400 KiB (11.6 MB vs 12.0 MB) and lower on large ones
(enwik8: 388 MB vs 850 MB at zstd -22). On Silesia,
`auto` now beats zstd -22 on all 12 files (e.g. nci 1,614,070 vs
1,664,988; ooffice 2,356,012 vs 2,595,311). `elza`'s block independence costs size at 100 MB+
(+11.3% vs zstd on enwik8). The fixed-width lane delta profile (`fwdelta`,
profile 36) targets 32/64-bit timestamp/counter lanes and 12/16-byte records;
`auto` runs it as a bounded strict-< trial, and it is not a general text codec.
`prism` (structured records) is a reversible
columnar transform coded by the NCI_SG backend: it reaches 33,718 B on
tele2.txt and 46,912 B on numeric.bin (2.25x / 3.47x smaller than zstd -19,
-30.7% / -34.6% vs auto) with exact roundtrip; it applies to inputs up to
4 MiB without NUL bytes, and its decode is the NCI_SG backend decode of the
smaller transformed stream (1.8-12.2x faster than the old auto decode on the
six structured corpora).
Echo targets links and storage where ratio matters
more than decode CPU - or use the fast tier when it doesn't.

## Layout

| path | purpose |
|---|---|
| `src/` | codec sources: predictor, codecs, session layer, CLI |
| `tests/` | C test programs, Python suites, Tear property tests |
| `tests/data/` | test and benchmark corpora used by the suites and bench scripts |
| `bench/` | benchmark and corpus-generation scripts |
| `tools/` | table generator and debug programs |
| `docs/` | objective, spec, performance, status, stress results |
| `corpora/` | standard benchmark corpora (not bundled; see `corpora/README.md`) |
| `esp32/` | ESP32-S3 porting guide and measured MCU profiles |

See [AGENTS.md](AGENTS.md) for the build/test commands, source map and
contribution invariants. Current focus is B1 Aurora and B5 Envelope
selector in [docs/GOALS.md](docs/GOALS.md).

## Contributing

Bug reports and pull requests are welcome. Please run `make test` before
sending a change, and include the measurement that shows the effect - Echo
accepts changes on data, not on intuition (see
[docs/OBJECTIVE.md](docs/OBJECTIVE.md)).

## License

MIT - see [LICENSE](LICENSE).
