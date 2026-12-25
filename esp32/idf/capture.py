#!/usr/bin/env python3
"""Capture the Echo ESP32-S3 benchmark console output from the USB-Serial/JTAG port.

Usage:
    python capture.py --port /dev/ttyACM0 --out results/console.log

The board re-enumerates on reset, so the script reopens the port on errors and
stops when the firmware prints ECHO_DONE (or on timeout).
"""
import argparse
import sys
import time

import serial


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--port", default="/dev/ttyACM0")
    ap.add_argument("--baud", type=int, default=115200)
    ap.add_argument("--out", default="console.log")
    ap.add_argument("--timeout", type=float, default=1800.0)
    ap.add_argument("--marker", default="ECHO_DONE")
    args = ap.parse_args()

    deadline = time.time() + args.timeout
    marker = args.marker.encode()
    buf = b""
    ser = None
    with open(args.out, "wb") as out:
        while time.time() < deadline:
            if ser is None:
                try:
                    ser = serial.Serial(args.port, args.baud, timeout=0.5)
                except Exception:
                    time.sleep(0.2)
                    continue
            try:
                data = ser.read(4096)
            except Exception:
                try:
                    ser.close()
                except Exception:
                    pass
                ser = None
                time.sleep(0.2)
                continue
            if data:
                out.write(data)
                out.flush()
                sys.stdout.buffer.write(data)
                sys.stdout.buffer.flush()
                buf += data
                if marker in buf:
                    break
        if ser is not None:
            ser.close()
    return 0 if marker in buf else 1


if __name__ == "__main__":
    sys.exit(main())
