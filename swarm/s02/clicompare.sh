#!/bin/sh
cd /home/timmy/echo/swarm/s02
echo "=== BASELINE CLI (/home/timmy/echo/echo) ==="
for i in 1 2 3; do
    (cd /home/timmy/echo && ./echo enc telemetry.txt /tmp/opencode/s02_cb_$i.echo byte) 2>&1
done
echo "=== OPTIMIZED CLI (s02/echo_opt) ==="
for i in 1 2 3; do
    ./echo_opt enc /home/timmy/echo/telemetry.txt /tmp/opencode/s02_co_$i.echo byte 2>&1
done
echo CLICOMPARE_DONE
