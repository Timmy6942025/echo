CC     ?= gcc
CFLAGS := -O3 -std=gnu11 -Wall -Wextra -Wno-unused-parameter -mtune=cortex-a72
DATA   := /home/timmy/echo
FILES  := telemetry.txt tele2.txt logs.txt json.txt csv.txt text.txt source.txt english.txt binary.bin random.bin
HERE   := /home/timmy/echo/swarm/s13

all: bench_base bench_opt

base/fastlz.o: base/fastlz.c base/fastlz.h
	$(CC) $(CFLAGS) -Ibase -c base/fastlz.c -o base/fastlz.o

bench_base: bench.c base/fastlz.o
	$(CC) $(CFLAGS) -Ibase bench.c base/fastlz.o -o bench_base

fastlz.o: fastlz.c fastlz.h
	$(CC) $(CFLAGS) -c fastlz.c -o fastlz.o

bench_opt: bench.c fastlz.o
	$(CC) $(CFLAGS) bench.c fastlz.o -o bench_opt

base-run: bench_base
	mkdir -p $(HERE)/B_OUT
	cd $(DATA) && OUTDIR=$(HERE)/B_OUT $(HERE)/bench_base base $(HERE)/B_OUT $(FILES) | tee $(HERE)/base-run.txt

opt-run: bench_opt
	mkdir -p $(HERE)/O_OUT
	cd $(DATA) && OUTDIR=$(HERE)/O_OUT $(HERE)/bench_opt opt $(HERE)/O_OUT $(FILES) | tee $(HERE)/opt-run.txt

stats-base: bench.c base/fastlz.c base/fastlz.h
	$(CC) $(CFLAGS) -DFLZ_STATS -Ibase bench.c base/fastlz.c -o stats_base

stats-opt: bench.c fastlz.c fastlz.h
	$(CC) $(CFLAGS) -DFLZ_STATS bench.c fastlz.c -o stats_opt

compare:
	@echo "=== size/byte comparison (base vs opt) ==="
	@for f in $(FILES); do \
	  b=$(HERE)/B_OUT/base_$$f.enc; o=$(HERE)/O_OUT/opt_$$f.enc; \
	  printf "%-16s base=%8s opt=%8s  " "$$f" "$$(stat -c%s $$b)" "$$(stat -c%s $$o)"; \
	  if cmp -s $$b $$o; then echo "BYTE-IDENTICAL"; else echo "DIFFER"; fi; \
	done

clean:
	rm -f *.o base/*.o bench_base bench_opt stats_base stats_opt \
	      base-run.txt opt-run.txt B_OUT/* O_OUT/*

.PHONY: all base-run opt-run compare clean
