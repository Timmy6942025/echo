CC ?= gcc
# Fast GENERAL profile configuration.  All variants are compile-time only.
DEFINES := -DECHO_NO_APM2 -DECHO_WCLAMP=65536 \
           -DECHO_HIBITS=14 -DECHO_HIBITS_HI=10 -DECHO_MATCH_BITS=15
CFLAGS := -Ofast -march=native -std=c11 -Wall -Wextra $(DEFINES) $(CFLAGS)
LDFLAGS ?= -lm
OPTFLAGS := -flto -funroll-loops -fno-plt

all: echo_fast

echo_fast: echo_fast.o cli.o proto.o session.o numeric.o
	$(CC) $(CFLAGS) $(OPTFLAGS) -flto -o $@ $^ $(LDFLAGS)

echo_fast.o: echo.c echo.h tables.h
	$(CC) $(CFLAGS) $(OPTFLAGS) -c -o $@ echo.c

proto.o: proto.c proto.h echo.h
	$(CC) $(CFLAGS) $(OPTFLAGS) -c -o $@ proto.c

session.o: session.c session.h proto.h echo.h
	$(CC) $(CFLAGS) $(OPTFLAGS) -c -o $@ session.c

numeric.o: numeric.c numeric.h echo.h
	$(CC) $(CFLAGS) $(OPTFLAGS) -c -o $@ numeric.c

cli.o: cli.c echo.h proto.h session.h
	$(CC) $(CFLAGS) $(OPTFLAGS) -c -o $@ cli.c

maskbench: maskbench.c echo.c echo.h tables.h
	$(CC) $(CFLAGS) $(OPTFLAGS) -o $@ maskbench.c echo.c $(LDFLAGS)

microbench: microbench.c echo.c echo.h tables.h
	$(CC) $(CFLAGS) $(OPTFLAGS) -o $@ microbench.c echo.c $(LDFLAGS)

loadbench: loadbench.c
	$(CC) -O3 -march=native -std=c11 -o $@ $<

chunkbench: chunkbench.c echo.c echo.h tables.h
	$(CC) $(CFLAGS) $(OPTFLAGS) -o $@ chunkbench.c echo.c $(LDFLAGS)

proto_estimator: proto_estimator.c
	$(CC) -Ofast -o $@ $< -lm

clean:
	rm -f echo_fast maskbench microbench loadbench chunkbench proto_estimator *.o
