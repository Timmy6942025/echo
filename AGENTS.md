# AGENTS.md

Echo is a lossless compressor in C11. Both encoder and decoder run the same
fixed-point predictor, so only residual bits go on the wire; the predictor
persists across messages in a session. Read [README.md](README.md) first,
then [docs/ALGORITHMS.md](docs/ALGORITHMS.md) for the codec map and
[docs/OBJECTIVE.md](docs/OBJECTIVE.md) for the rules of progress.

## Build and test

```sh
make                 # builds ./echo and ./echo_text (LTO link takes ~4 min on the Pi 4B)
make test            # C tests (coder, proto, session, bcj, ppm) + Python suites
make stress          # CLI property tests + framed-stream fuzz
make socks-test      # SOCKS5 end-to-end cases
make tear-test       # Tear property tests (needs bun)
make pgo             # profile-guided build (the shipped binary)
```

Test and benchmark corpora live in `tests/data/` (tracked). `corpora/` is
for the standard external corpora (Canterbury, Calgary, Silesia, enwik8/9)
and is not bundled; see `corpora/README.md`.

## Source map (`src/`)

| file | role |
|---|---|
| `echo.c`, `echo.h`, `tables.h` | context-mixing predictor (18 model inputs, logistic mixer, APM/SSE); compiled several times with different `-D` flags and rename headers (`txt_rename.h`, `sm_rename.h`) into `max`, `text`, `small`, `fast`, `lite`, `long`, `bin`, `nci` |
| `ppm_lite.c`, `ppm_lite.h` | PPM with escape coding and update exclusion (`ppmv2`, profile 32); geometry scales with declared input size |
| `elza.c`, `elza.h` | LZ77 + LZMA-style binary arithmetic coder + price-metered DP parse; also compiled as `elza_fast` and `elzaib` (BCJ) |
| `zfast.c`, `zfast.h`, `zfca.h`, `zfca_rename.h` | LZ + Huffman/rANS/tANS fast tier (`zfast`, `zf4`, `zfca`, `zfblk`) |
| `turbo.c`, `pturbo.c` | parallel LZ containers (`encpt`/`decpt`) |
| `numeric.c`, `bcj.c`, `fb.c`, `ranku.c`, `adlit.c`, `fastlz.c`, `plz.c` | numeric delta/varint transforms, executable filter, small codecs |
| `session.c`, `session.h`, `proto.c`, `proto.h` | ESP/2 transport: multi-stream framing, sequence numbers, reorder window, CRC32C + digests, resync, XOR/GF(256) FEC, lean v4 headers (`chdr4`) |
| `cli.c` | CLI and `auto` portfolio selector: bounded trials, strict-< admission, content gates |
| `socks.c`, `socks_cli.c` | SOCKS5 relay over the session layer |

## Invariants

- **Format stability.** New profiles/codecs never change the bytes of an
  existing one; old streams keep decoding. Changing a profile's geometry or
  model changes its streams and needs a new profile id.
- **Byte-identical streams.** Optimisations that do not change the model
  must produce identical output; verify against the old binary or the
  ledger's golden sizes.
- **Evidence, not intuition.** Every change is accepted on measurements:
  exact sizes on more than one corpus, CPU/wall time, true VmHWM memory,
  a zstd comparison at an equivalent setting, roundtrip + `make test`, and
  the command that produced the number. Record integrated and rejected
  experiments in `docs/SPEC.md` (next item number) and update
  `docs/STATUS.md` / `docs/PERFORMANCE.md` when numbers move.
- **Strict-< admission in `auto`.** Trials are bounded by the current best
  and only replace it when strictly smaller, so no corpus regresses.
- **Corrupt input is handled by explicit checks** (digests, bounds checks)
  and fuzz-tested; never crash or misdecode silently.

## Current focus

`docs/GOALS.md` is the goal ledger (a heartbeat automation works the first
unchecked active goal). Active tracks are **B1 Aurora** (Brotli-class
LZ77 + context-modeled static entropy) and **B5 Envelope selector**;
B2/B3/B4/B6 are parked. `docs/ARCHITECTURE.md` has the audit and gates.

## Working directories

`swarm/`, `experiments/`, `research/` and `attic/` are local scratch trees
(gitignored, not tracked). Keep new experiments there or in
`/home/timmy/tmpbuild/<lab>`; do not add them to git. Build outputs
(`*.o`, `echo`, `echo_text`, test binaries, `*.zf`, `out_*.txt`) are
gitignored too.
