# A6 hunt log

Ratio is bounded (see the entropy note at the end); other dimensions are
measured per class.  Best honest factors: 3.3x (parallel encode on 4
cores), 3.5x (session at 64 B messages vs dictionary zstd, fair; 7.6x vs plain per-message zstd), 2.0x
(JSON), 1.9x (SQL), 1.8x (machine text), 1.6x (64 MiB memory cap), 1.15x
(enwik9 ratio).  13.7x appears only on degenerate zero data.

First hunt (backup-class tar of the working tree, 2.74 GB):
zstd -22 --long already reaches 287.4 MB (9.5x below raw), so a
10x-over-zstd ratio there would need 28.7 MB, far below the unique
content. Long-range redundancy is zstd's home turf once its window
is large; the promising classes stay structured machine data and
scaling, and the hunt continues.
Second hunt (2026-12-15): degenerate/sparse classes.  10 MB of
zeros: echo 25 B vs zstd -22 342 B = 13.7x (the first measured
10x), but the class is degenerate.  10 MB of a repeating 256-byte
pattern: 870 vs 1,155 = 1.33x.  Mixed sparse+content does not hold
10x (the content dominates).
Third hunt (2026-12-15): binary/source mix, Silesia samba 4 MB
slice: echo auto 672,444 vs zstd -22 671,622 = 0.999x (no
advantage; recorded so the class is not re-tried blindly).
Fourth hunt (2026-12-15): the memory-budget dimension, 8 MB
enwik8 under ulimit -v.  At a 128 MiB cap echo auto gives
2,082,697 B while zstd -12 and above fail and the best fitting zstd
is -9 at 2,644,556 B (1.27x).  At a 64 MiB cap echo ppm gives
2,115,606 B while zstd -3 and above fail and zstd -1 fits at
3,443,447 B (1.63x).  Echo survives tighter caps, but the ratio
advantage at a matched cap is 1.3-1.6x, not 10x.
Fifth hunt (2026-12-15): record/log/CSV machine text vs zstd -22:
csv.txt 161,662 vs 271,152 (1.68x), logs.txt 97,219 vs 129,057
(1.33x), telemetry.txt 13,663 vs 24,134 (1.77x).  Consistently
ahead, nowhere near 10x.
Sixth hunt (2026-12-15): the random-access streaming dimension
(Echo's session: every message independently decodable, model
shared).  112 KB of 2000 small JSON messages, `senc2 MS fast chdr`.
Against zstd per independent message (no shared state possible):
64 B messages 19,949 vs 126,000 = 6.3x; 256 B 9,116 vs 31,536 =
3.5x; 1 KB 5,999 vs 7,920 = 1.3x.  Against one zstd -19 stream:
0.38x at 64 B (the session framing dominates), 0.79x at 256 B,
and a WIN 1.26x at 1 KB (5,999 vs 7,566).  Best representative
factor so far: 6.3x, on a dimension zstd cannot serve at all.
Seventh hunt (2026-12-15): the session dimension made fair -
zstd can share state too, via a trained dictionary.  112 KB of
2000 small JSON messages, `senc2 64`, per-message zstd -19:
plain 124,470 B, with a 16 KiB trained dictionary 57,175 B.
Echo session: fast 19,949, max 19,932 (senc2 takes fast/lite/numeric/byte only;
64 B: the model barely adapts inside one message - an earlier
note said ppm here, but senc2 ignores an unknown token).  So the honest
factors are 6.2x vs dictionary-less zstd but only 2.9x vs
dictionary-assisted zstd.  The 6.3x figure was the optimistic
framing; 2.9x is the fair one.
Eighth hunt (2026-12-15): the same fair form at 1 KB messages
(1000 x 1 KB of enwik8).  Echo session: fast 314,023, max 313,875.
Per-message zstd -19: plain 557,058 (1.77x), with a trained
112 KiB dictionary 329,267 (1.05x).  The session advantage shrinks
as messages grow - dictionaries work better with more content -
so the fair session result is 2.9x at 64 B and 1.05x at 1 KB.
Ninth hunt (2026-12-15): the same fair form at 10x the corpus
(10,000 x 1 KB from enwik8).  Echo session: fast 3,188,614,
max 3,187,916.  Per-message zstd -19: plain 5,725,599 (1.80x),
with the 112 KiB dictionary 3,864,690 (1.21x).  The fair factor
grows with corpus size (1.05x at 1 MB, 1.21x at 10 MB) as the
capped dictionary runs out of reach, but stays far from 10x.
Tenth hunt (2026-12-15): executables, after auto began filtering
them by default (SPEC 42).  vs zstd -22: binary.bin (ELF .so)
112,459 vs 128,174 = 1.14x; /bin/bash 484,600 vs 546,647 = 1.13x.
After the BIN-context follow-up (SPEC 43): binary.bin 110,364 =
1.16x, /bin/bash 479,001 = 1.14x.
This class used to LOSE to zstd -22 (elza+BCJ was -7% below it);
the BCJ default flipped it to a win.  Still not 10x.
Eleventh hunt (2026-12-15): objects and static archives, auto
(now BCJ-filtered) vs zstd -22: libcrypto.a 12.2 MB 2,677,973 vs
2,715,852 = 1.01x; gcrt1.o 771 vs 842 = 1.09x.  Parity again.
Twelfth hunt (2026-12-15): integer time series (delta-friendly
database/sensor columns) vs zstd -22: 2M monotone u64 timestamps
(16 MB) numeric 2,516,275 vs 4,226,010 = 1.68x; 2M-value int32
random walk (8 MB) 1,748,603 vs 2,298,325 = 1.31x.  numeric wins
internally (auto picks it) but the factor vs zstd stays under 2x.
Thirteenth hunt (2026-12-15): session overhead itself, 10 MB of
1 KB messages: session max 3,187,916 vs single-stream max
3,015,448 = +5.7% (session fast 3,188,614 vs single fast
3,017,560, same +5.7%).  That is the measured price of independent
per-message decodability - framing plus the reset of cross-message
context - not a 21% tax (an earlier comparison mistakenly set the
session against single-stream ppm).
Fourteenth hunt (2026-12-15): structured binary classes vs
zstd -22: Silesia osdb (database, 10 MB) auto 2,482,523 vs
3,100,177 = 1.25x; Silesia xml (5.3 MB) 444,659 vs 453,209 = 1.02x.
The 1-2x band again.
Fifteenth hunt (2026-12-15): JSON and source code vs zstd -22:
json.txt 25,165 vs 50,896 = 2.02x; 8 MB of generated JSONL
450,416 vs 862,500 = 1.91x; source.txt 53,796 vs 56,141 = 1.04x.
JSON is the best non-session class measured (schema repetition),
source code is at parity.
Sixteenth hunt (2026-12-15): SQL dump (3.4 MB of INSERT rows) auto
223,072 vs zstd -22 405,934 = 1.82x.  Structured records keep
landing at 1.8-2.0x.
Seventeenth hunt (2026-12-15): base64 text (1.4 MB, MIME-style
76-column wrap) auto 360,205 vs zstd -22 441,013 = 1.22x.
Eighteenth hunt (2026-12-15): UTF-16LE text (800 KB, Windows-style
wide chars) auto 45,474 vs zstd -22 48,165 = 1.06x.
Bound (2026-12-15, bench/proof_impossible.py): a 10x ratio win needs
zstd_size/10 >= source entropy.  On 200 KB of uniform random bytes
the floor is exact (200,000 B) and the target is 20,002 B - a
rigorous impossibility, and the same check fails on every corpus
in the tree.  Ratio 10x can only exist where zstd is already 10x
above entropy, which measured data does not contain; the honest
hunt therefore continues on non-ratio dimensions (parallel
throughput is the strongest).


Nineteenth (2026-12-16): the ESP/2 v4 lean header (SPEC 48) shrinks the
64 B JSON session from 19,932 to 16,432 B, so the fair factors rise to
7.6x vs plain per-message zstd and 3.5x vs dictionary-assisted zstd -
the best honest representative factor so far.
