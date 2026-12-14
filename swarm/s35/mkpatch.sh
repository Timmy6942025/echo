#!/bin/sh
# Produce a reviewable unified diff of everything s35 added.
# Core files are untouched; fb_stream.c is a verbatim copy of core fb.c with
# the streaming API appended, so the first hunk shows exactly the delta.
cd "$(dirname "$0")" || exit 1
{
  echo '# s35 patch: chunked streaming mode for the byte and lz coders.'
  echo '# Apply in a checkout of echo/ with `patch -p1 < patch.diff`.'
  echo '# No core file is modified; all paths are new.'
  echo
  diff -u --label a/fb.c --label b/fb_stream.c /home/timmy/echo/fb.c fb_stream.c
  for f in fb.h fb_stream.h chunk.h chunk.c chunkbench.c gen4mb.py Makefile; do
    echo
    diff -u --label /dev/null --label "b/$f" /dev/null "$f"
  done
} > patch.diff
wc -l patch.diff
