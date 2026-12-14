CC ?= gcc
CFLAGS := -O3 -std=gnu11 -Wall -Wextra -Wno-unused-parameter -mtune=cortex-a72

all: bench

fastlz.o: fastlz.c fastlz.h
	$(CC) $(CFLAGS) -c fastlz.c -o fastlz.o

bench: bench.c fastlz.o
	$(CC) $(CFLAGS) bench.c fastlz.o -o bench

clean:
	rm -f fastlz.o bench

.PHONY: all clean
