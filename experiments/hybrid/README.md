# Per-block hybrid mode selector

Work is confined to this directory. The core sources in `../..` are read but
never modified.

**Verdict:** Echo hybrid is both smaller and faster than zstd −1 only on
incompressible data (`random.bin`): 14 of 150 measured cells win on size *and*
encode+decode time, all of them raw-coded random blocks. On text, binary and
smooth numeric corpora Echo is smaller but 1.65–2700× slower. See `RESULTS.md`.

| File | Purpose |
|---|---|
| `hybrid.c` | Analyzer + mode selector + fair zstd −1 block-framed comparison |
| `Makefile` | Build `hybrid` against the untouched core sources |
| `run_all.py` | Full matrix: 3 strategies × 5 block sizes × 10 corpora, 3 reps |
| `classes.txt` | Classifier output for every corpus/block size |
| `results.jsonl` | Raw per-cell measurements (sizes, times, mode counts, verify flags) |
| `all_results.csv` | Same data, flat CSV |
| `make_report.py` | Generates `RESULTS.md` from the measurements |
| `RESULTS.md` | Final report and verdict |

Build and reproduce:

```sh
make
python3 run_all.py
python3 make_report.py
```
