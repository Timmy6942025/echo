# s35 — chunked streaming mode for the Echo `byte` and `lz` coders.
# Uses the same compile flags as the core Makefile so the byte coder's output
# is bit-identical to the reference fb.o.
CC ?= gcc
CFLAGS := -O3 -march=native -funroll-loops -flto -std=c11 -D_DEFAULT_SOURCE -Wall -Wextra -pthread
# Exact core fb.o configuration (core Makefile line 23).
FBFLAGS := -DORDER=3 -DHASHBITS=12 -DSEED=2 -DMAXTOT=8192 -DRECIP=1 -DSCANV=1 -DLAST=1 -DCFG_ID=44

all: chunkbench

fb_stream.o: fb_stream.c fb.h fb_stream.h
	$(CC) $(CFLAGS) $(FBFLAGS) -c -o $@ fb_stream.c
fastlz.o: fastlz.c fastlz.h
	$(CC) $(CFLAGS) -c -o $@ fastlz.c
chunk.o: chunk.c chunk.h fb_stream.h fastlz.h
	$(CC) $(CFLAGS) -c -o $@ chunk.c
chunkbench.o: chunkbench.c chunk.h fb_stream.h fastlz.h
	$(CC) $(CFLAGS) -c -o $@ chunkbench.c
chunkbench: chunkbench.o chunk.o fb_stream.o fastlz.o
	$(CC) $(CFLAGS) -o $@ $^ -lm

data/4mb.bin: gen4mb.py
	mkdir -p data
	python3 gen4mb.py

run: chunkbench data/4mb.bin
	./chunkbench run data/4mb.bin 2>&1 | tee measurements.log

equiv: chunkbench data/4mb.bin
	./chunkbench equiv data/4mb.bin

clean:
	rm -f *.o chunkbench measurements.log

.PHONY: all run equiv clean
