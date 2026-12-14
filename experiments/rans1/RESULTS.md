# Single-lane byte rANS — CORRECT and COMPRESSING

`r1.c` is now an exact port of Fabian Giesen's canonical `rans_byte.h`
(public domain), with a fixed shared probability table derived from a seed
string (zero model bytes on the wire).

## Exact invariants that made it work

Earlier attempts failed because the thresholds were guessed. The canonical
design uses:

- lower bound `L = 1 << 23` (not `1 << 16`)
- **byte-wise** renormalisation (8 bits at a time), not 16-bit words
- per-symbol emit threshold `x_max = (L >> scale_bits) << 8 * freq = 2^15 * freq`
- encoder processes symbols in **reverse** and writes bytes **backwards**
- encoder flushes the 4-byte final state at the **front** of the stream
- decoder reads bytes **forwards** and refills while `x < L`

With these, encode `x = (x/f)*2^16 + (x%f) + CDF` and decode
`x = f*(x>>16) + (x&0xFFFF) - CDF` are exact inverses.

## Unit test (`unit.c`) — all 9 pass

```
empty                PASS
one byte             PASS
two bytes            PASS
short text           PASS
all byte values      PASS
all same             PASS
pseudo-random        PASS
digits               PASS
all unit tests passed
```

## Corpus benchmark (byte-exact on every file)

```
telemetry.txt raw=177500 enc=170040 ok=1 encode=71.58 MB/s decode=65.29 MB/s
tele2.txt     raw=373835 enc=360172 ok=1 encode=78.16 MB/s decode=55.62 MB/s
text.txt      raw=400000 enc=378222 ok=1 encode=80.17 MB/s decode=53.87 MB/s
binary.bin    raw=300000 enc=301073 ok=1 encode=79.42 MB/s decode=47.20 MB/s
random.bin    raw=200000 enc=200239 ok=1 encode=72.12 MB/s decode=36.14 MB/s
```

## Comparison with zstd

```
telemetry.txt zstd-1=32447  zstd-19=24134   (r1=170040)
tele2.txt     zstd-1=92554  zstd-19=75792   (r1=360172)
text.txt      zstd-1=55353  zstd-19=44173   (r1=378222)
binary.bin    zstd-1=159028 zstd-19=128174  (r1=301073)
random.bin    zstd-1=200019 zstd-19=200019  (r1=200239)
```

## Conclusion

The primitive is correct and compresses modestly (4–5% on text/telemetry) with
zero model bytes, but it is **not competitive** with zstd: 4–7x larger output
and roughly 3–5x slower. The fixed shared table cannot adapt to input
statistics, so it cannot approach zstd's LZ+Huffman ratio. Not integrated into
core. The correctness result is retained as a reference for any future ANS work.
