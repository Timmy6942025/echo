CC ?= gcc
CFLAGS := -O3 -march=native -funroll-loops -flto -std=c11 $(CFLAGS) -Wall -Wextra
LDFLAGS ?= -lm

COMMON = echo.o proto.o session.o numeric.o fb.o fastlz.o plz.o

all: echo_base echo_opt echo_mmap

echo_base: cli_base.o $(COMMON)
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS)

echo_opt: cli.o $(COMMON)
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS)

echo_mmap: cli_mmap.o $(COMMON)
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS)

cli_mmap.o: cli_mmap.c echo.h proto.h session.h
	$(CC) $(CFLAGS) -c -o $@ cli_mmap.c

echo.o: echo.c echo.h tables.h
	$(CC) $(CFLAGS) -c -o $@ echo.c

cli_base.o: cli_base.c echo.h proto.h session.h
	$(CC) $(CFLAGS) -c -o $@ cli_base.c

cli.o: cli.c echo.h proto.h session.h
	$(CC) $(CFLAGS) -c -o $@ cli.c

proto.o: proto.c proto.h echo.h
	$(CC) $(CFLAGS) -c -o $@ proto.c

session.o: session.c session.h proto.h echo.h numeric.h
	$(CC) $(CFLAGS) -c -o $@ session.c

numeric.o: numeric.c numeric.h echo.h
	$(CC) $(CFLAGS) -c -o $@ numeric.c

fb.o: fb.c fb.h
	$(CC) $(CFLAGS) -DORDER=3 -DHASHBITS=12 -DSEED=2 -DMAXTOT=8192 -DRECIP=1 -DSCANV=1 -DLAST=1 -DCFG_ID=44 -c -o $@ fb.c

fastlz.o: fastlz.c fastlz.h
	$(CC) $(CFLAGS) -c -o $@ fastlz.c

plz.o: plz.c plz.h fastlz.h
	$(CC) $(CFLAGS) -c -o $@ plz.c

clean:
	rm -f echo_base echo_opt *.o *.enc

.PHONY: all clean
