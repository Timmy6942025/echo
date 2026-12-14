#!/usr/bin/env python3
"""Interleaved 3-repeat-median benchmark of two fastlz builds.

usage: measure.py BASE CAND [SESSIONS] [REPS]
Reports median and min of per-session medians for wall time and process CPU
time.  CPU time is immune to other swarm agents stealing wall-clock cycles.
"""
import os
import re
import subprocess
import sys
import statistics

D = '/home/timmy/echo/swarm/s01'
FILES = ['telemetry.txt', 'tele2.txt', 'text.txt', 'binary.bin']

base, cand = sys.argv[1:3]
sessions = int(sys.argv[3]) if len(sys.argv) > 3 else 5
reps = int(sys.argv[4]) if len(sys.argv) > 4 else 3
os.makedirs(D + '/out', exist_ok=True)


def run(binary, fname, tag):
    out = f'{D}/out/{tag}_{fname}.enc'
    p = subprocess.run([binary, f'{D}/{fname}', str(reps), out],
                       capture_output=True, text=True)
    if p.returncode != 0:
        raise RuntimeError(f'{binary} failed on {fname}: {p.stderr}')
    m = re.search(r'clen=(\d+).*?median=([0-9.]+).*?mbps=([0-9.]+).*?cpumed=([0-9.]+).*?cumbs=([0-9.]+)', p.stdout)
    return int(m.group(1)), float(m.group(2)), float(m.group(3)), float(m.group(4)), float(m.group(5)), out


print(f'sessions={sessions} reps={reps}  base={os.path.basename(base)} cand={os.path.basename(cand)}')
for fname in FILES:
    bw, cw, bc, cc = [], [], [], []
    bsizes, csizes = [], []
    for s in range(sessions):
        order = [(base, bw, bc, bsizes, 'base'), (cand, cw, cc, csizes, 'cand')]
        if s % 2:
            order.reverse()
        for binary, wt, ct, sizes, tag in order:
            clen, wmed, mbps, cmed, cumbs, out = run(binary, fname, tag)
            wt.append(wmed)
            ct.append(cmed)
            sizes.append(clen)
    bwmed, cwmed = statistics.median(bw), statistics.median(cw)
    bcmed, ccmed = statistics.median(bc), statistics.median(cc)
    raw = os.path.getsize(f'{D}/{fname}')
    identical = open(f'{D}/out/base_{fname}.enc', 'rb').read() == \
                open(f'{D}/out/cand_{fname}.enc', 'rb').read()
    print(f'{fname:14} raw={raw:7d} size {bsizes[0]:7d}->{csizes[0]:7d} '
          f'({(csizes[0]/bsizes[0]-1)*100:+.3f}%, identical={identical}) | '
          f'CPU {bcmed:6.2f}->{ccmed:6.2f} ms '
          f'({raw/bcmed/1000:.2f}->{raw/ccmed/1000:.2f} MB/s, x{bcmed/ccmed:.3f}) '
          f'min {min(bc):6.2f}->{min(cc):6.2f} (x{min(bc)/min(cc):.3f}) | '
          f'wall med {bwmed:6.2f}->{cwmed:6.2f} ms')
