# SIMD-style byte-symbol rANS experiment — FAILED

Implemented `sr.c`: 4-lane rANS with an adaptive order-0 frequency model whose
counts are updated in the same reverse order by encoder and decoder, so zero
model bytes are transmitted.

## Measured result

```
../../telemetry.txt raw=177500 enc=195199 dec=177500 ok=0 encode=1.50 MB/s decode=0.19 MB/s
../../tele2.txt     raw=373835 enc=400008 dec=373835 ok=0 encode=1.91 MB/s decode=0.19 MB/s
../../text.txt      raw=400000 enc=399303 dec=400000 ok=0 encode=1.03 MB/s decode=0.20 MB/s
```

- Round-trip: **FAILED** on all corpora.
- Output: **larger than input** (195,199 B for 177,500 B).
- Speed: **0.19–1.91 MB/s**, far below zstd -1 (13–29 MB/s CLI).

## Diagnosis

The rANS normalisation constant must equal the symbol output radix. With a
byte-alphabet radix of 256, the frequency total must also be 256; starting
from a uniform model gives frequency 1 for every symbol, so no symbol can
gain a count without another dropping below 1. With a larger total (tested
1024), 8-bit renormalisation no longer returns the state to `[F, 2F)`, which
causes the decode mismatch. Video/SIMD rANS therefore needs either a 9–16 bit
output path or a block-static frequency table — the latter would require
transmitting model bytes, which violates the zero-model-byte requirement.

All work is confined to `experiments/simdrans/`; the core codec is unchanged.
