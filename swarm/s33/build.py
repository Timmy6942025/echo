#!/usr/bin/env python3
"""Build the Echo CLI in this directory with an explicit CFLAGS string.

Never touches the core sources in /home/timmy/echo; this directory is a
snapshot copy. Usage: python3 build.py <name> <CFLAGS...>
"""
import concurrent.futures
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
SRCS = ["echo.c", "cli.c", "proto.c", "session.c", "numeric.c",
        "fb.c", "fastlz.c", "plz.c"]
FB_DEFS = ["-DORDER=3", "-DHASHBITS=12", "-DSEED=2", "-DMAXTOT=8192",
           "-DRECIP=1", "-DSCANV=1", "-DLAST=1", "-DCFG_ID=44"]


def build(name, flags, generate=None, use=None):
    bdir = os.path.join(HERE, "build", name)
    os.makedirs(bdir, exist_ok=True)
    def compile_one(src):
        obj = os.path.join(bdir, src[:-2] + ".o")
        cmd = ["gcc"] + list(flags)
        if src == "fb.c":
            cmd += FB_DEFS
        if generate:
            cmd += ["-fprofile-generate=" + generate]
        if use:
            cmd += ["-fprofile-use=" + use, "-fprofile-correction"]
        cmd += ["-c", os.path.join(HERE, src), "-o", obj]
        subprocess.run(cmd, check=True, stdout=subprocess.DEVNULL,
                       stderr=subprocess.PIPE)
        return obj

    with concurrent.futures.ThreadPoolExecutor(max_workers=8) as pool:
        objs = list(pool.map(compile_one, SRCS))
    exe = os.path.join(bdir, "echo")
    cmd = ["gcc"] + list(flags) + objs + ["-o", exe, "-lm"]
    if generate:
        cmd += ["-fprofile-generate=" + generate]
    if use:
        cmd += ["-fprofile-use=" + use, "-fprofile-correction"]
    subprocess.run(cmd, check=True, stdout=subprocess.DEVNULL,
                   stderr=subprocess.PIPE)
    return exe


if __name__ == "__main__":
    name = sys.argv[1]
    exe = build(name, sys.argv[2:])
    print(exe)
