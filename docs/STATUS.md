# Status (2026-12-11, 20:42 UTC)

Shipped binary verified: golden streams match the ledger (text auto 41,978 B;
enwik8 8 MB auto 2,115,606 B), `make test` 0 failures, Tear 7/7,
SOCKS5 20/20, session fuzz 45/45, header fuzz 1333 cases / 0 crashes,
valgrind clean on the header path.

Current verified results vs zstd 1.5.7 (best point per corpus):
Canterbury 11/11 wins, -20.8%; Calgary 16/18, -12.8%;
Silesia 9/12, -8.7%; enwik8 (100 MB) -3.9% vs zstd -22.
Scorecard: 15 wins / 1 loss / 1 tie. The loss is peak RSS at the
size profile (21,096 vs 12,232 KiB).

Running experiments (results not in yet):
- budget-selector replay (/tmp/lab_budget)
- small-input peak memory (/tmp/lab_mem)
- auto encode time on small inputs (/tmp/lab_atime)

Closed since the last update (rejected on pre-registered gates, in SPEC.md):
- semi-static CM with shipped tables for large files (/tmp/lab_semi)
- ZF6 middle-family codec (/tmp/lab_zf6; 23 MB/s decode, size gate failed)

Known open items:
- Final PGO rebuild is deferred while the budget experiment uses `./echo`.
- Silesia losses remain on nci (+19.2%), ooffice (+5.6%), samba (+0.8%).
- CM decode speed gap vs zstd is architectural (~100x); the fast tier is the
  zstd-class point.

Recent fixes: decoder 8-byte header acceptance for profiles 22-31;
bench_scorecard relative-path bug; bench_pareto --resume coercion;
stale-PGO Makefile tolerance. Full history in [SPEC.md](SPEC.md).
