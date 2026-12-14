#!/usr/bin/env python3
"""Stop only this directory's audit process and relaunch with more workers."""
import os
import signal
import subprocess
import time
from pathlib import Path

me = Path("/home/timmy/echo/swarm/s47")
for p in Path("/proc").iterdir():
    if not p.name.isdigit() or int(p.name) == os.getpid():
        continue
    try:
        cwd = os.readlink(p / "cwd")
        cmd = (p / "cmdline").read_bytes().decode("utf-8", "replace")
    except (OSError, PermissionError):
        continue
    if cwd == str(me) and "audit.py" in cmd:
        print("stopping", p.name, cmd.replace("\x00", " "), flush=True)
        try:
            os.kill(int(p.name), signal.SIGTERM)
        except ProcessLookupError:
            pass

time.sleep(3)
log = open(me / "audit16.log", "w")
proc = subprocess.Popen(
    ["python3", "-u", "audit.py", "--jobs", "16", "--resume"],
    cwd=me, stdout=log, stderr=subprocess.STDOUT, start_new_session=True,
)
print("launched pid", proc.pid, flush=True)
