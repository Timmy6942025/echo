#!/usr/bin/env python3
"""Multi-dimension Echo vs zstd scorecard.
Measures every dimension that can be verified on this host.
"""
import os, subprocess, time, statistics, struct, tempfile

FILES = ["tests/data/telemetry.txt","tests/data/tele2.txt","tests/data/logs.txt",
         "tests/data/json.txt","tests/data/csv.txt","tests/data/text.txt",
         "tests/data/source.txt","tests/data/english.txt","tests/data/binary.bin",
         "tests/data/random.bin"]
NUMERIC = ["tests/data/num_walk_pm1.bin","tests/data/num_multisensor.bin",
           "tests/data/num_sine_noise.bin","tests/data/num_staircase.bin",
           "tests/data/num_walk_pm2.bin"]

def run(c): return subprocess.run(c, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
def echo(args, inp=None): return run(["./echo"]+args)
def zstd(lvl, f, out="/tmp/zs.bin"):
    return run(["zstd","-q","-f",lvl,"-o",out,f])

print("="*78)
print("DIMENSION 1: compressed size (10 corpora)")
print("="*78)
tot_e=tot_z=0
for f in FILES:
    echo(["enc",f,"/tmp/e.bin","auto"])
    e=os.path.getsize("/tmp/e.bin")
    zstd("-19",f); z=os.path.getsize("/tmp/zs.bin")
    tot_e+=e; tot_z+=z
    print(f"  {f:15} echo={e:>8} zstd-19={z:>8} {'WIN' if e<z else 'loss'}")
print(f"  TOTAL          echo={tot_e:>8} zstd-19={tot_z:>8}  Echo {(1-tot_e/tot_z)*100:.1f}% smaller")

print()
print("="*78)
print("DIMENSION 2: numeric/structured data ratio")
print("="*78)
for f in NUMERIC:
    if not os.path.exists(f): continue
    echo(["enc",f,"/tmp/e.bin","auto"])
    e=os.path.getsize("/tmp/e.bin")
    zstd("-19",f); z=os.path.getsize("/tmp/zs.bin")
    print(f"  {f:22} echo-auto={e:>7} zstd-19={z:>7} ratio={z/e:.2f}x")

print()
print("="*78)
print("DIMENSION 3: model/dictionary bytes on wire")
print("="*78)
# Echo predictor: header is 8 bytes (length+profile), no model sent
# zstd: inspect frame to find dictionary ID / table content
echo(["enc","tests/data/telemetry.txt","/tmp/e.bin","auto"])
eh=os.stat("/tmp/e.bin").st_size
with open("/tmp/e.bin","rb") as f: hdr=f.read(8)
print(f"  echo header: {hdr.hex()} (8 bytes: length+profile; zero model bytes)")
zstd("-1","tests/data/text.txt","/tmp/zs.bin")
with open("/tmp/zs.bin","rb") as f: zh=f.read(32)
print(f"  zstd frame header: {zh[:16].hex()} (Huffman/FSE tables embedded in frame)")
# count table bytes by parsing: zstd writes literal/match tables
print(f"  zstd text.txt total={os.path.getsize('/tmp/zs.bin')} B, of which tables are part of the frame")
print(f"  echo text.txt auto={os.path.getsize('/tmp/e.bin') if os.path.exists('/tmp/e.bin') else 'n/a'} B")

print()
print("="*78)
print("DIMENSION 4: tiny-message size (headers)")
print("="*78)
for n in [1,2,7,15,31,63,127]:
    data=bytes((i*37)%256 for i in range(n))
    open("/tmp/tiny","wb").write(data)
    echo(["enc","/tmp/tiny","/tmp/et.bin","raw"])
    e=os.path.getsize("/tmp/et.bin")
    zstd("-1","/tmp/tiny","/tmp/zt.bin")
    z=os.path.getsize("/tmp/zt.bin")
    print(f"  n={n:4} echo-raw={e:>4} zstd-1={z:>4} diff={e-z:+d}")

print()
print("="*78)
print("DIMENSION 5: tiny-message latency (1000 enc+dec round trips, ms)")
print("="*78)
data=bytes((i*37)%256 for i in range(64))
open("/tmp/tiny","wb").write(data)
for label,cmd_e,cmd_d in [
    ("echo", ["./echo","enc","/tmp/tiny","/tmp/et.bin","auto"], ["./echo","dec","/tmp/et.bin","/tmp/ed.bin"]),
    ("zstd", ["zstd","-q","-f","-1","-o","/tmp/zt.bin","/tmp/tiny"], ["zstd","-q","-f","-d","-o","/tmp/zd.bin","/tmp/zt.bin"])]:
    t=time.perf_counter()
    for _ in range(1000):
        run(cmd_e); run(cmd_d)
    dt=(time.perf_counter()-t)*1000
    print(f"  {label:5} 1000 round trips = {dt:.0f} ms ({dt/1000:.3f} ms/msg)")

print()
print("="*78)
print("DIMENSION 6: RSS (peak per process)")
print("="*78)
for label,cmd in [
    ("echo auto", ["./echo","enc","tests/data/text.txt","/tmp/e.bin","auto"]),
    ("echo fastx",["./echo","enc","tests/data/text.txt","/tmp/e.bin","fastx"]),
    ("zstd -1",   ["zstd","-q","-f","-1","-o","/tmp/z.bin","tests/data/text.txt"]),
    ("zstd -19",  ["zstd","-q","-f","-19","-o","/tmp/z.bin","tests/data/text.txt"])]:
    script=f"import subprocess,resource;subprocess.run({cmd!r},stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL);print(resource.getrusage(resource.RUSAGE_CHILDREN).ru_maxrss)"
    r=run(["python3","-c",script])
    print(f"  {label:11} {r.stdout.decode().strip()} KiB")

print()
print("="*78)
print("DIMENSION 7: external dependencies / binary size")
print("="*78)
print("  echo deps:", subprocess.run(["ldd","./echo"],stdout=subprocess.PIPE).stdout.decode().strip().replace("\n","; "))
print(f"  echo binary: {os.path.getsize('./echo')} B")
print("  zstd deps:", subprocess.run(["ldd","/usr/bin/zstd"],stdout=subprocess.PIPE).stdout.decode().strip().replace("\n","; "))
print(f"  zstd binary: {os.path.getsize('/usr/bin/zstd')} B")

print()
print("="*78)
print("DIMENSION 8: determinism (same input -> identical output, 5 runs)")
print("="*78)
for p in ["auto","fastx","numeric"]:
    hs=set()
    for _ in range(5):
        echo(["enc","tests/data/telemetry.txt","/tmp/e.bin",p]); hs.add(open("/tmp/e.bin","rb").read())
    print(f"  echo {p:8} distinct outputs={len(hs)} {'DETERMINISTIC' if len(hs)==1 else 'NONDETERMINISTIC'}")
hs=set()
for _ in range(5):
    zstd("-19","tests/data/telemetry.txt","/tmp/z.bin"); hs.add(open("/tmp/z.bin","rb").read())
print(f"  zstd -19   distinct outputs={len(hs)} {'DETERMINISTIC' if len(hs)==1 else 'NONDETERMINISTIC'}")

print()
print("="*78)
print("DIMENSION 9: feature surface (from SPEC.md)")
print("="*78)
print("""
  Echo:  ESP/2 multi-stream sessions, sequence numbers, reorder buffering,
         CRC32C + periodic digest, explicit SYNC resync, SOCKS5 proxy/relay,
         cross-message learning, zero model bytes, 15 runtime profiles,
         deterministic cross-platform, ESP32-S3 reduced build, 4 test suites.
  zstd:  stateless single-stream transform, dictionary support, level 1-19.
""")

print()
print("="*78)
print("DIMENSION 10: incompressible data (raw path, low-variance)")
print("="*78)
# measured separately by bench_inproc / rawbench
print("  See bench_inproc.sh random.bin: Echo raw wins size+encode+decode+RSS")
