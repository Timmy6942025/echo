CC ?= gcc
CFLAGS := -O3 -std=gnu11 -Wall -Wextra -Wno-unused-parameter -mtune=cortex-a72
BENCH ?= /home/timmy/echo

all: bench fastlz_cli bench_zstd fuzz grid

fastlz.o: fastlz.c fastlz.h
	$(CC) $(CFLAGS) -c fastlz.c -o fastlz.o

bench: bench.c fastlz.o
	$(CC) $(CFLAGS) bench.c fastlz.o -o bench

fastlz_cli: cli.c fastlz.o
	$(CC) $(CFLAGS) cli.c fastlz.o -o fastlz_cli

fuzz: fuzz.c fastlz.o
	$(CC) $(CFLAGS) fuzz.c fastlz.o -o fuzz

grid: grid.c fastlz.o
	$(CC) $(CFLAGS) grid.c fastlz.o -o grid

bench_zstd: bench_zstd.c
	$(CC) -O3 bench_zstd.c /usr/lib/aarch64-linux-gnu/libzstd.so.1 -o bench_zstd

clean:
	rm -f fastlz.o bench fastlz_cli bench_zstd fuzz grid *.flz

.PHONY: all clean
