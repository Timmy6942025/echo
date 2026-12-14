#!/usr/bin/env python3
"""Re-run the size benchmarks on the CURRENT ./echo binary, with hash stamping."""
import hashlib
import os
import subprocess
import time

CORE = "/home/timmy/echo"
HERE = "/home/timmy/echo/swarm/s43"


def h(p):
    with open(p, "rb") as f:
        return hashlib.sha256(f.read()).hexdigest()


def run(script, outfile):
    with open(outfile, "w") as out:
        out.write("binary sha256 (start): " + h(CORE + "/echo") + "\n")
        out.write("SPEC.md sha256 (start): " + h(CORE + "/SPEC.md") + "\n")
        out.write("start epoch: " + str(int(time.time())) + "\n\n")
        out.flush()
        p = subprocess.run(["python3", "-u", script], cwd=CORE,
                           stdout=out, stderr=subprocess.STDOUT)
        out.write("\nreturncode: " + str(p.returncode) + "\n")
        out.write("binary sha256 (end): " + h(CORE + "/echo") + "\n")
        out.write("SPEC.md sha256 (end): " + h(CORE + "/SPEC.md") + "\n")
        out.write("end epoch: " + str(int(time.time())) + "\n")
    return p.returncode


run(HERE + "/bench_all_isolated.py", HERE + "/bench_all_current.out")
run(HERE + "/bench_numeric_isolated.py", HERE + "/bench_numeric_current.out")
