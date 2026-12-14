import heapq, os, math, sys
from collections import Counter

CORE = "/home/timmy/echo"

def build_counts(paths):
    c = Counter()
    for p in paths:
        with open(p, "rb") as f:
            c.update(f.read())
    return c

def huffman_lengths(counts, maxbits=15):
    heap = []
    seq = 0
    for s in range(256):
        w = counts.get(s, 0)
        if w == 0:
            w = 1
        heap.append((w, seq, s))
        seq += 1
    heapq.heapify(heap)
    while len(heap) > 1:
        w1, _, n1 = heapq.heappop(heap)
        w2, _, n2 = heapq.heappop(heap)
        heapq.heappush(heap, (w1 + w2, seq, [n1, n2]))
        seq += 1
    lens = [0] * 256
    def walk(node, d):
        if isinstance(node, int):
            lens[node] = max(1, d)
        else:
            walk(node[0], d + 1)
            walk(node[1], d + 1)
    walk(heap[0][2], 0)
    return lens

def enc_size(msg, lens, hdr=2):
    bits = sum(lens[b] for b in msg)
    return hdr + (bits + 7) // 8

def msgs(path, limit=5000):
    with open(os.path.join(CORE, path), "rb") as f:
        return [ln + b"\n" for ln in f.read().splitlines() if ln][:limit]

corpora = ['telemetry.txt', 'tele2.txt', 'json.txt', 'logs.txt', 'csv.txt',
           'text.txt', 'english.txt', 'source.txt', 'binary.bin', 'random.bin']
paths = [c for c in corpora if os.path.exists(os.path.join(CORE, c))]

sets = {
    'telemetry': build_counts([os.path.join(CORE, 'telemetry.txt')]),
    'alltext': build_counts([os.path.join(CORE, p) for p in paths if p.endswith('.txt')]),
    'all-no-rand': build_counts([os.path.join(CORE, p) for p in paths if p != 'random.bin']),
}
for name, c in sets.items():
    lens = huffman_lengths(c)
    print("=== codebook %s: maxlen=%d symbols=%d" % (name, max(lens), sum(1 for l in lens if l)), flush=True)
    for corpus in corpora:
        if not os.path.exists(os.path.join(CORE, corpus)):
            continue
        mm = [m for m in msgs(corpus) if len(m) <= 256]
        if not mm:
            continue
        raw = sum(len(m) for m in mm)
        hs = sum(enc_size(m, lens) for m in mm)
        cnt = Counter()
        for m in mm:
            cnt.update(m)
        tot = sum(cnt.values())
        ent = -sum((v / tot) * math.log2(v / tot) for v in cnt.values())
        print("  %-16s n=%5d raw=%8d staticHuff=%8d ratio=%.3f H=%.3f" %
              (corpus, len(mm), raw, hs, hs / raw, ent), flush=True)
