CC ?= gcc
CFLAGS := -O3 -std=gnu11 -Wall -Wextra -Wno-unused-parameter -mtune=cortex-a72
FILES := telemetry.txt tele2.txt text.txt binary.bin
DATA := /home/timmy/echo
REPS ?= 30

all: bench_base bench_opt

# Baseline object/bench from pristine copy
base/fastlz.o: base/fastlz.c base/fastlz.h
	$(CC) $(CFLAGS) -c base/fastlz.c -o base/fastlz.o

bench_base: bench.c base/fastlz.o
	$(CC) $(CFLAGS) -Ibase bench.c base/fastlz.o -o bench_base

# Optimized object/bench from working copy
fastlz.o: fastlz.c fastlz.h
	$(CC) $(CFLAGS) -c fastlz.c -o fastlz.o

bench_opt: bench.c fastlz.o
	$(CC) $(CFLAGS) bench.c fastlz.o -o bench_opt

base-run: bench_base
	cd $(DATA) && OUTDIR=/home/timmy/echo/swarm/s06/B_OUT /home/timmy/echo/swarm/s06/bench_base -i $(REPS) -o base $(FILES) | tee /home/timmy/echo/swarm/s06/base-run.txt

opt-run: bench_opt
	cd $(DATA) && OUTDIR=/home/timmy/echo/swarm/s06/O_OUT /home/timmy/echo/swarm/s06/bench_opt -i $(REPS) -o opt $(FILES) | tee /home/timmy/echo/swarm/s06/opt-run.txt

compare:
	@mkdir -p B_OUT O_OUT
	@echo "=== size/byte comparison (base vs opt) ==="
	@for f in $(FILES); do \
	  b=B_OUT/base_$$f.enc; o=O_OUT/opt_$$f.enc; \
	  printf "%-14s base=%8s opt=%8s  " "$$f" "$$(stat -c%s $$b)" "$$(stat -c%s $$o)"; \
	  if cmp -s $$b $$o; then echo "BYTE-IDENTICAL"; else echo "DIFFER!!"; fi; \
	done

# FLZ_STATS build: prints parse/entropy timing split
base_stats: bench.c base/fastlz.c base/fastlz.h
	$(CC) $(CFLAGS) -DFLZ_STATS -Ibase bench.c base/fastlz.c -o bench_base_stats

opt_stats: bench.c fastlz.c fastlz.h
	$(CC) $(CFLAGS) -DFLZ_STATS bench.c fastlz.c -o bench_opt_stats

clean:
	rm -f *.o base/*.o bench_base bench_opt bench_base_stats bench_opt_stats \
	      base-run.txt opt-run.txt B_OUT/* O_OUT/*

.PHONY: all base-run opt-run compare clean

# Paired A/B harness: baseline renamed to base_* in its own TU
RENAME := -DFLZ_error=base_error -DFLZ_stats=base_stats -DFLZ_defaults=base_defaults \
          -DFLZ_compressBound=base_compressBound -DFLZ_compress=base_compress \
          -DFLZ_decompress=base_decompress

base_renamed.o: base/fastlz.c base/fastlz.h
	$(CC) $(CFLAGS) $(RENAME) -Ibase -c base/fastlz.c -o base_renamed.o

dual: dual.c fastlz.o base_renamed.o
	$(CC) $(CFLAGS) -Ibase dual.c fastlz.o base_renamed.o -o dual

dual-run: dual
	cd $(DATA) && /home/timmy/echo/swarm/s06/dual -i $(REPS) $(FILES) | tee /home/timmy/echo/swarm/s06/dual-run.txt
