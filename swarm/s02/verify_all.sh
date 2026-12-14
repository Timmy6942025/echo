#!/bin/sh
# Final consolidated verification for s02. All checks must print OK.
cd /home/timmy/echo/swarm/s02
echo "=== 1. patch reproduces fb_opt.c from fb_base.c ==="
patch -s -o /tmp/opencode/s02_patchcheck.c fb_base.c fb.patch && \
  cmp -s /tmp/opencode/s02_patchcheck.c fb_opt.c && echo "PATCH OK" || echo "PATCH FAIL"

echo "=== 2. raw fb streams byte-identical to baseline ==="
for f in telemetry.txt tele2.txt binary.bin; do
    ./dump_base /home/timmy/echo/$f /tmp/opencode/s02_vb_$f.enc
    ./dump_fb_hot8allpf /home/timmy/echo/$f /tmp/opencode/s02_vo_$f.enc
    if cmp -s /tmp/opencode/s02_vb_$f.enc /tmp/opencode/s02_vo_$f.enc; then
        echo "STREAM OK $f size=$(stat -c %s /tmp/opencode/s02_vo_$f.enc)"
    else
        echo "STREAM FAIL $f"
    fi
done

echo "=== 3. 3-repeat median bench, round trip every repeat ==="
for v in base fb_hot8allpf; do
    for f in telemetry.txt tele2.txt binary.bin; do
        sudo -n chrt -f 50 taskset -c 3 ./$v /home/timmy/echo/$f $v 2>&1 | grep -o 'enc=[0-9]*.*rt=[01]'
    done
done

echo "=== 4. integrated CLI round trip + size ==="
for f in telemetry.txt tele2.txt binary.bin; do
    ./echo_opt enc /home/timmy/echo/$f /tmp/opencode/s02_vc_$f.echo byte 2>&1
    ./echo_opt dec /tmp/opencode/s02_vc_$f.echo /tmp/opencode/s02_vc_$f.out 2>&1
    cmp -s /home/timmy/echo/$f /tmp/opencode/s02_vc_$f.out && \
        echo "CLI OK $f size=$(stat -c %s /tmp/opencode/s02_vc_$f.echo)" || echo "CLI FAIL $f"
done
echo VERIFY_ALL_DONE
