CC := gcc
CFLAGS := -O3 -std=gnu11 -Wall -Wextra -Wno-unused-parameter -mtune=cortex-a72
DATA := /home/timmy/echo
CORPORA := telemetry.txt tele2.txt logs.txt json.txt csv.txt text.txt source.txt english.txt binary.bin random.bin
REPS ?= 15
BATCH ?= 3

RENAME := -DFLZ_error=base_error -DFLZ_stats=base_stats -DFLZ_defaults=base_defaults \
          -DFLZ_compressBound=base_compressBound -DFLZ_compress=base_compress \
          -DFLZ_decompress=base_decompress

all: dual bench_base bench_opt

base_renamed.o: fastlz_base.c fastlz.h
	$(CC) $(CFLAGS) $(RENAME) -c fastlz_base.c -o base_renamed.o

fastlz.o: fastlz.c fastlz.h
	$(CC) $(CFLAGS) -c fastlz.c -o fastlz.o

dual: dual.c fastlz.o base_renamed.o
	$(CC) $(CFLAGS) dual.c fastlz.o base_renamed.o -o dual

dual_small: dual_small.c fastlz.o base_renamed.o
	$(CC) $(CFLAGS) dual_small.c fastlz.o base_renamed.o -o dual_small

bench_base: bench_lz.c fastlz_base.c fastlz.h
	$(CC) $(CFLAGS) bench_lz.c fastlz_base.c -o bench_base

bench_opt: bench_lz.c fastlz.c fastlz.h
	$(CC) $(CFLAGS) bench_lz.c fastlz.c -o bench_opt

run-lz: dual
	cd $(DATA) && $(CURDIR)/dual -i $(REPS) -b $(BATCH) -p lz $(CORPORA) | tee $(CURDIR)/run-lz.txt

run-default: dual
	cd $(DATA) && $(CURDIR)/dual -i $(REPS) -b $(BATCH) -p default $(CORPORA) | tee $(CURDIR)/run-default.txt

freqdump: freqdump.c fastlz_base.c fastlz.h
	$(CC) $(CFLAGS) freqdump.c -o freqdump

tables: freqdump
	cd $(DATA) && $(CURDIR)/freqdump $(CORPORA) > $(CURDIR)/fixed_tables.txt

clean:
	rm -f *.o dual bench_base bench_opt freqdump run-*.txt

.PHONY: all run-lz run-default tables clean
