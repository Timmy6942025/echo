CC ?= gcc
CFLAGS := -O3 -march=native -std=c11 -Wall -Wextra $(CFLAGS)
LDFLAGS ?= -lm

# The baseline tool links the pristine copies of the core codec sources.
BASE_SRC := src/echo.c src/proto.c src/session.c src/numeric.c \
            src/loss_tool.c

IMP_SRC := src_imp/echo.c src_imp/proto.c src_imp/session.c src_imp/numeric.c \
           src_imp/loss_tool.c

all: loss_tool loss_tool_imp

loss_tool: $(BASE_SRC) src/echo.h src/proto.h src/session.h src/numeric.h src/tables.h
	$(CC) $(CFLAGS) -o $@ $(BASE_SRC) $(LDFLAGS)

# Improved copy: in-place model reset, duplicate detection, one-slot reorder.
loss_tool_imp: $(IMP_SRC) src_imp/echo.h src_imp/proto.h src_imp/session.h src_imp/numeric.h src_imp/tables.h
	$(CC) $(CFLAGS) -DIMPROVED -Isrc_imp -o $@ $(IMP_SRC) $(LDFLAGS)

clean:
	rm -f loss_tool loss_tool_imp *.o

.PHONY: all clean
