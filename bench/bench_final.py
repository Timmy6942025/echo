#!/usr/bin/env python3
"""Final verification: byte-exact size + throughput + per-process RSS."""
import os, subprocess, time, sys

CORPORA = ["tests/data/telemetry.txt","tests/data/tele2.txt","tests/data/logs.txt",
           "tests/data/json.txt","tests/data/csv.txt","tests/data/text.txt",
           "tests/data/source.txt","tests/data/english.txt","tests/data/binary.bin",
           "tests/data/random.bin"]
PROFILES = ["auto","max","text","autofast","lzs","lzsf","fastx","lz","numeric"]

def timed(cmd):
    """Run cmd in a fresh child; return (rc, seconds, peak RSS KiB)."""
    prog = ("import subprocess,time,resource,sys;"
            "t=time.perf_counter();"
            "r=subprocess.run(sys.argv[1:],stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL);"
            "print('%.6f %d' % (time.perf_counter()-t, resource.getrusage(resource.RUSAGE_CHILDREN).ru_maxrss));"
            "sys.exit(r.returncode)")
    p = subprocess.run([sys.executable, "-c", prog] + cmd,
                       stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
    if p.returncode: return p.returncode, 0, 0
    t, rss = p.stdout.decode().split()
    return 0, float(t), int(rss)

print(f"{'file':14}{'raw':>9}", end="")
for p in PROFILES: print(f"{p:>8}", end="")
print(f"{'zstd-1':>9}{'zstd-19':>9}")
print("-"*108)
tot = {p:0 for p in PROFILES}; tot['z1']=tot['z19']=tot['raw']=0
for f in CORPORA:
    raw = os.path.getsize(f); tot['raw'] += raw
    print(f"{f:14}{raw:>9}", end="")
    for p in PROFILES:
        rc, et, rss = timed(["./echo","enc",f,"/tmp/e.bin",p])
        if rc: print(f"{'ERR':>8}", end=""); continue
        sz = os.path.getsize("/tmp/e.bin")
        rc2, dt, _ = timed(["./echo","dec","/tmp/e.bin","/tmp/d.bin"])
        exact = rc2 == 0 and open(f,'rb').read()==open('/tmp/d.bin','rb').read()
        tot[p] += sz
        print(f"{sz:>8}" if exact else f"{'BAD':>8}", end="")
    for tag,lvl in (('z1','-1'),('z19','-19')):
        rc, et, rss = timed(["zstd","-q","-f",lvl,"-o","/tmp/z.bin",f])
        tot[tag] += os.path.getsize("/tmp/z.bin")
        print(f"{os.path.getsize('/tmp/z.bin'):>9}", end="")
    print()
print("-"*108)
print(f"{'TOTAL':14}{tot['raw']:>9}", end="")
for p in PROFILES: print(f"{tot[p]:>8}", end="")
print(f"{tot['z1']:>9}{tot['z19']:>9}")

print("\nPer-process RSS (KiB) and throughput, text.txt:")
for p in PROFILES:
    rc, et, rss = timed(["./echo","enc","tests/data/text.txt","/tmp/e.bin",p])
    rc2, dt, _ = timed(["./echo","dec","/tmp/e.bin","/tmp/d.bin"])
    raw = os.path.getsize("tests/data/text.txt")
    print(f"  {p:10} enc={raw/et/1e6:8.2f} MB/s dec={raw/dt/1e6:8.2f} MB/s RSS={rss:>9} KiB")
for lvl in ('-1','-19'):
    rc, et, rss = timed(["zstd","-q","-f",lvl,"-o","/tmp/z.bin","tests/data/text.txt"])
    rc2, dt, _ = timed(["zstd","-q","-f","-d","-o","/tmp/zd.bin","/tmp/z.bin"])
    raw = os.path.getsize("tests/data/text.txt")
    print(f"  zstd{lvl:6} enc={raw/et/1e6:8.2f} MB/s dec={raw/dt/1e6:8.2f} MB/s RSS={rss:>9} KiB")
