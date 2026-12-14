#!/usr/bin/env python3
"""Lossy/reordered-link simulator for Echo ESP/1, ESP/2 and zstd+dict.

Data: /home/timmy/echo/tele2.txt split into 500 line-aligned messages.
Every experiment is executed; numbers in RESULTS.md come from `sim.py run`.

Usage:
  python3 sim.py prepare            # build message file, train zstd dictionary
  python3 sim.py run                # encode + all loss patterns + json output
  python3 sim.py summarize          # print markdown table from results.json
"""
import json
import os
import random
import re
import shutil
import struct
import subprocess
import sys
import time
from pathlib import Path

import zstandard as zstd

import fec

ROOT = Path(__file__).resolve().parent
WORK = ROOT / "work"
SOURCE = Path("/home/timmy/echo/tele2.txt")
TOOL = ROOT / "loss_tool"
TOOL_IMP = ROOT / "loss_tool_imp"
NMSG = 500
SEEDS = (1, 2, 3)
TIMEOUT = 4  # frames of no progress before session timeout() is called

CRC_TABLE = []
for _i in range(256):
    _c = _i
    for _k in range(8):
        _c = (0x82F63B78 ^ (_c >> 1)) if _c & 1 else (_c >> 1)
    CRC_TABLE.append(_c)


def crc32c(data):
    c = 0xFFFFFFFF
    for x in data:
        c = CRC_TABLE[(c ^ x) & 0xFF] ^ (c >> 8)
    return c ^ 0xFFFFFFFF


def split_messages():
    lines = [ln + b"\n" for ln in SOURCE.read_bytes().splitlines() if ln]
    target = len(b"".join(lines)) / NMSG
    total = sum(map(len, lines))
    groups = [[] for _ in range(NMSG)]
    pos = 0
    for ln in lines:
        g = min(NMSG - 1, (pos * NMSG) // total)
        groups[g].append(ln)
        pos += len(ln)
    out = [b"".join(g) for g in groups]
    assert len(out) == NMSG and all(out), (len(out), [len(g) for g in out if not g][:3])
    return out


def prepare():
    WORK.mkdir(exist_ok=True)
    msgs = split_messages()
    with open(WORK / "messages.bin", "wb") as f:
        f.write(struct.pack(">I", len(msgs)))
        for m in msgs:
            f.write(struct.pack(">I", len(m)))
            f.write(m)
    samples = WORK / "samples"
    if samples.exists():
        shutil.rmtree(samples)
    samples.mkdir()
    for i, m in enumerate(msgs):
        (samples / f"s{i:04d}").write_bytes(m)
    best = None
    for dsz in (1024, 4096, 16384):
        dpath = WORK / f"dict{dsz}"
        r = subprocess.run(["zstd", "--train", "-r", "-q", f"--maxdict={dsz}",
                            "-o", str(dpath), str(samples)], capture_output=True)
        if r.returncode:
            print("train failed", dsz, r.stderr.decode()[:200])
            continue
        dd = zstd.ZstdCompressionDict(dpath.read_bytes())
        comp = zstd.ZstdCompressor(19, dd)
        total = sum(len(comp.compress(m)) for m in msgs)
        cand = (total + len(dd), dsz, total)
        if best is None or cand < best:
            best = cand
    _, dsz, _ = best
    shutil.copy(WORK / f"dict{dsz}", WORK / "dict.bin")
    print(f"prepared: {len(msgs)} messages, {sum(map(len, msgs))} raw bytes, "
          f"dictionary {dsz} B -> work/dict.bin")
    print("message lengths: min=%d max=%d" % (min(map(len, msgs)), max(map(len, msgs))))


def load_msgs():
    data = (WORK / "messages.bin").read_bytes()
    n = struct.unpack_from(">I", data, 0)[0]
    out, pos = [], 4
    for _ in range(n):
        ln = struct.unpack_from(">I", data, pos)[0]
        pos += 4
        out.append(data[pos:pos + ln])
        pos += ln
    return out


def run_tool(args, tool=TOOL):
    r = subprocess.run([str(tool)] + [str(a) for a in args],
                       capture_output=True, text=True)
    if r.returncode:
        raise RuntimeError(f"tool failed: {args}\n{r.stderr}")
    return r


def enc_echo(msgs, name, mode, sync, digest=0, nstreams=1, tool=TOOL):
    mf = WORK / "messages.bin"
    cf = WORK / f"c_{name}.bin"
    r = run_tool(["enc", mf, cf, mode, sync, digest, nstreams], tool=tool)
    m = re.search(r"secs=([0-9.]+)", r.stderr)
    enc_secs = float(m.group(1)) if m else 0.0
    meta = []
    for line in r.stdout.splitlines():
        p = line.split()
        if p and p[0] == "E":
            meta.append(dict(idx=int(p[1]), seq=int(p[2]), plen=int(p[3]),
                             crc=int(p[4]), flags=int(p[5])))
    assert len(meta) == len(msgs)
    entries = fec.parse_container(cf.read_bytes())
    return dict(name=name, mode="robust" if mode == 0 else "sessioncrc" if mode == 2
                else "session", enc_secs=enc_secs, meta=meta, entries=entries,
                raw=sum(map(len, msgs)))


def enc_zstd(msgs, name="zstd"):
    dd = zstd.ZstdCompressionDict((WORK / "dict.bin").read_bytes())
    comp = zstd.ZstdCompressor(19, dd)
    t0 = time.perf_counter()
    meta, entries = [], []
    for i, m in enumerate(msgs):
        z = comp.compress(m)
        frame = b"\xDA" + struct.pack(">I", i) + z + struct.pack(">I", crc32c(m))
        meta.append(dict(idx=i, seq=i, plen=len(m), crc=crc32c(m), flags=0))
        entries.append(("D", frame))
    secs = time.perf_counter() - t0
    return dict(name=name, mode="zstd", enc_secs=secs, meta=meta, entries=entries,
                raw=sum(map(len, msgs)), dict_bytes=len(dd))


def seq_of(frame, mode):
    return fec.frame_seq(frame, mode)


def payload_range(frame, mode):
    if mode == "zstd":
        return 5, len(frame) - 4
    _, _, off, trailer, _, _ = fec.echo_frame_parts(frame, mode)
    return off, len(frame) - trailer


def apply_pattern(entries, pattern, p, rng, mode):
    didx = [i for i, (t, _) in enumerate(entries) if t == "D"]
    events = []
    out = list(entries)
    if pattern == "clean":
        return out, events
    if pattern in ("drop", "corrupt"):
        keep = []
        for i, (t, b) in enumerate(entries):
            hit = rng.random() < p
            if hit:
                if t == "D":
                    events.append(int(seq_of(b, mode)))
                if pattern == "drop":
                    continue
                s, e = (5, len(b) - 4) if t == "P" else payload_range(b, mode)
                if e > s:
                    bb = bytearray(b)
                    bb[s + rng.randrange(e - s)] ^= 1 << rng.randrange(8)
                    b = bytes(bb)
            keep.append((t, b))
        return keep, events
    if pattern == "dup":
        out = []
        for t, b in entries:
            out.append((t, b))
            if t == "D" and rng.random() < p:
                out.append(("D", b))
                events.append(("dup", int(seq_of(b, mode))))
        return out, events
    if pattern == "reorder":
        # Adjacent transpositions, each independent with probability p.
        byseq = {seq_of(entries[i][1], mode): entries[i] for i in didx}
        seqs = sorted(byseq)
        for k in range(0, len(seqs) - 1, 2):
            if rng.random() < p:
                seqs[k], seqs[k + 1] = seqs[k + 1], seqs[k]
        rest = [e for e in entries if e[0] != "D"]
        return rest + [byseq[s] for s in seqs], events
    raise ValueError(pattern)


def dec_echo(entries, name, mode, timeout=TIMEOUT, tool=TOOL):
    cf = WORK / f"m_{name}.bin"
    pf = WORK / f"p_{name}.bin"
    fec.write_container(entries, cf)
    modeid = 0 if mode == "robust" else 2 if mode == "sessioncrc" else 1
    r = run_tool(["dec", cf, modeid, timeout, pf], tool=tool)
    m = re.search(r"secs=([0-9.]+)", r.stderr)
    secs = float(m.group(1)) if m else 0.0
    delivered, errors = [], []
    for line in r.stdout.splitlines():
        p = line.split()
        if len(p) < 6:
            continue
        if p[0] == "D":
            delivered.append(dict(seq=int(p[2]), plen=int(p[3]),
                                  crc=int(p[4]), fidx=int(p[1])))
        elif p[0] == "X":
            errors.append(dict(seq=int(p[2]), status=int(p[4])))
    return delivered, errors, secs


def dec_zstd(entries, timeout=TIMEOUT):
    dd = zstd.ZstdCompressionDict((WORK / "dict.bin").read_bytes())
    dec = zstd.ZstdDecompressor(dd)
    seqs = []
    for t, b in entries:
        if t == "D":
            seqs.append(int.from_bytes(b[1:5], "big"))
    expected = min(seqs) if seqs else 0
    pending = {}
    delivered, errors = [], []
    t0 = time.perf_counter()

    def deliver(fb):
        s2 = int.from_bytes(fb[1:5], "big")
        want = int.from_bytes(fb[-4:], "big")
        try:
            plain = dec.decompress(fb[5:-4])
        except zstd.ZstdError:
            errors.append(dict(seq=s2, status=-1))
            return
        if crc32c(plain) != want:
            errors.append(dict(seq=s2, status=-2))
        else:
            delivered.append(dict(seq=s2, plen=len(plain), crc=want, fidx=s2))

    for t, b in entries:
        if t != "D":
            continue
        s = int.from_bytes(b[1:5], "big")
        if s < expected:
            continue  # duplicate detection, no state change
        if s > expected:
            pending[s] = b
            if len(pending) > 8:  # link timeout: skip the missing frames
                expected = min(pending)
            else:
                continue
        else:
            deliver(b)
            expected += 1
        while expected in pending:
            deliver(pending.pop(expected))
            expected += 1
    secs = time.perf_counter() - t0
    return delivered, errors, secs


def overhead(codec, meta=None, dict_bytes=0, parity_bytes=0):
    meta = codec["meta"] if meta is None else meta
    raw = sum(m["plen"] for m in meta)
    if codec["mode"] == "zstd":
        wire = sum(len(b) for t, b in codec["entries"] if t == "D")
        return dict(raw=raw, wire=wire, hdr=5 * len(meta), crc=4 * len(meta),
                    seq=4 * len(meta), varint=0, sync_frames=0, digest_frames=0,
                    dict_bytes=dict_bytes, parity_bytes=parity_bytes,
                    payload=wire - 9 * len(meta))
    wire = 0
    hdr = crc = seq = varint = 0
    sync = dig = 0
    rob = codec["mode"] == "robust"
    for t, b in codec["entries"]:
        if t != "D":
            continue
        wire += len(b)
        s, flags, off, trailer, plen, clen = fec.echo_frame_parts(b, codec["mode"])
        hdr += (4 if rob else 10)
        seq += 2 if rob else 4
        varint += off - (4 if rob else 10)
        crc += 4 if flags & 0x02 else 0
        dig += 8 if flags & 0x08 else 0
        sync += 1 if flags & 0x01 else 0
    return dict(raw=raw, wire=wire, hdr=hdr, crc=crc, seq=seq, varint=varint,
                sync_frames=sync, digest_frames=dig, dict_bytes=dict_bytes,
                parity_bytes=parity_bytes, payload=wire - hdr - crc - varint - dig)


def analyze(codec, delivered, errors, events, t0, name, pattern, p, seed,
            variant="baseline", recovered=0, parity_bytes=0):
    meta = codec["meta"]
    seq2idx = {m["seq"]: m["idx"] for m in meta}
    msgs = codec.get("msgs") or []
    good, out_of_order = [], 0
    last_idx = -1
    for d in delivered:
        idx = seq2idx.get(d["seq"])
        if idx is None:
            continue
        m = meta[idx]
        if d["plen"] != m["plen"] or d["crc"] != m["crc"]:
            continue
        if idx < last_idx:
            out_of_order += 1
        last_idx = idx
        good.append(idx)
    uniq = sorted(set(good))
    correct_bytes = sum(meta[i]["plen"] for i in uniq)
    prefix = 0
    for i in uniq:
        if i != prefix:
            break
        prefix += 1
    in_order_bytes = sum(meta[i]["plen"] for i in range(prefix))
    # Resync delay: frames skipped between each loss/corruption event and the
    # first correct message delivered strictly after it.
    delays = []
    for ev in events:
        ev_idx = ev[1] if isinstance(ev, tuple) else seq2idx.get(ev, -1)
        if ev_idx < 0:
            continue
        nxt = [i for i in uniq if i > ev_idx]
        delays.append((min(nxt) - ev_idx - 1) if nxt else None)
    finite = [d for d in delays if d is not None]
    return dict(name=name, variant=variant, pattern=pattern, p=p, seed=seed,
                recovered=recovered, parity_bytes=parity_bytes,
                raw=codec["raw"], delivered_correct_bytes=correct_bytes,
                in_order_bytes=in_order_bytes, delivered_msgs=len(uniq),
                out_of_order=out_of_order, errors=len(errors),
                events=len(events), resync_mean=sum(finite) / len(finite) if finite else None,
                resync_max=max(finite) if finite else None,
                unrecovered=len(delays) - len(finite),
                decode_secs=t0, decode_mbps=codec["raw"] / t0 / 1e6 if t0 else 0)


def main():
    cmd = sys.argv[1] if len(sys.argv) > 1 else "run"
    if cmd == "prepare":
        prepare()
        return
    msgs = load_msgs()
    # Codec configurations: (name, mode, sync, digest)
    configs = [
        ("robust_s0", 0, 0, 0),
        ("robust_s25", 0, 25, 0),
        ("robust_s50", 0, 50, 0),
        ("session_s0", 2, 0, 0),
        ("session_s25", 2, 25, 0),
        ("session_s25_d20", 2, 25, 20),
    ]
    patterns = [("clean", 0.0), ("drop", 0.001), ("drop", 0.01), ("drop", 0.05),
                ("corrupt", 0.001), ("corrupt", 0.01), ("corrupt", 0.05),
                ("dup", 0.01), ("dup", 0.05), ("reorder", 0.01), ("reorder", 0.05)]
    results = []
    overheads = {}
    for name, mode, sync, dig in configs:
        codec = enc_echo(msgs, name, mode, sync, dig)
        codec["msgs"] = msgs
        overheads[name] = overhead(codec)
        print(f"encoded {name}: wire={overheads[name]['wire']} sync={overheads[name]['sync_frames']}", flush=True)
        for pattern, p in patterns:
            for seed in SEEDS:
                rng = random.Random(seed * 7919 + sum(map(ord, pattern)))
                entries, events = apply_pattern(codec["entries"], pattern, p, rng,
                                                codec["mode"])
                nm = f"{name}_{pattern}_{p}_{seed}"
                d, e, secs = dec_echo(entries, nm, codec["mode"])
                results.append(analyze(codec, d, e, events, secs, name,
                                       pattern, p, seed))
        print(f"  decoded {name}: {len(patterns) * len(SEEDS)} runs", flush=True)

    zc = enc_zstd(msgs)
    zc["msgs"] = msgs
    overheads["zstd"] = overhead(zc, dict_bytes=zc.get("dict_bytes", 0))
    print(f"encoded zstd: wire={overheads['zstd']['wire']} dict={zc['dict_bytes']}", flush=True)
    for pattern, p in patterns:
        for seed in SEEDS:
            rng = random.Random(seed * 7919 + hash(pattern) % 1000)
            entries, events = apply_pattern(zc["entries"], pattern, p, rng, "zstd")
            d, e, secs = dec_zstd(entries)
            results.append(analyze(zc, d, e, events, secs, "zstd", pattern, p, seed))
    print("decoded zstd", flush=True)

    out = dict(messages=NMSG, raw=sum(map(len, msgs)), timeout=TIMEOUT,
               overheads=overheads, results=results)
    (WORK / "results.json").write_text(json.dumps(out, indent=2))
    print("wrote work/results.json")


def run_improvements():
    msgs = load_msgs()
    improved = []
    overheads = {}
    imp_patterns = [("dup", 0.01), ("dup", 0.05), ("reorder", 0.01),
                    ("reorder", 0.05), ("drop", 0.01), ("drop", 0.05),
                    ("corrupt", 0.01), ("corrupt", 0.05)]
    configs = [("robust_s25", 0, 25), ("robust_s50", 0, 50),
               ("session_s25", 2, 25)]
    for name, mode, sync in configs:
        codec = enc_echo(msgs, "imp_" + name, mode, sync,
                         20 if mode == 2 else 0, tool=TOOL_IMP)
        overheads["imp_" + name] = overhead(codec)
        for pattern, p in imp_patterns:
            for seed in SEEDS:
                rng = random.Random(seed * 7919 + sum(map(ord, pattern)))
                entries, events = apply_pattern(codec["entries"], pattern, p, rng,
                                                codec["mode"])
                d, e, secs = dec_echo(entries, f"i_{name}_{pattern}_{p}_{seed}",
                                      codec["mode"], tool=TOOL_IMP)
                improved.append(analyze(codec, d, e, events, secs, name, pattern, p,
                                        seed, variant="imp", recovered=0))
        print(f"improved decoder {name}: {len(imp_patterns) * len(SEEDS)} runs",
              flush=True)

    # Shorter sync intervals change only a parameter; measure the size/resync
    # trade-off explicitly (no code change for this one).
    for sync in (5, 10, 100):
        name = f"robust_s{sync}"
        codec = enc_echo(msgs, "sweep_" + name, 0, sync)
        overheads[name] = overhead(codec)
        for pattern, p in [("clean", 0.0), ("drop", 0.01), ("drop", 0.05)]:
            for seed in SEEDS:
                rng = random.Random(seed * 7919 + sum(map(ord, pattern)))
                entries, events = apply_pattern(codec["entries"], pattern, p, rng,
                                                codec["mode"])
                d, e, secs = dec_echo(entries, f"s_{name}_{pattern}_{seed}",
                                      codec["mode"])
                improved.append(analyze(codec, d, e, events, secs, name, pattern, p,
                                        seed, variant="sync_sweep"))
        print(f"sync sweep {name}: wire={overheads[name]['wire']}", flush=True)

    # Systematic XOR FEC framing: parity every K frames, repair one loss/group.
    fec_patterns = [("drop", 0.001), ("drop", 0.01), ("drop", 0.05),
                    ("corrupt", 0.01), ("dup", 0.01), ("reorder", 0.01)]
    for base, mode, sync in [("robust_s25", 0, 25), ("session_s25", 2, 25)]:
        plain = enc_echo(msgs, "fecbase_" + base, mode, sync,
                         20 if mode == 2 else 0)
        for group in (8, 16):
            withenc, pbytes = fec.add_parity(plain["entries"], plain["mode"], group)
            codec = dict(plain, entries=withenc)
            for pattern, p in fec_patterns:
                for seed in SEEDS:
                    rng = random.Random(seed * 7919 + sum(map(ord, pattern)))
                    entries, events = apply_pattern(withenc, pattern, p, rng,
                                                    plain["mode"])
                    repaired, rec = fec.repair(entries, plain["mode"])
                    d, e, secs = dec_echo(repaired,
                                          f"f_{base}_{group}_{pattern}_{p}_{seed}",
                                          plain["mode"])
                    improved.append(analyze(plain, d, e, events, secs, base, pattern,
                                            p, seed, variant=f"fec{group}",
                                            recovered=rec, parity_bytes=pbytes))
            print(f"FEC {base} group={group}: parity={pbytes} B", flush=True)

    zc = enc_zstd(msgs)
    for group in (8, 16):
        withenc, pbytes = fec.add_parity(zc["entries"], "zstd", group)
        for pattern, p in fec_patterns:
            for seed in SEEDS:
                rng = random.Random(seed * 7919 + sum(map(ord, pattern)))
                entries, events = apply_pattern(withenc, pattern, p, rng, "zstd")
                repaired, rec = fec.repair(entries, "zstd")
                d, e, secs = dec_zstd(repaired)
                improved.append(analyze(zc, d, e, events, secs, "zstd", pattern,
                                        p, seed, variant=f"fec{group}",
                                        recovered=rec, parity_bytes=pbytes))
        print(f"FEC zstd group={group}: parity={pbytes} B", flush=True)

    (WORK / "improvements.json").write_text(json.dumps(
        dict(results=improved, overheads=overheads), indent=2))
    print("wrote work/improvements.json")


if __name__ == "__main__":
    cmd = sys.argv[1] if len(sys.argv) > 1 else "run"
    if cmd == "prepare":
        prepare()
    elif cmd == "run":
        main()
    elif cmd == "improve":
        run_improvements()
    else:
        raise SystemExit("unknown command: " + cmd)
