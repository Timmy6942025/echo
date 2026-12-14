#!/usr/bin/env python3
"""Fast, restart-resilient benchmark. Writes quickbench.json after EVERY corpus."""
import os, sys, json, subprocess, hashlib
import transforms as X

ECHO = "/home/timmy/echo/echo"
HERE = os.path.dirname(os.path.abspath(__file__))
WORK = os.path.join(HERE, "_qb"); os.makedirs(WORK, exist_ok=True)
OUT = os.path.join(HERE, "quickbench.json")

CORPORA = [
    ("source.txt",   "/home/timmy/echo/source.txt"),
    ("text.txt",     "/home/timmy/echo/text.txt"),
    ("binary.bin",   "/home/timmy/echo/binary.bin"),
    ("csv.txt",      "/home/timmy/echo/csv.txt"),
    ("json.txt",     "/home/timmy/echo/json.txt"),
    ("telemetry.txt","/home/timmy/echo/telemetry.txt"),
]
MODES = ("lz", "byte")
TF = ("csv", "plane2", "plane4")

def run(args):
    p = subprocess.run([ECHO] + args, stdout=subprocess.DEVNULL,
                       stderr=subprocess.PIPE)
    if p.returncode:
        raise RuntimeError("echo %s: %s" % (args[0], p.stderr.decode().strip()))
    return p

def measure(data, mode, tname):
    """Return dict or None (if inapplicable)."""
    encfn, decfn = X.TRANSFORMS[tname]
    T, meta = encfn(data)
    if T is None: return None
    tf = os.path.join(WORK, "t.bin"); ef = os.path.join(WORK, "e.echo")
    with open(tf, "wb") as f: f.write(T)
    run(["enc", tf, ef, mode])
    with open(ef, "rb") as f: echo_file = f.read()
    archive = X.pack(tname, meta, echo_file)
    # verify via the real CLI-driven pipeline
    tname2, meta2, echo2 = X.unpack(archive)
    ef2 = os.path.join(WORK, "d.echo"); tf2 = os.path.join(WORK, "d.bin")
    with open(ef2, "wb") as f: f.write(echo2)
    run(["dec", ef2, tf2])
    with open(tf2, "rb") as f: T2 = f.read()
    back = decfn(T2, meta2)
    return {
        "transform": tname,
        "echo_size": len(echo_file),
        "meta_size": len(meta),
        "container": len(archive) - len(echo_file) - len(meta),
        "archive_size": len(archive),
        "roundtrip_exact": back == data,
    }

def main():
    results = {}
    if os.path.exists(OUT):
        with open(OUT) as f: results = json.load(f)
    for label, path in CORPORA:
        if label in results and all("modes" in results[label] for _ in [0]):
            # skip already-completed corpora only if every mode is filled
            if all(m in results[label]["modes"] and results[label]["modes"][m]["rows"]
                   for m in MODES):
                print("skip", label, flush=True); continue
        with open(path, "rb") as f: data = f.read()
        entry = {"orig": len(data), "sha256": hashlib.sha256(data).hexdigest(),
                 "modes": {}}
        for mode in MODES:
            tf = os.path.join(WORK, "b.bin"); ef = os.path.join(WORK, "b.echo")
            with open(tf, "wb") as f: f.write(data)
            run(["enc", tf, ef, mode])
            base = os.path.getsize(ef)
            rows = []
            for t in TF:
                r = measure(data, mode, t)
                if r:
                    r["baseline"] = base
                    r["saved"] = base - r["archive_size"]
                    rows.append(r)
            entry["modes"][mode] = {"baseline": base, "rows": rows}
        results[label] = entry
        with open(OUT, "w") as f: json.dump(results, f, indent=2)
        print("done", label, "orig", len(data), flush=True)
    print("ALL DONE", flush=True)

if __name__ == "__main__":
    main()
