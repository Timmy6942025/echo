#!/usr/bin/env python3
"""Run exactly one pinned command and report its wall time and peak RSS.

This process is spawned fresh for every measured run so that os.wait4's
ru_maxrss (a cumulative high-water mark for all previously reaped children of
a process) can never be contaminated by earlier codec runs.

Usage: python3 runner.py <pin> <errfile> <resultfile> <command...>
"""
import json
import os
import subprocess
import sys
import time

pin, errfile, resultfile, *cmd = sys.argv[1:]
with open(errfile, "wb") as ef:
    t0 = time.perf_counter()
    p = subprocess.Popen(["taskset", "-c", pin, *cmd],
                         stdout=subprocess.DEVNULL, stderr=ef)
    _pid, status, ru = os.wait4(p.pid, 0)
    wall = time.perf_counter() - t0
    rc = os.waitstatus_to_exitcode(status)
    p.returncode = rc
with open(resultfile, "w") as f:
    json.dump({"wall": wall, "rss": int(ru.ru_maxrss), "rc": rc}, f)
