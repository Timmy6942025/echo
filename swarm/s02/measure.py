#!/usr/bin/env python3
"""Robust interleaved measurement of fb coder variants.

Each invocation of bench3 performs 3 encode+decode repeats and reports the
median ns.  We invoke each (variant,file) R times in round-robin order to
cancel machine drift, then report the median of those R medians (the
'3-repeat median' throughput), plus the raw spread.
"""
import os
import re
import statistics
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
DATA = '/home/timmy/echo'
FILES = ['telemetry.txt', 'tele2.txt', 'binary.bin']
VARIANTS = sys.argv[1:] or ['base', 'fb_all']
R = int(os.environ.get('MEASURE_R', '5'))
PAT = re.compile(r'enc=(\d+).*e_ns=\d+/\d+/\d+ \(med (\d+)\).*'
                 r'd_ns=\d+/\d+/\d+ \(med (\d+)\).*e_MBps=([\d.]+) d_MBps=([\d.]+) rt=(\d+)')


def run(variant, fn):
    cmd = ['sudo', '-n', 'chrt', '-f', '50', 'taskset', '-c', '3',
           os.path.join(HERE, variant), os.path.join(DATA, fn), variant]
    p = subprocess.run(cmd, cwd=HERE, capture_output=True, text=True, timeout=120)
    if p.returncode:
        raise RuntimeError(f'{variant} {fn}: rc={p.returncode} {p.stderr[:200]}')
    m = PAT.search(p.stdout.strip().splitlines()[-1])
    if not m:
        raise RuntimeError(f'unparsable: {p.stdout}')
    enc, em, dm, emb, dmb, rt = m.groups()
    assert rt == '1', f'roundtrip failed {variant} {fn}'
    return int(enc), int(em), int(dm)


results = {}
for fn in FILES:
    samples = {v: [] for v in VARIANTS}
    for rep in range(R):
        for v in VARIANTS:
            samples[v].append(run(v, fn))
    results[fn] = {}
    print(f'\n=== {fn} (raw {os.path.getsize(os.path.join(DATA,fn))} B) ===')
    print(f'{"variant":10} {"enc B":>8} {"e_ns med":>12} {"d_ns med":>12} '
          f'{"e_MB/s":>8} {"d_MB/s":>8} {"e_ns range":>20}')
    for v in VARIANTS:
        ens = [s[0] for s in samples[v]]
        ems = [s[1] for s in samples[v]]
        dms = [s[2] for s in samples[v]]
        assert len(set(ens)) == 1, f'size varies for {v} {fn}: {ens}'
        em = int(statistics.median(ems))
        dm = int(statistics.median(dms))
        n = os.path.getsize(os.path.join(DATA, fn))
        results[fn][v] = {'enc': ens[0], 'enc_ns_med': em, 'dec_ns_med': dm,
                          'enc_MBps': n / em * 1000, 'dec_MBps': n / dm * 1000,
                          'e_samples': ems, 'd_samples': dms}
        print(f'{v:10} {ens[0]:8d} {em:12d} {dm:12d} '
              f'{n/em*1000:8.3f} {n/dm*1000:8.3f} {min(ems):9d}..{max(ems):<9d}')
