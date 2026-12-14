#!/usr/bin/env python3
"""General-purpose entropy estimators used for the text/ELF corpora.

All functions return *bits* (not bits/byte) unless noted.  Methods:

  static_order_n  : empirical order-n block entropy  H_n(x) = -log2 P_ML,n(x).
                    MDL lower bound for the class of order-n static models
                    fitted to the file.  Decreasing in n; with sparse contexts
                    it is biased LOW (overfit) -- a lower bound for an order-n
                    coder but not for a smarter model.

  adaptive_bits   : code length of a REAL adaptive interpolated backoff coder
                    (order 0..k, escape mass alpha) that learns from past bytes
                    only, with no transmitted model.  An ACHIEVABLE size -> an
                    upper bound on the optimum, i.e. a practical
                    "you cannot do much better than this" estimate.

  cv_adaptive_bits: same, but contexts are estimated on a disjoint half of the
                    file (2-fold cross validation).  Removes overfit bias and
                    gives an unbiased estimate of the entropy rate for the
                    model class -- the most defensible practical floor.

  lz_estimate_bits: greedy LZ77 parse; literal stream cost + match cost.
"""
import math
from collections import Counter, defaultdict


def static_order_n(data, order):
    """Empirical order-n entropy in bits (whole-file ML counts)."""
    pair = Counter()
    ctxc = Counter()
    ctx = 0
    mask = (1 << (8 * order)) - 1
    for b in data:
        if order:
            pair[(ctx, b)] += 1
            ctxc[ctx] += 1
            ctx = ((ctx << 8) | b) & mask
        else:
            pair[0, b] += 1
            ctxc[0] += 1
    bits = 0.0
    for (c, b), v in pair.items():
        bits -= v * math.log2(v / ctxc[c])
    return bits


def _build_tables(data, max_order):
    """list of (counts dict, totals dict) for orders 0..max_order."""
    tables = []
    for _ in range(max_order + 1):
        cnt = defaultdict(Counter)
        tot = defaultdict(int)
        tables.append((cnt, tot))
    masks = [(1 << (8 * k)) - 1 for k in range(max_order + 1)]
    ctxs = [0] * (max_order + 1)
    for b in data:
        for k in range(max_order + 1):
            tables[k][0][ctxs[k]][b] += 1
            tables[k][1][ctxs[k]] += 1
            ctxs[k] = ((ctxs[k] << 8) | b) & masks[k]
    return tables


def adaptive_bits(data, max_order=4, alpha=16.0):
    """Adaptive interpolated backoff coder; returns total bits."""
    tables = []
    for _ in range(max_order + 1):
        tables.append((defaultdict(Counter), defaultdict(int)))
    masks = [(1 << (8 * k)) - 1 for k in range(max_order + 1)]
    ctxs = [0] * (max_order + 1)
    log2 = math.log2
    total = 0.0
    for b in data:
        p = 0.00390625
        for k in range(max_order + 1):
            cnt, tot = tables[k]
            c = cnt[ctxs[k]]
            n = tot[ctxs[k]]
            p = (c.get(b, 0) + alpha * p) / (n + alpha)
        total -= log2(p)
        for k in range(max_order + 1):
            cnt, tot = tables[k]
            cnt[ctxs[k]][b] += 1
            tot[ctxs[k]] += 1
            ctxs[k] = ((ctxs[k] << 8) | b) & masks[k]
    return total


def cv_adaptive_bits(data, max_order=4, alpha=16.0):
    """2-fold cross-validated adaptive estimate (unbiased for model class)."""
    n = len(data)
    h = n // 2
    halves = (data[:h], data[h:])
    masks = [(1 << (8 * k)) - 1 for k in range(max_order + 1)]
    total = 0.0
    for train, test in ((halves[0], halves[1]), (halves[1], halves[0])):
        tables = _build_tables(train, max_order)
        ctxs = [0] * (max_order + 1)
        for b in test:
            p = 0.00390625
            for k in range(max_order + 1):
                cnt, tot = tables[k]
                c = cnt[ctxs[k]]
                nv = tot[ctxs[k]]
                p = (c.get(b, 0) + alpha * p) / (nv + alpha)
            total -= math.log2(p)
            for k in range(max_order + 1):
                ctxs[k] = ((ctxs[k] << 8) | b) & masks[k]
    return total


def lz_estimate_bits(data, window=65536, maxlen=258):
    """Greedy LZ77 parse; estimate bits of a literal+match coder."""
    n = len(data)
    lit = bytearray()
    nmatch = 0
    chain = {}
    i = 0
    while i < n:
        best_len, best_dist = 0, 0
        if i + 2 < n:
            key = data[i:i + 3]
            cand = chain.get(key)
            if cand is not None and i - cand <= window:
                l = 3
                while (l < maxlen and i + l < n and
                       data[cand + l] == data[i + l]):
                    l += 1
                best_len, best_dist = l, i - cand
        if best_len >= 3:
            for j in range(best_len):
                if i + j + 2 < n:
                    chain[data[i + j:i + j + 3]] = i + j
            i += best_len
            nmatch += 1
        else:
            lit.append(data[i])
            if i + 2 < n:
                chain[data[i:i + 3]] = i
            i += 1
    cnt = Counter(lit)
    m = len(lit)
    litbits = -sum(v * math.log2(v / m) for v in cnt.values())
    matchbits = nmatch * (math.log2(window) + math.log2(maxlen) + 1)
    return litbits + matchbits, len(lit), nmatch


def empirical_entropy(data):
    n = len(data)
    c = Counter(data)
    return -sum((v / n) * math.log2(v / n) for v in c.values())
