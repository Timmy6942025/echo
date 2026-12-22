#!/usr/bin/env python3
"""Pareto benchmark: echo profiles vs zstd levels.

For every (file, tool) pair measures compressed size, encode time,
decode time and encode/decode peak RSS (true VmHWM when the preload shim
is available), verifies every encode round-trips byte-exactly, and marks
the non-dominated points (size, enc, dec, rss all minimised) per file.

Corpora: the standard corpora in ./corpora (canterbury, silesia, enwik8)
plus any files given on the command line.  See corpora/README.md.

Usage examples:
  python3 bench_pareto.py                             # canterbury only
  python3 bench_pareto.py --corpora silesia --reps 1
  python3 bench_pareto.py --corpora canterbury enwik8 --zstd-levels 1 19
  python3 bench_pareto.py --files tests/data/text.txt --echo-profiles zfast auto
"""
import argparse, csv, glob, os, re, shutil, statistics, subprocess, sys, tempfile, time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
HWM_SHIM = '/tmp/audit_rss/hwm.so'
DEFAULT_ZSTD = [1, 3, 5, 10, 15, 19, 22]
DEFAULT_ECHO = ['zfast', 'fast', 'lite', 'auto', 'max']
CORPUS_DIRS = {'canterbury': 'corpora/canterbury', 'calgary': 'corpora/calgary',
               'silesia': 'corpora/silesia', 'enwik8': 'corpora/enwik',
               'enwik9': 'corpora/enwik'}


def discover(corpora):
    files = []
    for c in corpora:
        d = os.path.join(ROOT, CORPUS_DIRS.get(c, c))
        if not os.path.isdir(d):
            sys.stderr.write(f'warning: corpus dir {d} missing\n')
            continue
        for f in sorted(glob.glob(os.path.join(d, '*'))):
            if os.path.isfile(f) and os.path.getsize(f) > 0:
                files.append(f)
    return files


def run_measured(cmd, stdout_path=None):
    """Run cmd, return (wall_seconds, hwm_kib, returncode, stderr)."""
    env = dict(os.environ)
    if os.path.exists(HWM_SHIM):
        env['LD_PRELOAD'] = HWM_SHIM
    t0 = time.perf_counter()
    r = subprocess.run(cmd, capture_output=True, env=env)
    dt = time.perf_counter() - t0
    m = re.search(rb'HWM (\d+) KiB', r.stderr)
    hwm = int(m.group(1)) if m else -1
    return dt, hwm, r.returncode, r.stderr


def median_measured(cmd, reps):
    walls, hwms = [], []
    for _ in range(reps):
        dt, hwm, rc, err = run_measured(cmd)
        if rc != 0:
            return None, -1, rc, err
        walls.append(dt)
        hwms.append(hwm)
    return statistics.median(walls), statistics.median(hwms), 0, b''


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--corpora', nargs='*', default=['canterbury'],
                    help='standard corpora to run (canterbury silesia enwik8) or dirs')
    ap.add_argument('--files', nargs='*', default=[], help='extra files')
    ap.add_argument('--zstd-levels', nargs='*', type=int, default=DEFAULT_ZSTD)
    ap.add_argument('--echo-profiles', nargs='*', default=DEFAULT_ECHO)
    ap.add_argument('--reps', type=int, default=3)
    ap.add_argument('--reps-large', type=int, default=1,
                    help='reps used for files > --large (MB)')
    ap.add_argument('--large', type=float, default=10.0)
    ap.add_argument('--max-size', type=float, default=0,
                    help='skip files larger than this many MB (0 = no cap)')
    ap.add_argument('--csv', default='/tmp/pareto_results.csv')
    ap.add_argument('--resume', action='store_true',
                    help='append to --csv and skip (file, tool) pairs already measured')
    args = ap.parse_args()

    files = discover(args.corpora) + [os.path.abspath(f) for f in args.files]
    if args.max_size:
        files = [f for f in files if os.path.getsize(f) <= args.max_size * 1e6]
    if not files:
        sys.exit('no input files')
    echo = os.path.join(ROOT, 'echo')
    tmpd = tempfile.mkdtemp(prefix='pareto_')
    rows = []
    done = set()
    keys = ['file', 'raw', 'tool', 'size', 'enc', 'dec', 'enc_rss', 'dec_rss', 'ok']
    if args.resume and os.path.exists(args.csv):
        for r in csv.DictReader(open(args.csv)):
            for k in ('raw', 'size', 'enc_rss', 'dec_rss'):
                r[k] = int(float(r[k]))
            for k in ('enc', 'dec'):
                r[k] = float(r[k])
            r['ok'] = r['ok'] == 'True'
            rows.append(r)
            done.add((r['file'], r['tool']))
    csv_fh = open(args.csv, 'a' if args.resume else 'w', newline='')
    csv_w = csv.DictWriter(csv_fh, fieldnames=keys)
    if not (args.resume and os.path.getsize(args.csv) > 0 if os.path.exists(args.csv) else False):
        csv_w.writeheader()
    total = len(files)
    for fi, f in enumerate(files):
        raw = open(f, 'rb').read()
        n = len(raw)
        reps = args.reps if n <= args.large * 1e6 else args.reps_large
        tools = []
        for lvl in args.zstd_levels:
            tools.append((f'zstd -{lvl}',
                          (['zstd', '-q', '-f'] + (['--ultra'] if lvl > 19 else [])
                           + [f'-{lvl}', '-o', f'{tmpd}/c.zst', f]),
                          ['zstd', '-q', '-f', '-d', '-o', f'{tmpd}/d.out', f'{tmpd}/c.zst']))
        for prof in args.echo_profiles:
            tools.append((f'echo {prof}',
                          [echo, 'enc', f, f'{tmpd}/c.echo', prof],
                          [echo, 'dec', f'{tmpd}/c.echo', f'{tmpd}/d.out']))
        sys.stderr.write(f'[{fi + 1}/{total}] {os.path.basename(f)} ({n} B) reps={reps}\n')
        for name, ecmd, dcmd in tools:
            rel = os.path.relpath(f, ROOT)
            if (rel, name) in done:
                continue
            enc, enc_rss, rc, err = median_measured(ecmd, reps)
            if rc != 0:
                sys.stderr.write(f'  {name}: encode failed rc={rc} {err[:120]}\n')
                continue
            cpath = f'{tmpd}/c.zst' if name.startswith('zstd') else f'{tmpd}/c.echo'
            size = os.path.getsize(cpath)
            if os.path.exists(f'{tmpd}/d.out'):
                os.remove(f'{tmpd}/d.out')
            dec, dec_rss, rc2, err2 = median_measured(dcmd, reps)
            ok = rc2 == 0 and os.path.exists(f'{tmpd}/d.out') and \
                open(f'{tmpd}/d.out', 'rb').read() == raw
            row = dict(file=rel, raw=n, tool=name,
                       size=size, enc=enc, dec=dec,
                       enc_rss=enc_rss, dec_rss=dec_rss, ok=ok)
            rows.append(row)
            csv_w.writerow(row)
            csv_fh.flush()
            sys.stderr.write(f'  {name:12} {size:>9} B  enc {enc:6.3f}s  dec {dec:6.3f}s  '
                             f'rss {enc_rss:>6} KiB  {"ok" if ok else "RT_FAIL"}\n')

    csv_fh.close()
    shutil.rmtree(tmpd, ignore_errors=True)

    # Per-file Pareto frontier over (size, enc, dec) minimisation.
    print(f'{"file":28} {"frontier tools (size/enc/dec)":60}')
    by_file = {}
    for r in rows:
        by_file.setdefault(r['file'], []).append(r)
    for f, rs in by_file.items():
        front = []
        for a in rs:
            if not any(b is not a and b['size'] <= a['size'] and b['enc'] <= a['enc']
                       and b['dec'] <= a['dec']
                       and (b['size'] < a['size'] or b['enc'] < a['enc'] or b['dec'] < a['dec'])
                       for b in rs):
                front.append(a)
        names = ', '.join(f"{x['tool']} ({x['size']}B/{x['enc']:.3f}/{x['dec']:.3f})" for x in front)
        print(f'{f:28} {names}')
    print(f'\nCSV: {args.csv}')


if __name__ == '__main__':
    main()
