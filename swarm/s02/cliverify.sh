#!/bin/sh
cd /home/timmy/echo/swarm/s02
for f in telemetry.txt tele2.txt binary.bin; do
    ./echo_opt enc /home/timmy/echo/$f /tmp/opencode/s02_opt_$f.echo byte
    ./echo_opt dec /tmp/opencode/s02_opt_$f.echo /tmp/opencode/s02_opt_$f.out
    if cmp -s /home/timmy/echo/$f /tmp/opencode/s02_opt_$f.out; then
        echo "CLI RT OK $f size=$(stat -c %s /tmp/opencode/s02_opt_$f.echo)"
    else
        echo "CLI RT FAIL $f"
    fi
done
echo CLIVERIFY_DONE
