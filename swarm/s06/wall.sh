#!/bin/bash
cd /home/timmy/echo/swarm/s06
cc -O3 -std=gnu11 -Wall -Wextra -mtune=cortex-a72 -Ibase dual_wall.c fastlz.o base_renamed.o -o dual_wall
cd /home/timmy/echo
/home/timmy/echo/swarm/s06/dual_wall -i 9 -b 4 telemetry.txt tele2.txt text.txt binary.bin
