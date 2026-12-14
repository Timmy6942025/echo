# Correct rANS attempt — still failing

`r.c` implements 4-lane rANS with correctly paired variable-bit renorm,
explicit per-lane bit counts, a reverse bit reader, and an identical fixed
shared frequency table on both sides (zero model bytes). During debugging the
table-sum bug (1032), wrong shift convention, and encoder/decoder table
mismatch were fixed. Decoder states now start at the encoder's final states.

## Measured

```
telemetry.txt raw=177500 enc=180086 ok=0 encode=47.46 MB/s decode=24.10 MB/s
tele2.txt     raw=373835 enc=382453 ok=0 encode=43.89 MB/s decode=24.83 MB/s
text.txt      raw=400000 enc=406808 ok=0 encode=46.65 MB/s decode=18.34 MB/s
binary.bin    raw=300000 enc=286783 ok=0 encode=40.77 MB/s decode=18.91 MB/s
random.bin    raw=200000 enc=211748 ok=0 encode=45.10 MB/s decode=21.74 MB/s
```

All corpora still fail byte-exact round-trip. The first decoded symbol is
wrong, so the reverse-bitstream order or the state reconstruction order is
still not the exact inverse of the encoder. Output is also larger than raw on
most corpora (fixed table is not a good model). Not integrated. Core unchanged.
