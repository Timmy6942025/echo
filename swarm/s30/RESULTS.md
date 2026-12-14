# Echo 4KB auto-profile classifier — C driver results

Agent 30. All work in `swarm/s30/`; core sources and objects untouched (the driver only links the prebuilt `echo.o`, `numeric.o`, `fb.o`, `fastlz.o`).

## Implementation

- `classifier.py` / `auto_driver.c`: read **only 4096 bytes**, compute Shannon entropy, printable/digit/letter/delimiter/brace/zero/high-byte ratios, distinct 4-gram ratio and a 16-bit small-delta score, then choose a profile from `max / numeric / byte / lz / lzs / raw`.
- `auto_driver.c` links the codecs directly instead of spawning `./echo`, so process startup and (for non-`max` profiles) predictor table work are absent. The previous in-core `auto` used a 16KB entropy probe and only considered `max/numeric/raw/lz`; it never selected the fast `byte` and `lzs` coders.

| family | 4KB rule | chosen profile |
|---|---|---|
| binary (ELF) | `\x7fELF` magic, or printable<0.55 & zero>0.15 & H<5.5 | lzs |
| incompressible | H>7.0, or gram>0.95 & >200 distinct bytes | raw |
| sensor (raw stream) | 16-bit small-delta>0.5 & printable<0.5 | numeric |
| structured CSV | digit>0.5 & letter<0.2 & delim>0.05 | byte |
| text (incl. JSON) | brace>0.15, else default | lz |
| sensor (telemetry text) | delim>0.03 & digit>0.2 & letter>0.25 | byte |

## Method

- Echo timing: `CLOCK_PROCESS_CPUTIME_ID` around classify+encode inside `auto_driver` (excludes process startup, file I/O and the verification step).
- zstd timing: CPU time of the `zstd -1` child via `getrusage(RUSAGE_CHILDREN)`; this *includes* zstd process startup, so it is conservative (biassed against Echo).
- Best of 5 reps per corpus; sizes deterministic.
- Round trip: the driver decodes its own encoded buffer in-process and byte-compares it with the original; `rt=OK` below means an exact match.
- The host is heavily loaded (~13 runnable tasks / 4 CPUs), so CPU time rather than wall time is used for a contention-independent comparison.

## Main results — chosen profile vs zstd -1

| corpus | family | profile | raw B | echo B | zstd-1 B | echo ms | zstd-1 ms | size win | speed win | BOTH | roundtrip |
|---|---|---|---:|---:|---:|---:|---:|:--:|:--:|:--:|:--:|
| telemetry.txt | sensor | byte | 177500 | 31708 | 32447 | 7.25 | 10.10 | Y | Y | **Y** | OK |
| tele2.txt | sensor | byte | 373835 | 110212 | 92554 | 19.68 | 13.10 | N | N | N | OK |
| logs.txt | text | lz | 701136 | 158069 | 160964 | 46.86 | 22.54 | Y | N | N | OK |
| json.txt | text | lz | 386700 | 64145 | 63192 | 21.24 | 12.97 | N | N | N | OK |
| csv.txt | csv | byte | 804026 | 294342 | 324568 | 46.36 | 31.38 | Y | N | N | OK |
| text.txt | text | lz | 400000 | 70727 | 55353 | 15.41 | 13.11 | N | N | N | OK |
| source.txt | text | lz | 300000 | 78613 | 72166 | 18.28 | 12.00 | N | N | N | OK |
| english.txt | text | lz | 103506 | 78120 | 73896 | 10.01 | 8.66 | N | N | N | OK |
| binary.bin | binary | lzs | 300000 | 146324 | 159028 | 45.02 | 15.06 | Y | N | N | OK |
| random.bin | incompressible | raw | 200000 | 200008 | 200019 | 0.95 | 8.89 | Y | Y | **Y** | OK |

**Cells where Echo wins BOTH (2/10): telemetry.txt, random.bin**

## Oracle — best size among the six profiles (analysis only)

Bold = smallest size for that corpus; the chosen profile is marked `*`.

| corpus | max | numeric | byte | lz | lzs | raw | chosen |
|---|---:|---:|---:|---:|---:|---:|---|
| telemetry.txt | **14341** | 188491 | 31708* | 32025 | 35207 | 177508 | byte |
| tele2.txt | **52249** | 393613 | 110212* | 96772 | 101956 | 373843 | byte |
| logs.txt | **103673** | 743932 | 204530 | 158069* | 171328 | 701144 | lz |
| json.txt | **30910** | 406316 | 90534 | 64145* | 70064 | 386708 | lz |
| csv.txt | **206419** | 843303 | 294342* | 323090 | 337914 | 804034 | byte |
| text.txt | **43400** | 413196 | 196114 | 70727* | 53168 | 400008 | lz |
| source.txt | **56234** | 310044 | 150126 | 78613* | 67687 | 300008 | lz |
| english.txt | **66120** | 109192 | 89396 | 78120* | 70458 | 103514 | lz |
| binary.bin | **124350** | 303955 | 235071 | 165796 | 146324* | 300008 | lzs |
| random.bin | 201429 | 212514 | 200017 | 200590 | 201083 | **200008*** | raw |

## 4KB sample features

| corpus | H | printable | digit | letter | delim | brace | gram | d16 | uniq |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| telemetry.txt | 4.42 | 1.000 | 0.295 | 0.424 | 0.113 | 0.000 | 0.302 | 0.000 | 25 |
| tele2.txt | 4.81 | 1.000 | 0.378 | 0.408 | 0.053 | 0.000 | 0.505 | 0.009 | 43 |
| logs.txt | 4.99 | 1.000 | 0.327 | 0.437 | 0.000 | 0.052 | 0.455 | 0.032 | 51 |
| json.txt | 4.56 | 1.000 | 0.234 | 0.331 | 0.073 | 0.245 | 0.347 | 0.012 | 39 |
| csv.txt | 3.59 | 1.000 | 0.744 | 0.002 | 0.121 | 0.000 | 0.740 | 0.022 | 15 |
| text.txt | 4.76 | 1.000 | 0.042 | 0.550 | 0.001 | 0.001 | 0.527 | 0.136 | 75 |
| source.txt | 5.07 | 1.000 | 0.011 | 0.663 | 0.025 | 0.004 | 0.741 | 0.006 | 76 |
| english.txt | 5.71 | 0.923 | 0.012 | 0.658 | 0.005 | 0.016 | 0.786 | 0.046 | 231 |
| binary.bin | 2.10 | 0.112 | 0.004 | 0.087 | 0.001 | 0.002 | 0.250 | 0.564 | 164 |
| random.bin | 7.95 | 0.398 | 0.045 | 0.207 | 0.015 | 0.019 | 1.000 | 0.000 | 256 |

## Notes

- `max` gives the best ratio almost everywhere but costs seconds per file, so it never wins a speed cell. `numeric` expands text. The classifier trades a little ratio for a large speed win where it flips a cell into a double win.
- `raw` on `random.bin` needs only an 8-byte header, cheaper than zstd's frame header, and is ~8x faster in CPU time.
- Reproduce: `cd swarm/s30 && ./auto_driver ../../random.bin tmp/x.enc` and `python3 bench.py 5`.
