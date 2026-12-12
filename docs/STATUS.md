# Status (2026-12-12, 02:15 UTC)

Shipped binary verified: golden streams match the ledger (text auto 41,978 B;
enwik8 8 MB auto 2,115,606 B), `make test` 0 failures, Tear 7/7,
SOCKS5 20/20, session fuzz 45/45, header fuzz 1333 cases / 0 crashes,
valgrind clean on the header path.

Current verified results vs zstd 1.5.7 (best point per corpus):
Canterbury 11/11 wins, -20.8%; Calgary 16/18, -12.8%;
Silesia 9/12, -8.7%; enwik8 (100 MB) -3.9% vs zstd -22.
Scorecard: 15 wins / 1 loss / 1 tie. The loss is peak RSS at the
size profile (21,096 vs 12,232 KiB). Every scorecard dimension was
independently re-verified on 2026-12-12 (ledger) except RSS.

Running experiments (results not in yet):
- enwik9 (1 GB) full-corpus verification vs zstd -22
- PPM decode speed (/tmp/lab_ppmspeed): byte-identical, Ir-gated; PPM
  decode is the auto stream's bottleneck at enwik8 (107 s / 100 MB)

Closed since the last update (verdicts in SPEC.md):
- small-input peak memory: RSS gate unachievable byte-identically; the
  patch is a zero-regression win, regenerated on real disk at
  /home/timmy/tmpbuild/lab_mem/echo-smallmem.patch (integration pending)
- semi-static CM with shipped tables for large files: rejected
- ZF6 round 1: rejected on the size gate (23 MB/s decode)
- block routing on mixed data: rejected (CM wins 46/50 blocks)
- byte-level mixed model: held (match model helps text, regresses others)
- nightly Tear triage: 7 FlakyFailures under load; all saved
  counterexample tokens replay clean (1 pass / 0 fail each) - no bug
- budget-selector replay: FAIL at every speed budget (fast tier loses
  to zstd at matched speed); memory-budget replay is a win at 128 MiB
- binary/ooffice CM (`bin` profile): PASS on size (-14.0% ooffice,
  now below zstd -22) and byte-identity, but +12.9% peak RSS and ~2x
  encode time on executables - mitigation needed before integration
  (valgrind clean on the profile-25+BCJ decode path)
- PPM-lite v2: size win reproduced (-2.10% enwik8) but REJECTED as-is:
  silent wire break on profile 29 (no version marker) and 24 -> 48 MB
  PPM trial memory
- DNA-specialized model for nci: REJECTED - nci is not DNA; size gate
  passes (1,557,430 B) but decode 0.202 MB/s misses the 0.3 gate
- parallel auto trials: REJECTED - identity 219/219 and RSS under cap,
  but wall speedup 1.40x misses the 1.7x gate (+5-9% CPU)
- ZF6 round 2: REJECTED - decode 21.6 MB/s passes, size beats zstd -19
  on 14/20 files (gate 15); aggregate +1.46% and decode far slower
- match-table sweep: REJECTED - more capacity does help samba (flips it
  at 19 bits) but misses the 170 KB gate, costs +5-31 MiB RSS and is a
  wire break (no header field for the table size)
- CM decode speed: PASS and verified (decode Ir -9.17%, encode -5.8%,
  identity 250/250) - integration pending, PGO must confirm
- small-input RSS round 2: PASS and verified (16 KiB 5.3 MB, 64 KiB
  9.9 MB, identity 204/204) - integration pending
- bin mitigation: RSS fixed (56,476 KiB = baseline) but FAIL on the time
  gate (+69.6% Ir is a second full CM encode) - integrate opt-in only

Pending integration (when the tree is free; all verified in labs):
1. memory patch 1: /home/timmy/tmpbuild/lab_mem/echo-smallmem.patch (-p0;
   md5 117e2659e37cd725e5182f52f00e49e0).
2. memory patch 2: /tmp/lab_mem2/echo-smallmem2.patch (-p1, ON TOP of 1;
   RSS 512 B 3.9 MB, 16 KiB 5.3 MB, 64 KiB 9.9 MB - verified).
3. auto encode-time pruning: /tmp/lab_atime/prune.patch (-p0, cli.c;
   4 KiB encode Ir -34.3% - verified). Regenerate if it conflicts.
4. CM decode speed: /tmp/lab_dec/cm_decode_speed.patch (-p1, echo.c/h;
   decode Ir -9.17% - verified). The noinline hints must prove
   themselves under PGO.
5. bin profile (OPT-IN ONLY): /tmp/lab_bin2/bin_profile_hardened.patch -
   the auto trial fails the time gate (+69.6% Ir), so no auto trial.
   Wire id 25 (held zfmax must move if revived).
Checklist per step: apply -> make pgo -> make test -> make tear-test ->
golden streams (text 41,978; enwik8 8m 2,115,606) -> hdr_fuzz -> RSS
matrix spot-check -> ledger entry. Steps 1-4 first, re-running make pgo
after each batch; bin last (it changes ooffice/binary output only when
the profile is chosen).

Known open items:
- Final PGO rebuild is deferred while the budget experiment uses `./echo`.
- Silesia losses remain on nci (+19.2%), ooffice (+5.6%), samba (+0.8%).
- esp32 port source drift: its recorded build predates the current src/
  (4 of 5 hashes differ); re-validation on hardware needed.
- CM decode speed gap vs zstd is architectural (~100x); the fast tier is the
  zstd-class point.

Recent fixes: decoder 8-byte header acceptance for profiles 22-31;
bench_scorecard relative-path bug; bench_pareto --resume coercion;
stale-PGO Makefile tolerance. Full history in [SPEC.md](SPEC.md).
