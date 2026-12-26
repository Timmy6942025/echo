SRC := src
CC ?= gcc
# Stale profile data after a source edit must not break a plain `make`:
# coverage-mismatch is demoted to a warning (gcc's recommended flags).
PGOFLAGS ?= $(shell ls *.gcda >/dev/null 2>&1 && echo "-fprofile-use -fprofile-correction -Wno-error=coverage-mismatch -Wno-missing-profile")
# No unwind tables + gc-sections: C only, keeps the binary below zstd's size.
# max-page-size=0x1000: the default 64 KiB segment alignment rounds the file
# up to the next 64 KiB boundary; 4 KiB pages keep the binary below zstd.
CFLAGS := -O3 -mcpu=native -funroll-loops -flto -std=c11 -fno-asynchronous-unwind-tables -fno-unwind-tables -ffunction-sections -fdata-sections $(PGOFLAGS) -Wall -Wextra -I$(SRC)
LDFLAGS ?= -s -Wl,--gc-sections -Wl,-z,max-page-size=0x1000

all: echo echo_text

echo: echo.o cli.o proto.o session.o numeric.o fb.o fb5.o fastlz.o plz.o pecho.o echotxt.o echonn.o echosmall.o fastlzh.o adlit.o turbo.o pturbo.o fblocal.o ranku.o zfast.o zfca.o bcj.o ppm_lite.o elza.o elza_fast.o elza64.o prism.o aurora2.o aurora3.o aurora6.o lzma2.o zf5.o zf6.o zf7.o cmfast.o cmfast2.o fppm.o
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS) -lpthread -lm
	-strip --strip-section-headers $@ 2>/dev/null

# Text-tuned build: smaller mixer, slower counter decay, shorter match scan.
echo_text: echo_text.o cli.o proto.o session.o numeric.o fb.o fb5.o fastlz.o plz.o pecho.o echotxt.o echonn.o echosmall.o fastlzh.o adlit.o turbo.o pturbo.o fblocal.o ranku.o zfast.o zfca.o bcj.o ppm_lite.o elza.o elza_fast.o elza64.o prism.o aurora2.o aurora3.o aurora6.o lzma2.o zf5.o zf6.o zf7.o cmfast.o cmfast2.o fppm.o
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS) -lpthread -lm
	-strip --strip-section-headers $@ 2>/dev/null

echo_text.o: $(SRC)/echo.c $(SRC)/echo.h $(SRC)/tables.h
	$(CC) $(CFLAGS) -DECHO_MIXCTX=512 -DECHO_MIX_LAYOUT=9 -DECHO_MIX_SHIFT=11 -DECHO_COUNT_LIMIT=1023 -DECHO_MATCH_MARGIN=3 -DECHO_MATCH_VMAX=32 -DECHO_APM_BLEND1=3 -DECHO_ET_IDX_TOP=1 -DECHO_HIBITS_HI=7 -DECHO_APM1_CTX=15 -DECHO_APM1_ROWS=4096 -DECHO_APM2_CTX=28 -DECHO_APM2_ROWS=1024 -DECHO_APM2_RATE=10 -DECHO_ECOUNT_LIMIT=29 -DECHO_DROP=2048 -c -o $@ $(SRC)/echo.c

# Max predictor: mixer/APM tuning for binary and structured data.
# The CM predictors are the largest code objects; -Os -fno-unroll-loops
# keeps the LTO binary below zstd's size (streams are byte-identical;
# the fast-tier/scorecard speed dimensions do not use the CM profiles).
echo.o: $(SRC)/echo.c $(SRC)/echo.h $(SRC)/tables.h
	$(CC) $(CFLAGS) -Os -fno-unroll-loops -DECHO_MIX_LAYOUT=58 -DECHO_DROP=96 -c -o $@ $(SRC)/echo.c

proto.o: $(SRC)/proto.c $(SRC)/proto.h $(SRC)/echo.h
	$(CC) $(CFLAGS) -Os -c -o $@ $(SRC)/proto.c

session.o: $(SRC)/session.c $(SRC)/session.h $(SRC)/proto.h $(SRC)/echo.h $(SRC)/numeric.h
	$(CC) $(CFLAGS) -Os -c -o $@ $(SRC)/session.c

numeric.o: $(SRC)/numeric.c $(SRC)/numeric.h $(SRC)/echo.h
	$(CC) $(CFLAGS) -Os -c -o $@ $(SRC)/numeric.c

fb.o: $(SRC)/fb.c $(SRC)/fb.h
	$(CC) $(CFLAGS) -Os -DORDER=3 -DHASHBITS=12 -DSEED=2 -DMAXTOT=8192 -DRECIP=1 -DSCANV=1 -DLAST=1 -DCFG_ID=44 -c -o $@ $(SRC)/fb.c

ranku.o: $(SRC)/ranku.c $(SRC)/ranku.h
	$(CC) $(CFLAGS) -Os -c -o $@ $(SRC)/ranku.c

ppm_lite.o: $(SRC)/ppm_lite.c $(SRC)/ppm_lite.h
	$(CC) $(CFLAGS) -c -o $@ $(SRC)/ppm_lite.c

elza.o: $(SRC)/elza.c $(SRC)/elza.h
	$(CC) $(CFLAGS) -c -o $@ $(SRC)/elza.c

aurora2.o: $(SRC)/aurora2.c $(SRC)/aurora2.h
	$(CC) $(CFLAGS) -c -o $@ $(SRC)/aurora2.c

# -fno-unroll-loops: the codec's hot loops are hand-unrolled; compiler
# unrolling bloats the object ~27% (pushing the LTO binary past the 64 KiB
# ELF alignment boundary and above zstd's size) and is slower on decode
# (obj1 57 -> 61 MB/s, progp 128 -> 151 MB/s in-process; streams identical).
aurora3.o: $(SRC)/aurora3.c $(SRC)/aurora3.h
	$(CC) $(CFLAGS) -O2 -fno-unroll-loops -c -o $@ $(SRC)/aurora3.c

# Aurora6: LZ77 + static Huffman literals/sequences with DP parse
# (profile 52 / block codec 11).  -fno-unroll-loops keeps the object
# compact and the hand-unrolled decode loops fast.  -fno-lto keeps the
# decoder at the compile-time -O2 codegen (the LTO link's -O3/unrolling
# is 10-15% slower on the hot decode loops).
aurora6.o: $(SRC)/aurora6.c $(SRC)/aurora6.h
	$(CC) $(CFLAGS) -O2 -fno-unroll-loops -fno-lto -c -o $@ $(SRC)/aurora6.c

# LZMA-family codec: LZ77 + static rANS context tables with DP parse
# (profile 54 / block codec 12).  -fno-lto keeps the decoder at -O2 codegen.
lzma2.o: $(SRC)/lzma2.c $(SRC)/lzma2.h
	$(CC) $(CFLAGS) -O2 -fno-unroll-loops -fno-lto -c -o $@ $(SRC)/lzma2.c

# Fast-encode elza: shallower match search and one DP pass.  The stream is
# plain elza (codec 3) - decode is identical - so no new codec id exists.
elza_fast.o: $(SRC)/elza.c $(SRC)/elza.h
	$(CC) $(CFLAGS) -DELZA_DEPTH=128 -DELZA_NICE=64 -DELZA_DP_ITERS=1 -Delza_dp_iters=elzaf_dp_iters -Delza_compress_bound=elzaf_compress_bound -Delza_encode=elzaf_encode -Delza_decode=elzaf_decode -Delza_encode_dict=elzaf_encode_dict -Delza_decode_dict=elzaf_decode_dict -c -o $@ $(SRC)/elza.c

# Decode-optimised elza (64-bit range coder, 2-bit speculative trees):
# a new stream format (block codec 4, CLI `elza64`), so it has its own
# codec id and never changes codec 3 streams.
elza64.o: $(SRC)/elza64.c $(SRC)/elza.h
	$(CC) $(CFLAGS) -Delza_dp_iters=elza64_dp_iters -Delza_compress_bound=elza64_compress_bound -Delza_encode=elza64_encode -Delza_decode=elza64_decode -c -o $@ $(SRC)/elza64.c

fblocal.o: $(SRC)/fb.c $(SRC)/fb.h
	$(CC) $(CFLAGS) -Os -DORDER=0 -DBLOCK=96 -DMAXTOT=640 -DINITCOUNT=1 -DCFG_ID=91 -Dfb_encode=fb_encode_local -Dfb_decode=fb_decode_local -Dfb_config_name=fb_config_name_local -c -o $@ $(SRC)/fb.c

fb5.o: $(SRC)/fb.c $(SRC)/fb.h
	$(CC) $(CFLAGS) -Os -DORDER=5 -DCTXCLASS=1 -DHASHBITS=14 -DSEED=2 -DMAXTOT=8192 -DRECIP=1 -DSCANV=1 -DLAST=1 -DCFG_ID=85 -Dfb_encode=fb_encode_o5 -Dfb_decode=fb_decode_o5 -Dfb_config_name=fb5_config_name -c -o $@ $(SRC)/fb.c

fastlz.o: $(SRC)/fastlz.c $(SRC)/fastlz.h
	$(CC) $(CFLAGS) -c -o $@ $(SRC)/fastlz.c

plz.o: $(SRC)/plz.c $(SRC)/plz.h $(SRC)/fastlz.h
	$(CC) $(CFLAGS) -Os -c -o $@ $(SRC)/plz.c

turbo.o: $(SRC)/turbo.c $(SRC)/turbo.h
	$(CC) $(CFLAGS) -c -o $@ $(SRC)/turbo.c

zfast.o: $(SRC)/zfast.c $(SRC)/zfast.h
	$(CC) $(CFLAGS) -c -o $@ $(SRC)/zfast.c

# Cache-aware MAXDEC ("ca256"): same source as zfast.o, compiled under a
# private namespace with the held MAXDEC search gates plus a 256 KiB
# LLC-bounded row walk, associativity guard and next-row prefetch.
ZFCA_CONF := -DZF_ROW=1 -DZF_ROWSTEPS=256 -DZF_LAZY_FULL=1 -DZF_LAZY_DEPTH=3 \
             -DZF_HB4=18 -DZF_HB8=16 -DZF_INSLIMIT=6 -DZF_PROBEGATE=1000000 \
             -DZF_ROWBREAK=4096 -DZF_TAB8SKIP=1000000 -DZF_NOTAIL8=0 \
             -DZF_ROWWIN=262144 -DZF_ROWASSOC=16 -DZF_ROWPF_SRC=3

zfca.o: $(SRC)/zfast.c $(SRC)/zfast.h $(SRC)/zfca.h $(SRC)/zfca_rename.h
	$(CC) $(CFLAGS) -include zfca_rename.h $(ZFCA_CONF) -c -o $@ $(SRC)/zfast.c

# ZF5: zstd -1-class LZ77 + static Huffman codec (profile 38 / block codec
# 6).  Same match finder as zfca but a 32 KiB window (decode speed) and a
# joint (LL,ML) sequence table; separate object under the ZF5_* namespace.
ZF5_CONF := -DZF_ROW=1 -DZF_ROWSTEPS=256 -DZF_LAZY_FULL=1 -DZF_LAZY_DEPTH=3 \
            -DZF_HB4=18 -DZF_HB8=16 -DZF_INSLIMIT=6 -DZF_PROBEGATE=1000000 \
            -DZF_ROWBREAK=4096 -DZF_TAB8SKIP=1000000 -DZF_NOTAIL8=0 \
            -DZF_ROWWIN=32768 -DZF_ROWASSOC=16 -DZF_ROWPF_SRC=3

zf5.o: $(SRC)/zf5.c $(SRC)/zfast.h $(SRC)/zf5.h $(SRC)/zf5_rename.h
	$(CC) $(CFLAGS) -include zf5_rename.h $(ZF5_CONF) -c -o $@ $(SRC)/zf5.c

# ZF6: ultra-fast LZ77 + 4-stream token Huffman codec (profile 39 / block
# codec 7).  Same match finder as zf5 with a 64 KiB window and a full
# ntok candidate search; separate object under the ZF6_* namespace.
ZF6_CONF := -DZF_ROW=1 -DZF_ROWSTEPS=256 -DZF_LAZY_FULL=1 -DZF_LAZY_DEPTH=3 \
            -DZF_HB4=18 -DZF_HB8=16 -DZF_INSLIMIT=6 -DZF_PROBEGATE=1000000 \
            -DZF_ROWBREAK=4096 -DZF_TAB8SKIP=1000000 -DZF_NOTAIL8=0 \
            -DZF_ROWWIN=65535 -DZF_ROWASSOC=16 -DZF_ROWPF_SRC=3

zf6.o: $(SRC)/zf6.c $(SRC)/zfast.h $(SRC)/zf6.h $(SRC)/zf6_rename.h
	$(CC) $(CFLAGS) -include zf6_rename.h $(ZF6_CONF) -c -o $@ $(SRC)/zf6.c

# ZF7: ultra-fast LZ77 + 4-stream token Huffman codec (profile 51 / block
# codec 10).  Same match finder as zf6 with a 64 KiB window; new stream
# format (direct offsets, 3 hlen varints, rk3 fast-loop hint) under the
# ZF7_* namespace.  -O2 -fno-unroll-loops: the hot loops are hand-unrolled
# and -O3 unrolling bloats the object (57 KB vs 26 KB) and is slower.
ZF7_CONF := -DZF_ROW=1 -DZF_ROWSTEPS=256 -DZF_LAZY_FULL=1 -DZF_LAZY_DEPTH=3 \
            -DZF_HB4=18 -DZF_HB8=16 -DZF_INSLIMIT=6 -DZF_PROBEGATE=1000000 \
            -DZF_ROWBREAK=4096 -DZF_TAB8SKIP=1000000 -DZF_NOTAIL8=0 \
            -DZF_ROWWIN=65535 -DZF_ROWASSOC=16 -DZF_ROWPF_SRC=3

zf7.o: $(SRC)/zf7.c $(SRC)/zfast.h $(SRC)/zf7.h $(SRC)/zf7_rename.h
	$(CC) $(CFLAGS) -O2 -fno-unroll-loops -include zf7_rename.h $(ZF7_CONF) -c -o $@ $(SRC)/zf7.c

# CMFAST: fast PPM with streak match model, record/column contexts and
# executable BCJ filter (profile 40, opt-in).  -Os: -O3 unrolling bloats
# the object 49 KB -> 13.5 KB and the LTO binary past zstd's size; the
# streams are unchanged (codegen only).
cmfast.o: $(SRC)/cmfast.c $(SRC)/cmfast.h $(SRC)/bcj.h
	$(CC) $(CFLAGS) -Os -c -o $@ $(SRC)/cmfast.c

# CMFAST2: faster CMFAST variant (profile 43).  The per-mode decoder loops
# are specialized copies; -fno-unroll-loops keeps the object compact.
cmfast2.o: $(SRC)/cmfast2.c $(SRC)/cmfast2.h $(SRC)/cmfast2_dec.inc $(SRC)/bcj.h
	$(CC) $(CFLAGS) -fno-lto -fno-unroll-loops -c -o $@ $(SRC)/cmfast2.c

# FPPM: fast PPM / LZ77+matched-literal codec (profile 49, codec 9).
# -Os keeps the object inside the binary-size budget.
fppm.o: $(SRC)/fppm.c $(SRC)/fppm.h $(SRC)/bcj.h
	$(CC) $(CFLAGS) -Os -c -o $@ $(SRC)/fppm.c

pturbo.o: $(SRC)/pturbo.c $(SRC)/pturbo.h $(SRC)/turbo.h
	$(CC) $(CFLAGS) -Os -c -o $@ $(SRC)/pturbo.c

pecho.o: $(SRC)/pecho.c $(SRC)/pecho.h $(SRC)/echo.h
	$(CC) $(CFLAGS) -Os -c -o $@ $(SRC)/pecho.c

cli.o: $(SRC)/cli.c $(SRC)/echo.h $(SRC)/proto.h $(SRC)/session.h $(SRC)/turbo.h $(SRC)/pturbo.h $(SRC)/bcj.h $(SRC)/ppm_lite.h $(SRC)/elza.h $(SRC)/prism.h $(SRC)/cmfast.h $(SRC)/cmfast2.h $(SRC)/aurora3.h $(SRC)/aurora6.h $(SRC)/lzma2.h $(SRC)/fppm.h $(SRC)/zf7.h
	$(CC) $(CFLAGS) -Os -c -o $@ $(SRC)/cli.c

bcj.o: $(SRC)/bcj.c $(SRC)/bcj.h
	$(CC) $(CFLAGS) -Os -c -o $@ $(SRC)/bcj.c

# -Os: the prism transform is a small part of its decode time (the backend
# dominates) and -O3 inlining bloats the binary by ~70 KB.
prism.o: $(SRC)/prism.c $(SRC)/prism.h
	$(CC) $(CFLAGS) -Os -c -o $@ $(SRC)/prism.c

tables:
	$(CC) -O2 -std=c11 -o /tmp/echo_dumptables tools/dumptables.c -lm
	/tmp/echo_dumptables > $(SRC)/tables.h

codertest: tests/codertest.c $(SRC)/echo.c $(SRC)/echo.h $(SRC)/tables.h
	$(CC) $(CFLAGS) -o $@ tests/codertest.c $(SRC)/echo.c $(LDFLAGS)

prototest: tests/prototest.c $(SRC)/proto.c $(SRC)/proto.h $(SRC)/echo.c $(SRC)/echo.h $(SRC)/tables.h
	$(CC) $(CFLAGS) -o $@ tests/prototest.c $(SRC)/proto.c $(SRC)/echo.c $(LDFLAGS)

sessiontest: tests/sessiontest.c $(SRC)/session.c $(SRC)/session.h $(SRC)/proto.c $(SRC)/proto.h $(SRC)/echo.c $(SRC)/echo.h $(SRC)/numeric.c $(SRC)/numeric.h $(SRC)/fb.c $(SRC)/fb.h $(SRC)/fastlz.c $(SRC)/fastlz.h $(SRC)/zfast.c $(SRC)/zfast.h $(SRC)/tables.h
	$(CC) $(CFLAGS) -o $@ tests/sessiontest.c $(SRC)/session.c $(SRC)/proto.c $(SRC)/echo.c $(SRC)/numeric.c $(SRC)/fb.c $(SRC)/fastlz.c $(SRC)/zfast.c $(LDFLAGS)

socks_cli: $(SRC)/socks_cli.c $(SRC)/socks.c $(SRC)/socks.h $(SRC)/echo.c $(SRC)/proto.c $(SRC)/echo.h $(SRC)/proto.h $(SRC)/tables.h
	$(CC) $(CFLAGS) -o $@ $(SRC)/socks_cli.c $(SRC)/socks.c $(SRC)/echo.c $(SRC)/proto.c $(LDFLAGS)

bcjtest: tests/bcj_test.c $(SRC)/bcj.c $(SRC)/bcj.h
	$(CC) $(CFLAGS) -o $@ tests/bcj_test.c $(SRC)/bcj.c $(LDFLAGS)

ppmtest: tests/ppmtest.c $(SRC)/ppm_lite.c $(SRC)/ppm_lite.h $(SRC)/echo.c $(SRC)/echo.h $(SRC)/tables.h
	$(CC) $(CFLAGS) -o $@ tests/ppmtest.c $(SRC)/ppm_lite.c $(SRC)/echo.c $(LDFLAGS)

prismtest: tests/prismtest.c $(SRC)/prism.c $(SRC)/prism.h
	$(CC) $(CFLAGS) -o $@ tests/prismtest.c $(SRC)/prism.c $(LDFLAGS)

zf5test: tests/zf5test.c $(SRC)/zf5.c $(SRC)/zf5.h $(SRC)/zf5_rename.h $(SRC)/zfast.h
	$(CC) $(CFLAGS) -include zf5_rename.h $(ZF5_CONF) -o $@ tests/zf5test.c $(SRC)/zf5.c $(LDFLAGS) -lm

aurora6test: tests/aurora6test.c $(SRC)/aurora6.c $(SRC)/aurora6.h
	$(CC) $(CFLAGS) -O2 -fno-unroll-loops -o $@ tests/aurora6test.c $(SRC)/aurora6.c $(LDFLAGS) -lpthread -lm

lzma2test: tests/lzma2test.c $(SRC)/lzma2.c $(SRC)/lzma2.h
	$(CC) $(CFLAGS) -O2 -fno-unroll-loops -o $@ tests/lzma2test.c $(SRC)/lzma2.c $(LDFLAGS) -lpthread -lm

cmfasttest: tests/cmfasttest.c $(SRC)/cmfast.c $(SRC)/cmfast.h $(SRC)/bcj.c $(SRC)/bcj.h
	$(CC) $(CFLAGS) -o $@ tests/cmfasttest.c $(SRC)/cmfast.c $(SRC)/bcj.c $(LDFLAGS)

cmfast2test: tests/cmfast2test.c $(SRC)/cmfast2.c $(SRC)/cmfast2.h $(SRC)/cmfast2_dec.inc $(SRC)/bcj.c $(SRC)/bcj.h
	$(CC) $(CFLAGS) -fno-unroll-loops -o $@ tests/cmfast2test.c $(SRC)/cmfast2.c $(SRC)/bcj.c $(LDFLAGS)

fppmtest: tests/fppmtest.c $(SRC)/fppm.c $(SRC)/fppm.h $(SRC)/bcj.c $(SRC)/bcj.h
	$(CC) $(CFLAGS) -o $@ tests/fppmtest.c $(SRC)/fppm.c $(SRC)/bcj.c $(LDFLAGS)

test: echo codertest prototest sessiontest bcjtest ppmtest prismtest zf5test aurora6test lzma2test cmfasttest cmfast2test fppmtest
	./codertest
	./prototest
	./sessiontest
	./bcjtest
	./ppmtest
	./prismtest
	./zf5test
	./aurora6test
	./lzma2test
	./cmfasttest
	./cmfast2test
	./fppmtest
	python3 tests/test.py
	python3 tests/hdr_fuzz.py
	python3 tests/numeric_test.py
	python3 tests/pturbo_test.py
	python3 tests/prism_test.py

socks-test: socks_cli
	python3 tests/socks_test.py

tear-test:
	cd tests/tear && bun test --timeout 60000

stress: echo
	python3 tests/stress.py
	python3 tests/stream_fuzz.py

messages: echo
	python3 bench/bench_messages.py

numeric: echo
	python3 bench/bench_numeric.py

stream-bench: echo
	python3 bench/bench_stream.py

clean:
	rm -f echo echo_text codertest prototest sessiontest bcjtest ppmtest prismtest zf5test aurora6test lzma2test cmfasttest cmfast2test fppmtest socks_cli *.o *.enc *.out

.PHONY: all clean test tables socks-test stress messages numeric stream-bench tear-test

echosmall.o: $(SRC)/echo.c $(SRC)/echo.h $(SRC)/tables.h $(SRC)/sm_rename.h
	$(CC) $(CFLAGS) -Os -fno-unroll-loops -include sm_rename.h -DSMALL_BUILD -DECHO_MIXCTX=512 -DECHO_MIX_LAYOUT=12 -DECHO_MIX_SHIFT=9 -DECHO_COUNT_LIMIT=255 -DECHO_MATCH_MARGIN=3 -DECHO_MATCH_VMAX=16 -DECHO_APM_BLEND1=3 -DECHO_ET_IDX_TOP=1 -DECHO_HIBITS=17 -DECHO_HIBITS_HI=7 -DECHO_APM1_CTX=15 -DECHO_APM1_ROWS=4096 -DECHO_APM2_CTX=28 -DECHO_APM2_ROWS=1024 -DECHO_APM2_RATE=9 -DECHO_ECOUNT_LIMIT=15 -DECHO_DROP=8192 -DECHO_MIX_PRIOR=196608 -DECHO_MIX_BIAS=8192 -DECHO_MATCH_CANDS=1 -DECHO_RUN_BITS=5 -DECHO_SMALL_FLAT=1 -c -o $@ $(SRC)/echo.c

echotxt.o: $(SRC)/echo.c $(SRC)/echo.h $(SRC)/tables.h $(SRC)/txt_rename.h
	$(CC) $(CFLAGS) -Os -fno-unroll-loops -include txt_rename.h -DTXT_BUILD -DECHO_MIXCTX=512 -DECHO_MIX_LAYOUT=9 -DECHO_MIX_SHIFT=11 -DECHO_COUNT_LIMIT=1023 -DECHO_MATCH_MARGIN=3 -DECHO_MATCH_VMAX=32 -DECHO_APM_BLEND1=3 -DECHO_ET_IDX_TOP=1 -DECHO_HIBITS_HI=7 -DECHO_APM1_CTX=15 -DECHO_APM1_ROWS=4096 -DECHO_APM2_CTX=28 -DECHO_APM2_ROWS=1024 -DECHO_APM2_RATE=10 -DECHO_ECOUNT_LIMIT=29 -DECHO_DROP=2048 -c -o $@ $(SRC)/echo.c

# Neural/nonlinear-SSE text profile (opt-in, wire id 34): the text-tuned
# predictor with the APM2 stage keyed on the partial-byte tree node x the
# previous byte's high nibble (the classic PAQ SSE context) and the APM1
# blend rebalanced to 2/4.  Separate object so existing profiles stay
# byte-identical.
echonn.o: $(SRC)/echo.c $(SRC)/echo.h $(SRC)/tables.h $(SRC)/nn_rename.h
	$(CC) $(CFLAGS) -Os -fno-unroll-loops -include nn_rename.h -DTXT_BUILD -DECHO_MIXCTX=512 -DECHO_MIX_LAYOUT=9 -DECHO_MIX_SHIFT=11 -DECHO_COUNT_LIMIT=1023 -DECHO_MATCH_MARGIN=3 -DECHO_MATCH_VMAX=32 -DECHO_APM_BLEND1=2 -DECHO_ET_IDX_TOP=1 -DECHO_HIBITS_HI=7 -DECHO_APM1_CTX=15 -DECHO_APM1_ROWS=4096 -DECHO_APM2_CTX=64 -DECHO_APM2_ROWS=4096 -DECHO_APM2_RATE=10 -DECHO_APM_BLEND2=2 -DECHO_ECOUNT_LIMIT=29 -DECHO_DROP=2048 -c -o $@ $(SRC)/echo.c

# Optional profile-guided build: trains on representative corpora, then
# rebuilds with profile data. Yields ~25% faster LZ encode with identical
# output bytes. Usage: make pgo
.PHONY: pgo pgo-clean
pgo-clean:
	rm -f *.gcda *.gcno

pgo: pgo-clean
	$(MAKE) clean
	[ -f /tmp/text2m.bin ] || cat tests/data/text.txt tests/data/text.txt tests/data/text.txt tests/data/text.txt tests/data/text.txt > /tmp/text2m.bin
	$(MAKE) PGOFLAGS="-fprofile-generate -fprofile-update=atomic"
	./echo enc tests/data/text.txt /tmp/echo_pgo_train1.bin autofast >/dev/null 2>&1 || true
	./echo enc tests/data/telemetry.txt /tmp/echo_pgo_train2.bin autofast >/dev/null 2>&1 || true
	./echo enc tests/data/csv.txt /tmp/echo_pgo_train3.bin autofast >/dev/null 2>&1 || true
	./echo enc tests/data/source.txt /tmp/echo_pgo_train4.bin max >/dev/null 2>&1 || true
	./echo enc /tmp/text2m.bin /tmp/echo_pgo_train5.bin autofast >/dev/null 2>&1 || true
	./echo enc tests/data/text.txt /tmp/echo_pgo_turbo1.bin turbo >/dev/null 2>&1 || true
	./echo enc tests/data/csv.txt /tmp/echo_pgo_turbo2.bin turbo >/dev/null 2>&1 || true
	./echo enc tests/data/binary.bin /tmp/echo_pgo_turbo3.bin turbo >/dev/null 2>&1 || true
	./echo dec /tmp/echo_pgo_train1.bin /tmp/echo_pgo_train1.out >/dev/null 2>&1 || true
	./echo dec /tmp/echo_pgo_turbo1.bin /tmp/echo_pgo_turbo1.out >/dev/null 2>&1 || true
	./echo enc tests/data/num_sine_noise.bin /tmp/echo_pgo_num1.bin auto >/dev/null 2>&1 || true
	./echo enc tests/data/num_walk_pm2.bin /tmp/echo_pgo_num2.bin auto >/dev/null 2>&1 || true
	./echo enc tests/data/num_staircase.bin /tmp/echo_pgo_num3.bin auto >/dev/null 2>&1 || true
	./echo enc tests/data/num_walk_pm2.bin /tmp/echo_pgo_num4.bin varint >/dev/null 2>&1 || true
	./echo dec /tmp/echo_pgo_num1.bin /tmp/echo_pgo_num1.out >/dev/null 2>&1 || true
	./echo dec /tmp/echo_pgo_num4.bin /tmp/echo_pgo_num4.out >/dev/null 2>&1 || true
	./echo encpt /tmp/text2m.bin /tmp/echo_pgo_pt.bin 4 >/dev/null 2>&1 || true
	./echo decpt /tmp/echo_pgo_pt.bin /tmp/echo_pgo_pt.out >/dev/null 2>&1 || true
	./echo enc tests/data/text.txt /tmp/echo_pgo_ppm1.bin ppm >/dev/null 2>&1 || true
	./echo dec /tmp/echo_pgo_ppm1.bin /tmp/echo_pgo_ppm1.out >/dev/null 2>&1 || true
	./echo enc /tmp/text2m.bin /tmp/echo_pgo_ppm2.bin ppm >/dev/null 2>&1 || true
	./echo dec /tmp/echo_pgo_ppm2.bin /tmp/echo_pgo_ppm2.out >/dev/null 2>&1 || true
	./echo enc tests/data/text.txt /tmp/echo_pgo_elza1.bin elzaf:1024 >/dev/null 2>&1 || true
	./echo dec /tmp/echo_pgo_elza1.bin /tmp/echo_pgo_elza1.out 4 >/dev/null 2>&1 || true
	./echo enc tests/data/csv.txt /tmp/echo_pgo_elza2.bin elzaf:512 >/dev/null 2>&1 || true
	./echo dec /tmp/echo_pgo_elza2.bin /tmp/echo_pgo_elza2.out 4 >/dev/null 2>&1 || true
	$(MAKE) clean
	$(MAKE) PGOFLAGS="-fprofile-use -fprofile-correction"

fastlzh.o: $(SRC)/fastlz.c $(SRC)/fastlz.h $(SRC)/adlit.h
	$(CC) $(CFLAGS) -DFLZ_ADLIT -DFLZ_compress=AD_compress -DFLZ_decompress=AD_decompress -DFLZ_compressBound=AD_compressBound -DFLZ_defaults=AD_defaults -DFLZ_error=AD_error -DFLZ_stats=AD_stats -c -o $@ $(SRC)/fastlz.c

adlit.o: $(SRC)/adlit.c $(SRC)/adlit.h
	$(CC) $(CFLAGS) -Os -c -o $@ $(SRC)/adlit.c
