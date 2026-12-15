#!/usr/bin/env python3
"""Run a command while sampling SoC temperature, CPU frequency and the
firmware throttle flags, then print a summary.

    python3 bench/bench_monitor.py ./echo enc corpora/enwik/enwik8 /tmp/e.echo auto

Exits with the command's exit status.  On a Raspberry Pi this catches
thermal throttling, frequency capping and under-voltage, which otherwise
turn a benchmark number into a lie.  On other hosts it samples whatever
of /sys/class/thermal and the cpufreq drivers exists and says so.
"""
import glob
import os
import subprocess
import sys
import time

TEMP = "/sys/class/thermal/thermal_zone0/temp"
FREQ = "/sys/devices/system/cpu/cpu*/cpufreq/scaling_cur_freq"

THROTTLE_BITS = [
    (0, "under-voltage now"), (1, "arm frequency capped now"),
    (2, "currently throttled"), (3, "soft temperature limit now"),
    (16, "under-voltage occurred"), (17, "arm frequency capped occurred"),
    (18, "throttled occurred"), (19, "soft temperature limit occurred"),
]


def read_temp():
    try:
        with open(TEMP) as f:
            return int(f.read().strip()) / 1000.0
    except OSError:
        return None


def read_freq():
    out = []
    for path in sorted(glob.glob(FREQ)):
        try:
            with open(path) as f:
                out.append(int(f.read().strip()) / 1000.0)
        except OSError:
            pass
    return out


def read_throttled():
    try:
        txt = subprocess.run(["vcgencmd", "get_throttled"],
                             capture_output=True, text=True, timeout=5).stdout
        return int(txt.strip().split("=")[1], 16)
    except Exception:
        return None


def main(argv):
    if len(argv) < 2:
        print(__doc__, file=sys.stderr)
        return 2
    temps, freqs, throttle_seen = [], [], 0
    p = subprocess.Popen(argv[1:])
    while p.poll() is None:
        t = read_temp()
        if t is not None:
            temps.append(t)
        f = read_freq()
        if f:
            freqs.append(f)
        th = read_throttled()
        if th:
            throttle_seen |= th
        time.sleep(2)
    print("\nmonitor: command exit %d" % p.returncode, file=sys.stderr)
    if temps:
        print("monitor: SoC temperature %.1f..%.1f C" %
              (min(temps), max(temps)), file=sys.stderr)
    else:
        print("monitor: no temperature sensor", file=sys.stderr)
    if freqs:
        flat = [x for row in freqs for x in row]
        print("monitor: CPU frequency %.0f..%.0f MHz"
              % (min(flat), max(flat)), file=sys.stderr)
    else:
        print("monitor: no cpufreq data", file=sys.stderr)
    if throttle_seen:
        for bit, name in THROTTLE_BITS:
            if throttle_seen & (1 << bit):
                print("monitor: THROTTLE FLAG: %s" % name, file=sys.stderr)
    else:
        print("monitor: no throttle flags", file=sys.stderr)
    return p.returncode


if __name__ == "__main__":
    sys.exit(main(sys.argv))
