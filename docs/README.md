# Documentation

Start with the top-level [README](../README.md) for what Echo is and how to
use it, and [AGENTS.md](../AGENTS.md) for the build/test commands, source
map and contribution invariants. The documents here go deeper:

| file | contents |
|---|---|
| [OBJECTIVE.md](OBJECTIVE.md) | the envelope goal, the improvement contract and the branch policy |
| [ARCHITECTURE.md](ARCHITECTURE.md) | architecture audit, measured reference envelope, candidate designs and research gates |
| [GOALS.md](GOALS.md) | the goal ledger (achieved: B1 Aurora, B2 Prism, B4 Helix, B6 neural, B0 support; B5 Envelope selector closed with evidence) |
| [SPEC.md](SPEC.md) | format design and the full experiment ledger - every idea, integrated or rejected, with numbers |
| [PERFORMANCE.md](PERFORMANCE.md) | measured performance vs zstd: size, speed, memory, ratio/speed surface |
| [STATUS.md](STATUS.md) | the current verified state and open items |
| [STRESS_RESULTS.md](STRESS_RESULTS.md) | stress, fuzz and robustness results |
| [RESEARCH.md](RESEARCH.md) | open research directions, hypotheses, literature |
| [ALGORITHMS.md](ALGORITHMS.md) | how each codec works and why |
| [EXPERIMENTS.md](EXPERIMENTS.md) | measurement protocol and the running experiment log |
| [ROADMAP.md](ROADMAP.md) | priorities and current bottlenecks |

Benchmark and corpus scripts live in [`bench/`](../bench); test and
benchmark corpora live in [`tests/data/`](../tests/data), and the standard
external corpora are described in [`corpora/README.md`](../corpora/README.md).
