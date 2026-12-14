# Agent 36 — Lossless transforms on Echo's worst corpora

Every number below is measured with the shipped `./echo` CLI (`enc INPUT OUT {lz,byte}` / `dec OUT RESTORED`). Sizes include Echo's 8-byte big-endian header. All round trips were checked byte-exact.

## 1. Method

- Worst corpora: `source.txt` 300,000 B; `text.txt` 400,000 B; `binary.bin` 300,000 B (truncated ELF64). Context corpora: `csv.txt`, `english.txt`, `json.txt`, `logs.txt`, `telemetry.txt`.
- Six transforms surveyed: byte **delta**, **XOR-delta**, **byte-plane split** (k=2,4,8), **bit-plane split**, **CSV column-major reorder**, **ELF layout-aware reorder** (section headers when present, else program-header segments — `binary.bin` is truncated so segments are used).
- Utility is `echo_size + metadata (+ container header) < untouched Echo size`.
- Prototype container: `"E36\x01" + tid(1) + meta_len(4,BE) + meta + echo_file` = **9 bytes** of wrapper beyond Echo's own header and the transform metadata.

## 2. Survey — all six transforms

`total = echo stream + metadata`. `Δ` vs untouched Echo in the same mode. Invertibility was confirmed separately by `verify_transforms.py`.

### source.txt — 300,000 B

**`lz`** baseline 78,613 B

| transform | total B | echo B | meta B | Δ B | Δ % | inverse |
|---|---:|---:|---:|---:|---:|:---:|
| identity | 78,613 | 78,613 | 0 | +0 | +0.00% | exact |
| xordelta | 95,155 | 95,155 | 0 | +16542 | +21.04% | exact |
| delta | 100,425 | 100,425 | 0 | +21812 | +27.75% | exact |
| plane2 | 122,528 | 122,527 | 1 | +43915 | +55.86% | exact |
| plane4 | 159,448 | 159,447 | 1 | +80835 | +102.83% | exact |
| plane8 | 183,945 | 183,944 | 1 | +105332 | +133.99% | exact |
| bitplane | 226,628 | 226,624 | 4 | +148015 | +188.28% | exact |

**`byte`** baseline 150,126 B

| transform | total B | echo B | meta B | Δ B | Δ % | inverse |
|---|---:|---:|---:|---:|---:|:---:|
| identity | 150,126 | 150,126 | 0 | +0 | +0.00% | exact |
| xordelta | 182,287 | 182,287 | 0 | +32161 | +21.42% | exact |
| delta | 188,655 | 188,655 | 0 | +38529 | +25.66% | exact |
| plane2 | 190,799 | 190,798 | 1 | +40673 | +27.09% | exact |
| plane4 | 226,250 | 226,249 | 1 | +76124 | +50.71% | exact |
| bitplane | 238,218 | 238,214 | 4 | +88092 | +58.68% | exact |
| plane8 | 246,557 | 246,556 | 1 | +96431 | +64.23% | exact |

### text.txt — 400,000 B

**`lz`** baseline 70,727 B

| transform | total B | echo B | meta B | Δ B | Δ % | inverse |
|---|---:|---:|---:|---:|---:|:---:|
| identity | 70,727 | 70,727 | 0 | +0 | +0.00% | exact |
| xordelta | 86,001 | 86,001 | 0 | +15274 | +21.60% | exact |
| delta | 89,956 | 89,956 | 0 | +19229 | +27.19% | exact |
| plane2 | 112,121 | 112,120 | 1 | +41394 | +58.53% | exact |
| plane4 | 143,429 | 143,428 | 1 | +72702 | +102.79% | exact |
| plane8 | 165,923 | 165,922 | 1 | +95196 | +134.60% | exact |
| bitplane | 210,659 | 210,655 | 4 | +139932 | +197.85% | exact |

**`byte`** baseline 196,114 B

| transform | total B | echo B | meta B | Δ B | Δ % | inverse |
|---|---:|---:|---:|---:|---:|:---:|
| identity | 196,114 | 196,114 | 0 | +0 | +0.00% | exact |
| plane2 | 248,865 | 248,864 | 1 | +52751 | +26.90% | exact |
| xordelta | 256,014 | 256,014 | 0 | +59900 | +30.54% | exact |
| delta | 263,795 | 263,795 | 0 | +67681 | +34.51% | exact |
| plane4 | 282,791 | 282,790 | 1 | +86677 | +44.20% | exact |
| plane8 | 303,730 | 303,729 | 1 | +107616 | +54.87% | exact |
| bitplane | 315,002 | 314,998 | 4 | +118888 | +60.62% | exact |

### binary.bin — 300,000 B

**`lz`** baseline 165,796 B

| transform | total B | echo B | meta B | Δ B | Δ % | inverse |
|---|---:|---:|---:|---:|---:|:---:|
| identity | 165,796 | 165,796 | 0 | +0 | +0.00% | exact |
| elf_name | 165,861 | 165,819 | 42 | +65 | +0.04% | exact |
| elf_type | 165,871 | 165,829 | 42 | +75 | +0.05% | exact |
| plane2 | 174,714 | 174,713 | 1 | +8918 | +5.38% | exact |
| plane4 | 182,103 | 182,102 | 1 | +16307 | +9.84% | exact |
| xordelta | 198,718 | 198,718 | 0 | +32922 | +19.86% | exact |
| delta | 200,327 | 200,327 | 0 | +34531 | +20.83% | exact |
| plane8 | 205,934 | 205,933 | 1 | +40138 | +24.21% | exact |
| bitplane | 240,949 | 240,945 | 4 | +75153 | +45.33% | exact |

**`byte`** baseline 235,071 B

| transform | total B | echo B | meta B | Δ B | Δ % | inverse |
|---|---:|---:|---:|---:|---:|:---:|
| plane4 | 230,611 | 230,610 | 1 | -4460 | -1.90% | exact |
| identity | 235,071 | 235,071 | 0 | +0 | +0.00% | exact |
| elf_type | 235,129 | 235,087 | 42 | +58 | +0.02% | exact |
| elf_name | 235,129 | 235,087 | 42 | +58 | +0.02% | exact |
| plane2 | 238,789 | 238,788 | 1 | +3718 | +1.58% | exact |
| plane8 | 246,802 | 246,801 | 1 | +11731 | +4.99% | exact |
| xordelta | 260,716 | 260,716 | 0 | +25645 | +10.91% | exact |
| delta | 261,262 | 261,262 | 0 | +26191 | +11.14% | exact |
| bitplane | 272,619 | 272,615 | 4 | +37548 | +15.97% | exact |

### csv.txt — 804,026 B

**`lz`** baseline 323,090 B

| transform | total B | echo B | meta B | Δ B | Δ % | inverse |
|---|---:|---:|---:|---:|---:|:---:|
| csv_colmajor | 294,987 | 294,971 | 16 | -28103 | -8.70% | exact |
| plane2 | 321,616 | 321,615 | 1 | -1474 | -0.46% | exact |
| identity | 323,090 | 323,090 | 0 | +0 | +0.00% | exact |
| plane4 | 327,445 | 327,444 | 1 | +4355 | +1.35% | exact |
| plane8 | 342,010 | 342,009 | 1 | +18920 | +5.86% | exact |
| bitplane | 389,337 | 389,333 | 4 | +66247 | +20.50% | exact |
| delta | 420,597 | 420,597 | 0 | +97507 | +30.18% | exact |
| xordelta | 424,567 | 424,567 | 0 | +101477 | +31.41% | exact |

**`byte`** baseline 294,342 B

| transform | total B | echo B | meta B | Δ B | Δ % | inverse |
|---|---:|---:|---:|---:|---:|:---:|
| csv_colmajor | 291,934 | 291,918 | 16 | -2408 | -0.82% | exact |
| plane2 | 292,510 | 292,509 | 1 | -1832 | -0.62% | exact |
| identity | 294,342 | 294,342 | 0 | +0 | +0.00% | exact |
| plane4 | 305,735 | 305,734 | 1 | +11393 | +3.87% | exact |
| plane8 | 332,489 | 332,488 | 1 | +38147 | +12.96% | exact |
| xordelta | 345,400 | 345,400 | 0 | +51058 | +17.35% | exact |
| bitplane | 411,887 | 411,883 | 4 | +117545 | +39.93% | exact |
| delta | 436,551 | 436,551 | 0 | +142209 | +48.31% | exact |

### english.txt — 103,506 B

**`lz`** baseline 78,120 B

| transform | total B | echo B | meta B | Δ B | Δ % | inverse |
|---|---:|---:|---:|---:|---:|:---:|
| identity | 78,120 | 78,120 | 0 | +0 | +0.00% | exact |
| xordelta | 84,187 | 84,187 | 0 | +6067 | +7.77% | exact |
| delta | 85,426 | 85,426 | 0 | +7306 | +9.35% | exact |
| plane2 | 86,307 | 86,306 | 1 | +8187 | +10.48% | exact |
| plane4 | 88,722 | 88,721 | 1 | +10602 | +13.57% | exact |
| plane8 | 89,692 | 89,691 | 1 | +11572 | +14.81% | exact |
| bitplane | 92,566 | 92,562 | 4 | +14446 | +18.49% | exact |

**`byte`** baseline 89,396 B

| transform | total B | echo B | meta B | Δ B | Δ % | inverse |
|---|---:|---:|---:|---:|---:|:---:|
| identity | 89,396 | 89,396 | 0 | +0 | +0.00% | exact |
| bitplane | 92,725 | 92,721 | 4 | +3329 | +3.72% | exact |
| xordelta | 94,824 | 94,824 | 0 | +5428 | +6.07% | exact |
| delta | 95,350 | 95,350 | 0 | +5954 | +6.66% | exact |
| plane2 | 96,226 | 96,225 | 1 | +6830 | +7.64% | exact |
| plane4 | 99,468 | 99,467 | 1 | +10072 | +11.27% | exact |
| plane8 | 100,624 | 100,623 | 1 | +11228 | +12.56% | exact |

### logs.txt — 701,136 B

**`lz`** baseline 158,069 B

| transform | total B | echo B | meta B | Δ B | Δ % | inverse |
|---|---:|---:|---:|---:|---:|:---:|
| csv_colmajor | 157,980 | 157,964 | 16 | -89 | -0.06% | exact |
| identity | 158,069 | 158,069 | 0 | +0 | +0.00% | exact |
| plane2 | 191,642 | 191,641 | 1 | +33573 | +21.24% | exact |
| xordelta | 199,196 | 199,196 | 0 | +41127 | +26.02% | exact |
| delta | 204,129 | 204,129 | 0 | +46060 | +29.14% | exact |
| plane4 | 272,746 | 272,745 | 1 | +114677 | +72.55% | exact |
| plane8 | 339,418 | 339,417 | 1 | +181349 | +114.73% | exact |
| bitplane | 435,301 | 435,297 | 4 | +277232 | +175.39% | exact |

**`byte`** baseline 204,530 B

| transform | total B | echo B | meta B | Δ B | Δ % | inverse |
|---|---:|---:|---:|---:|---:|:---:|
| csv_colmajor | 198,903 | 198,887 | 16 | -5627 | -2.75% | exact |
| identity | 204,530 | 204,530 | 0 | +0 | +0.00% | exact |
| plane2 | 218,205 | 218,204 | 1 | +13675 | +6.69% | exact |
| plane4 | 234,465 | 234,464 | 1 | +29935 | +14.64% | exact |
| plane8 | 258,382 | 258,381 | 1 | +53852 | +26.33% | exact |
| xordelta | 276,104 | 276,104 | 0 | +71574 | +34.99% | exact |
| delta | 296,788 | 296,788 | 0 | +92258 | +45.11% | exact |
| bitplane | 420,333 | 420,329 | 4 | +215803 | +105.51% | exact |

### json.txt — 386,700 B

**`lz`** baseline 64,145 B

| transform | total B | echo B | meta B | Δ B | Δ % | inverse |
|---|---:|---:|---:|---:|---:|:---:|
| identity | 64,145 | 64,145 | 0 | +0 | +0.00% | exact |
| plane2 | 71,955 | 71,954 | 1 | +7810 | +12.18% | exact |
| xordelta | 76,127 | 76,127 | 0 | +11982 | +18.68% | exact |
| delta | 76,329 | 76,329 | 0 | +12184 | +18.99% | exact |
| plane4 | 80,683 | 80,682 | 1 | +16538 | +25.78% | exact |
| plane8 | 110,886 | 110,885 | 1 | +46741 | +72.87% | exact |
| bitplane | 171,008 | 171,004 | 4 | +106863 | +166.60% | exact |

**`byte`** baseline 90,534 B

| transform | total B | echo B | meta B | Δ B | Δ % | inverse |
|---|---:|---:|---:|---:|---:|:---:|
| plane2 | 87,293 | 87,292 | 1 | -3241 | -3.58% | exact |
| identity | 90,534 | 90,534 | 0 | +0 | +0.00% | exact |
| plane4 | 93,807 | 93,806 | 1 | +3273 | +3.62% | exact |
| plane8 | 101,752 | 101,751 | 1 | +11218 | +12.39% | exact |
| delta | 118,917 | 118,917 | 0 | +28383 | +31.35% | exact |
| xordelta | 120,008 | 120,008 | 0 | +29474 | +32.56% | exact |
| bitplane | 172,128 | 172,124 | 4 | +81594 | +90.13% | exact |

## 3. Top-2 selection

Ranked by verified bytes saved against untouched Echo:

1. **CSV column-major reorder** — the largest win: `csv.txt`/`lz` saves **28,094 B (−8.70%)**; `telemetry.txt`/`lz` saves **7,165 B (−22.37%)**. Metadata is 16 B (rows, cols, delimiter, trailing-newline flag).
2. **Byte-plane split (k=2/4)** — the only transform that helps a *worst* corpus: `binary.bin`/`byte` at k=4 saves **4,451 B (−1.89%)**; `json.txt`/`byte` at k=2 saves **3,232 B (−3.57%)**. Metadata is 1 B.

Delta, XOR-delta, bit-plane split and ELF reorder never beat baseline on the worst corpora (ELF reorder is ~neutral, +0.04% on `binary.bin`/lz) and were rejected.

## 4. Prototype — exact verified numbers

Each case was encoded with the container above, decoded through `./echo dec`, inverse-transformed and compared to the original bytes. `archive = echo + meta + 9`.

### source.txt — 300,000 B (sha256 d2653236dc07a50c…)

**`lz`** baseline 78,613 B

| transform | archive B | echo B | meta B | container B | saved B | saved % | round-trip |
|---|---:|---:|---:|---:|---:|---:|:---:|
| plane2 | 122,537 | 122,527 | 1 | 9 | -43924 | -55.87% | byte-exact |
| plane4 | 159,457 | 159,447 | 1 | 9 | -80844 | -102.84% | byte-exact |

**`byte`** baseline 150,126 B

| transform | archive B | echo B | meta B | container B | saved B | saved % | round-trip |
|---|---:|---:|---:|---:|---:|---:|:---:|
| plane2 | 190,808 | 190,798 | 1 | 9 | -40682 | -27.10% | byte-exact |
| plane4 | 226,259 | 226,249 | 1 | 9 | -76133 | -50.71% | byte-exact |

### text.txt — 400,000 B (sha256 47e433b9afda4d4b…)

**`lz`** baseline 70,727 B

| transform | archive B | echo B | meta B | container B | saved B | saved % | round-trip |
|---|---:|---:|---:|---:|---:|---:|:---:|
| plane2 | 112,130 | 112,120 | 1 | 9 | -41403 | -58.54% | byte-exact |
| plane4 | 143,438 | 143,428 | 1 | 9 | -72711 | -102.81% | byte-exact |

**`byte`** baseline 196,114 B

| transform | archive B | echo B | meta B | container B | saved B | saved % | round-trip |
|---|---:|---:|---:|---:|---:|---:|:---:|
| plane2 | 248,874 | 248,864 | 1 | 9 | -52760 | -26.90% | byte-exact |
| plane4 | 282,800 | 282,790 | 1 | 9 | -86686 | -44.20% | byte-exact |

### binary.bin — 300,000 B (sha256 e25f73bcc111adb3…)

**`lz`** baseline 165,796 B

| transform | archive B | echo B | meta B | container B | saved B | saved % | round-trip |
|---|---:|---:|---:|---:|---:|---:|:---:|
| plane2 | 174,723 | 174,713 | 1 | 9 | -8927 | -5.38% | byte-exact |
| plane4 | 182,112 | 182,102 | 1 | 9 | -16316 | -9.84% | byte-exact |

**`byte`** baseline 235,071 B

| transform | archive B | echo B | meta B | container B | saved B | saved % | round-trip |
|---|---:|---:|---:|---:|---:|---:|:---:|
| plane4 | 230,620 | 230,610 | 1 | 9 | +4451 | +1.89% | byte-exact |
| plane2 | 238,798 | 238,788 | 1 | 9 | -3727 | -1.59% | byte-exact |

### csv.txt — 804,026 B (sha256 2d947d6229909267…)

**`lz`** baseline 323,090 B

| transform | archive B | echo B | meta B | container B | saved B | saved % | round-trip |
|---|---:|---:|---:|---:|---:|---:|:---:|
| csv | 294,996 | 294,971 | 16 | 9 | +28094 | +8.70% | byte-exact |
| plane2 | 321,625 | 321,615 | 1 | 9 | +1465 | +0.45% | byte-exact |
| plane4 | 327,454 | 327,444 | 1 | 9 | -4364 | -1.35% | byte-exact |

**`byte`** baseline 294,342 B

| transform | archive B | echo B | meta B | container B | saved B | saved % | round-trip |
|---|---:|---:|---:|---:|---:|---:|:---:|
| csv | 291,943 | 291,918 | 16 | 9 | +2399 | +0.82% | byte-exact |
| plane2 | 292,519 | 292,509 | 1 | 9 | +1823 | +0.62% | byte-exact |
| plane4 | 305,744 | 305,734 | 1 | 9 | -11402 | -3.87% | byte-exact |

### json.txt — 386,700 B (sha256 879f7460400e7499…)

**`lz`** baseline 64,145 B

| transform | archive B | echo B | meta B | container B | saved B | saved % | round-trip |
|---|---:|---:|---:|---:|---:|---:|:---:|
| plane2 | 71,964 | 71,954 | 1 | 9 | -7819 | -12.19% | byte-exact |
| plane4 | 80,692 | 80,682 | 1 | 9 | -16547 | -25.80% | byte-exact |

**`byte`** baseline 90,534 B

| transform | archive B | echo B | meta B | container B | saved B | saved % | round-trip |
|---|---:|---:|---:|---:|---:|---:|:---:|
| plane2 | 87,302 | 87,292 | 1 | 9 | +3232 | +3.57% | byte-exact |
| plane4 | 93,816 | 93,806 | 1 | 9 | -3282 | -3.63% | byte-exact |

### telemetry.txt — 177,500 B (sha256 720252bb22e484b5…)

**`lz`** baseline 32,025 B

| transform | archive B | echo B | meta B | container B | saved B | saved % | round-trip |
|---|---:|---:|---:|---:|---:|---:|:---:|
| csv | 24,860 | 24,835 | 16 | 9 | +7165 | +22.37% | byte-exact |
| plane2 | 32,563 | 32,553 | 1 | 9 | -538 | -1.68% | byte-exact |
| plane4 | 34,556 | 34,546 | 1 | 9 | -2531 | -7.90% | byte-exact |

**`byte`** baseline 31,708 B

| transform | archive B | echo B | meta B | container B | saved B | saved % | round-trip |
|---|---:|---:|---:|---:|---:|---:|:---:|
| csv | 31,319 | 31,294 | 16 | 9 | +389 | +1.23% | byte-exact |
| plane2 | 33,061 | 33,051 | 1 | 9 | -1353 | -4.27% | byte-exact |
| plane4 | 34,350 | 34,340 | 1 | 9 | -2642 | -8.33% | byte-exact |

## 5. Headline

- `csv.txt` / `lz`: 323,090 → 294,996 B, saved 28,094 B (−8.70%).
- `binary.bin` / `byte`: 235,071 → 230,620 B, saved 4,451 B (−1.89%).
- 28/28 end-to-end archive cases verified byte-exact.

## 6. Reproduction

```sh
cd /home/timmy/echo/swarm/s36
python3 survey.py            # survey_results.json (Echo sizes, all transforms)
python3 verify_transforms.py # verify_results.json (inverse correctness)
python3 quickbench.py        # quickbench.json (end-to-end, top 2)
python3 make_results.py > RESULTS.md
python3 pipeline.py enc csv lz /home/timmy/echo/csv.txt csv.e36
python3 pipeline.py dec csv.e36 csv.restored
cmp csv.restored /home/timmy/echo/csv.txt
```

Metadata: CSV = `rows:u32, cols:u32, delim:u8, trailing-newline:u8` (16 B); plane = `k:u8` (1 B). CSV rejects inputs containing NUL or with non-uniform field counts; plane requires k ≥ 2 and non-empty input.

