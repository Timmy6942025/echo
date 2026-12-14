import time
import token_cache as tc
import zstandard as zstd

data = open("corpus/logs.txt", "rb").read()
bs = 4096
cctx = zstd.ZstdCompressor(level=1)
zsum = sum(len(cctx.compress(data[i:i + bs])) for i in range(0, len(data), bs))
print("zstd1 per-block baseline", zsum, flush=True)

configs = []
for T in (32, 48, 64, 96):
    for minlen in (16, 24, 32):
        for maxlen in (256, 512):
            configs.append((T, minlen, maxlen))

for T, minlen, maxlen in configs:
    pats, st = tc.mine_dictionary(data, block_size=bs, dict_budget=8192,
                                  max_entries=T, min_len=minlen, max_len=maxlen)
    l = tc.Layer(pats)
    blob = l.encode(data, bs)
    info = tc.unpack(blob)
    ok = l.decode(blob) == data
    print("T=%3d len=%2d..%4d tok=%3d dict=%5d wire=%7d ratio=%.3f ok=%s" %
          (T, minlen, maxlen, len(pats), info["dict_wire_bytes"], len(blob),
           len(blob) / zsum, ok), flush=True)
