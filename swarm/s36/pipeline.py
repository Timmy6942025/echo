#!/usr/bin/env python3
"""Agent 36 — end-to-end preprocessor prototype.

Pipeline (enc):
  original -> transform -> stream T + metadata M
           -> ./echo enc T <echo-file> {lz,byte}
           -> container = "E36\\x01" + tid + len(M) + M + echo-file

Pipeline (dec):
  container -> M + echo-file -> ./echo dec -> T' -> inverse(T', M) -> original'
  Assert original' == original (byte-exact).

Usage:
  python3 pipeline.py bench            # full benchmark + verification, writes bench_results.json
  python3 pipeline.py enc <tf> <mode> <in> <archive>
  python3 pipeline.py dec <archive> <out>
"""
import os, subprocess, sys, json, tempfile, hashlib
import transforms as X

ECHO = "/home/timmy/echo/echo"
HERE = os.path.dirname(os.path.abspath(__file__))
WORK = os.path.join(HERE, "_pipeline")
os.makedirs(WORK, exist_ok=True)


def _run(args):
    p = subprocess.run([ECHO] + args, stdout=subprocess.DEVNULL,
                       stderr=subprocess.PIPE)
    if p.returncode != 0:
        raise RuntimeError("echo %s failed: %s" % (args[0], p.stderr.decode().strip()))
    return p


def enc(tname, mode, data):
    encfn, _ = X.TRANSFORMS[tname]
    T, meta = encfn(data)
    if T is None:
        return None
    tf = os.path.join(WORK, "_t.bin")
    ef = os.path.join(WORK, "_e.echo")
    with open(tf, "wb") as f: f.write(T)
    _run(["enc", tf, ef, mode])
    with open(ef, "rb") as f: echo_file = f.read()
    return X.pack(tname, meta, echo_file), len(echo_file), len(meta)


def dec(archive):
    tname, meta, echo_file = X.unpack(archive)
    ef = os.path.join(WORK, "_d.echo")
    tf = os.path.join(WORK, "_d.bin")
    with open(ef, "wb") as f: f.write(echo_file)
    _run(["dec", ef, tf])
    with open(tf, "rb") as f: T = f.read()
    _, decfn = X.TRANSFORMS[tname]
    return decfn(T, meta)


def cmd_enc(tname, mode, inp, outp):
    with open(inp, "rb") as f: data = f.read()
    res = enc(tname, mode, data)
    if res is None:
        print("transform %s inapplicable" % tname, file=sys.stderr); return 1
    archive, echo_size, meta_size = res
    with open(outp, "wb") as f: f.write(archive)
    print("in=%d echo=%d meta=%d container=%d archive=%d" %
          (len(data), echo_size, meta_size, len(archive) - echo_size - meta_size,
           len(archive)), file=sys.stderr)
    return 0


def cmd_dec(archive_path, outp):
    with open(archive_path, "rb") as f: archive = f.read()
    data = dec(archive)
    with open(outp, "wb") as f: f.write(data)
    print("restored=%d sha256=%s" % (len(data), hashlib.sha256(data).hexdigest()),
          file=sys.stderr)
    return 0


def bench():
    corpora = [
        ("source.txt", "/home/timmy/echo/source.txt"),
        ("text.txt",   "/home/timmy/echo/text.txt"),
        ("binary.bin", "/home/timmy/echo/binary.bin"),
        ("csv.txt",    "/home/timmy/echo/csv.txt"),
        ("english.txt","/home/timmy/echo/english.txt"),
        ("json.txt",   "/home/timmy/echo/json.txt"),
        ("logs.txt",   "/home/timmy/echo/logs.txt"),
        ("numeric.bin","/home/timmy/echo/numeric.bin"),
        ("telemetry.txt","/home/timmy/echo/telemetry.txt"),
    ]
    results = {}
    for label, path in corpora:
        if not os.path.exists(path): continue
        with open(path, "rb") as f: data = f.read()
        entry = {"orig": len(data), "sha256": hashlib.sha256(data).hexdigest(), "modes": {}}
        for mode in ("lz", "byte"):
            # baseline: identity (echo only, no container)
            tf = os.path.join(WORK, "_b.bin"); ef = os.path.join(WORK, "_b.echo")
            with open(tf, "wb") as f: f.write(data)
            _run(["enc", tf, ef, mode])
            base = os.path.getsize(ef)
            rows = []
            for tname in ("csv", "plane2", "plane4", "plane8"):
                encfn, _ = X.TRANSFORMS[tname]
                T, meta = encfn(data)
                if T is None: continue
                res = enc(tname, mode, data)
                if res is None: continue
                archive, echo_size, meta_size = res
                restored = dec(archive)
                ok = restored == data
                rows.append({
                    "transform": tname, "echo_size": echo_size,
                    "meta_size": meta_size,
                    "container_overhead": len(archive) - echo_size - meta_size,
                    "archive_size": len(archive),
                    "baseline": base,
                    "saved_vs_baseline": base - len(archive),
                    "roundtrip_exact": ok,
                })
            entry["modes"][mode] = {"baseline": base, "rows": rows}
        results[label] = entry
    with open(os.path.join(HERE, "bench_results.json"), "w") as f:
        json.dump(results, f, indent=2)
    # print summary
    for label, e in results.items():
        print("\n=== %s  orig=%d ===" % (label, e["orig"]))
        for mode in ("lz", "byte"):
            m = e["modes"][mode]
            print("  %s baseline=%d" % (mode, m["baseline"]))
            for r in sorted(m["rows"], key=lambda r: r["archive_size"]):
                mark = "OK" if r["roundtrip_exact"] else "*** FAIL ***"
                print("    %-7s archive=%7d (echo=%7d meta=%2d hdr=%d) "
                      "save=%+7d  %s" %
                      (r["transform"], r["archive_size"], r["echo_size"],
                       r["meta_size"], r["container_overhead"],
                       r["saved_vs_baseline"], mark))
    return results


if __name__ == "__main__":
    if len(sys.argv) < 2:
        print(__doc__); sys.exit(2)
    cmd = sys.argv[1]
    if cmd == "bench":
        bench()
    elif cmd == "enc":
        sys.exit(cmd_enc(sys.argv[2], sys.argv[3], sys.argv[4], sys.argv[5]))
    elif cmd == "dec":
        sys.exit(cmd_dec(sys.argv[2], sys.argv[3]))
    else:
        print(__doc__); sys.exit(2)
