CC ?= gcc
CFLAGS := -O3 -march=native -funroll-loops -flto -std=c11 $(CFLAGS) -Wall -Wextra
LDFLAGS ?= -lm

all: echo

echo: echo.o cli.o proto.o session.o numeric.o fb.o fastlz.o plz.o
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS)

echo.o: echo.c echo.h tables.h
	$(CC) $(CFLAGS) -c -o $@ echo.c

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

cli.o: cli.c echo.h proto.h session.h
	$(CC) $(CFLAGS) -c -o $@ cli.c

tables:
	$(CC) -O2 -std=c11 -o /tmp/echo_dumptables tools/dumptables.c -lm
	/tmp/echo_dumptables > tables.h

codertest: codertest.c echo.c echo.h tables.h
	$(CC) $(CFLAGS) -o $@ codertest.c echo.c $(LDFLAGS)

prototest: prototest.c proto.c proto.h echo.c echo.h tables.h
	$(CC) $(CFLAGS) -o $@ prototest.c proto.c echo.c $(LDFLAGS)

sessiontest: sessiontest.c session.c session.h proto.c proto.h echo.c echo.h numeric.c numeric.h fb.c fb.h fastlz.c fastlz.h tables.h
	$(CC) $(CFLAGS) -o $@ sessiontest.c session.c proto.c echo.c numeric.c fb.c fastlz.c $(LDFLAGS)

socks_cli: socks_cli.c socks.c socks.h echo.c proto.c echo.h proto.h tables.h
	$(CC) $(CFLAGS) -o $@ socks_cli.c socks.c echo.c proto.c $(LDFLAGS)

test: echo codertest prototest sessiontest
	./codertest
	./prototest
	./sessiontest
	python3 test.py
	python3 numeric_test.py

socks-test: socks_cli
	python3 socks_test.py

stress: echo
	python3 stress.py
	python3 stream_fuzz.py

messages: echo
	python3 bench_messages.py

numeric: echo
	python3 bench_numeric.py

clean:
	rm -f echo codertest prototest sessiontest socks_cli *.o *.enc *.out

.PHONY: all clean test tables socks-test stress messages numeric
