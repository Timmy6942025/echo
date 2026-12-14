CC ?= gcc
CFLAGS := -O3 -march=native -std=c11 -Wall -Wextra $(CFLAGS)
LDFLAGS ?= -lm

# All objects are built from the local copies in experiments/.
all: echo_exp

echo_exp: echo_exp.o cli.o proto.o session.o
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS)

echo_exp.o: echo.c echo.h tables.h
	$(CC) $(CFLAGS) -c -o $@ echo.c

proto.o: proto.c proto.h echo.h
	$(CC) $(CFLAGS) -c -o $@ proto.c

session.o: session.c session.h proto.h echo.h
	$(CC) $(CFLAGS) -c -o $@ session.c

cli.o: cli.c echo.h proto.h session.h
	$(CC) $(CFLAGS) -c -o $@ cli.c

clean:
	rm -f echo_exp *.o
