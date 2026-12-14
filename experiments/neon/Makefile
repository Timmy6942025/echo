CC ?= gcc
CFLAGS := -O3 -march=native -std=c11 -Wall -Wextra $(CFLAGS)
LDFLAGS ?= -lm

BINS := bench_core bench_components bench_neon bench_rc4 bench_bytesym bench_byterc \
        bench_rans microbench_ref loadbench_ref

.PHONY: all bench clean
all: $(BINS)

bench_core: bench_core.c echo.c echo.h tables.h
	$(CC) $(CFLAGS) -o $@ bench_core.c echo.c $(LDFLAGS)
bench_components: bench_components.c echo.c echo.h tables.h
	$(CC) $(CFLAGS) -o $@ bench_components.c echo.c $(LDFLAGS)
bench_neon: bench_neon.c echo.c echo.h tables.h
	$(CC) $(CFLAGS) -o $@ bench_neon.c echo.c $(LDFLAGS)
bench_rc4: bench_rc4.c echo.c echo.h tables.h
	$(CC) $(CFLAGS) -o $@ bench_rc4.c echo.c $(LDFLAGS)
bench_bytesym: bench_bytesym.c echo.c echo.h tables.h
	$(CC) $(CFLAGS) -o $@ bench_bytesym.c echo.c $(LDFLAGS)
bench_byterc: bench_byterc.c echo.c echo.h tables.h
	$(CC) $(CFLAGS) -o $@ bench_byterc.c echo.c $(LDFLAGS)
bench_rans: bench_rans.c echo.c echo.h tables.h
	$(CC) $(CFLAGS) -o $@ bench_rans.c echo.c $(LDFLAGS)
microbench_ref: microbench_ref.c echo.c echo.h tables.h
	$(CC) $(CFLAGS) -o $@ microbench_ref.c echo.c $(LDFLAGS)
loadbench_ref: loadbench_ref.c
	$(CC) $(CFLAGS) -o $@ $<

clean:
	rm -f $(BINS)
