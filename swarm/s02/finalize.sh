#!/bin/sh
# Finalize artifacts and verify end-to-end through the integrated CLI.
set -x
cd /home/timmy/echo/swarm/s02
cp fb_hot8allpf.c fb_opt.c
diff -u fb_base.c fb_opt.c > fb.patch || true

BASE="-O3 -march=native -funroll-loops -flto -std=c11 -D_POSIX_C_SOURCE=200809L -Wall -Wextra"
DEF="-DORDER=3 -DHASHBITS=12 -DSEED=2 -DMAXTOT=8192 -DRECIP=1 -DSCANV=1 -DLAST=1 -DCFG_ID=44"
gcc $BASE $DEF -c fb_opt.c -o fb_opt.o
gcc $BASE -o echo_opt /home/timmy/echo/cli.c /home/timmy/echo/echo.c \
    /home/timmy/echo/proto.c /home/timmy/echo/session.c /home/timmy/echo/numeric.c \
    fb_opt.o /home/timmy/echo/fastlz.c /home/timmy/echo/plz.c -lm

for f in telemetry.txt tele2.txt binary.bin; do
    ./echo_opt enc /home/timmy/echo/$f /tmp/opencode/s02_opt_$f.echo byte
    ./echo_opt dec /tmp/opencode/s02_opt_$f.echo /tmp/opencode/s02_opt_$f.out
    if cmp -s /home/timmy/echo/$f /tmp/opencode/s02_opt_$f.out; then
        echo "CLI RT OK $f size=$(stat -c %s /tmp/opencode/s02_opt_$f.echo)"
    else
        echo "CLI RT FAIL $f"
    fi
done
echo FINALIZE_DONE
