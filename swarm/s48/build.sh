#!/bin/sh
# Incremental build of the Agent 48 measurement drivers. Safe to re-run after
# interruption: each object/binary is produced only if absent. Core is read-only.
D=/home/timmy/echo/swarm/s48
S=$D/src
B=$D/bin
mkdir -p "$B"
CFLAGS="-O3 -march=native -funroll-loops -flto -std=c11 -Wall -Wextra"
LIBS="-lm -lpthread"

obj() { # obj source output extra-defs...
  src=$1; out=$2; shift 2
  if [ ! -f "$B/$out" ]; then
    cc $CFLAGS "$@" -c "$S/$src" -o "$B/$out" || exit 1
  fi
}
obj echo.c echo.o
obj proto.c proto.o
obj session.c session.o
obj numeric.c numeric.o
obj fastlz.c fastlz.o
obj plz.c plz.o
if [ ! -f "$B/b48.o" ]; then
  cc $CFLAGS -I"$S" -c "$D/b48.c" -o "$B/b48.o" || exit 1
fi

fbdefs() {
  case "$1" in
    fb44)   echo "-DORDER=3 -DHASHBITS=12 -DSEED=2 -DMAXTOT=8192 -DRECIP=1 -DSCANV=1 -DLAST=1 -DCFG_ID=44";;
    fb_o2)  echo "-DORDER=2 -DHASHBITS=12 -DSEED=2 -DMAXTOT=8192 -DRECIP=1 -DSCANV=1 -DLAST=1 -DCFG_ID=60";;
    fb_o4)  echo "-DORDER=4 -DHASHBITS=13 -DSEED=2 -DMAXTOT=8192 -DRECIP=1 -DSCANV=1 -DLAST=1 -DCFG_ID=61";;
    fb_o5)  echo "-DORDER=5 -DHASHBITS=11 -DSEED=2 -DMAXTOT=8192 -DRECIP=1 -DSCANV=1 -DLAST=1 -DCFG_ID=62";;
    fb_noRec) echo "-DORDER=3 -DHASHBITS=12 -DSEED=2 -DMAXTOT=8192 -DRECIP=0 -DSCANV=1 -DLAST=1 -DCFG_ID=63";;
    fb_noScn) echo "-DORDER=3 -DHASHBITS=12 -DSEED=2 -DMAXTOT=8192 -DRECIP=1 -DSCANV=0 -DLAST=1 -DCFG_ID=64";;
    fb_small) echo "-DORDER=3 -DHASHBITS=10 -DSEED=2 -DMAXTOT=2048 -DRECIP=0 -DSCANV=0 -DLAST=1 -DCFG_ID=65";;
  esac
}
for v in fb44 fb_o2 fb_o4 fb_o5 fb_noRec fb_noScn fb_small; do
  if [ ! -f "$B/fb_$v.o" ]; then
    cc $CFLAGS $(fbdefs "$v") -c "$S/fb.c" -o "$B/fb_$v.o" || exit 1
  fi
done
link() {
  name=$1; fbobj=$2
  if [ ! -x "$B/$name" ]; then
    cc $CFLAGS -o "$B/$name" "$B/b48.o" "$B/echo.o" "$B/proto.o" \
       "$B/session.o" "$B/numeric.o" "$B/fastlz.o" "$B/plz.o" \
       "$B/$fbobj" $LIBS || exit 1
  fi
}
link b48 fb_fb44.o
for v in fb_o2 fb_o4 fb_o5 fb_noRec fb_noScn fb_small; do link "b48_$v" "fb_$v.o"; done
echo "built:"; ls -1 "$B"/b48*
