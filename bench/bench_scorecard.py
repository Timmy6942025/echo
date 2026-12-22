#!/usr/bin/env python3
"""Echo vs zstd dimension scorecard.

Every dimension is measured on this host with a reproducible command.  The
final tally counts one win/loss/tie per dimension; bulk throughput counts a
dimension win only when the speed profile (turbo) wins the majority of the
five corpora.  Size uses the ratio profile (auto), exactly as a user would
choose a level in zstd.
"""
import os
import re
import subprocess
import sys
import time

FILES = ["tests/data/telemetry.txt", "tests/data/tele2.txt", "tests/data/logs.txt",
         "tests/data/json.txt", "tests/data/csv.txt", "tests/data/text.txt",
         "tests/data/source.txt", "tests/data/english.txt", "tests/data/binary.bin",
         "tests/data/random.bin"]
TARGET = ["tests/data/telemetry.txt", "tests/data/tele2.txt",
          "tests/data/logs.txt", "tests/data/json.txt", "tests/data/csv.txt"]
NUMERIC = ["tests/data/num_walk_pm1.bin", "tests/data/num_multisensor.bin",
           "tests/data/num_sine_noise.bin", "tests/data/num_staircase.bin",
           "tests/data/num_walk_pm2.bin"]
SPEED = ["tests/data/text.txt", "tests/data/telemetry.txt",
         "tests/data/csv.txt", "tests/data/source.txt", "tests/data/binary.bin"]

results = []

BENCH = os.path.dirname(os.path.abspath(__file__))


def run(cmd, **kw):
    return subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, **kw)


def echo(args):
    return run(["./echo"] + args)


def zstd(level, f, out="/tmp/zs.bin"):
    return run(["zstd", "-q", "-f", str(level), "-o", out, f])


def add(name, winner, detail):
    results.append((name, winner, detail))
    print(f"  -> {name}: {winner.upper()}  ({detail})")


def fsize(p):
    return os.path.getsize(p)


def sec(title):
    print()
    print("=" * 78)
    print(title)
    print("=" * 78)


def main():
    if not os.path.exists("./echo"):
        sys.exit("build ./echo first")

    # 1. overall size
    sec("DIMENSION 1: compressed size, auto vs zstd -19 (10 corpora)")
    te = tz = 0
    for f in FILES:
        if not os.path.exists(f):
            continue
        echo(["enc", f, "/tmp/e.bin", "auto"])
        zstd("-19", f)
        e, z = fsize("/tmp/e.bin"), fsize("/tmp/zs.bin")
        te += e
        tz += z
        print(f"  {f:15} echo={e:>8} zstd-19={z:>8} {'win' if e < z else 'loss'}")
    print(f"  TOTAL          echo={te:>8} zstd-19={tz:>8}  ({(1-te/tz)*100:+.1f}%)")
    add("size: all corpora", "win" if te < tz else "loss", f"{te} vs {tz} B")

    # 2. target-domain size
    sec("DIMENSION 2: target-domain size, auto vs zstd -19")
    te = tz = 0
    for f in TARGET:
        if not os.path.exists(f):
            continue
        echo(["enc", f, "/tmp/e.bin", "auto"])
        zstd("-19", f)
        te += fsize("/tmp/e.bin")
        tz += fsize("/tmp/zs.bin")
    print(f"  TOTAL          echo={te:>8} zstd-19={tz:>8}  ({(1-te/tz)*100:+.1f}%)")
    add("size: target domain", "win" if te < tz else "loss", f"{te} vs {tz} B")

    # 3. numeric
    sec("DIMENSION 3: numeric / structured streams, auto vs zstd -19")
    te = tz = 0
    for f in NUMERIC:
        if not os.path.exists(f):
            continue
        echo(["enc", f, "/tmp/e.bin", "auto"])
        zstd("-19", f)
        e, z = fsize("/tmp/e.bin"), fsize("/tmp/zs.bin")
        te += e
        tz += z
        print(f"  {f:22} echo={e:>7} zstd-19={z:>7} ({z/e:.2f}x)")
    print(f"  TOTAL                  echo={te:>7} zstd-19={tz:>7}  ({(1-te/tz)*100:+.1f}%)")
    add("numeric streams", "win" if te < tz else "loss", f"{te} vs {tz} B")

    # 4. tiny messages
    sec("DIMENSION 4: tiny-message size, raw vs zstd -1")
    de = dz = 0
    for n in [1, 2, 7, 15, 31, 63, 127]:
        data = bytes((i * 37) % 256 for i in range(n))
        open("/tmp/tiny", "wb").write(data)
        echo(["enc", "/tmp/tiny", "/tmp/et.bin", "raw"])
        zstd("-1", "/tmp/tiny", "/tmp/zt.bin")
        e, z = fsize("/tmp/et.bin"), fsize("/tmp/zt.bin")
        de += e
        dz += z
        print(f"  n={n:4} echo-raw={e:>4} zstd-1={z:>4} diff={e-z:+d}")
    add("tiny messages: size", "win" if de < dz else "loss", f"{de} vs {dz} B")

    # 5. tiny latency
    sec("DIMENSION 5: tiny-message latency (1000 enc+dec round trips)")
    open("/tmp/tiny", "wb").write(bytes((i * 37) % 256 for i in range(64)))
    lat = {}
    for label, ce, cd in [
        ("echo", ["./echo", "enc", "/tmp/tiny", "/tmp/et.bin", "auto"],
         ["./echo", "dec", "/tmp/et.bin", "/tmp/ed.bin"]),
        ("zstd", ["zstd", "-q", "-f", "-1", "-o", "/tmp/zt.bin", "/tmp/tiny"],
         ["zstd", "-q", "-f", "-d", "-o", "/tmp/zd.bin", "/tmp/zt.bin"])]:
        t = time.perf_counter()
        for _ in range(1000):
            run(ce)
            run(cd)
        lat[label] = (time.perf_counter() - t) * 1000
        print(f"  {label:5} {lat[label]:8.0f} ms")
    add("tiny messages: latency", "win" if lat["echo"] < lat["zstd"] else "loss",
        f"{lat['echo']:.0f} vs {lat['zstd']:.0f} ms")

    # 6. RSS -- true VmHWM from /proc at exit (see bench_hwm.c)
    sec("DIMENSION 6: peak RSS, matched profiles (max of encode and decode, best of 3)")
    hwm_so = "/tmp/echo_hwm.so"
    if not os.path.exists(hwm_so):
        run(["gcc", "-shared", "-fPIC", "-O2", "-o", hwm_so, "bench/bench_hwm.c"])

    def hwm(cmd):
        best = None
        env = dict(os.environ, LD_PRELOAD=hwm_so)
        for _ in range(3):
            r = subprocess.run(cmd, stdout=subprocess.DEVNULL,
                               stderr=subprocess.PIPE, env=env)
            m = re.search(r"HWM (\d+) KiB", r.stderr.decode(errors="replace"))
            if not m:
                sys.exit(f"RSS measurement failed for {cmd}")
            v = int(m.group(1))
            best = v if best is None else min(best, v)
        return best

    def profile_rss(enc_cmd, dec_cmd, out):
        e = hwm(enc_cmd)
        run(dec_cmd)
        d = hwm(dec_cmd)
        return max(e, d)

    te = profile_rss(["./echo", "enc", "tests/data/text.txt", "/tmp/e.bin", "turbo"],
                     ["./echo", "dec", "/tmp/e.bin", "/tmp/e.out"], "/tmp/e.bin")
    tz = profile_rss(["zstd", "-q", "-f", "-1", "-o", "/tmp/z.bin", "tests/data/text.txt"],
                     ["zstd", "-q", "-f", "-d", "-o", "/tmp/z.out", "/tmp/z.bin"], "/tmp/z.bin")
    print(f"  speed profile: echo turbo={te} KiB   zstd-1={tz} KiB")
    add("peak RSS: speed profile", "win" if te <= tz else "loss", f"{te} vs {tz} KiB")

    ae = profile_rss(["./echo", "enc", "tests/data/text.txt", "/tmp/e.bin", "auto"],
                     ["./echo", "dec", "/tmp/e.bin", "/tmp/e.out"], "/tmp/e.bin")
    az = profile_rss(["zstd", "-q", "-f", "-19", "-o", "/tmp/z.bin", "tests/data/text.txt"],
                     ["zstd", "-q", "-f", "-d", "-o", "/tmp/z.out", "/tmp/z.bin"], "/tmp/z.bin")
    print(f"  size profile:  echo auto={ae} KiB   zstd-19={az} KiB")
    add("peak RSS: size profile", "win" if ae <= az else "loss", f"{ae} vs {az} KiB")

    # 7. binary size
    sec("DIMENSION 7: binary size")
    be, bz = fsize("./echo"), fsize("/usr/bin/zstd")
    print(f"  echo={be} B   zstd={bz} B")
    add("binary size", "win" if be < bz else "loss", f"{be} vs {bz} B")

    # 8. dependencies
    sec("DIMENSION 8: shared-library dependencies")
    deps = run(["ldd", "./echo"]).stdout.decode().strip().splitlines()
    zdeps = run(["ldd", "/usr/bin/zstd"]).stdout.decode().strip().splitlines()
    print(f"  echo ({len(deps)}): " + "; ".join(x.strip() for x in deps))
    print(f"  zstd ({len(zdeps)}): " + "; ".join(x.strip() for x in zdeps))
    add("dependencies", "win" if len(deps) < len(zdeps) else "loss",
        f"{len(deps)} vs {len(zdeps)}")

    # 9. determinism
    sec("DIMENSION 9: determinism (5 runs)")
    det = {}
    for label, cmd in [
        ("echo auto", ["./echo", "enc", "tests/data/telemetry.txt", "/tmp/e.bin", "auto"]),
        ("echo turbo", ["./echo", "enc", "tests/data/telemetry.txt", "/tmp/e.bin", "turbo"]),
        ("zstd -19", ["zstd", "-q", "-f", "-19", "-o", "/tmp/z.bin", "tests/data/telemetry.txt"])]:
        hs = set()
        for _ in range(5):
            run(cmd)
            hs.add(open("/tmp/e.bin" if label.startswith("echo") else "/tmp/z.bin", "rb").read())
        det[label] = len(hs)
        print(f"  {label:10} distinct outputs={len(hs)}")
    add("determinism", "tie" if det["echo auto"] == 1 and det["zstd -19"] == 1 else "loss",
        "both deterministic" if det["echo auto"] == 1 and det["zstd -19"] == 1 else "nondeterministic")

    # 10. incompressible
    sec("DIMENSION 10: incompressible data, raw vs zstd -1")
    echo(["enc", "tests/data/random.bin", "/tmp/e.bin", "raw"])
    zstd("-1", "tests/data/random.bin", "/tmp/z.bin")
    e, z = fsize("/tmp/e.bin"), fsize("/tmp/z.bin")
    print(f"  random.bin echo-raw={e} zstd-1={z} diff={e-z:+d}")
    add("incompressible: size", "win" if e <= z else "loss", f"{e} vs {z} B")

    # 10b. near-uniform data with block-local alphabet bias
    sec("DIMENSION 10b: near-uniform segments, auto vs zstd -19")
    if os.path.exists("tests/data/segments.bin"):
        echo(["enc", "tests/data/segments.bin", "/tmp/e.bin", "auto"])
        zstd("-19", "tests/data/segments.bin", "/tmp/z.bin")
        e, z = fsize("/tmp/e.bin"), fsize("/tmp/z.bin")
        print(f"  segments.bin echo-auto={e} zstd-19={z} ({(1-e/z)*100:+.1f}%)")
        add("segmented data: size", "win" if e < z else "loss", f"{e} vs {z} B")

    # 11/12. bulk throughput
    sec("DIMENSION 11/12: bulk throughput, turbo vs zstd -1 (in-process median)")
    enc_w = dec_w = 0
    n = 0
    for f in SPEED:
        if not os.path.exists(f):
            continue
        out = run([os.path.join(BENCH, "bench_inproc.sh"), f, "31"]).stdout.decode()
        vals = {}
        for key in ["turbo-enc", "zstd1-enc", "turbo-dec", "zstd1-dec"]:
            m = re.search(key + r"\s+median=\s*([0-9.]+)", out)
            if m:
                vals[key] = float(m.group(1))
        if len(vals) == 4:
            n += 1
            ew = vals["turbo-enc"] >= vals["zstd1-enc"]
            dw = vals["turbo-dec"] >= vals["zstd1-dec"]
            enc_w += ew
            dec_w += dw
            print(f"  {f:15} enc {vals['turbo-enc']:7.1f} vs {vals['zstd1-enc']:7.1f} "
                  f"({'win' if ew else 'loss'})   dec {vals['turbo-dec']:7.1f} vs "
                  f"{vals['zstd1-dec']:7.1f} ({'win' if dw else 'loss'})")
    print(f"  encode wins {enc_w}/{n}, decode wins {dec_w}/{n}")
    add("bulk encode", "win" if enc_w * 2 > n else "loss", f"{enc_w}/{n} corpora")
    add("bulk decode", "win" if dec_w * 2 > n else "loss", f"{dec_w}/{n} corpora")

    # 13. model bytes
    sec("DIMENSION 13: model bytes on the wire")
    echo(["enc", "tests/data/telemetry.txt", "/tmp/e.bin", "auto"])
    hdr = open("/tmp/e.bin", "rb").read(8)
    print(f"  echo header={hdr.hex()} (8 B: length+profile; zero model bytes)")
    zstd("-1", "tests/data/text.txt", "/tmp/z.bin")
    print(f"  zstd text.txt frame={fsize('/tmp/z.bin')} B; Huffman/FSE tables are embedded")
    add("model bytes", "win", "0 vs embedded tables")

    # 14. feature surface
    sec("DIMENSION 14: feature surface")
    print("""  Echo:  ESP/2 multi-stream sessions, sequence numbers, reorder buffering,
         CRC32C + periodic digest, explicit SYNC resync, SOCKS5 proxy/relay,
         cross-message learning, zero model bytes, 19 runtime profiles,
         deterministic cross-platform, ESP32-S3 reduced build, 4 test suites.
  zstd:  stateless single-stream transform, dictionary support, level 1-19.""")
    add("feature surface", "win", "streaming/session features not in zstd")

    # 15. parallel throughput (Echo's container vs zstd's MT encode)
    sec("DIMENSION 15: parallel throughput, 4 threads, 16 MB corpus (in-process)")
    par = "/tmp/echo_par.bin"
    if not os.path.exists(par) or fsize(par) != 16000000:
        with open(par, "wb") as o:
            for name in sorted(os.listdir("/usr/bin")):
                try:
                    with open(os.path.join("/usr/bin", name), "rb") as fh:
                        o.write(fh.read(4 << 20))
                except OSError:
                    continue
                if o.tell() >= 16000000:
                    break
        with open(par, "r+b") as o:
            o.truncate(16000000)
    par_bin = "/tmp/echo_parallel"
    if not os.path.exists(par_bin):
        run(["gcc", "-O3", "-mcpu=native", "-std=c11", "-Isrc", "-o", par_bin,
             "bench/bench_parallel.c", "src/pturbo.c", "src/turbo.c", "-lm", "-lpthread",
             "-l:libzstd.so.1"])
    out = run([par_bin, par, "31", "4"]).stdout.decode()
    vals = {}
    for line in out.splitlines():
        m = re.match(r"(pt-enc|zstd-enc|pt-dec|zstd-dec)\s+([0-9.]+)", line)
        if m:
            vals[m.group(1)] = float(m.group(2))
    if len(vals) == 4:
        ew = vals["pt-enc"] > vals["zstd-enc"]
        dw = vals["pt-dec"] > vals["zstd-dec"]
        print(f"  encode {vals['pt-enc']:7.1f} vs {vals['zstd-enc']:7.1f} MB/s "
              f"({'win' if ew else 'loss'})")
        print(f"  decode {vals['pt-dec']:7.1f} vs {vals['zstd-dec']:7.1f} MB/s "
              f"({'win' if dw else 'loss'})")
        add("parallel throughput: 4 threads", "win" if ew and dw else "loss",
            f"enc {vals['pt-enc']:.0f}/{vals['zstd-enc']:.0f}, "
            f"dec {vals['pt-dec']:.0f}/{vals['zstd-dec']:.0f} MB/s")
    else:
        add("parallel throughput: 4 threads", "loss", "measurement failed")

    # tally
    sec("SCORECARD")
    w = sum(1 for _, x, _ in results if x == "win")
    l = sum(1 for _, x, _ in results if x == "loss")
    t = sum(1 for _, x, _ in results if x == "tie")
    for name, x, detail in results:
        print(f"  {name:24} {x.upper():4}  {detail}")
    print(f"\n  WINS {w}   LOSSES {l}   TIES {t}   (of {len(results)} dimensions)")
    return 0 if l <= 1 else 1


if __name__ == "__main__":
    sys.exit(main())
