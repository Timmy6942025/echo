#!/usr/bin/env python3
"""Generate offset-coding sweep configs for the LZ (fast) profile."""
import sys

BASE = "hb=11,c=4,m=5,lazy=2,ctx=1,ins=4,hbytes=8,mm=2048"
LZS  = "hb=15,c=2,m=4,lazy=1,ctx=1,ins=32,hbytes=4,mm=2048"

family = sys.argv[1] if len(sys.argv) > 1 else "lz"
base = BASE if family == "lz" else LZS
print("# family=%s base=%s" % (family, base))
for of in (0, 1, 2, 3):
    for r in (0, 1, 2, 3, 4, 6, 8):
        for nr in (0, 1):
            print("%s_of%d_r%d_nr%d,%s,of=%d,r=%d,nr=%d" %
                  (family, of, r, nr, base, of, r, nr))
