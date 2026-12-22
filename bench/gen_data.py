#!/usr/bin/env python3
"""Generate a synthetic telemetry corpus for benchmarking."""
import random

random.seed(42)
with open("tests/data/telemetry.txt", "w") as f:
    for i in range(5000):
        f.write(
            f"sensor,{i % 20},temp={20 + random.random() * 5:.2f},"
            f"hum={40 + random.random() * 10:.2f},ok=1\n"
        )
print("wrote tests/data/telemetry.txt (177,500 bytes)")
