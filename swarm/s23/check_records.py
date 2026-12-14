#!/usr/bin/env python3
import json, collections
rs = json.load(open('records.json'))
bad = [r for r in rs if r['rc'] != 0]
print('total records', len(rs))
print('rc!=0 count', len(bad))
for r in bad[:40]:
    print(' ', r['build'], r['profile'], r['input'], r['tag'], 'rc=', r['rc'], r['stderr'][:140])
print('size None', sum(1 for r in rs if r['size'] is None))
print('hash None', sum(1 for r in rs if r['hash'] is None))
g = collections.defaultdict(set)
for r in rs:
    g[(r['profile'], r['input'])].add(r['hash'])
print('groups', len(g), 'all single?', all(len(v) == 1 for v in g.values()))
print('per-profile invocations', dict(collections.Counter(r['profile'] for r in rs)))
