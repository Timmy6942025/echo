#!/usr/bin/env python3
"""Aggregate paired benchmark output: size deltas, time-weighted speedup, geomean."""
import math, re, sys

def rows(path):
    prof = None
    out = []
    for line in open(path):
        line = line.strip()
        if line.startswith('# profile='):
            prof = re.search(r'profile=(\S+)', line).group(1)
        elif line and not line.startswith('#'):
            m = re.match(r'(\S+)\s+raw=\s*(\d+)\s+base=\s*(\d+)\s+opt=\s*(\d+)\s+dsize=\s*([+-]?\d+)\s+b_ms=\s*([\d.]+)\s+o_ms=\s*([\d.]+)\s+b_mbps=\s*([\d.]+)\s+o_mbps=\s*([\d.]+)\s+speedup=\s*([\d.]+)x\s+(\S+)', line)
            if m:
                d = dict(name=m[1], raw=int(m[2]), base=int(m[3]), opt=int(m[4]),
                         dsize=int(m[5]), bt=float(m[6]), ot=float(m[7]),
                         bm=float(m[8]), om=float(m[9]), sp=float(m[10]),
                         ok=m[11], prof=prof)
                out.append(d)
    return out

rs = rows(sys.argv[1])
for prof in ('lz', 'lzs'):
    p = [r for r in rs if r['prof'] == prof]
    if not p: continue
    tb = sum(r['bt'] for r in p); to = sum(r['ot'] for r in p)
    sb = sum(r['base'] for r in p); so = sum(r['opt'] for r in p)
    geo = math.exp(sum(math.log(r['sp']) for r in p) / len(p))
    worst = min(p, key=lambda r: r['sp'])
    print(f'{prof}: sum(base_ms)={tb:.3f} sum(opt_ms)={to:.3f} '
          f'time-weighted speedup={tb/to:.4f}x geomean={geo:.4f}x '
          f'size {sb}->{so} ({100*(so-sb)/sb:+.3f}%) '
          f'worst={worst["name"]}:{worst["sp"]:.3f}x '
          f'all_ok={all(r["ok"]=="OK" for r in p)}')
    for r in p:
        print(f'  {r["name"]:<20} {r["sp"]:6.3f}x  dsize={r["dsize"]:+d} '
              f'({100*r["dsize"]/r["base"]:+.3f}%)')
