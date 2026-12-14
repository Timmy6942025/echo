CC ?= gcc
CFLAGS := -O3 -march=native -std=c11 -Wall -Wextra $(CFLAGS)
LDFLAGS ?= -lm
MODES := 0 1 2 3 4

all: echo_core $(foreach m,$(MODES),echo_v$(m))

echo_core: src/corebench.c src/proto.c src/proto.h src/echo.c src/echo.h src/tables.h
	$(CC) $(CFLAGS) -Isrc -o $@ src/corebench.c src/proto.c src/echo.c $(LDFLAGS)

echo_v%: src/bench.c src/proto_tiny.c src/proto.h src/echo.c src/echo.h src/tables.h
	$(CC) $(CFLAGS) -DTINY_MODE=$* -Isrc -o $@ src/bench.c src/proto_tiny.c src/echo.c $(LDFLAGS)

clean:
	rm -f echo_core echo_v* *.o

.PHONY: all clean
