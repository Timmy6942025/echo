#!/usr/bin/env python3
"""PPM-C style adaptive entropy estimator (escape to lower orders).

For each byte, P(b) is estimated recursively from order K down to order 0:

    P_k(b | ctx_k) = (c_k(b) + e_k * P_{k-1}(b | ctx_{k-1})) / (n_k + e_k)

where e_k = number of DISTINCT bytes seen in ctx_k (PPM-C escape mass),
P_{-1} = 1/256.  Counts are updated online from past bytes only; no model
is transmitted.  The resulting -sum log2 P(b) is an achievable code length
(an order-K PPM coder realises it) and a tight practical entropy estimate.
"""
import math, time

def ppm_bits(data, max_order=5, escape="distinct", alpha_const=1.0):
    masks = [(1 << (8*k)) - 1 for k in range(max_order + 1)]
    tables = [{} for _ in range(max_order + 1)]  # ctx -> [total, {sym:cnt}, distinct]
    ctx = [0] * (max_order + 1)
    log2 = math.log2
    total_bits = 0.0
    for b in data:
        p = 0.00390625
        for k in range(max_order + 1):
            e = tables[k].get(ctx[k])
            if e is None:
                continue  # unseen context: escape completely, keep lower-order p
            n, cnt, dist = e
            if escape == "distinct":
                a = max(1, dist)
            elif escape == "one":
                a = alpha_const
            elif escape == "half":
                a = max(1.0, n / 2.0)
            else:
                raise ValueError(escape)
            p = (cnt.get(b, 0) + a * p) / (n + a)
        total_bits -= log2(p)
        for k in range(max_order + 1):
            c = ctx[k]
            e = tables[k].get(c)
            if e is None:
                e = [0, {}, 0]
                tables[k][c] = e
            cnt = e[1]
            old = cnt.get(b, 0)
            cnt[b] = old + 1
            e[0] += 1
            if old == 0:
                e[2] += 1
            ctx[k] = ((c << 8) | b) & masks[k]
    return total_bits

if __name__ == "__main__":
    import sys
    name = sys.argv[1]
    order = int(sys.argv[2]) if len(sys.argv) > 2 else 5
    esc = sys.argv[3] if len(sys.argv) > 3 else "distinct"
    d = open("/home/timmy/echo/" + name, "rb").read()
    t0 = time.time()
    bits = ppm_bits(d, order, esc)
    print(f"{name} order={order} escape={esc}: {bits/8:.1f} B "
          f"({bits/len(d):.4f} bits/B) [{time.time()-t0:.1f}s]", flush=True)
