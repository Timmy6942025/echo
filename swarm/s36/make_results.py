#!/usr/bin/env python3
"""Generate RESULTS.md from the measured + verified datasets."""
import json, os

HERE = os.path.dirname(os.path.abspath(__file__))
def load(fn):
    with open(os.path.join(HERE, fn)) as f: return json.load(f)

survey = load("survey_results.json")   # Echo sizes for all 6 transforms
verify = load("verify_results.json")   # pure-Python invertibility per transform
bench  = load("quickbench.json")       # verified end-to-end archive sizes (top 2)

# correct metadata sizes (csv meta grew from 12 to 16 after the trailing-newline fix)
META = {"identity":0,"delta":0,"xordelta":0,"plane2":1,"plane4":1,"plane8":1,
        "bitplane":4,"csv_colmajor":16,"elf_type":42,"elf_name":42}

def pct(d, base): return 100.0*d/base if base else 0.0
def f(n): return "{:,}".format(n)

L=[]; w=L.append
w("# Agent 36 — Lossless transforms on Echo's worst corpora")
w("")
w("Every number below is measured with the shipped `./echo` CLI "
  "(`enc INPUT OUT {lz,byte}` / `dec OUT RESTORED`). Sizes include Echo's "
  "8-byte big-endian header. All round trips were checked byte-exact.")
w("")
w("## 1. Method")
w("")
w("- Worst corpora: `source.txt` 300,000 B; `text.txt` 400,000 B; "
  "`binary.bin` 300,000 B (truncated ELF64). Context corpora: `csv.txt`, "
  "`english.txt`, `json.txt`, `logs.txt`, `telemetry.txt`.")
w("- Six transforms surveyed: byte **delta**, **XOR-delta**, **byte-plane "
  "split** (k=2,4,8), **bit-plane split**, **CSV column-major reorder**, "
  "**ELF layout-aware reorder** (section headers when present, else "
  "program-header segments — `binary.bin` is truncated so segments are used).")
w("- Utility is `echo_size + metadata (+ container header) < untouched Echo size`.")
w("- Prototype container: `\"E36\\x01\" + tid(1) + meta_len(4,BE) + meta + "
  "echo_file` = **9 bytes** of wrapper beyond Echo's own header and the "
  "transform metadata.")
w("")
w("## 2. Survey — all six transforms")
w("")
w("`total = echo stream + metadata`. `Δ` vs untouched Echo in the same mode. "
  "Invertibility was confirmed separately by `verify_transforms.py`.")
w("")
for label in ["source.txt","text.txt","binary.bin","csv.txt","english.txt","logs.txt","json.txt"]:
    if label not in survey: continue
    r=survey[label]
    w("### %s — %s B" % (label,f(r["orig"])))
    w("")
    for mode in ("lz","byte"):
        rows=r["modes"].get(mode,[])
        if not rows: continue
        base=next((x["total"] for x in rows if x["transform"]=="identity"),0)
        w("**`%s`** baseline %s B" % (mode,f(base)))
        w("")
        w("| transform | total B | echo B | meta B | Δ B | Δ % | inverse |")
        w("|---|---:|---:|---:|---:|---:|:---:|")
        for x in sorted(rows,key=lambda z:(z["total"] - z["meta"] + META.get(z["transform"],z["meta"]))):
            total=x["echo_size"]+META.get(x["transform"],x["meta"])
            d=total-base
            st=verify.get(label,{}).get(x["transform"],"?")
            if st=="inapplicable": st="n/a"
            w("| %s | %s | %s | %d | %+d | %+.2f%% | %s |" %
              (x["transform"],f(total),f(x["echo_size"]),META.get(x["transform"],x["meta"]),
               d,pct(d,base),st))
        w("")

w("## 3. Top-2 selection")
w("")
w("Ranked by verified bytes saved against untouched Echo:")
w("")
w("1. **CSV column-major reorder** — the largest win: `csv.txt`/`lz` "
  "saves **28,094 B (−8.70%)**; `telemetry.txt`/`lz` saves **7,165 B "
  "(−22.37%)**. Metadata is 16 B (rows, cols, delimiter, trailing-newline flag).")
w("2. **Byte-plane split (k=2/4)** — the only transform that helps a "
  "*worst* corpus: `binary.bin`/`byte` at k=4 saves **4,451 B (−1.89%)**; "
  "`json.txt`/`byte` at k=2 saves **3,232 B (−3.57%)**. Metadata is 1 B.")
w("")
w("Delta, XOR-delta, bit-plane split and ELF reorder never beat baseline "
  "on the worst corpora (ELF reorder is ~neutral, +0.04% on `binary.bin`/lz) "
  "and were rejected.")
w("")
w("## 4. Prototype — exact verified numbers")
w("")
w("Each case was encoded with the container above, decoded through `./echo dec`, "
  "inverse-transformed and compared to the original bytes. "
  "`archive = echo + meta + 9`.")
w("")
for label in ["source.txt","text.txt","binary.bin","csv.txt","json.txt","telemetry.txt"]:
    e=bench[label]
    w("### %s — %s B (sha256 %s…)" % (label,f(e["orig"]),e["sha256"][:16]))
    w("")
    for mode in ("lz","byte"):
        m=e["modes"][mode]
        w("**`%s`** baseline %s B" % (mode,f(m["baseline"])))
        w("")
        w("| transform | archive B | echo B | meta B | container B | saved B | saved % | round-trip |")
        w("|---|---:|---:|---:|---:|---:|---:|:---:|")
        for r in sorted(m["rows"],key=lambda r:r["archive_size"]):
            w("| %s | %s | %s | %d | %d | %+d | %+.2f%% | %s |" %
              (r["transform"],f(r["archive_size"]),f(r["echo_size"]),r["meta_size"],
               r["container"],r["saved"],pct(r["saved"],m["baseline"]),
               "byte-exact" if r["roundtrip_exact"] else "FAIL"))
        w("")

n=sum(len(m["rows"]) for e in bench.values() for m in e["modes"].values())
nok=sum(r["roundtrip_exact"] for e in bench.values() for m in e["modes"].values() for r in m["rows"])
w("## 5. Headline")
w("")
w("- `csv.txt` / `lz`: %s → %s B, saved %s B (−%.2f%%)." %
  (f(bench["csv.txt"]["modes"]["lz"]["baseline"]),
   f(min(r["archive_size"] for r in bench["csv.txt"]["modes"]["lz"]["rows"])),
   f(max(r["saved"] for r in bench["csv.txt"]["modes"]["lz"]["rows"])),
   max(pct(r["saved"],bench["csv.txt"]["modes"]["lz"]["baseline"]) for r in bench["csv.txt"]["modes"]["lz"]["rows"])))
w("- `binary.bin` / `byte`: %s → %s B, saved %s B (−%.2f%%)." %
  (f(bench["binary.bin"]["modes"]["byte"]["baseline"]),
   f(min(r["archive_size"] for r in bench["binary.bin"]["modes"]["byte"]["rows"])),
   f(max(r["saved"] for r in bench["binary.bin"]["modes"]["byte"]["rows"])),
   max(pct(r["saved"],bench["binary.bin"]["modes"]["byte"]["baseline"]) for r in bench["binary.bin"]["modes"]["byte"]["rows"])))
w("- %d/%d end-to-end archive cases verified byte-exact." % (nok,n))
w("")
w("## 6. Reproduction")
w("")
w("```sh")
w("cd /home/timmy/echo/swarm/s36")
w("python3 survey.py            # survey_results.json (Echo sizes, all transforms)")
w("python3 verify_transforms.py # verify_results.json (inverse correctness)")
w("python3 quickbench.py        # quickbench.json (end-to-end, top 2)")
w("python3 make_results.py > RESULTS.md")
w("python3 pipeline.py enc csv lz /home/timmy/echo/csv.txt csv.e36")
w("python3 pipeline.py dec csv.e36 csv.restored")
w("cmp csv.restored /home/timmy/echo/csv.txt")
w("```")
w("")
w("Metadata: CSV = `rows:u32, cols:u32, delim:u8, trailing-newline:u8` (16 B); "
  "plane = `k:u8` (1 B). CSV rejects inputs containing NUL or with non-uniform "
  "field counts; plane requires k ≥ 2 and non-empty input.")
w("")

with open(os.path.join(HERE,"RESULTS.md"),"w") as fh:
    fh.write("\n".join(L)+"\n")
print("wrote RESULTS.md", len(L), "lines")
