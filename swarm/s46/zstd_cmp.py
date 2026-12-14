#!/usr/bin/env python3
"""Agent 46 — zstd side of the loss/framing comparison.

For each corpus, split into fixed-size frames and compress each one with a
FRESH zstd context at level 19, with and without the frame checksum. This is
the only fair comparison under loss: an independent zstd frame survives a
lost neighbour, whereas a single zstd stream does not. Also compress the
whole corpus as one stream (with checksum) and model datagram loss on it.

Emits JSON lines on stdout, one record per experiment.
"""
import json
import struct
import sys

import zstandard as zstd

FRAME = 512
LOSSES = [0.0, 0.01, 0.02, 0.05]
SEEDS = 5


def rng_next(state):
    x = state & 0xFFFFFFFF
    x ^= (x << 13) & 0xFFFFFFFF
    x ^= x >> 17
    x ^= (x << 5) & 0xFFFFFFFF
    return x & 0xFFFFFFFF, x


def parse_zstd_frame(f):
    """Return (header_len, checksum_bytes, dict_id_bytes, fcs_bytes, blocks_est)."""
    assert f[:4] == b'\x28\xb5\x2f\xfd', 'bad zstd magic'
    d = f[4]
    fcs_flag = d >> 6
    single = (d >> 5) & 1
    reserved = (d >> 3) & 1
    checksum = (d >> 2) & 1
    dict_flag = d & 3
    pos = 5
    if not single:
        pos += 1  # window descriptor
    dict_bytes = {0: 0, 1: 1, 2: 2, 3: 4}[dict_flag]
    pos += dict_bytes
    if fcs_flag == 0:
        fcs_bytes = 1 if single else 0
    else:
        fcs_bytes = {1: 2, 2: 4, 3: 8}[fcs_flag]
    pos += fcs_bytes
    # Small inputs (< 128 KB) use exactly one block: 3-byte block header.
    block_headers = 3
    trailer = 4 if checksum else 0
    return {
        'header_len': pos,
        'checksum_bytes': trailer,
        'dict_id_bytes': dict_bytes,
        'fcs_bytes': fcs_bytes,
        'single_segment': bool(single),
        'block_headers': block_headers,
        'framing_bytes': pos + block_headers + trailer,
        'frame_descriptor': d,
    }


def run(path, frame_len=FRAME):
    with open(path, 'rb') as fh:
        raw = fh.read()
    n = (len(raw) + frame_len - 1) // frame_len
    chunks = [raw[i*frame_len:(i+1)*frame_len] for i in range(n)]

    for check in (False, True):
        # Fresh context per frame = no cross-frame learning.
        lens = []
        info = None
        for c in chunks:
            ctx = zstd.ZstdCompressor(level=19, write_checksum=check)
            out = ctx.compress(c)
            lens.append(len(out))
            if info is None:
                info = parse_zstd_frame(out)
        empty = zstd.ZstdCompressor(level=19, write_checksum=check).compress(b'')
        total = sum(lens)
        print(json.dumps({
            'kind': 'zstd_encode', 'corpus': path, 'checksum': check,
            'raw_bytes': len(raw), 'frames': n, 'frame_len': frame_len,
            'wire_bytes': total, 'framing_per_frame': info['framing_bytes'],
            'header_len': info['header_len'],
            'checksum_bytes': info['checksum_bytes'],
            'fcs_bytes': info['fcs_bytes'],
            'single_segment': info['single_segment'],
            'empty_frame_len': len(empty),
            'payload_bytes': total - n * info['framing_bytes'],
        }))

        # Loss simulation: drop frames, decode survivors, verify exact bytes.
        for p in LOSSES:
            delivered = 0
            rt_fail = 0
            received = 0
            for s in range(1, SEEDS + 1):
                st = 0x9E3779B9 ^ (s * 7919)
                dctx = zstd.ZstdDecompressor()
                for i, c in enumerate(chunks):
                    r, st = rng_next(st)
                    if (r >> 8) / float(1 << 24) < p:
                        continue
                    # Recompress deterministically to obtain the wire bytes.
                    enc = zstd.ZstdCompressor(level=19, write_checksum=check).compress(c)
                    plain = dctx.decompress(enc)
                    if plain != c:
                        rt_fail += 1
                    else:
                        delivered += len(plain)
                        received += 1
            print(json.dumps({
                'kind': 'zstd_loss', 'corpus': path, 'checksum': check,
                'loss': p, 'delivered_bytes': delivered // SEEDS,
                'delivered_frames': received // SEEDS,
                'delivered_pct': 100.0 * delivered / SEEDS / len(raw),
                'rt_fail': rt_fail,
            }))

    # Whole-corpus single stream, with checksum, chopped into FRAME datagrams.
    ctx = zstd.ZstdCompressor(level=19, write_checksum=True)
    whole = ctx.compress(raw)
    info = parse_zstd_frame(whole)
    packets = (len(whole) + frame_len - 1) // frame_len
    print(json.dumps({
        'kind': 'zstd_single', 'corpus': path, 'checksum': True,
        'raw_bytes': len(raw), 'wire_bytes': len(whole),
        'header_len': info['header_len'],
        'checksum_bytes': info['checksum_bytes'],
        'framing_bytes': info['header_len'] + info['checksum_bytes'],
        'packet_count': packets,
    }))
    for p in LOSSES:
        prob_all = (1.0 - p) ** packets
        print(json.dumps({
            'kind': 'zstd_single_loss', 'corpus': path, 'loss': p,
            'delivered_pct': 100.0 * prob_all,
        }))


if __name__ == '__main__':
    for arg in sys.argv[1:]:
        run(arg)
