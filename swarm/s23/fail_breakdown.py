#!/usr/bin/env python3
import json, collections
rs = json.load(open('records.json'))
bad = [r for r in rs if r['rc'] != 0]
print('failed invocations', len(bad), 'of', len(rs))
print('failed combos', len({(r['build'],r['profile'],r['input']) for r in bad}))
print('\nby profile:')
for k,v in sorted(collections.Counter(r['profile'] for r in bad).items()):
    print(f'  {k:10s} {v}')
print('\nby build:')
for k,v in sorted(collections.Counter(r['build'] for r in bad).items()):
    print(f'  {k:6s} {v}')
print('\nby input:')
for k,v in sorted(collections.Counter(r['input'] for r in bad).items()):
    print(f'  {k:32s} {v}')
print('\nunique (profile,input) pairs:')
pairs = collections.Counter((r['profile'],r['input']) for r in bad)
for (p,i),v in sorted(pairs.items()):
    print(f'  {p:8s} {i:32s} invocations={v} combos={v//8}')
print('pair count', len(pairs))
print('\nerror messages:')
for k,v in sorted(collections.Counter(r['stderr'].strip()[:80] for r in bad).items()):
    print(f'  {v:4d}  {k}')
