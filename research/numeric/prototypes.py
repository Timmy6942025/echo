#!/usr/bin/env python3
"""Measured cross-entropy of numeric predictors on walk16.bin.

All models are strictly online: the probability for value/byte/bit t uses only
information available before t (decoded bytes for t-1 and earlier).  No model
is trained on the test corpus in advance.  For a fair, conservative comparison
the first 16-bit value is always coded with a fixed 2^-16 probability (16 bits)
in every model; drop 16 bits from any total if the seed is known out of band.

Outputs: numeric_results.json in this directory.
"""
import json
import math
import os
import struct
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
DATA = os.path.join(HERE, "..", "..", "walk16.bin")
N_EXPECTED = 200000
EPS = 1e-12
LOG2 = math.log2


def load():
    raw = open(DATA, "rb").read()
    assert len(raw) == 2 * N_EXPECTED, len(raw)
    return np.frombuffer(raw, dtype="<u2").astype(np.int64)


def sgn(x):
    return 1 if x > 0 else (-1 if x < 0 else 0)


def clamp(p):
    return EPS if p < EPS else (1.0 - EPS if p > 1.0 - EPS else p)


# ---------------------------------------------------------------- value-level
def delta_symbol(vals, K, prior=1.0):
    """Adaptive multinomial over deltas [-K..K]; escape+raw for outliers."""
    nb = 2 * K + 1
    cnt = [prior] * (nb + 1)          # last bin = escape
    total = (nb + 1) * prior
    bits = 16.0                       # fixed code for v0
    for t in range(1, len(vals)):
        d = int(vals[t] - vals[t - 1])
        idx = d + K
        if 0 <= idx < nb:
            p = cnt[idx] / total
            bits -= LOG2(clamp(p))
            cnt[idx] += 1.0
            total += 1.0
        else:
            # escape (p ~ prior/total) + 16 raw bits
            bits -= LOG2(clamp(cnt[-1] / total)) + 16.0
            cnt[-1] += 1.0
            total += 1.0
    return bits


def delta2_symbol(vals, K, prior=1.0):
    """Adaptive transition counts P(d_t | d_{t-1}) (delta-of-delta coding)."""
    nb = 2 * K + 1
    cnt = [[prior] * (nb + 1) for _ in range(nb + 1)]
    tot = [(nb + 1) * prior] * (nb + 1)
    bits = 16.0
    prev = 0                          # no previous delta for v0
    pi = K
    for t in range(1, len(vals)):
        d = int(vals[t] - vals[t - 1])
        di = d + K if 0 <= d + K < nb else nb
        p = cnt[pi][di] / tot[pi]
        bits -= LOG2(clamp(p)) + (16.0 if di == nb else 0.0)
        cnt[pi][di] += 1.0
        tot[pi] += 1.0
        pi = di
    return bits


def delta_bit_probs(vals, K, prior=1.0):
    """Echo-compatible: bit probabilities from a delta distribution.

    Returns (bits, probs) with probs[t, b] = P(bit b of value t == 1),
    b = 0..7 low byte MSB-first, b = 8..15 high byte MSB-first.
    """
    n = len(vals)
    nb = 2 * K + 1
    cnt = [prior] * nb
    total = nb * prior
    probs = np.empty((n, 16), dtype=np.float64)
    probs[0, :] = 0.5
    bits = 16.0
    ds = [d for d in range(-K, K + 1)]
    for t in range(1, n):
        prev = int(vals[t - 1])
        cur = int(vals[t])
        cands = [(prev + d) & 0xFFFF for d in ds]
        # Condition every bit probability on the already-decoded prefix.
        # Without this the 16 bits only code the marginal bit frequencies and
        # cost ~2 bits/value instead of H(delta).
        match = list(range(nb))
        for byte in (0, 1):
            shift = 8 * byte
            cb = (cur >> shift) & 0xFF
            for j in range(8):
                mask = 1 << (7 - j)
                den = sum(cnt[i] for i in match)
                num = sum(cnt[i] for i in match if (cands[i] >> shift) & mask)
                p1 = clamp(num / den)
                probs[t, 8 * byte + j] = p1
                x = (cb >> (7 - j)) & 1
                bits -= LOG2(p1 if x else 1.0 - p1)
                match = [i for i in match if ((cands[i] >> shift) & mask) == (x << (7 - j))]
        assert len(match) == 1, (t, match)
        di = int(cur - prev) + K
        if 0 <= di < nb:
            cnt[di] += 1.0
            total += 1.0
        else:
            # Out-of-range delta: escape already charged implicitly; keep model
            # stable by widening the support (never happens on this corpus).
            cnt = [prior] * (nb + 2)
            total = (nb + 2) * prior
    return bits, probs


def lpc(vals, order, R, mu, prior=0.25, mode="lms"):
    """AR model on values, residual coded with adaptive counts over [-R,R].

    Parameterisation: v_t = v_{t-1} + sum_{i=1..order} a_i*(v_{t-1-i}-v_{t-1})
    so a_i = 0 is the plain delta predictor.  a_i updated by (sign-)LMS.
    """
    nb = 2 * R + 1
    cnt = [prior] * nb
    total = nb * prior
    a = [0.0] * order
    bits = 16.0
    v = vals.tolist()
    for t in range(1, len(v)):
        base = v[t - 1]
        pred = float(base)
        for i in range(1, order + 1):
            if t > i:
                pred += a[i - 1] * (v[t - 1 - i] - base)
        r = int(round(v[t] - pred))
        ri = r + R
        if 0 <= ri < nb:
            bits -= LOG2(clamp(cnt[ri] / total))
            cnt[ri] += 1.0
            total += 1.0
        else:
            bits -= LOG2(clamp(prior / total)) + 16.0
            total += 1.0
        e = float(v[t] - pred)
        if mode == "signlms":
            e = 1.0 if e > 0 else (-1.0 if e < 0 else 0.0)
        for i in range(1, order + 1):
            if t > i:
                a[i - 1] += mu * e * (v[t - 1 - i] - base)
                if a[i - 1] > 2.0:
                    a[i - 1] = 2.0
                if a[i - 1] < -2.0:
                    a[i - 1] = -2.0
    return bits


# ------------------------------------------------------- byte-position model
SIDX = {-1: 0, 0: 1, 1: 2}


def conditional_byte_bits(counts, byte, probs, t, base, prior):
    """Code one byte with adaptive counts over its 256 values.

    counts is a 1-D array of 256 weights.  Bit probabilities are conditional
    on the already-coded prefix (this is the chain rule for the byte value).
    """
    cum = np.cumsum(counts)          # cum[k] = sum(counts[0..k])
    def seg(a, b):                   # sum over [a, b)
        return cum[b - 1] - (cum[a - 1] if a else 0.0)
    bits = 0.0
    lo, hi = 0, 256                   # surviving value range (MSB-first prefix)
    for j in range(8):
        mid = (lo + hi) >> 1
        den = seg(lo, hi)
        num = seg(mid, hi)           # values with this bit == 1
        p = clamp(num / den)
        probs[t, base + j] = p
        x = (byte >> (7 - j)) & 1
        bits -= LOG2(p if x else 1.0 - p)
        if x:
            lo = mid
        else:
            hi = mid
    assert hi - lo == 1
    counts[lo] += 1.0
    return bits


def byte_context_probs(vals, prior=1.0, neighbor=0.0):
    """Separate adaptive value-count tables for the low and high bytes.

    low byte:  counts[previous low byte][current low byte]
    high byte: counts[previous high byte][step sign][carry/borrow][current high]

    The step sign and the carry/borrow are derived from the decoded low byte,
    so both endpoints know them before coding the high byte.  Bit probabilities
    are computed conditionally on the prefix bits of the current byte.

    prior    = flat Dirichlet mass per byte value (1.0 = uniform)
    neighbor = extra mass on the locally plausible bytes (prev +-1 for the
               low byte, prev_high + sign + carry for the high byte).
    """
    n = len(vals)
    lo = np.full((256, 256), prior, dtype=np.float64)
    hi = np.full((256, 3, 3, 256), prior, dtype=np.float64)
    if neighbor:
        for p in range(256):
            lo[p, (p - 1) & 0xFF] += neighbor
            lo[p, (p + 1) & 0xFF] += neighbor
            for si, d in enumerate((-1, 0, 1)):
                for carry in (-1, 0, 1):
                    hi[p, si, carry + 1, (p + d + carry) & 0xFF] += neighbor
    probs = np.empty((n, 16), dtype=np.float64)
    probs[0, :] = 0.5
    bits = 16.0
    v = vals.tolist()
    for t in range(1, n):
        prev, cur = v[t - 1], v[t]
        lprev, lcur = prev & 0xFF, cur & 0xFF
        bits += conditional_byte_bits(lo[lprev], lcur, probs, t, 0, prior)
        dm = (lcur - lprev) & 0xFF
        d = dm if dm <= 128 else dm - 256
        s_cur = SIDX[sgn(d)]
        carry = 1 if lprev + d > 255 else (-1 if lprev + d < 0 else 0)
        bits += conditional_byte_bits(hi[(prev >> 8) & 0xFF, s_cur, carry + 1],
                                      (cur >> 8) & 0xFF, probs, t, 8, prior)
    return bits, probs


def stretch(p):
    p = clamp(p)
    return max(-12.0, min(12.0, LOG2(p) - LOG2(1.0 - p)))


def squash(x):
    return 1.0 / (1.0 + 2.0 ** (-x))


def mix_two(pa, pb, lr=0.02):
    """Online logistic mix of two per-bit predictors (stretch domain)."""
    n, m = pa.shape
    wa = wb = 0.0
    b = 0.0
    bits = 16.0
    probs = np.empty_like(pa)
    probs[0, :] = 0.5
    for t in range(1, n):
        for j in range(m):
            sa, sb = stretch(pa[t, j]), stretch(pb[t, j])
            p = clamp(squash(wa * sa + wb * sb + b))
            probs[t, j] = p
            x = 0  # filled below from actual byte bits
        # actual bits recovered from probs? no - need data; handled in caller
    return probs


def mix_two_on_data(pa, pb, vals, lr=0.02):
    n, m = pa.shape
    wa = wb = b = 0.0
    bits = 16.0
    v = vals.tolist()
    grad_sum = 0.0
    for t in range(1, n):
        sa_all = [stretch(pa[t, j]) for j in range(m)]
        sb_all = [stretch(pb[t, j]) for j in range(m)]
        cur = v[t]
        for byte in (0, 1):
            cb = (cur >> (8 * byte)) & 0xFF
            for j in range(8):
                k = 8 * byte + j
                sa, sb = sa_all[k], sb_all[k]
                p = clamp(squash(wa * sa + wb * sb + b))
                x = (cb >> (7 - j)) & 1
                bits -= LOG2(p if x else 1.0 - p)
                e = x - p
                wa += lr * e * sa
                wb += lr * e * sb
                b += lr * e * 0.25
                grad_sum += e * e
    return bits, (wa, wb, b)


# --------------------------------------------------------------------- main
def main():
    vals = load()
    n = len(vals)
    out = {"n_values": n, "data": os.path.relpath(DATA, HERE),
           "note": "16 bits charged for v0 in every model"}

    # baselines measured independently
    out["zstd19_bytes"] = 54059
    out["echo_current_bytes"] = 33675
    out["entropy_floor_bytes"] = 16 * 1 * n / 8.0  # 1 bit/step + seed

    res = {}
    for K in (1, 3, 7):
        for prior in (1.0, 0.5):
            tag = "1" if prior == 1.0 else "05"
            res[f"delta_{K}_prior{tag}"] = delta_symbol(vals, K, prior)
    res["delta2_K1_prior1"] = delta2_symbol(vals, 1, 1.0)
    res["delta2_K3_prior1"] = delta2_symbol(vals, 3, 1.0)
    out["symbol_models_bits"] = res

    dbits, dprobs = delta_bit_probs(vals, 3, 1.0)
    out["delta_bit_K3_bits"] = dbits
    out["delta_bit_K3_eq_symbol"] = abs(dbits - res["delta_3_prior1"]) < 1e-6
    dbits1, _ = delta_bit_probs(vals, 1, 1.0)
    out["delta_bit_K1_bits"] = dbits1
    out["delta_bit_K1_eq_symbol"] = abs(dbits1 - res["delta_1_prior1"]) < 1e-6

    lpc_res = {}
    for order in (1, 2, 4, 8):
        for R in (1, 3, 7):
            for mu in (0.0005, 0.002, 0.008):
                b = lpc(vals, order, R, mu)
                lpc_res[f"ord{order}_R{R}_mu{mu}"] = b
    out["lpc_bits"] = lpc_res

    cbits, cprobs = byte_context_probs(vals, 1.0)
    out["byte_context_bits"] = cbits
    cbits025, _ = byte_context_probs(vals, 0.25)
    out["byte_context_prior025_bits"] = cbits025
    cbits_nb, cprobs_nb = byte_context_probs(vals, 0.001, 1.0)
    out["byte_context_neighbor_bits"] = cbits_nb
    mbits_nb, w_nb = mix_two_on_data(dprobs, cprobs_nb, vals, 0.02)
    out["mix_delta_byte_neighbor_bits"] = mbits_nb
    out["mix_weights_neighbor"] = {"delta": w_nb[0], "byte": w_nb[1], "bias": w_nb[2]}
    mbits, w = mix_two_on_data(dprobs, cprobs, vals, 0.02)
    out["mix_delta_byte_bits"] = mbits
    out["mix_weights"] = {"delta": w[0], "byte": w[1], "bias": w[2]}

    # summary table
    summary = []
    for name, bits in [("delta_-1..1 (prior1)", res["delta_1_prior1"]),
                       ("delta_-3..3 (prior1)", res["delta_3_prior1"]),
                       ("delta_-7..7 (prior1)", res["delta_7_prior1"]),
                       ("delta-of-delta K=1", res["delta2_K1_prior1"]),
                       ("delta bit model K=1 (Echo-compatible)", dbits1),
                       ("delta bit model K=3 (Echo-compatible)", dbits),
                       ("LPC order1 R=1 mu=0.0005", lpc_res["ord1_R1_mu0.0005"]),
                       ("LPC order4 R=3 mu=0.002", lpc_res["ord4_R3_mu0.002"]),
                       ("byte-position counts (uniform prior)", cbits),
                       ("byte-position counts (neighbor prior)", cbits_nb),
                       ("logistic mix delta+byte (uniform)", mbits),
                       ("logistic mix delta+byte (neighbor)", mbits_nb)]:
        summary.append({"model": name, "bits_total": bits,
                        "bits_per_value": bits / n,
                        "projected_bytes": bits / 8.0,
                        "vs_zstd": 54059.0 / (bits / 8.0)})
    out["summary"] = summary

    path = os.path.join(HERE, "numeric_results.json")
    with open(path, "w") as f:
        json.dump(out, f, indent=2)
    print(json.dumps(out["summary"], indent=2))
    print("best LPC:", min(lpc_res.items(), key=lambda kv: kv[1]))
    print("wrote", path)


if __name__ == "__main__":
    main()
