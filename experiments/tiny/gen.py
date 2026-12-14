#!/usr/bin/env python3
"""Deterministic tiny-message corpus.

Uniform pseudo-random bytes are used on purpose: no compressor can shrink
them, so every byte difference between codecs is framing/coder overhead
rather than model quality.  The same generator is imported by bench.py.
"""
import random

COUNT = 1000
SIZES = (1, 2, 8, 16, 64, 256)
SEED = 0xEC40  # fixed, reproducible


def messages(size, count=COUNT, seed=SEED):
    rng = random.Random(seed + size)
    return [bytes(rng.randrange(256) for _ in range(size)) for _ in range(count)]
