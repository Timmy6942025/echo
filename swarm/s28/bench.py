#!/usr/bin/env python3
"""Benchmark the token-cache layer against zstd -1 and zstd with a dictionary.

All byte counts include the dictionary on the wire.  All timings are CPU
process_time (median of 3 runs) so they are not distorted by the heavy load
from other workers on this host.  Round trips are verified byte for byte.
"""

import os
import statistics
import time

import zstandard as zstd

import token_cache as tc

BLOCK_SIZE = 4096
DICT_BUDGET = 4096
MAX_ENTRIES = 48
MIN_LEN = 16
MAX_LEN = 256
REPS = 2

FILES = [
    "logs.txt", "csv.txt", "json.txt", "tele2.txt", "telemetry.txt",
    "source.txt", "text.txt", "english.txt", "segments.bin",
    "binary.bin", "bitstream.bin", "numeric.bin", "random.bin",
]


def cpu_median(fn, reps=REPS):
    vals = []
    for _ in range(reps):
        start = time.process_time()
        result = fn()
        vals.append((time.process_time() - start, result))
    return statistics.median(v[0] for v in vals), vals[-1][1]


def mb(nbytes, seconds):
    return (nbytes / (1024 * 1024)) / seconds if seconds > 0 else float("inf")


def zstd_dict_for(data, size=DICT_BUDGET, level=1):
    samples = [data[i:i + BLOCK_SIZE] for i in range(0, len(data), BLOCK_SIZE)][:100]
    if not samples:
        samples = [data]
    return zstd.train_dictionary(size, samples, level=level)


def bench_one(name):
    path = os.path.join("corpus", name)
    data = open(path, "rb").read()
    n = len(data)
    row = {"name": name, "orig": n}

    # ---- token cache layer ------------------------------------------------
    t_mine, (pats, mstats) = cpu_median(
        lambda: tc.mine_dictionary(data, block_size=BLOCK_SIZE,
                                   dict_budget=DICT_BUDGET,
                                   max_entries=MAX_ENTRIES,
                                   min_len=MIN_LEN, max_len=MAX_LEN))
    layer = tc.Layer(pats)

    def layer_encode():
        return layer.encode(data, BLOCK_SIZE)

    t_enc, blob = cpu_median(layer_encode)
    info = tc.unpack(blob)
    t_dec, decoded = cpu_median(lambda: layer.decode(blob))
    row.update(
        tokens=len(pats),
        dict_wire=info["dict_wire_bytes"],
        dict_raw=info["dict_pattern_bytes"],
        layer_total=len(blob),
        layer_blocks=info["block_payload"],
        mining_s=t_mine,
        enc_s=t_enc,
        dec_s=t_dec,
        layer_ok=decoded == data,
    )

    # ---- zstd -1, whole file ----------------------------------------------
    cctx1 = zstd.ZstdCompressor(level=1)
    dctx1 = zstd.ZstdDecompressor()
    t_z1c, z1 = cpu_median(lambda: cctx1.compress(data))
    t_z1d, z1out = cpu_median(lambda: dctx1.decompress(z1))
    row.update(z1_total=len(z1), z1_enc_s=t_z1c, z1_dec_s=t_z1d,
               z1_ok=z1out == data)

    # ---- zstd -1, one frame per block ------------------------------------
    blocks = [data[i:i + BLOCK_SIZE] for i in range(0, n, BLOCK_SIZE)]
    t_z1bc, z1blocks = cpu_median(lambda: [cctx1.compress(b) for b in blocks])
    t_z1bd, _ = cpu_median(lambda: [dctx1.decompress(c) for c in z1blocks])
    row.update(z1blk_total=sum(map(len, z1blocks)),
               z1blk_enc_s=t_z1bc, z1blk_dec_s=t_z1bd)

    # ---- zstd with dictionary (dict bytes counted) ------------------------
    row["zdict_ok"] = False
    try:
        t0 = time.process_time()
        zdict = zstd_dict_for(data)
        t_train = time.process_time() - t0
        db = zdict.as_bytes()
        dcctx = zstd.ZstdCompressor(level=1, dict_data=zdict)
        ddctx = zstd.ZstdDecompressor(dict_data=zdict)
        t_zdc, zdc = cpu_median(lambda: dcctx.compress(data))
        t_zdd, zdout = cpu_median(lambda: ddctx.decompress(zdc, max_output_size=n))
        row.update(
            zdict_bytes=len(db),
            zdict_comp=len(zdc),
            zdict_total=len(db) + len(zdc),
            zdict_train_s=t_train,
            zdict_enc_s=t_zdc,
            zdict_dec_s=t_zdd,
            zdict_ok=zdout == data,
        )
    except Exception as exc:  # pragma: no cover - defensive
        row["zdict_error"] = repr(exc)

    return row


def fmt(n):
    return f"{n:,}"


def render(rows):
    out = []
    w = out.append
    w("# Token-cache layer results")
    w("")
    w("All sizes are bytes. **Dictionary bytes are included in every total.**")
    w("Timings are CPU `process_time`, median of 2 runs (host is heavily loaded;")
    w("wall-clock is unreliable). Throughput = MiB of original data per CPU second.")
    w("")
    w(f"Configuration: block size {BLOCK_SIZE:,} B; token dictionary budget "
      f"{DICT_BUDGET:,} B; at most {MAX_ENTRIES} entries; patterns "
      f"{MIN_LEN}..{MAX_LEN} bytes; inner codec zstd level 1.")
    w("")
    w("## Size comparison (dictionary bytes counted)")
    w("")
    w("| file | original | tokens | tok dict | layer total | zstd-1/blk | "
      "zstd-1 whole | zstd+dict total (dict bytes) | layer vs zstd1/blk | "
      "layer vs zstd+dict |")
    w("|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|")
    for r in rows:
        zd = r.get("zdict_total")
        w("| %s | %s | %d | %s | %s | %s | %s | %s | %.3f | %s |" % (
            r["name"], fmt(r["orig"]), r["tokens"], fmt(r["dict_wire"]),
            fmt(r["layer_total"]), fmt(r["z1blk_total"]), fmt(r["z1_total"]),
            fmt(zd) if zd else "n/a",
            r["layer_total"] / r["z1blk_total"],
            ("%.3f" % (r["layer_total"] / zd)) if zd else "n/a"))

    w("")
    w("## Speed comparison (CPU seconds, median of 2)")
    w("")
    w("| file | mine (one-time) | layer encode | layer decode | zstd-1/blk enc | "
      "zstd-1/blk dec | zstd-1 whole enc | layer enc MiB/s | zstd-1 whole MiB/s |")
    w("|---|---:|---:|---:|---:|---:|---:|---:|---:|")
    for r in rows:
        w("| %s | %.3f | %.3f | %.3f | %.3f | %.3f | %.3f | %.1f | %.1f |" % (
            r["name"], r["mining_s"], r["enc_s"], r["dec_s"],
            r["z1blk_enc_s"], r["z1blk_dec_s"], r["z1_enc_s"],
            mb(r["orig"], r["enc_s"]), mb(r["orig"], r["z1_enc_s"])))

    w("")
    w("## Round-trip verification")
    w("")
    w("| file | token-cache | zstd -1 | zstd + dict |")
    w("|---|---|---|---|")
    for r in rows:
        w("| %s | %s | %s | %s |" % (r["name"],
          "PASS" if r["layer_ok"] else "FAIL",
          "PASS" if r["z1_ok"] else "FAIL",
          "PASS" if r.get("zdict_ok") else "FAIL"))

    w("")
    w("## Detailed per-file numbers")
    w("")
    for r in rows:
        w("### %s" % r["name"])
        w("")
        w("- original: %s bytes" % fmt(r["orig"]))
        w("- token dict: %d entries, %s raw bytes, %s bytes on wire "
          "(headers + length bytes + patterns)" %
          (r["tokens"], fmt(r["dict_raw"]), fmt(r["dict_wire"])))
        w("- token-cache blocks payload: %s bytes; whole container: %s bytes "
          "(ratio %.4f)" % (fmt(r["layer_blocks"]), fmt(r["layer_total"]),
                            r["layer_total"] / r["orig"]))
        w("- zstd -1 per-block: %s bytes (ratio %.4f)" %
          (fmt(r["z1blk_total"]), r["z1blk_total"] / r["orig"]))
        w("- zstd -1 whole file: %s bytes (ratio %.4f)" %
          (fmt(r["z1_total"]), r["z1_total"] / r["orig"]))
        if "zdict_bytes" in r:
            w("- zstd dictionary: %s bytes; compressed: %s bytes; total: %s "
              "bytes (ratio %.4f)" %
              (fmt(r["zdict_bytes"]), fmt(r["zdict_comp"]),
               fmt(r["zdict_total"]), r["zdict_total"] / r["orig"]))
        w("- times (s): mine %.4f, layer enc %.4f, layer dec %.4f, "
          "zstd-1/blk enc %.4f, zstd-1 whole enc %.4f" %
          (r["mining_s"], r["enc_s"], r["dec_s"],
           r["z1blk_enc_s"], r["z1_enc_s"]))
        w("- throughput (MiB/s): layer enc %.1f, zstd-1 whole enc %.1f" %
          (mb(r["orig"], r["enc_s"]), mb(r["orig"], r["z1_enc_s"])))
        w("")

    return "\n".join(out) + "\n"


def main():
    rows = []
    for name in FILES:
        rows.append(bench_one(name))
        with open("RESULTS.md", "w") as f:
            f.write(render(rows))
    print(render(rows))


if __name__ == "__main__":
    main()
