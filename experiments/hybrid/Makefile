CC ?= gcc
CFLAGS ?= -O3 -march=native -std=c11 -Wall -Wextra
CORE := ../../echo.c ../../numeric.c

all: hybrid

hybrid: hybrid.c $(CORE) ../../echo.h ../../numeric.h
	$(CC) $(CFLAGS) -I../.. hybrid.c $(CORE) -lm -l:libzstd.so.1 -o $@

report:
	python3 make_report.py

run:
	python3 run_all.py

clean:
	rm -rf hybrid hybrid_asan hybrid_dbg ztest ztest.c __pycache__

.PHONY: all report run clean
