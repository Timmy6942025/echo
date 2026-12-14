#!/usr/bin/env python3
"""Print 4KB-sample features for each corpus to calibrate classifier thresholds."""
import math, os
DATA = "/home/timmy/echo"
CORPORA = ["telemetry.txt","tele2.txt","logs.txt","json.txt","csv.txt",
           "text.txt","source.txt","english.txt","binary.bin","random.bin"]

def features(s):
    n = len(s)
    hist = [0]*256
    for b in s: hist[b] += 1
    H = -sum((c/n)*math.log2(c/n) for c in hist if c)
    printable = sum(c for b,c in enumerate(hist) if 0x20<=b<=0x7e or b in (9,10,13))
    digits = sum(c for b,c in enumerate(hist) if 0x30<=b<=0x39)
    letters = sum(c for b,c in enumerate(hist) if 0x41<=b<=0x5a or 0x61<=b<=0x7a)
    comma = hist[44]+hist[59]+hist[9]            # , ; tab
    braces = hist[0x7b]+hist[0x7d]+hist[0x5b]+hist[0x5d]+hist[34]  # {} [] "
    zero = hist[0]
    high = sum(c for b,c in enumerate(hist) if b>=0x80)
    # unique byte count
    uniq = sum(1 for c in hist if c)
    # repeat structure: distinct 4-byte grams / count
    grams = len(set(s[i:i+4] for i in range(0,n-3,4)))
    # 16-bit LE small-delta fraction
    small = tot = 0
    for i in range(2, n-1, 2):
        pv = s[i-2] | (s[i-1]<<8); cv = s[i] | (s[i+1]<<8)
        d = cv-pv
        if d>32767: d-=65536
        if d<-32768: d+=65536
        if -2<=d<=2: small+=1
        tot+=1
    return dict(H=H, pr=printable/n, dg=digits/n, lt=letters/n, delim=comma/n,
                br=braces/n, z=zero/n, hi=high/n, uniq=uniq, gr=grams/max(1,(n-3)//4),
                d16=small/max(1,tot))

print(f"{'corpus':15}{'H':>6}{'print':>7}{'dig':>6}{'let':>6}{'delim':>7}{'brace':>7}{'zero':>6}{'hi':>6}{'uniq':>5}{'gram':>6}{'d16':>6}")
for name in CORPORA:
    with open(os.path.join(DATA,name),'rb') as f: s=f.read(4096)
    ft=features(s)
    print(f"{name:15}{ft['H']:>6.2f}{ft['pr']:>7.3f}{ft['dg']:>6.3f}{ft['lt']:>6.3f}"
          f"{ft['delim']:>7.3f}{ft['br']:>7.3f}{ft['z']:>6.3f}{ft['hi']:>6.3f}"
          f"{ft['uniq']:>5}{ft['gr']:>6.3f}{ft['d16']:>6.3f}")
