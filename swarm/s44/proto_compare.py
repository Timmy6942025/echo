"""Quick feasibility check: static Huffman (frozen alltext codebook) vs zstd -1 per message."""
import ctypes, ctypes.util, heapq, os
from collections import Counter

CORE = "/home/timmy/echo"
lib = ctypes.CDLL(ctypes.util.find_library("zstd"))
lib.ZSTD_compressBound.argtypes = [ctypes.c_size_t]
lib.ZSTD_compressBound.restype = ctypes.c_size_t
lib.ZSTD_compress.argtypes = [ctypes.c_void_p, ctypes.c_size_t, ctypes.c_void_p, ctypes.c_size_t, ctypes.c_int]
lib.ZSTD_compress.restype = ctypes.c_size_t
lib.ZSTD_decompress.argtypes = [ctypes.c_void_p, ctypes.c_size_t, ctypes.c_void_p, ctypes.c_size_t]
lib.ZSTD_decompress.restype = ctypes.c_size_t
lib.ZSTD_isError.argtypes = [ctypes.c_size_t]
lib.ZSTD_isError.restype = ctypes.c_uint

def zsize(m):
    cap = lib.ZSTD_compressBound(len(m))
    out = ctypes.create_string_buffer(cap)
    n = lib.ZSTD_compress(out, cap, m, len(m), 1)
    assert not lib.ZSTD_isError(n)
    return n

def counts(paths):
    c = Counter()
    for p in paths:
        with open(p, "rb") as f:
            c.update(f.read())
    return c

def lens(counts):
    heap = []
    seq = 0
    for s in range(256):
        w = max(1, counts.get(s, 0))
        heap.append((w, seq, s)); seq += 1
    heapq.heapify(heap)
    while len(heap) > 1:
        a, _, x = heapq.heappop(heap); b, _, y = heapq.heappop(heap)
        heapq.heappush(heap, (a + b, seq, [x, y])); seq += 1
    L = [0] * 256
    def walk(n, d):
        if isinstance(n, int): L[n] = max(1, d)
        else: walk(n[0], d + 1); walk(n[1], d + 1)
    walk(heap[0][2], 0)
    return L

paths = [os.path.join(CORE, p) for p in
         ("telemetry.txt", "tele2.txt", "json.txt", "logs.txt", "csv.txt",
          "text.txt", "english.txt", "source.txt") if os.path.exists(os.path.join(CORE, p))]
L = lens(counts(paths))
print("codebook maxlen", max(L), flush=True)

for name in ("telemetry.txt", "tele2.txt", "json.txt", "logs.txt", "csv.txt",
             "text.txt", "english.txt", "source.txt", "binary.bin", "random.bin"):
    p = os.path.join(CORE, name)
    if not os.path.exists(p): continue
    with open(p, "rb") as f:
        msgs = [ln + b"\n" for ln in f.read().splitlines() if ln and len(ln) <= 255][:2000]
    raw = sum(len(m) for m in msgs)
    huff = sum(2 + (sum(L[b] for b in m) + 7) // 8 for m in msgs)
    zstd = sum(zsize(m) for m in msgs)
    # raw fallback mode: 2 + len if that beats huff
    tiny = sum(2 + min(len(m), (sum(L[b] for b in m) + 7) // 8) for m in msgs)
    print("%-16s n=%5d raw=%8d huff=%8d tiny=%8d zstd-1=%8d tiny/zstd=%.3f" %
          (name, len(msgs), raw, huff, tiny, zstd, tiny / zstd), flush=True)
