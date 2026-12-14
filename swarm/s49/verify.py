#!/usr/bin/env python3
"""s49: verify 4-byte variable header round trips on all corpora/profiles,
compare wire bytes with the original 8-byte header, and measure zstd frame
header overhead.  Writes verify_results.json and verify.log."""
import concurrent.futures as cf
import hashlib
import json
import os
import re
import subprocess
import sys

import zstandard as zstd

ROOT = "/home/timmy/echo"
HERE = "/home/timmy/echo/swarm/s49"
NEW = os.path.join(HERE, "echo")
OLD = os.path.join(ROOT, "echo")
WORK = os.path.join(HERE, "tmp")
os.makedirs(WORK, exist_ok=True)

CORPORA = [
    "english.txt", "source.txt", "csv.txt", "json.txt", "logs.txt",
    "tele2.txt", "telemetry.txt", "text.txt",
    "binary.bin", "random.bin", "numeric.bin", "bitstream.bin",
    "segments.bin", "walk16.bin",
    "num_multisensor.bin", "num_sine_noise.bin", "num_staircase.bin",
    "num_walk_pm1.bin", "num_walk_pm2.bin",
]
PROFILES = ["max", "fast", "lite", "numeric", "raw", "auto", "byte", "lz",
            "autofast", "lzs"]


def parse_vhdr(buf):
    v = 0
    shift = 0
    n = 0
    while n < len(buf) and n < 10:
        b = buf[n]
        n += 1
        v |= (b & 0x7f) << shift
        if not (b & 0x80):
            return {"hdrlen": n, "profile": v & 15,
                    "lanes": ((v >> 4) & 3) + 1, "length": v >> 6}
        shift += 7
    return None


def run(cmd):
    p = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    if p.returncode != 0:
        raise RuntimeError("cmd failed %r: %s" % (cmd, p.stderr.decode(errors="replace")))
    return p.stderr.decode(errors="replace")


def one(corpus, profile):
    src = os.path.join(ROOT, corpus)
    with open(src, "rb") as f:
        data = f.read()
    tag = hashlib.sha1((corpus + profile).encode()).hexdigest()[:12]
    nenc = os.path.join(WORK, "new_" + tag + ".enc")
    ndec = os.path.join(WORK, "new_" + tag + ".dec")
    oenc = os.path.join(WORK, "old_" + tag + ".enc")

    serr = run([NEW, "enc", src, nenc, profile])
    m = re.search(r"hdr=(\d+)", serr)
    if not m:
        raise RuntimeError("no hdr= in stderr: " + serr)
    stderr_hdr = int(m.group(1))
    with open(nenc, "rb") as f:
        newenc = f.read()
    h = parse_vhdr(newenc)
    if h is None or h["hdrlen"] != stderr_hdr:
        raise RuntimeError("header parse mismatch: %r vs %d (%s)" % (h, stderr_hdr, serr))
    if h["length"] != len(data):
        raise RuntimeError("length mismatch %s %s: %d != %d" %
                           (corpus, profile, h["length"], len(data)))
    if h["hdrlen"] != 4:
        raise RuntimeError("expected 4-byte header for %s (%d bytes), got %d" %
                           (corpus, len(data), h["hdrlen"]))

    run([NEW, "dec", nenc, ndec])
    with open(ndec, "rb") as f:
        dec = f.read()
    if dec != data:
        raise RuntimeError("ROUND TRIP MISMATCH %s %s" % (corpus, profile))

    # Baseline binary uses the original fixed 8-byte header.
    run([OLD, "enc", src, oenc, profile])
    with open(oenc, "rb") as f:
        oldenc = f.read()
    oh = int.from_bytes(oldenc[:8], "big")
    old = {"hdrlen": 8, "profile": (oh >> 60) & 15,
           "lanes": ((oh >> 58) & 3) + 1, "length": oh & ((1 << 58) - 1)}
    if old["length"] != h["length"] or old["profile"] != h["profile"] or \
            old["lanes"] != h["lanes"]:
        raise RuntimeError("header field mismatch %s %s: %r vs %r" %
                           (corpus, profile, h, old))
    if oldenc[8:] != newenc[h["hdrlen"]:]:
        raise RuntimeError("payload mismatch %s %s" % (corpus, profile))
    if len(oldenc) - len(newenc) != 4:
        raise RuntimeError("wire delta != 4: %s %s" % (corpus, profile))

    for p in (nenc, ndec, oenc):
        os.remove(p)
    return {"corpus": corpus, "profile": profile, "inlen": len(data),
            "new_hdrlen": h["hdrlen"], "old_hdrlen": 8,
            "new_profile": h["profile"], "lanes": h["lanes"],
            "new_total": len(newenc), "old_total": len(oldenc),
            "saved": len(oldenc) - len(newenc), "roundtrip": "OK"}


# ---- zstd frame header measurement ---------------------------------------
def fhd_probe():
    data = bytes(range(256)) * 4
    c = zstd.ZstdCompressor(level=3, write_content_size=False, write_checksum=False)
    base = c.compress(data)
    c2 = zstd.ZstdCompressor(level=3, write_content_size=False, write_checksum=True)
    chk = c2.compress(data)
    c3 = zstd.ZstdCompressor(level=3, write_content_size=True, write_checksum=False)
    fcs = c3.compress(data)
    d0, d1, d2 = base[4], chk[4], fcs[4]
    ck = d0 ^ d1
    # Spec: Frame_Content_Size_flag = bits 7-6, Single_Segment_flag = bit 5,
    # Content_Checksum_flag = bit 2, Dictionary_ID_flag = bits 1-0.
    # py-zstandard sets FCS flag=1 (2-byte size) plus single=1 for this input,
    # so the size probe changes two bits; derive the single bit from bit 5.
    if ck != (1 << 2):
        raise RuntimeError("unexpected checksum FHD: %02x ^ %02x" % (d0, d1))
    if not (d2 & (1 << 5)):
        raise RuntimeError("unexpected size FHD: %02x" % d2)
    dctx = zstd.ZstdCompressionDict(b"abcd" * 32)
    c4 = zstd.ZstdCompressor(level=3, dict=dctx, write_content_size=False)
    dfhd = c4.compress(data)[4]
    if (dfhd & 3) == 0:
        raise RuntimeError("unexpected dict FHD: %02x" % dfhd)
    return {"checksum_bit": 2, "single_bit": 5,
            "base_fhd": d0, "checksum_fhd": d1, "size_fhd": d2,
            "dict_fhd": dfhd}


def zstd_frame_header_len(frame, probe):
    if frame[:4] != b"\x28\xb5\x2f\xfd":
        raise RuntimeError("not a zstd frame")
    fhd = frame[4]
    fcs_flag = (fhd >> 6) & 3
    single = (fhd >> probe["single_bit"]) & 1
    dict_flag = fhd & 3
    fcs_bytes = (1 if single else 0) if fcs_flag == 0 else (2, 4, 8)[fcs_flag - 1]
    dict_bytes = (0, 1, 2, 4)[dict_flag]
    win_bytes = 0 if single else 1
    n = 4 + 1 + fcs_bytes + dict_bytes + win_bytes
    # Sanity: a valid zstd block header must follow the frame header.
    if n + 3 <= len(frame):
        bh = int.from_bytes(frame[n:n + 3], "little")
        btype = (bh >> 1) & 3
        bsize = bh >> 3
        if btype > 2 or n + 3 + bsize > len(frame):
            raise RuntimeError("implausible frame header len %d fhd=%02x" % (n, fhd))
    return n, {"fhd": fhd, "fcs_flag": fcs_flag, "single": single,
               "dict_bytes": dict_bytes, "fcs_bytes": fcs_bytes,
               "window_bytes": win_bytes, "header": n,
               "frame_len": len(frame)}


def zstd_measure():
    probe = fhd_probe()
    out = []
    for corpus in CORPORA:
        with open(os.path.join(ROOT, corpus), "rb") as f:
            data = f.read()
        row = {"corpus": corpus, "inlen": len(data), "levels": {}}
        for level in (1, 3, 9, 19):
            c = zstd.ZstdCompressor(level=level, write_content_size=True,
                                    write_checksum=False)
            frame = c.compress(data)
            n, info = zstd_frame_header_len(frame, probe)
            row["levels"][str(level)] = dict(info)
        out.append(row)
    return probe, out


def main():
    results = []
    with cf.ThreadPoolExecutor(max_workers=4) as ex:
        futs = [ex.submit(one, c, p) for c in CORPORA for p in PROFILES]
        for i, fut in enumerate(cf.as_completed(futs)):
            r = fut.result()
            results.append(r)
            if (i + 1) % 20 == 0:
                print("roundtrips: %d/%d" % (i + 1, len(futs)), flush=True)
    results.sort(key=lambda r: (CORPORA.index(r["corpus"]), PROFILES.index(r["profile"])))
    probe, zrows = zstd_measure()

    payload = {
        "new_header": "LEB128 varint of V=(len<<6)|((lanes-1)<<4)|profile",
        "old_header_bytes": 8,
        "new_header_bytes_corpora": sorted({r["new_hdrlen"] for r in results}),
        "combos": len(results),
        "roundtrips_ok": sum(1 for r in results if r["roundtrip"] == "OK"),
        "total_bytes_saved": sum(r["saved"] for r in results),
        "fhd_probe": probe,
        "results": results,
        "zstd": zrows,
    }
    with open(os.path.join(HERE, "verify_results.json"), "w") as f:
        json.dump(payload, f, indent=1)

    z3 = [r["levels"]["3"]["header"] for r in zrows]
    print("ROUND TRIPS: %d/%d OK" % (payload["roundtrips_ok"], payload["combos"]))
    print("NEW HEADER BYTES (all corpora): %s" % payload["new_header_bytes_corpora"])
    print("Saved per file: %d bytes; aggregate over %d combos: %d bytes" %
          (4, payload["combos"], payload["total_bytes_saved"]))
    print("ZSTD FHD probe: %r" % probe)
    print("ZSTD frame header bytes (level 3): min=%d mean=%.2f max=%d" %
          (min(z3), sum(z3) / len(z3), max(z3)))
    print("Wire: echo new=4 B vs zstd=%d B -> %.1f%% smaller; echo old=8 B vs zstd=%d B -> %.1f%% smaller" %
          (round(sum(z3) / len(z3)),
           100.0 * (1 - 4 / (sum(z3) / len(z3))),
           round(sum(z3) / len(z3)),
           100.0 * (1 - 8 / (sum(z3) / len(z3)))))
    print("wrote verify_results.json")


if __name__ == "__main__":
    main()
