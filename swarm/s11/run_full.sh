#!/bin/bash
# Full audit run: wait for a low-load window, then benchmark and analyze.
# If the host never becomes quiet, fall back to FIFO-50 isolation applied to
# the whole driver (all measured children inherit the priority).
cd /home/timmy/echo/swarm/s11 || exit 1

echo "=== run_full START $(date) ==="
echo "load at start: $(cat /proc/loadavg)"

 waited=0
while [ "$waited" -lt 7200 ]; do
    load_int=$(cut -d' ' -f1 /proc/loadavg | cut -d. -f1)
    if [ "$load_int" -le 3 ]; then break; fi
    sleep 60
    waited=$((waited+60))
    if [ $((waited % 600)) -eq 0 ]; then
        echo "waiting for quiet window: waited=${waited}s load=$(cat /proc/loadavg)"
    fi
done

load_int=$(cut -d' ' -f1 /proc/loadavg | cut -d. -f1)
echo "launch condition at $(date): load=$(cat /proc/loadavg) waited=${waited}s"

if [ "$load_int" -le 3 ]; then
    echo "MODE=quiet"
    python3 harness.py
else
    echo "MODE=rt-fifo-50 (host still loaded)"
    ECHO_AUDIT_RT=1 sudo -n chrt -f 50 python3 harness.py
fi

sudo -n chown timmy:timmy raw_results.json RESULTS.md run_full.log 2>/dev/null || true
python3 analyze.py
echo "=== run_full DONE $(date) ==="
