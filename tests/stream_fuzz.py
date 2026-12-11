#!/usr/bin/env python3
"""Adversarial tests of the ESP/1 framing layer via ./echo senc / sdec.

Covers frame sizes, both profiles, all sync intervals, frame loss with
DESYNC->SYNC recovery, random bit flips, truncation at many cut points, and a
16-bit sequence-number wrap (>65540 frames).
"""
import os
import random
import re
import subprocess
import sys
import tempfile
import time

ECHO = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "echo")
TMP = tempfile.mkdtemp(prefix="echo_sfuzz_", dir="/tmp/opencode")
PASS = 0
FAIL = 0
NOTES = []
BAD_RE = re.compile(r"([0-9]+) frames ok, ([0-9]+) bad")
FRAMES_RE = re.compile(r"([0-9]+) bytes in ([0-9]+) frames")


def report(ok, name, detail=""):
    global PASS, FAIL
    if ok:
        PASS += 1
    else:
        FAIL += 1
    print("%-4s %s%s" % ("ok" if ok else "FAIL", name,
                         ("  -- " + detail) if detail else ""))
    sys.stdout.flush()
    return ok


def run(args, data, timeout=600):
    # Other agents may be rebuilding ./echo concurrently; tolerate a briefly
    # missing binary rather than misreporting it as a protocol failure.
    for attempt in range(50):
        try:
            r = subprocess.run([ECHO] + args, input=data, capture_output=True,
                               timeout=timeout)
            return r.stdout, r.stderr.decode(errors="replace"), r.returncode
        except (FileNotFoundError, PermissionError, OSError):
            if attempt == 49:
                raise
            time.sleep(0.2)


def enc(data, msgsize, robust=False, sync=None, timeout=600):
    args = ["senc", str(msgsize)]
    if robust:
        args.append("robust")
    if sync is not None:
        args += ["sync", str(sync)]
    out, err, rc = run(args, data, timeout=timeout)
    if rc != 0:
        raise RuntimeError("senc rc=%d: %s" % (rc, err.strip()))
    return out, err


def dec(stream, robust=False):
    args = ["sdec"] + (["robust"] if robust else [])
    out, err, rc = run(args, stream)
    return out, err, rc


def parse_frames(stream, robust):
    """Return list of dicts: start, end, seq, flags, plen, msg (from stream)."""
    frames = []
    pos = 0

    def varint(p):
        v = 0
        shift = 0
        i = 0
        while i < 10 and p + i < len(stream):
            b = stream[p + i]
            i += 1
            v |= (b & 0x7F) << shift
            if not (b & 0x80):
                return v, i
            shift += 7
        raise ValueError("bad varint")

    while pos < len(stream):
        start = pos
        seq, flags = None, 0
        if robust:
            if len(stream) - pos < 4:
                raise ValueError("short robust header")
            if stream[pos] != 0xEC:
                raise ValueError("bad magic at %d" % pos)
            flags = stream[pos + 1] & 0x0F
            seq = (stream[pos + 2] << 8) | stream[pos + 3]
            pos += 4
        plen, n = varint(pos)
        pos += n
        clen, n = varint(pos)
        pos += n
        payload = pos
        pos += clen
        if flags & 0x02:
            pos += 4  # CRC32C
        frames.append({"start": start, "end": pos, "seq": seq, "flags": flags,
                       "plen": plen, "payload": payload, "clen": clen})
    return frames


def make_data(n, seed):
    rng = random.Random(seed)
    return bytes(rng.getrandbits(8) for _ in range(n))


# ---------------------------------------------------------------- sections

def section_sizes_and_profiles():
    print("\n== frame sizes / profiles / sync intervals ==")
    cases = []
    for msgsize, nframes in [(1, 300), (7, 200), (64, 200),
                             (512, 200), (65536, 3)]:
        cases.append((msgsize, nframes, False, None))
        cases.append((msgsize, nframes, True, None))
        for si in (1, 7, 50, 0):
            cases.append((msgsize, nframes, True, si))
    for msgsize, nframes, robust, sync in cases:
        data = make_data(msgsize * nframes, 1000 + msgsize + (sync or 0))
        label = "size=%-5d %s sync=%s" % (
            msgsize, "robust" if robust else "compact",
            "none" if sync is None else sync)
        try:
            stream, e1 = enc(data, msgsize, robust, sync)
            out, e2, rc = dec(stream, robust)
            m = FRAMES_RE.search(e1)
            nf = int(m.group(2)) if m else -1
            ok = (rc == 0 and out == data and nf == nframes)
            detail = "frames=%d/%d %d bytes" % (nf, nframes, len(stream))
            if not ok:
                detail += " rc=%d out=%d expected=%d err=%s" % (
                    rc, len(out), len(data), e2.strip())
            report(ok, label, detail)
        except Exception as exc:
            report(False, label, str(exc))


def expected_after_drop(messages, frames, dropped):
    """Mirror decoder state machine: gap -> DESYNC until SYNC frame."""
    kept = []
    seq = 0
    lost = False
    for i, f in enumerate(frames):
        if i in dropped:
            continue
        if f["flags"] & 0x01:  # ECHO_FLAG_SYNC
            lost = False
            seq = f["seq"]
        elif lost:
            continue
        elif f["seq"] != seq:
            lost = True
            continue
        kept.append(messages[i])
        seq = (seq + 1) & 0xFFFF
    return b"".join(kept)


def section_frame_loss():
    print("\n== robust frame loss: DESYNC and SYNC recovery ==")
    msgsize, nframes = 64, 40
    data = make_data(msgsize * nframes, 4242)
    messages = [data[i * msgsize:(i + 1) * msgsize] for i in range(nframes)]
    stream, _ = enc(data, msgsize, True, 7)
    frames = parse_frames(stream, True)
    sync_idx = [i for i, f in enumerate(frames) if f["flags"] & 0x01]
    report(len(frames) == nframes, "parsed %d frames" % nframes,
           "sync frames at %s" % sync_idx)

    scenarios = [
        ("drop non-SYNC frame 10", {10}),
        ("drop non-SYNC frames 10,11", {10, 11}),
        ("drop SYNC frame 14", {14}),
        ("drop frames 9,14,15", {9, 14, 15}),
        ("drop last frame", {nframes - 1}),
        ("drop first frame", {0}),
    ]
    for name, dropped in scenarios:
        trimmed = b"".join(stream[f["start"]:f["end"]]
                           for i, f in enumerate(frames) if i not in dropped)
        expect = expected_after_drop(messages, frames, dropped)
        out, err, rc = dec(trimmed, True)
        m = BAD_RE.search(err)
        bad = int(m.group(2)) if m else -1
        exact = out == expect
        # Need at least one bad frame for scenarios with a following non-SYNC
        # frame before the next SYNC, except dropping the final frame.
        want_bad = any(i not in dropped for i in range(min(dropped) + 1,
                       nframes) if not (frames[i]["flags"] & 0x01))
        ok = rc == 0 and exact and (bad >= 1 if want_bad else bad >= 0)
        report(ok, name, "bad=%d rc=%d out=%d expected=%d" %
               (bad, rc, len(out), len(expect)))


def section_bitflips():
    print("\n== random bit flips in framed stream ==")
    for sync in (None, 7):
        msgsize, nframes = 64, 24
        data = make_data(msgsize * nframes, 777 + (sync or 0))
        messages = [data[i * msgsize:(i + 1) * msgsize]
                    for i in range(nframes)]
        stream, _ = enc(data, msgsize, True, sync)
        frames = parse_frames(stream, True)
        rng = random.Random(31337 + (sync or 0))
        crashes = 0
        clean = 0
        crc = 0
        other = 0
        for trial in range(40):
            f = rng.choice(frames)
            # flip a byte inside the compressed payload (header stays valid)
            off = rng.randrange(f["payload"], f["payload"] + f["clen"])
            b = bytearray(stream)
            b[off] ^= 1 << rng.randrange(8)
            out, err, rc = run(["sdec", "robust"], bytes(b))
            if rc < 0 or rc not in (0, 1):
                crashes += 1
                report(False, "flip trial %d sync=%s" % (trial, sync),
                       "crash rc=%d at byte %d" % (rc, off))
                continue
            m = BAD_RE.search(err)
            bad = int(m.group(2)) if m else -1
            if out == data and bad == 0:
                clean += 1
            elif bad >= 1 and len(out) <= len(data) and len(out) % msgsize == 0 and \
                    all(out[k * msgsize:(k + 1) * msgsize] in messages
                        for k in range(len(out) // msgsize)):
                # CRC error (possibly followed by SYNC recovery) skips whole
                # frames; every emitted frame must still be an original one.
                crc += 1
            else:
                other += 1
                report(False, "flip trial %d sync=%s" % (trial, sync),
                       "rc=%d bad=%d out=%d expected=%d err=%s" %
                       (rc, bad, len(out), len(data), err.strip()))
        report(crashes == 0 and other == 0,
               "80 bit-flip trials (sync=%s)" % sync,
               "clean=%d crc/desync=%d crash=%d other=%d" %
               (clean, crc, crashes, other))


def section_truncation():
    print("\n== truncation at many cut points ==")
    msgsize, nframes = 128, 40
    data = make_data(msgsize * nframes, 999)
    stream, _ = enc(data, msgsize, True, 7)
    rng = random.Random(555)
    cuts = sorted(set([0, 1, 2, 3, 4, 5, len(stream) // 2, len(stream) - 1] +
                      [int(len(stream) * i / 60) for i in range(61)] +
                      [rng.randrange(len(stream) + 1) for _ in range(60)]))
    crashes = 0
    badout = 0
    for cut in cuts:
        out, err, rc = dec(stream[:cut], True)
        if rc < 0 or rc not in (0, 1):
            crashes += 1
            report(False, "truncate at %d" % cut, "crash rc=%d" % rc)
        elif len(out) > len(data) or not data.startswith(out):
            badout += 1
            report(False, "truncate at %d" % cut,
                   "output not a prefix (%d bytes)" % len(out))
    report(crashes == 0 and badout == 0,
           "%d truncation cut points" % len(cuts),
           "crashes=%d bad-output=%d stream=%d bytes" %
           (crashes, badout, len(stream)))


def section_empty_and_header_flips():
    print("\n== empty streams and header/trailer corruption ==")
    for robust in (False, True):
        args = ["senc", "64"] + (["robust"] if robust else [])
        out, err, rc = run(args, b"")
        dout, derr, drc = dec(out, robust)
        report(rc == 0 and drc == 0 and dout == b"",
               "empty stream %s" % ("robust" if robust else "compact"),
               "frames=%s err=%s" % (err.strip(), derr.strip()))

    data = make_data(64 * 20, 12345)
    stream, _ = enc(data, 64, True, 7)
    frames = parse_frames(stream, True)
    rng = random.Random(8080)
    crashes = 0
    checked = 0
    for trial in range(60):
        f = rng.choice(frames)
        # Header (magic/version/flags/seq), length varint, or CRC trailer.
        zone = rng.choice(["header", "plen", "crc"])
        if zone == "header":
            off = f["start"] + rng.randrange(4)
        elif zone == "plen":
            off = f["start"] + 4 + rng.randrange(2)
        else:
            off = f["end"] - 1 - rng.randrange(4)
        b = bytearray(stream)
        b[off] ^= 1 << rng.randrange(8)
        try:
            out2, err2, rc2 = run(["sdec", "robust"], bytes(b), timeout=60)
        except subprocess.TimeoutExpired:
            report(False, "header-flip trial %d" % trial, "TIMEOUT")
            crashes += 1
            continue
        checked += 1
        if rc2 < 0 or rc2 not in (0, 1) or len(out2) > len(data):
            crashes += 1
            report(False, "header-flip trial %d (%s)" % (trial, zone),
                   "rc=%d out=%d err=%s" % (rc2, len(out2), err2.strip()))
    report(crashes == 0, "%d header/length/CRC flip trials" % checked,
           "crashes/bad-output=%d" % crashes)


def section_seq_wrap():
    print("\n== 16-bit sequence wrap ==")
    n = 65540  # > 65536, crosses seq 0xffff -> 0
    data = bytes(i & 0xFF for i in range(n))
    t0 = time.time()
    try:
        stream, e1 = enc(data, 1, True, None, timeout=900)
        out, e2, rc = dec(stream, True)
        m = FRAMES_RE.search(e1)
        nf = int(m.group(2)) if m else -1
        b = BAD_RE.search(e2)
        bad = int(b.group(2)) if b else -1
        ok = rc == 0 and out == data and nf == n and bad == 0
        report(ok, "seq wrap: %d one-byte frames" % n,
               "frames=%d bad=%d stream=%d bytes out=%d rc=%d %.1fs" %
               (nf, bad, len(stream), len(out), rc, time.time() - t0))
        # Also wrap with a SYNC interval, which resets seq on decoder side.
        stream2, e3 = enc(data, 1, True, 1000, timeout=900)
        out2, e4, rc2 = dec(stream2, True)
        m2 = FRAMES_RE.search(e3)
        nf2 = int(m2.group(2)) if m2 else -1
        report(rc2 == 0 and out2 == data and nf2 == n,
               "seq wrap with sync=1000",
               "frames=%d out=%d rc=%d %.1fs" %
               (nf2, len(out2), rc2, time.time() - t0))
    except Exception as exc:
        report(False, "seq wrap", str(exc))


def main():
    section_sizes_and_profiles()
    section_frame_loss()
    section_bitflips()
    section_truncation()
    section_empty_and_header_flips()
    section_seq_wrap()
    print("\n=== stream_fuzz.py summary ===")
    print("passed: %d  failed: %d" % (PASS, FAIL))
    for n in NOTES:
        print("NOTE: " + n)
    return 1 if FAIL else 0


if __name__ == "__main__":
    sys.exit(main())
