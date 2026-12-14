#!/usr/bin/env python3
"""Generate fastlz_v4.c: v3 + skip candidates/reps that cannot improve best."""
from pathlib import Path
src = Path('/home/timmy/echo/swarm/s01/fastlz_v3.c').read_text()
old1 = "        if (__builtin_expect(d == 0 || d > pos, 0)) continue;\n        if (ld32(s + pos - d) != probe) continue;"
new1 = "        if (__builtin_expect(d == 0 || d > pos || d <= (uint32_t)best, 0)) continue;\n        if (ld32(s + pos - d) != probe) continue;"
assert src.count(old1) == 1
src = src.replace(old1, new1)
old2 = """            uint32_t d = (uint32_t)(pos - q);
            if (ld32(s + q) != probe) continue;"""
new2 = """            uint32_t d = (uint32_t)(pos - q);
            if (d <= (uint32_t)best &&
                !(bestRep >= 0 && d == (uint32_t)best && d < bestOff)) continue;
            if (ld32(s + q) != probe) continue;"""
assert src.count(old2) == 1
src = src.replace(old2, new2)
Path('/home/timmy/echo/swarm/s01/fastlz_v4.c').write_text(src)
print('wrote fastlz_v4.c')
