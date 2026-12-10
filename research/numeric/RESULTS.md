# Numeric predictor research — `walk16.bin`

**Verdict: yes, ≤27,000 B is easily achievable.** The simplest design that clears
the target is an adaptive multinomial over value deltas. Measured online
cross-entropy is **1.0002–1.0006 bits/value**, i.e. **~25,005–25,015 B** for
200,000 values, versus zstd -19's **54,059 B** (2.16×) and Echo's current
**33,675 B**. The entropy floor for this corpus is
`(16 + 199999·1)/8 = 25,001.9 B`, so these designs are within ~13 B of optimal.

All numbers below are *measured*, not estimated. Script: `prototypes.py`;
raw output: `numeric_results.json`; reproduction: `python3 prototypes.py`
(~5 min). I did not modify any core file.

---

## 1. Methodology

* Input: `/home/timmy/echo/walk16.bin`, 400,000 bytes = 200,000 little-endian
  `uint16` values (byte 0 = low byte, byte 1 = high byte, MSB-first bit order,
  matching Echo's `predict()` order).
* Data check: values 29,613–30,290; **every** step is exactly `+1` (100,143×)
  or `−1` (99,856×); lag-1…10 step autocorrelations are <0.005 in magnitude.
  The process is an i.i.d. fair coin on the step sign. Hence the floor of
  1 bit/value.
* Every model is strictly online: the probability for value/symbol/bit *t* uses
  only bytes 0…t−1. No training pass over the test corpus.
* For a common, conservative accounting, **every model pays a fixed 16 bits
  for the first value** (`P(v₀)=2⁻¹⁶`). Subtract 16 bits (2 B) if the seed is
  known out of band.
* Cross-entropy is `−Σ_t log₂ P(observed | past)`; bits/value = total/N;
  projected bytes = total/8. Arithmetic coding at 12-bit precision changes
  these figures by <0.1 %.
* Measured baselines: `zstd -19` → **54,059 B**; current `./echo enc` →
  **33,675 B** (including its 8-byte header), verified byte-exact on decode.

## 2. Measured results

Sorted by design family. `prior` is the Laplace/Dirichlet mass per bin.

| Model | bits total | bits/value | bytes | × vs zstd |
|---|---:|---:|---:|---:|
| Delta ∈ {−1,0,1}, prior 1 | 200,055.82 | 1.000279 | **25,006.98** | 2.162 |
| Delta ∈ {−1,0,1}, prior 0.5 | 200,041.44 | 1.000207 | **25,005.18** | 2.162 |
| Delta ∈ {−3..3}, prior 1 | 200,116.54 | 1.000583 | **25,014.57** | 2.161 |
| Delta ∈ {−3..3}, prior 0.5 | 200,074.08 | 1.000370 | **25,009.26** | 2.161 |
| Delta ∈ {−7..7}, prior 1 | 200,229.47 | 1.001147 | 25,028.68 | 2.160 |
| Delta-of-delta, K=1 (transition counts) | 200,092.92 | 1.000465 | 25,011.61 | 2.161 |
| Delta-of-delta, K=3 | 200,207.37 | 1.001037 | 25,025.92 | 2.158 |
| **Echo-compatible bit model, delta K=1** | 200,039.79 | 1.000199 | **25,004.97** | 2.162 |
| Echo-compatible bit model, delta K=3 | 200,101.74 | 1.000509 | **25,012.72** | 2.161 |
| **LPC order 1, residual ∈ {−1,0,1}, LMS** | 200,029.51 | 1.000148 | **25,003.69** | 2.162 |
| LPC order 4, residual ∈ {−3..3}, LMS | 201,316.39 | 1.006582 | 25,164.55 | 2.148 |
| Byte-position counts, uniform prior | 424,321.94 | 2.121610 | 53,040.24 | 1.019 |
| Byte-position counts, prior 0.25 | 289,250.49 | 1.446252 | 36,156.31 | 1.495 |
| Byte-position counts + neighbour prior | 201,897.18 | 1.009486 | 25,237.15 | 2.142 |
| Online logistic mix: delta bit + byte counts | 200,133.95 | 1.000670 | 25,016.74 | 2.161 |
| Online logistic mix: delta bit + neighbour-byte | 200,123.48 | 1.000617 | 25,015.44 | 2.161 |

Notes:

* The "Echo-compatible bit model" codes the 16 bits of each value from a
  delta distribution, low byte first; it is **mathematically the same code** as
  the symbol-level delta model (chain rule) — differences of ~14 bits are only
  the presence/absence of an escape bin in the prototype's prior.
* LPC was parameterised as
  `v_t = v_{t−1} + Σᵢ aᵢ(v_{t−1−i} − v_{t−1})`, residuals coded with adaptive
  counts. Order 1 with LMS converges to the plain delta predictor; higher
  orders add ~0.6 % redundancy because the true process has no memory.
  Best of 36 LPC configurations: 25,003.69 B.
* Byte-position model: separate adaptive count tables for the low byte
  (`P(low_t | low_{t−1})`) and high byte
  (`P(high_t | high_{t−1}, sign_t, carry/borrow)`), where sign/carry are derived
  from the already-decoded low byte. With a flat prior it spends ~7 bits per
  newly seen low byte and needs 53 kB; a neighbour prior makes it competitive
  but redundant with the delta model. It is useful as a *fallback*, not as the
  primary predictor.
* The two-model logistic mixer learned weights
  `w_delta ≈ 1.89–1.92`, `w_byte ≈ 0.006`, bias ≈ 0.135: it correctly discovers
  that the delta model carries essentially all the information, but mixing
  costs ~11 B versus the pure delta model. **No hybrid is needed.**

## 3. Two concrete defects in the current `M_DELTA` model

These are the likely reasons Echo currently emits 33,675 B instead of ~25 kB.
Both were found by reading `echo.c` as of the 12:47 snapshot (line numbers may
have shifted if you edited concurrently).

1. **Marginal instead of conditional bit probabilities** (`echo.c:330–333`).
   It computes `P(bit_j=1) = Σ_d P(d)·bit(cand_d, j)` over *all* candidate
   deltas, ignoring the bits of the current byte already coded. The chain rule
   requires restricting the sum to candidates consistent with the decoded
   prefix. With the naive marginal, the 16 bits of a value cost **2.0135
   bits/value = 50,337 B** in my prototype even with a perfect delta
   distribution (I measured this before fixing the prototype). The corrected
   conditional version costs 1.0005 bits/value = 25,012.72 B.
2. **Off-by-one when reconstructing the previous value** (`echo.c:514–522`).
   At `push_byte`, the current byte `b` has already been appended to `hist`
   (`echo.c:430`), so `hist[hist_len-2]` is the **high** byte of the previous
   value, not its low byte. The low byte is `hist[hist_len-3]`. The current
   code therefore learns the distribution of nonsense deltas such as
   `(high_prev | low_cur<<8) − garbage`. Use
   `p->hist[p->hist_len - 3] | ((uint16_t)b << 8)` (guard `hist_len >= 3`).

Fixing both makes the *existing* model nearly optimal, so the cheapest route
to <27 kB is a repair rather than a new model. The sketch below nevertheless
shows how to add a clean, separately controlled model to the mixer.

## 4. Best predictor design

**Adaptive delta distribution with conditional bit probabilities.** Use a
7-bin counter over `d ∈ {−3..+3}` (or 3 bins `d ∈ {−1,0,1}` if the corpus is
known to be unit-step; the 7-bin version is robust and only 8 B worse). For
each value, the candidate values are `prev + d` (mod 2¹⁶). Code the 16 bits
low-byte-first; for each bit, sum the counts of *only those candidate deltas
whose prefix bits match the bits already decoded*, then emit
`P(bit=1) = num/den`. After the high byte, observe the true delta and increment
its counter. Laplace prior 0.5–1.0 per bin. Projected size: **25,005–25,015 B**,
within 0.05 % of the 25,002 B floor and 2.16× smaller than zstd.

The residual-LPC variant is 1.3 B smaller but needs float/integer LMS state
and offers no practical advantage on this corpus; the byte-position model is
a useful general fallback but costs 10–28 kB by itself.

## 5. C implementation sketch (new model feeding the logistic mixer)

Add a model `M_NUM` (index 18) alongside `M_DELTA`. It must be driven by the
same three hooks as every other model; no separate wire state is transmitted.

### 5.1 Header changes (`echo.h`, conceptual — do not apply without coordination)

```c
#define ECHO_NMODELS (ECHO_NENTRY + ECHO_NFLAT + 2)   /* was +1 */
#define ECHO_M_NUM   (1u << 18)                       /* new drop-mask bit */

typedef struct {
    uint16_t prev;        /* last completed little-endian value */
    uint8_t  prev_lo;     /* low byte of the value currently being decoded */
    uint16_t mask;        /* bitmask of still-possible deltas (bits 0..6 = d+3) */
    uint32_t cnt[7];      /* deltas -3..+3, seeded to 1 */
    uint32_t total;       /* sum(cnt) */
    uint8_t  have_prev;   /* 0 until the first full value has been decoded */
} EchoNum;
/* add `EchoNum num;` to EchoPredictor */
```

`apos[]`, `p12[]`, `st[]` and `w[][]` are already sized by `ECHO_NMODELS`;
bumping the constant is the only array change. Add `ECHO_M_NUM` to
`ECHO_DROP` semantics: keep it enabled in all three runtime profiles so the
determinism argument is unchanged.

### 5.2 State lifecycle and hooks

```c
static void num_init(EchoNum *s) {
    s->prev = 0; s->prev_lo = 0; s->have_prev = 0; s->mask = 0;
    s->total = 7;
    for (int i = 0; i < 7; i++) s->cnt[i] = 1;   /* prior = 1/bin */
}

/* echo_predictor_begin_byte(): phase = p->pos & 1; 0 = low, 1 = high.
   Reset the candidate set once per byte, before bit 0 is predicted. */
static void num_begin_byte(EchoPredictor *p) {
    EchoNum *s = &p->num;
    s->mask = s->have_prev ? 0x7Fu : 0u;
}

/* echo_predictor_predict(), inside the M_NUM branch:
   j = bit index 0..7 (MSB first); phase = p->pos & 1. */
static uint16_t num_prob(const EchoPredictor *p, int j) {
    const EchoNum *s = &p->num;
    if (!s->have_prev) return 2048;              /* p = 0.5 for the seed */
    uint32_t den = 0, num = 0;
    for (uint16_t m = s->mask, i = 0; m; m >>= 1, i++) {
        if (!(m & 1u)) continue;
        int d = (int)i - 3;
        uint16_t cand = (uint16_t)(s->prev + (uint16_t)d);
        int bit = (cand >> ((p->pos & 1u) ? 8 : 0)) >> (7 - j) & 1;
        if (bit) num += s->cnt[i];
        den += s->cnt[i];
    }
    if (!den) return 2048;
    uint32_t v = ((uint64_t)num << 12) / den;    /* integer only */
    if (v < ECHO_PROB_MIN) v = ECHO_PROB_MIN;
    if (v > ECHO_PROB_MAX) v = ECHO_PROB_MAX;
    return (uint16_t)v;
}

/* echo_predictor_update(): called after bit x is coded/decoded.
   Narrow the candidate set to deltas consistent with the observed bit. */
static void num_update_bit(EchoPredictor *p, int j, int x) {
    EchoNum *s = &p->num;
    if (!s->have_prev) return;
    uint16_t keep = 0;
    for (uint16_t m = s->mask, i = 0; m; m >>= 1, i++) {
        if (!(m & 1u)) continue;
        uint16_t cand = (uint16_t)(s->prev + (uint16_t)((int)i - 3));
        int bit = (cand >> ((p->pos & 1u) ? 8 : 0)) >> (7 - j) & 1;
        if (bit == x) keep |= (uint16_t)(1u << i);
    }
    s->mask = keep;
}

/* echo_predictor_push_byte(): after the HIGH byte (phase 1) has been pushed,
   before p->pos++ (or using p->pos&1 captured at entry). */
static void num_push_byte(EchoPredictor *p, uint8_t b) {
    EchoNum *s = &p->num;
    int phase = (int)(p->pos & 1u);
    if (phase == 1) {                    /* complete LE value */
        uint16_t nv = (uint16_t)((uint16_t)b << 8) |
                      (uint16_t)p->prev_lo;   /* low byte saved at phase 0 */
        if (!s->have_prev) {
            s->prev = nv; s->have_prev = 1;   /* seed costs 16 bits elsewhere */
        } else {
            int d = (int)(int16_t)(nv - s->prev);
            if (d < -3) d = -3;              /* clamp: no escape on the wire */
            if (d >  3) d =  3;
            s->cnt[d + 3]++;
            s->total++;
            s->prev = nv;
        }
    } else {
        s->prev_lo = b;                  /* low byte held until the high byte arrives */
    }
}
```

In `predict()`, publish `bs->p12[M_NUM]` and `bs->st[M_NUM]` exactly like
`M_DELTA` (`echo_stretch_lut[p12]`); the existing mixer, APM and range coder
then consume it unchanged. In `update()`, use `err = (x<<12) − bs->p_mix12` and
`st[M_NUM]` for the weight gradient exactly as for all other models.

### 5.3 Determinism / correctness checklist

* All predictor arithmetic is integer (`uint32_t`/`uint64_t`, shifts, table
  lookups); no `libm`, no floats. The same code runs identically in the
  encoder and decoder because both call `begin_byte/predict/update/push_byte`
  in lockstep with the same decoded byte `b`.
* `num_prob()` must **not** use the eventual value — only `s->prev`, `s->mask`
  and the counters. `num_update_bit()` and `num_push_byte()` use the decoded
  bit/byte, which is available on both sides at the same point.
* Reset `mask` in `begin_byte()` and narrow it in `update()`; forgetting the
  prefix conditioning is the 2.0-bits/value regression measured in §3.
* Keep the first-value seed policy identical on both sides (fixed 16-bit code,
  or a previously negotiated out-of-band seed). `have_prev` gates this.
* On `SYNC`/model reset, call `num_init()` in both endpoints.
* Memory: 16 bytes of state; no allocation; no per-frame wire bytes.
* Expected result on `walk16.bin` once the mixer learns the new model's
  weight: ~25,005–25,015 B total (<27,000 B target, 2.16× zstd). Given the
  measured mixer weights in §2 (delta ≫ byte models), a single well-formed
  delta model is sufficient; the byte-position model can remain as a fallback
  for non-numeric corpora.

## 6. Files

* `prototypes.py` — all measured prototypes (delta symbols, delta-of-delta,
  Echo-compatible conditional bit model, LPC grid, byte-position tables,
  logistic mixer).
* `numeric_results.json` — full raw measurements, including the 36-point LPC
  grid and prior sweeps. (Ignore its `entropy_floor_bytes` field: it holds a
  mislabelled calculation; the correct floor is 25,001.9 B as stated above.)
* `_echo_walk16.echo` / `_echo_walk16.out` — verified Echo baseline artifact.
