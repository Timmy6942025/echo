#!/bin/bash
# Full audit run under RT FIFO isolation: the driver and all measured children
# inherit the priority, so co-tenant processes cannot pre-empt a measurement.
cd /home/timmy/echo/swarm/s11 || exit 1
echo "=== run_rt START $(date) load=$(cat /proc/loadavg) ==="
ECHO_AUDIT_RT=1 python3 harness.py
rc=$?
sudo -n chown timmy:timmy raw_results.json RESULTS.md run_rt.log 2>/dev/null || true
if [ "$rc" -eq 0 ]; then python3 analyze.py; fi
echo "=== run_rt DONE $(date) rc=$rc ==="
exit $rc
