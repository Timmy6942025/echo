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
- ZF6 round 2 (/tmp/lab_zf6b): close the size gap at >=20 MB/s
- PPM-lite v2 (/tmp/lab_ppm2): higher orders, escape/SSE refinements
- auto encode time on small inputs (/tmp/lab_atime)
- DNA-specialized model for nci (/tmp/lab_dna)
- binary-tuned CM for ooffice (/tmp/lab_bin)
- parallel auto trials (/tmp/lab_par): 2-4 threads, byte-identical gate
- small-input RSS round 2 (/tmp/lab_mem2): byte-identical, on top of the
  pending memory patch; targets the 16-64 KiB auto peak (~20.8 MB)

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

Pending integration (when the tree is free):
- small-input memory patch: /home/timmy/tmpbuild/lab_mem/echo-smallmem.patch
  (md5 117e2659e37cd725e5182f52f00e49e0). Checklist: apply -p0 ->
  make pgo -> make test -> make tear-test -> golden streams (text 41,978;
  enwik8 8m 2,115,606) -> RSS matrix spot-check -> ledger entry.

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
