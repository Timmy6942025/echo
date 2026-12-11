CC ?= gcc
PGOFLAGS ?= $(shell ls *.gcda >/dev/null 2>&1 && echo "-fprofile-use -fprofile-correction")
CFLAGS := -O3 -mcpu=native -funroll-loops -flto -std=c11 $(PGOFLAGS) -Wall -Wextra
LDFLAGS ?= -s

all: echo echo_text

echo: echo.o cli.o proto.o session.o numeric.o fb.o fb5.o fastlz.o plz.o pecho.o echotxt.o echosmall.o fastlzh.o adlit.o turbo.o pturbo.o fblocal.o ranku.o zfast.o
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS) -lpthread
	-strip --strip-section-headers $@ 2>/dev/null

# Text-tuned build: smaller mixer, slower counter decay, shorter match scan.
echo_text: echo_text.o cli.o proto.o session.o numeric.o fb.o fb5.o fastlz.o plz.o pecho.o echotxt.o echosmall.o fastlzh.o adlit.o turbo.o pturbo.o fblocal.o ranku.o zfast.o
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS) -lpthread
	-strip --strip-section-headers $@ 2>/dev/null

echo_text.o: echo.c echo.h tables.h
	$(CC) $(CFLAGS) -DECHO_MIXCTX=512 -DECHO_MIX_LAYOUT=9 -DECHO_MIX_SHIFT=11 -DECHO_COUNT_LIMIT=1023 -DECHO_MATCH_MARGIN=3 -DECHO_MATCH_VMAX=32 -DECHO_APM_BLEND1=3 -DECHO_ET_IDX_TOP=1 -DECHO_HIBITS_HI=7 -DECHO_APM1_CTX=15 -DECHO_APM1_ROWS=4096 -DECHO_APM2_CTX=28 -DECHO_APM2_ROWS=1024 -DECHO_APM2_RATE=10 -DECHO_ECOUNT_LIMIT=29 -DECHO_DROP=2048 -c -o $@ echo.c

# Max predictor: mixer/APM tuning for binary and structured data.
echo.o: echo.c echo.h tables.h
	$(CC) $(CFLAGS) -DECHO_MIX_LAYOUT=58 -DECHO_DROP=96 -c -o $@ echo.c

proto.o: proto.c proto.h echo.h
	$(CC) $(CFLAGS) -c -o $@ proto.c

session.o: session.c session.h proto.h echo.h numeric.h
	$(CC) $(CFLAGS) -c -o $@ session.c

numeric.o: numeric.c numeric.h echo.h
	$(CC) $(CFLAGS) -c -o $@ numeric.c

fb.o: fb.c fb.h
	$(CC) $(CFLAGS) -DORDER=3 -DHASHBITS=12 -DSEED=2 -DMAXTOT=8192 -DRECIP=1 -DSCANV=1 -DLAST=1 -DCFG_ID=44 -c -o $@ fb.c

ranku.o: ranku.c ranku.h
	$(CC) $(CFLAGS) -c -o $@ ranku.c

fblocal.o: fb.c fb.h
	$(CC) $(CFLAGS) -DORDER=0 -DBLOCK=96 -DMAXTOT=640 -DINITCOUNT=1 -DCFG_ID=91 -Dfb_encode=fb_encode_local -Dfb_decode=fb_decode_local -Dfb_config_name=fb_config_name_local -c -o $@ fb.c

fb5.o: fb.c fb.h
	$(CC) $(CFLAGS) -DORDER=5 -DCTXCLASS=1 -DHASHBITS=14 -DSEED=2 -DMAXTOT=8192 -DRECIP=1 -DSCANV=1 -DLAST=1 -DCFG_ID=85 -Dfb_encode=fb_encode_o5 -Dfb_decode=fb_decode_o5 -Dfb_config_name=fb5_config_name -c -o $@ fb.c

fastlz.o: fastlz.c fastlz.h
	$(CC) $(CFLAGS) -c -o $@ fastlz.c

plz.o: plz.c plz.h fastlz.h
	$(CC) $(CFLAGS) -c -o $@ plz.c

turbo.o: turbo.c turbo.h
	$(CC) $(CFLAGS) -c -o $@ turbo.c

zfast.o: zfast.c zfast.h
	$(CC) $(CFLAGS) -c -o $@ zfast.c

pturbo.o: pturbo.c pturbo.h turbo.h
	$(CC) $(CFLAGS) -c -o $@ pturbo.c

pecho.o: pecho.c pecho.h echo.h
	$(CC) $(CFLAGS) -c -o $@ pecho.c

cli.o: cli.c echo.h proto.h session.h turbo.h pturbo.h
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
	python3 pturbo_test.py

socks-test: socks_cli
	python3 socks_test.py

tear-test:
	cd tear && bun test

stress: echo
	python3 stress.py
	python3 stream_fuzz.py

messages: echo
	python3 bench_messages.py

numeric: echo
	python3 bench_numeric.py

clean:
	rm -f echo echo_text codertest prototest sessiontest socks_cli *.o *.enc *.out

.PHONY: all clean test tables socks-test stress messages numeric tear-test

echosmall.o: echo.c echo.h tables.h sm_rename.h
	$(CC) $(CFLAGS) -include sm_rename.h -DSMALL_BUILD -DECHO_MIXCTX=512 -DECHO_MIX_LAYOUT=12 -DECHO_MIX_SHIFT=9 -DECHO_COUNT_LIMIT=255 -DECHO_MATCH_MARGIN=3 -DECHO_MATCH_VMAX=16 -DECHO_APM_BLEND1=3 -DECHO_ET_IDX_TOP=1 -DECHO_HIBITS=17 -DECHO_HIBITS_HI=7 -DECHO_APM1_CTX=15 -DECHO_APM1_ROWS=4096 -DECHO_APM2_CTX=28 -DECHO_APM2_ROWS=1024 -DECHO_APM2_RATE=9 -DECHO_ECOUNT_LIMIT=15 -DECHO_DROP=8192 -DECHO_MIX_PRIOR=196608 -DECHO_MIX_BIAS=8192 -DECHO_SMALL_FLAT=1 -c -o $@ echo.c

echotxt.o: echo.c echo.h tables.h txt_rename.h
	$(CC) $(CFLAGS) -include txt_rename.h -DTXT_BUILD -DECHO_MIXCTX=512 -DECHO_MIX_LAYOUT=9 -DECHO_MIX_SHIFT=11 -DECHO_COUNT_LIMIT=1023 -DECHO_MATCH_MARGIN=3 -DECHO_MATCH_VMAX=32 -DECHO_APM_BLEND1=3 -DECHO_ET_IDX_TOP=1 -DECHO_HIBITS_HI=7 -DECHO_APM1_CTX=15 -DECHO_APM1_ROWS=4096 -DECHO_APM2_CTX=28 -DECHO_APM2_ROWS=1024 -DECHO_APM2_RATE=10 -DECHO_ECOUNT_LIMIT=29 -DECHO_DROP=2048 -c -o $@ echo.c

# Optional profile-guided build: trains on representative corpora, then
# rebuilds with profile data. Yields ~25% faster LZ encode with identical
# output bytes. Usage: make pgo
.PHONY: pgo pgo-clean
pgo-clean:
	rm -f *.gcda *.gcno

pgo: pgo-clean
	$(MAKE) clean
	[ -f /tmp/text2m.bin ] || cat text.txt text.txt text.txt text.txt text.txt > /tmp/text2m.bin
	$(MAKE) PGOFLAGS="-fprofile-generate -fprofile-update=atomic"
	./echo enc text.txt /tmp/echo_pgo_train1.bin autofast >/dev/null 2>&1 || true
	./echo enc telemetry.txt /tmp/echo_pgo_train2.bin autofast >/dev/null 2>&1 || true
	./echo enc csv.txt /tmp/echo_pgo_train3.bin autofast >/dev/null 2>&1 || true
	./echo enc source.txt /tmp/echo_pgo_train4.bin max >/dev/null 2>&1 || true
	./echo enc /tmp/text2m.bin /tmp/echo_pgo_train5.bin autofast >/dev/null 2>&1 || true
	./echo enc text.txt /tmp/echo_pgo_turbo1.bin turbo >/dev/null 2>&1 || true
	./echo enc csv.txt /tmp/echo_pgo_turbo2.bin turbo >/dev/null 2>&1 || true
	./echo enc binary.bin /tmp/echo_pgo_turbo3.bin turbo >/dev/null 2>&1 || true
	./echo dec /tmp/echo_pgo_train1.bin /tmp/echo_pgo_train1.out >/dev/null 2>&1 || true
	./echo dec /tmp/echo_pgo_turbo1.bin /tmp/echo_pgo_turbo1.out >/dev/null 2>&1 || true
	./echo enc num_sine_noise.bin /tmp/echo_pgo_num1.bin auto >/dev/null 2>&1 || true
	./echo enc num_walk_pm2.bin /tmp/echo_pgo_num2.bin auto >/dev/null 2>&1 || true
	./echo enc num_staircase.bin /tmp/echo_pgo_num3.bin auto >/dev/null 2>&1 || true
	./echo enc num_walk_pm2.bin /tmp/echo_pgo_num4.bin varint >/dev/null 2>&1 || true
	./echo dec /tmp/echo_pgo_num1.bin /tmp/echo_pgo_num1.out >/dev/null 2>&1 || true
	./echo dec /tmp/echo_pgo_num4.bin /tmp/echo_pgo_num4.out >/dev/null 2>&1 || true
	./echo encpt /tmp/text2m.bin /tmp/echo_pgo_pt.bin 4 >/dev/null 2>&1 || true
	./echo decpt /tmp/echo_pgo_pt.bin /tmp/echo_pgo_pt.out >/dev/null 2>&1 || true
	$(MAKE) clean
	$(MAKE) PGOFLAGS="-fprofile-use -fprofile-correction"

fastlzh.o: fastlz.c fastlz.h adlit.h
	$(CC) $(CFLAGS) -DFLZ_ADLIT -DFLZ_compress=AD_compress -DFLZ_decompress=AD_decompress -DFLZ_compressBound=AD_compressBound -DFLZ_defaults=AD_defaults -DFLZ_error=AD_error -DFLZ_stats=AD_stats -c -o $@ fastlz.c

adlit.o: adlit.c adlit.h
	$(CC) $(CFLAGS) -c -o $@ adlit.c
