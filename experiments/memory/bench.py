#!/usr/bin/env python3
"""Build and measure Echo memory variants.

Usage:
  python3 bench.py --build          # build all variant dirs
  python3 bench.py --measure        # measure already-built variants
  python3 bench.py --all            # build + measure
  python3 bench.py --variant NAME   # restrict to one variant
"""
import os, subprocess, sys, json, shutil, re

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))  # /home/timmy/echo
WORK = "/tmp/opencode/echo_mem_bench"
os.makedirs(WORK, exist_ok=True)

CORPORA = ["telemetry.txt", "tele2.txt", "json.txt", "text.txt", "binary.bin"]

VARIANTS = {
    "v0_base":        dict(flags=[]),
    "v1_match15":     dict(flags=[], match=15),
    "v2_match16":     dict(flags=[], match=16),
    "v3_h14_m15":     dict(flags=["-DECHO_HIBITS=14"], match=15),
    "v4_h15_m15":     dict(flags=["-DECHO_HIBITS=15", "-DECHO_APM1_SHIFT=1"], match=15),
    "v5_h15_m16":     dict(flags=["-DECHO_HIBITS=15", "-DECHO_APM1_SHIFT=1"], match=16),
    "v6_h14_m16":     dict(flags=["-DECHO_HIBITS=14", "-DECHO_APM1_SHIFT=1"], match=16),
    "v7_h15_m17":     dict(flags=["-DECHO_HIBITS=15", "-DECHO_APM1_SHIFT=1"], match=17),
    "v8_h14_m17":     dict(flags=["-DECHO_HIBITS=14", "-DECHO_APM1_SHIFT=1"], match=17),
    "v9_h15_m15_apm3": dict(flags=["-DECHO_HIBITS=15", "-DECHO_APM1_SHIFT=3"], match=15),
    "v10_h15_3m16":   dict(flags=["-DECHO_HIBITS=15", "-DECHO_APM1_SHIFT=1"], match=16, three=True),
    "v11_h14_3m17":   dict(flags=["-DECHO_HIBITS=14", "-DECHO_APM1_SHIFT=1"], match=17, three=True),
    "v12_h14_m17_hash2": dict(flags=["-DECHO_HIBITS=14", "-DECHO_APM1_SHIFT=1"], match=17, hash2=True),
    "v13_h15_3m17":   dict(flags=["-DECHO_HIBITS=15", "-DECHO_APM1_SHIFT=1"], match=17, three=True),
    "v14_h15_m15_share": dict(flags=["-DECHO_HIBITS=15", "-DECHO_APM1_SHIFT=1"], match=15, share=True),
    "v15_lazy_drop":  dict(flags=["-DECHO_HIBITS=15", "-DECHO_APM1_SHIFT=1"], match=15, lazy=True),
}


def run(cmd, **kw):
    return subprocess.run(cmd, check=True, stdout=subprocess.PIPE,
                          stderr=subprocess.STDOUT, text=True, **kw)


def patch_variant(name, cfg):
    d = os.path.join(HERE, "variants", name)
    os.makedirs(d, exist_ok=True)
    for f in ("echo.c", "echo.h", "tables.h", "proto.c", "proto.h",
              "session.c", "session.h", "numeric.c", "numeric.h", "cli.c",
              "Makefile", "memprobe.c"):
        shutil.copyfile(os.path.join(HERE, f), os.path.join(d, f))

    hp = os.path.join(d, "echo.h")
    cp = os.path.join(d, "echo.c")
    h = open(hp).read()
    c = open(cp).read()

    if "match" in cfg:
        h = h.replace("#define ECHO_MATCH_BITS 19",
                      f"#define ECHO_MATCH_BITS {cfg['match']}")
    if cfg.get("hash2"):
        old = """static inline uint64_t hash1(uint64_t k) {
    k *= 0x9E3779B97F4A7C15ULL;
    k ^= k >> 29;
    return k;
}"""
        new = """static inline uint64_t hash1(uint64_t k) {
    k *= 0x9E3779B97F4A7C15ULL;
    k ^= k >> 29;
    return k;
}
/* Compensated hashing for smaller byte-context tables: a second avalanche
 * round spreads adjacent byte n-grams over the reduced index space. */
static inline uint64_t hash_ctx(uint64_t k) {
    k *= 0x9E3779B97F4A7C15ULL;
    k ^= k >> 29;
    k ^= k >> 33;
    k *= 0xFF51AFD7ED558CCDULL;
    k ^= k >> 29;
    k *= 0xC4CEB9FE1A85EC53ULL;
    k ^= k >> 32;
    return k;
}
#define hash1 hash_ctx"""
        assert old in c
        c = c.replace(old, new)
    if cfg.get("three"):
        # Keep the candidate scan in bounds after removing the 4th table.
        h = h.replace("#define ECHO_MATCH_CANDS 4", "#define ECHO_MATCH_CANDS 3")
        # Drop the 4th long-match table; keep three candidates (tab1/2/3).
        c = c.replace("    uint32_t *match_tab4;\n", "")
        c = c.replace("    p->match_tab4 = calloc(ECHO_MATCH_SIZE, sizeof(uint32_t));\n", "")
        c = c.replace("""    if (!p->match_tab || !p->match_tab2 || !p->match_tab3 ||
        !p->match_tab4 || !p->match_tab_s) abort();""",
                      "    if (!p->match_tab || !p->match_tab2 || !p->match_tab3 ||\n        !p->match_tab_s) abort();")
        c = c.replace("    free(p->match_tab4);    p->match_tab4 = NULL;\n", "")
        c = c.replace("            memset(p->match_tab4, 0, ECHO_MATCH_SIZE * sizeof(uint32_t));\n", "")
        c = c.replace("        uint32_t c4 = p->match_tab4[slot];\n", "")
        c = c.replace("        p->match_tab4[slot] = c3;\n", "")
        c = c.replace("uint32_t cands[4] = { c1, c2, c3, c4 };",
                      "uint32_t cands[3] = { c1, c2, c3 };")
        assert "match_tab4" not in c
    if cfg.get("share"):
        # O2/M_O2 and WORD/M_WORD share one big entry table.
        old = """    for (int k = 0; k < ECHO_NENTRY; k++)
        etable_init(&p->et[k], entry_bits[k]);"""
        new = """    for (int k = 0; k < ECHO_NENTRY; k++) {
        if (k == M_WORD) continue;
        etable_init(&p->et[k], entry_bits[k]);
    }
    /* M_WORD shares the O2 table; fingerprints keep the contexts distinct. */
    p->et[M_WORD].e = p->et[M_O2].e;
    p->et[M_WORD].mask = p->et[M_O2].mask;"""
        assert old in c
        c = c.replace(old, new)
        old = """    for (int k = 0; k < ECHO_NENTRY; k++) { free(p->et[k].e); p->et[k].e = NULL; }"""
        new = """    for (int k = 0; k < ECHO_NENTRY; k++) {
        if (k == M_WORD) { p->et[k].e = NULL; continue; }
        free(p->et[k].e); p->et[k].e = NULL;
    }"""
        assert old in c
        c = c.replace(old, new)
    if cfg.get("lazy"):
        # Allocate each entry table on first use; never allocate dropped models.
        old = """    for (int k = 0; k < ECHO_NENTRY; k++)
        etable_init(&p->et[k], entry_bits[k]);
    for (int k = 0; k < ECHO_NFLAT; k++)
        ftable_init(&p->ft[k], flat_bits[k]);"""
        new = """    /* Tables are allocated lazily on first active use. */
    memset(p->et, 0, sizeof(p->et));
    memset(p->ft, 0, sizeof(p->ft));"""
        assert old in c
        c = c.replace(old, new)
        old = """        uint64_t h = p->ctx_h[k];
        size_t idx = (size_t)(h & p->et[k].mask);"""
        new = """        if (!p->et[k].e) etable_init(&p->et[k], entry_bits[k]);
        uint64_t h = p->ctx_h[k];
        size_t idx = (size_t)(h & p->et[k].mask);"""
        assert old in c
        c = c.replace(old, new)
        old = """        size_t idx = ftable_slot(&p->ft[m], key[m]);"""
        new = """        if (!p->ft[m].s) ftable_init(&p->ft[m], flat_bits[m]);
        size_t idx = ftable_slot(&p->ft[m], key[m]);"""
        assert old in c
        c = c.replace(old, new)
        old = """    for (int k = 0; k < ECHO_NENTRY; k++) { free(p->et[k].e); p->et[k].e = NULL; }
    for (int k = 0; k < ECHO_NFLAT; k++) { free(p->ft[k].s); p->ft[k].s = NULL; }"""
        new = """    for (int k = 0; k < ECHO_NENTRY; k++) { free(p->et[k].e); p->et[k].e = NULL; }
    for (int k = 0; k < ECHO_NFLAT; k++) { free(p->ft[k].s); p->ft[k].s = NULL; }"""
        assert old in c  # free already safe on NULL
    open(hp, "w").write(h)
    open(cp, "w").write(c)


def build(name):
    d = os.path.join(HERE, "variants", name)
    cfg = VARIANTS[name]
    env = dict(os.environ)
    env["CFLAGS"] = " ".join(cfg["flags"])
    run(["make", "-s", "clean"], cwd=d, env=env)
    out = run(["make", "-s", "echo_mem", "memprobe"], cwd=d, env=env)
    return d


def measure(name):
    d = os.path.join(HERE, "variants", name)
    exe = os.path.join(d, "echo_mem")
    probe = os.path.join(d, "memprobe")
    env = dict(os.environ)
    env["CFLAGS"] = " ".join(VARIANTS[name]["flags"])
    # Memory at init (no input coding): exact requested bytes via wrapped malloc.
    memout = run([probe], cwd=d).stdout
    init_m = re.search(r"init allocations: (\d+) calls=(\d+) total=(\d+) B", memout)
    fixed = int(init_m.group(3))
    # RSS after coding the largest corpus (all tables touched).
    rssout = run([probe, os.path.join(ROOT, "tele2.txt")], cwd=d).stdout
    rss_m = re.search(r"after encode\s+VmSize=\s*(\d+) KiB VmRSS=\s*(\d+) KiB", rssout)
    rss = int(rss_m.group(2)) if rss_m else None
    sizes = {}
    for fn in CORPORA:
        path = os.path.join(ROOT, fn)
        enc = os.path.join(WORK, f"{name}_{fn}.enc")
        dec = os.path.join(WORK, f"{name}_{fn}.dec")
        run([exe, "enc", path, enc], cwd=d)
        run([exe, "dec", enc, dec], cwd=d)
        with open(path, "rb") as f, open(dec, "rb") as g:
            ok = f.read() == g.read()
        if not ok:
            raise RuntimeError(f"ROUND TRIP FAILED {name} {fn}")
        sizes[fn] = os.path.getsize(enc)
    return dict(name=name, fixed=fixed, rss_kib=rss, sizes=sizes,
                total=sum(sizes.values()), memraw=memout)


def main():
    args = sys.argv[1:]
    do_build = "--build" in args or "--all" in args
    do_measure = "--measure" in args or "--all" in args or not (("--build" in args) or ("--measure" in args))
    names = [a for a in args if not a.startswith("--")]
    if not names:
        names = list(VARIANTS)
    results = []
    for name in names:
        if do_build:
            print(f"BUILD {name}", flush=True)
            patch_variant(name, VARIANTS[name])
            build(name)
        if do_measure:
            r = measure(name)
            results.append(r)
            print(f"{name:22} fixed={r['fixed']:>9,} B ({r['fixed']/1048576:5.2f} MiB) "
                  f"rss={r['rss_kib']:>6} KiB total={r['total']:>8,} B "
                  + " ".join(f"{k[:5]}={v}" for k, v in r["sizes"].items()),
                  flush=True)
    if do_measure:
        path = os.path.join(HERE, "measurements.json")
        merged = {}
        if os.path.exists(path):
            try:
                merged = {r["name"]: r for r in json.load(open(path))}
            except (ValueError, KeyError):
                merged = {}
        for r in results:
            merged[r["name"]] = r
        with open(path, "w") as f:
            json.dump([merged[k] for k in sorted(merged)], f, indent=2)


if __name__ == "__main__":
    main()
