#!/bin/bash
# build.sh <name> [extra cc flags...]
set -e
cd "$(dirname "$0")"
name=$1; shift
gcc -O3 -march=native -std=c11 -Wall -Wextra "$@" \
    -o "echo_$name" echo.c cli.c proto.c session.c numeric.c -lm
echo "built echo_$name"
