#!/usr/bin/env python3
"""Fair comparison for the protocol's actual use case: many small messages.

Baselines (all bytes counted, nothing given for free):
  zstd-independent : zstd -19 on each message, no shared state.
  zstd+dict        : zstd -19 with a PROPERLY TRAINED dictionary
                     (zstd --train -r, 1000 sample files), dictionary bytes
                     counted. Three dictionary sizes tried; best total kept.
  zstd+ref         : zstd -19 --patch-from=<20 KB reference>, ref counted.
  zstd-whole       : zstd -19 on the fully concatenated stream (one-shot).
  echo-session     : ESP/1 compact stream, one message per frame, one
                     persistent predictor, ZERO model bytes on the wire.

Every Echo result is verified by a byte-exact round-trip.

Usage: python3 bench_messages.py
"""
import os
import subprocess
import tempfile

MSGSIZE = 40
DICT_SIZES = (1024, 4096, 16384)
TRAIN_MSGS = 1000
REF_BYTES = 20000


def split_lines(path, limit=5000):
    with open(path, "rb") as f:
        lines = [ln for ln in f.read().splitlines() if ln]
    return [ln + b"\n" for ln in lines[:limit]]


def size(p):
    return os.path.getsize(p)


def bench(name, msgs, d):
    blob = b"".join(msgs)
    raw = len(blob)
    open(d + "/all", "wb").write(blob)

    # Echo: persistent predictor, one frame per message, zero model bytes.
    subprocess.run(["./echo", "senc", str(MSGSIZE)], input=blob,
                   stdout=open(d + "/echo", "wb"), stderr=subprocess.DEVNULL,
                   check=True)
    echo = size(d + "/echo")
    subprocess.run(["./echo", "sdec"], stdin=open(d + "/echo", "rb"),
                   stdout=open(d + "/rt", "wb"), stderr=subprocess.DEVNULL,
                   check=True)
    if open(d + "/rt", "rb").read() != blob:
        raise RuntimeError(f"round-trip failed for {name}")

    zind = 0
    for m in msgs:
        open(d + "/m", "wb").write(m)
        subprocess.run(["zstd", "-q", "-19", "-f", "-o", d + "/z", d + "/m"],
                       check=True)
        zind += size(d + "/z")

    # Proper dictionary training: -r makes zstd treat each file as a sample.
    os.makedirs(d + "/samples", exist_ok=True)
    for i, m in enumerate(msgs[:TRAIN_MSGS]):
        open(f"{d}/samples/s{i:05d}", "wb").write(m)
    best = None
    for dsz in DICT_SIZES:
        r = subprocess.run(["zstd", "--train", "-r", "-q", f"--maxdict={dsz}",
                            "-o", d + "/dict", d + "/samples"],
                           capture_output=True)
        if r.returncode != 0:
            continue
        ds = size(d + "/dict")
        tot = 0
        for m in msgs:
            open(d + "/m", "wb").write(m)
            subprocess.run(["zstd", "-q", "-19", "-f", "-D", d + "/dict",
                            "-o", d + "/z", d + "/m"], check=True)
            tot += size(d + "/z")
        cand = (tot + ds, ds)
        if best is None or cand < best:
            best = cand
    if best is None:
        raise RuntimeError("dictionary training failed")
    zdict, dictsz = best

    # Patch-from reference baseline (reference counted).
    ref = blob[:REF_BYTES]
    open(d + "/ref", "wb").write(ref)
    zref = 0
    for m in msgs:
        open(d + "/m", "wb").write(m)
        subprocess.run(["zstd", "-q", "-19", "-f", "--patch-from=" + d + "/ref",
                        "-o", d + "/z", d + "/m"], check=True)
        zref += size(d + "/z")
    zref += len(ref)

    subprocess.run(["zstd", "-q", "-19", "-f", "-o", d + "/zall", d + "/all"],
                   check=True)
    zall = size(d + "/zall")
    # Strongest possible zstd: whole stream with the best of all three dicts.
    zalld = None
    for dsz in DICT_SIZES:
        r = subprocess.run(["zstd", "--train", "-r", "-q", f"--maxdict={dsz}",
                            "-o", d + "/dictw", d + "/samples"], capture_output=True)
        if r.returncode != 0:
            continue
        ws = size(d + "/dictw")
        subprocess.run(["zstd", "-q", "-19", "-f", "-D", d + "/dictw",
                        "-o", d + "/zalld", d + "/all"], check=True)
        cand = size(d + "/zalld") + ws
        if zalld is None or cand < zalld:
            zalld = cand

    print(f"{name:16} msgs={len(msgs):6} raw={raw:8} echo={echo:7} "
          f"zstd_indep={zind:8} zstd+dict={zdict:8} (dict={dictsz:5}) "
          f"zstd+ref={zref:8} zstd_whole={zall:7}  "
          f"vs dict={zdict/echo:5.2f}x  vs ref={zref/echo:5.2f}x  "
          f"zstd_opt={zalld:7} vs whole={zall/echo:5.2f}x  vs OPT={zalld/echo:5.2f}x")
    return zalld / echo


def main():
    d = tempfile.mkdtemp(prefix="echo_msg_")
    ratios = []
    import random
    random.seed(7)
    gen = [f"sensor-{i%25:02d}|t={20+random.random()*10:.2f}|"
           f"h={30+random.random()*60:.2f}|id={i}|ok=1\n".encode()
           for i in range(5000)]
    ratios.append(bench("generated IoT", gen, d))
    for path in ("tests/data/telemetry.txt", "tests/data/tele2.txt",
                 "tests/data/json.txt", "tests/data/logs.txt"):
        if os.path.exists(path):
            msgs = split_lines(path)
            if msgs:
                ratios.append(bench(os.path.basename(path), msgs, d))
    print("\nFAIR baseline = zstd whole stream + trained dictionary, dict bytes counted.")
    print(f"FAIR ratio (zstd_optimal / echo): min={min(ratios):.2f}x max={max(ratios):.2f}x")
    print("Per-message zstd ratios in the table are NOT fair: they are dominated by zstd's")
    print("per-frame overhead on tiny messages. See SPEC.md section 8.2.")


if __name__ == "__main__":
    main()
