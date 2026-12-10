#!/bin/bash
# Wait for the encode matrix, then run all cross-build/sanitizer checks.
set -u
D=/home/timmy/echo/research/portability
cd "$D" || exit 1
while ! grep -q 'ENCODE MATRIX DONE' logs/encode-progress.log 2>/dev/null; do sleep 5; done
python3 compare.py > logs/compare-run.log 2>&1
echo "compare done $(date)" >> logs/phase2-progress.log
./crossdecode.sh >> logs/phase2-progress.log 2>&1
echo "crossdecode done $(date)" >> logs/phase2-progress.log
chmod +x framing.sh
./framing.sh >> logs/phase2-progress.log 2>&1
echo "framing done $(date)" >> logs/phase2-progress.log
./sanitize.sh >> logs/phase2-progress.log 2>&1
echo "sanitize done $(date)" >> logs/phase2-progress.log
