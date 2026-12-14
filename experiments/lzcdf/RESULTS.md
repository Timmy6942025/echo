# Combined LZ + byte-CDF coder — FAILED

Implemented `lzcdf.c`: greedy LZ for matches and an adaptive order-1 byte-CDF
for literals. Both token bits and match metadata are range-coded; the byte
model and token model are updated from decoded bytes, so zero model bytes are
transmitted.

## Measured

```
telemetry.txt raw=177500 enc=101512 dec=0 ok=0 encode=5.76 MB/s
tele2.txt     raw=373835 enc=218104 dec=0 ok=0 encode=4.60 MB/s
text.txt      raw=400000 enc=139215 dec=0 ok=0 encode=6.66 MB/s
binary.bin    raw=300000 enc=305540 dec=0 ok=0 encode=2.08 MB/s
random.bin    enc=0
```

Debug trace shows divergence on the very first literal:

```
ENC lit i=0 s=115
lit i=0 s=230
BAD i=1 ml=42033 off=12182
```

The adaptive byte-symbol interval coder and the decoder's cumulative lookup
do not agree after renormalisation; the decoded symbol is wrong immediately,
so all later state diverges. Fixing this requires a redesign of the symbol
interval bookkeeping (cumulative lookup must use the pre-narrowing range and
the exact interval split), which was not completed in this session.

Core codec was not modified.
