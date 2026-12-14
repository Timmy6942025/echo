CC ?= gcc
CORE ?= /home/timmy/echo
# Match the core fb.o build flags exactly so the baseline is apples-to-apples.
FBFLAGS := -DORDER=3 -DHASHBITS=12 -DSEED=2 -DMAXTOT=8192 -DRECIP=1 -DSCANV=1 -DLAST=1 -DCFG_ID=44
CFLAGS := -O3 -march=native -funroll-loops -flto -std=c11 -Wall -Wextra -pthread $(FBFLAGS)

all: bench

fb_single.o: $(CORE)/fb.c $(CORE)/fb.h
	$(CC) $(CFLAGS) -I$(CORE) -c -o $@ $<

fb_tls.o: fb_tls.c fb_tls.h $(CORE)/fb.h
	$(CC) $(CFLAGS) -I$(CORE) -I. -c -o $@ fb_tls.c

fb_par.o: fb_par.c fb_par.h fb_tls.h
	$(CC) $(CFLAGS) -I. -c -o $@ fb_par.c

bench.o: bench.c fb_par.h $(CORE)/fb.h
	$(CC) $(CFLAGS) -I$(CORE) -I. -c -o $@ bench.c

bench: bench.o fb_par.o fb_tls.o fb_single.o
	$(CC) $(CFLAGS) -o $@ $^ -lm

run: bench
	cp $(CORE)/telemetry.txt $(CORE)/tele2.txt $(CORE)/text.txt $(CORE)/binary.bin .
	./bench

clean:
	rm -f *.o bench telemetry.txt tele2.txt text.txt binary.bin

.PHONY: all run clean
