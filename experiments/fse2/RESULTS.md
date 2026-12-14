# Shared static order-1 coder — byte-exact on all corpora, but loses

`fse2.c` is now byte-exact on all five test corpora. The binary.bin bug was
a one-off rounding disagreement: the encoder rounds interval edges down, so
at i=180 the decoder computed cumulative 1356 while the encoder's symbol
started at 1357. The decoder now nudges `cum` to the next edge when `code`
is at/above that edge.

## Measured (Pi 4B, -O3 -march=native -flto)

```
telemetry.txt raw=177500 enc=72715 ok=1 encode=14.40 MB/s decode=4.16 MB/s
tele2.txt     raw=373835 enc=167647 ok=1 encode=12.69 MB/s decode=4.06 MB/s
text.txt      raw=400000 enc=229542 ok=1 encode=10.74 MB/s decode=3.37 MB/s
binary.bin    raw=300000 enc=205696 ok=1 encode=7.80 MB/s decode=2.56 MB/s
random.bin    raw=200000 enc=241680 ok=1 encode=4.69 MB/s decode=2.02 MB/s
```

Zero model bytes on the wire (frequency table embedded, derived from a
deterministic training set). All round-trips byte-exact.

## Verdict

Correctness fixed, but it does not beat zstd: telemetry 72,715 B vs zstd -19
24,134 B; encode ~4–14 MB/s vs zstd -1 CLI 13–29 MB/s and in-process
90–122 MB/s; decode 2–4 MB/s vs zstd 8–300 MB/s. The shared static table
cannot model field structure well enough. Not integrated into core.
