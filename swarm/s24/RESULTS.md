# Shannon-entropy floors for the ten Echo corpora

Agent 24 / s24. All measurements made in `s24/`; no core files were modified. 
Raw sizes are exact byte counts. Every Echo number is the smallest of the ten 
round-trip-verified profiles (`max fast lite auto autofast byte lz lzs numeric 
raw`); each decode was compared byte-for-byte with the input.

## Main result

| Corpus | Raw B | zstd -19 B | Best Echo B (profile) | Floor B | Floor bits/B | Echo/floor | Verdict |
|---|---:|---:|---:|---:|---:|---:|---|
| telemetry.txt | 177,500 | 24,134 | 14,341 (max) | 11,708.4 | 0.5277 | 1.225× | HEADROOM |
| tele2.txt | 373,835 | 75,792 | 52,222 (fast) | 28,466.2 | 0.6092 | 1.835× | HEADROOM |
| logs.txt | 701,136 | 129,057 | 103,649 (fast) | 48,577.5 | 0.5543 | 2.134× | HEADROOM |
| json.txt | 386,700 | 50,896 | 30,910 (max) | 17,521.5 | 0.3625 | 1.764× | HEADROOM |
| csv.txt | 804,026 | 271,152 | 206,419 (max) | 158,826.5 | 1.5803 | 1.300× | HEADROOM |
| text.txt | 400,000 | 44,173 | 43,390 (fast) | 42,316.0 | 0.8463 | 1.025× | CAPPED |
| source.txt | 300,000 | 56,141 | 56,221 (fast) | 54,500.0 | 1.4533 | 1.032× | CAPPED |
| english.txt | 103,506 | 66,305 | 66,111 (fast) | 65,532.0 | 5.0650 | 1.009× | CAPPED |
| binary.bin | 300,000 | 128,174 | 124,350 (max) | 110,260.0 | 2.9403 | 1.128× | HEADROOM |
| random.bin | 200,000 | 200,019 | 200,008 (auto) | 200,000.0 | 8.0000 | 1.000× | CAPPED |

Totals: raw 3,746,703 B, zstd -19 1,045,843 B, best Echo 897,621 B, floor 737708.0 B.

`HEADROOM` = Echo is ≥10% above the floor; `CAPPED` = within 10% of it. 
`Echo/floor` uses the unrounded analytic floors stored in `field_floor.json`; 
for the other five corpora the floor is an integer byte count from a real coder.

## How each floor was obtained

**1. Five synthetic corpora — analytic, generator-derived.** `gen_data.py` and 
`gen_data2.py` are in the repo, so the exact random experiment behind every byte 
is known. Records were parsed into their generator fields; literal template 
strings and fields that are deterministic functions of the record index (`i`, 
`seq`, `id`, `ts`, `i mod 20`, `uptime`) carry **zero** bits. Each random field 
contributes `n · H_emp(field)` bits, using the ML distribution of the tokens 
actually emitted. Because the generator's fields are independent, the sum is 
the Shannon entropy of the realisation and is attainable by a per-field 
arithmetic coder with adaptively learned marginals (no model bytes on the wire). 
It is a genuine lower bound for any general-purpose coder.

| Corpus | Derivation | Floor B |
|---|---|---:|
| telemetry.txt | 5000 × (H(temp 2dp) + H(hum 2dp)); sensor index i mod 20 is deterministic | 11,708.4 |
| tele2.txt | 4 message types, timestamp deltas randint(1,5), sensor name, metric subset+order, per-metric values, rssi/retry/code/attempt/clients | 28,466.2 |
| logs.txt | 9000 × (timestamp delta, level, module, 32-bit req, duration, status, message) | 48,577.5 |
| json.txt | 4000 × (device, temp, hum, ok, tags-array); id and ts deterministic | 17,521.5 |
| csv.txt | 12000 × 8 columns of rounded Gaussian values; t deterministic | 158,826.5 |

Cross-check: `telemetry.txt` = 11,708 B exactly reproduces the independent 
value in SPEC.md §8.2 (8.899 + 9.834 bits/line × 5000 / 8).

**2. `random.bin` — exact.** Seeded uniform bytes: H = 8.000 bits/B, floor = 
200,000 B. Measured order-0 entropy is 7.999 bits/B (finite-sample noise); 
no lossless system can beat 200,000 B. Echo's `auto`/`raw` modes emit 200,008 B 
(8-byte header), i.e. 1.00004× the floor — capped to within the header.

**3. Natural text, source, Markdown and ELF — estimated.** No generator is 
known, so the entropy cannot be computed analytically. Three estimators were 
computed and cross-checked against real coders:

- **Static order-N empirical entropy** (`static_order_n`, N=0..4): a lower bound 
  for the class of order-N static models. It is NOT a defensible floor at high 
  N because singleton contexts are coded for free — e.g. `random.bin` scores 
  2.2 B at order 4. Only N≤2 is free of severe overfit, and N=2 is very loose.
- **Adaptive interpolated backoff** (order 4, escape mass 16, past-only counts) 
  and **PPM-C** (escape = number of distinct bytes) give achievable sizes but 
  are weaker than zstd/xz on these files; they are reported as diagnostics, not 
  as the floor.
- **LZ77 parse estimator** (greedy 64 KiB window, literal entropy + match cost): 
  a loose *upper* estimate; its phrase overhead inflates it well above the 
  achievable size, so it is used only as a sanity bound.

For these four corpora the tightest *defensible* floor is therefore the 
**smallest size achieved by any zero-model-bytes general-purpose coder we 
tested** — a tight achievable estimate; the true Shannon floor is at or below 
it. In every case an LZMA preset (`xz -9` for `english.txt` and `binary.bin`, 
`xz -9e` for `text.txt` and `source.txt`) was the winner. These values are 
upper estimates of the entropy, not rigorous lower bounds, and are flagged as such.

## Estimator cross-check (bytes)

| Corpus | H0 | Static O1 | Static O2 | Static O3 | Static O4* | Adaptive O4 | LZ est | xz -9 | zstd -19 |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| telemetry.txt | 98,140 | 37,239 | 18,294 | 16,049 | 15,651 | 16,789 | 74,675 | 16,824 | 24,134 |
| tele2.txt | 224,940 | 120,269 | 74,728 | 60,171 | 49,512 | 63,590 | 191,517 | 69,636 | 75,792 |
| logs.txt | 442,156 | 225,689 | 122,598 | 95,990 | 68,448 | 108,254 | 291,695 | 124,228 | 129,057 |
| json.txt | 223,278 | 97,185 | 60,756 | 45,575 | 36,133 | 43,213 | 165,285 | 43,824 | 50,896 |
| csv.txt | 361,388 | 322,333 | 269,314 | 220,122 | 209,291 | 224,853 | 648,662 | 226,484 | 271,152 |
| text.txt | 256,720 | 184,174 | 115,913 | 64,443 | 39,935 | 76,635 | 133,993 | 42,324 | 44,173 |
| source.txt | 198,136 | 136,531 | 84,804 | 49,295 | 33,093 | 66,886 | 118,197 | 54,524 | 56,141 |
| english.txt | 88,345 | 69,054 | 23,488 | 11,418 | 6,957 | 76,286 | 83,616 | 65,532 | 66,305 |
| binary.bin | 244,450 | 177,145 | 102,534 | 56,584 | 26,541 | 155,508 | 199,757 | 110,260 | 128,174 |
| random.bin | 199,975 | 193,496 | 46,464 | 304 | 2 | 225,129 | 200,056 | 200,080 | 200,019 |

\* Static O4 is shown for completeness but is overfit for the sparse corpora 
(`english.txt` 6,957 B, `binary.bin` 26,541 B, `random.bin` 2 B); it must not 
be read as a floor. PPM-C on a 20 KB `english.txt` prefix gave 14,085 B at 
order 3 (5.63 bits/B), worse than `xz -9` (5.06 bits/B), confirming that the 
simple byte models do not beat the practical floor.

## Interpretation: headroom vs capped

**Headroom (Echo can still get smaller):**
- `telemetry.txt`: Echo 14,341 B vs floor 11,708.4 B = 1.22×; ~2,633 B of theoretical room.
- `tele2.txt`: Echo 52,222 B vs floor 28,466.2 B = 1.83×; ~23,756 B of theoretical room.
- `logs.txt`: Echo 103,649 B vs floor 48,577.5 B = 2.13×; ~55,072 B of theoretical room.
- `json.txt`: Echo 30,910 B vs floor 17,521.5 B = 1.76×; ~13,389 B of theoretical room.
- `csv.txt`: Echo 206,419 B vs floor 158,826.5 B = 1.30×; ~47,593 B of theoretical room.
- `binary.bin`: Echo 124,350 B vs floor 110,260.0 B = 1.13×; ~14,090 B of theoretical room.

**Capped (Echo is at the floor to within measurement/practical error):**
- `text.txt`: Echo 43,390 B vs floor 42,316.0 B = 1.025×.
- `source.txt`: Echo 56,221 B vs floor 54,500.0 B = 1.032×.
- `english.txt`: Echo 66,111 B vs floor 65,532.0 B = 1.009×.
- `random.bin`: Echo 200,008 B vs floor 200,000.0 B = 1.000×.

The five generator-driven structured corpora have the most room: their random 
payload is a handful of independent numeric/text fields, while Echo's generic 
byte-level context mixer pays for template and value structure it cannot 
address field-by-field (1.23×–2.13× above the analytic floor). `binary.bin` is 
the only non-synthetic corpus with clear room: `xz -9` is 12.8% smaller than 
Echo, so the generic predictor is leaving ~14 KB on the table. Prose, source, 
Markdown and random data are effectively capped: Echo is within 0.1–3.2% of 
the best size any coder we tested achieves, so a 2× improvement is not 
available to any model we could identify.

## Reproduction

```sh
cd /home/timmy/echo/swarm/s24
python3 measure_sizes.py      # zstd/xz + all Echo profiles, byte-exact decode check -> sizes.json
python3 field_floor.py        # analytic generator field entropies -> field_floor.json
python3 general_entropy.py    # order-N, adaptive backoff, LZ estimates -> general_entropy.json
# strongest-precision presets for the four natural corpora -> bestfloor.json:
python3 -c "import subprocess as s; p='/home/timmy/echo/text.txt'; print(len(s.check_output(['xz','-9e','-c',p])), len(s.check_output(['zstd','-q','--ultra','-22','--long=27','-c',p])))"
python3 make_results.py       # this file
```

