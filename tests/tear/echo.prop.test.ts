import { expect } from "bun:test";
import { gen, property } from "@anomaly/tear/pbt";
import { propTest } from "@anomaly/tear/pbt/bun";
import { mkdtempSync, writeFileSync, readFileSync, rmSync } from "node:fs";
import { execFileSync } from "node:child_process";
import { tmpdir } from "node:os";
import { join } from "node:path";

const ECHO = process.env.ECHO_BIN ?? join(import.meta.dir, "../../echo");
const PROFILES = [
  "auto", "max", "fast", "lite", "byte", "lz", "turbo", "zfast",
  "local", "raw", "small", "numeric", "delta", "varint",
];

propTest(
  "enc/dec round-trips for every profile",
  property(
    gen.array(gen.int({ min: 0, max: 255 }), { maxLength: 96 }),
    gen.constantFrom(...PROFILES),
    (bytes, profile, cx) => {
      cx.collect(`len=${bytes.length}`);
      cx.collect(profile);
      const dir = mkdtempSync(join(tmpdir(), "echo-pbt-"));
      try {
        const inp = join(dir, "in.bin");
        writeFileSync(inp, Buffer.from(bytes));
        const enc = join(dir, "out.enc");
        execFileSync(ECHO, ["enc", inp, enc, profile], { stdio: "ignore" });
        const dec = join(dir, "out.dec");
        execFileSync(ECHO, ["dec", enc, dec], { stdio: "ignore" });
        expect(readFileSync(dec).equals(Buffer.from(bytes))).toBe(true);
      } finally {
        rmSync(dir, { recursive: true, force: true });
      }
    },
  ),
);

propTest(
  "senc2/sdec2 session round-trips across message sizes, sync and FEC",
  property(
    gen.array(gen.int({ min: 0, max: 255 }), { maxLength: 400 }),
    gen.constantFrom(16, 64, 512),
    gen.constantFrom(0, 1, 50),
    gen.constantFrom("none", "fec", "fecm", "fecq", "fecma", "chdr"),
    (bytes, msg, sync, fecMode, cx) => {
      cx.collect(`len=${bytes.length}`);
      cx.collect(fecMode);
      const fecArgs: string[] =
        fecMode === "none" ? [] :
        fecMode === "chdr" ? ["chdr"] :
        fecMode === "fecma" ? ["fecma", "20"] :
        [fecMode, "8"];
      const args = ["senc2", String(msg), "fast", "sync", String(sync), ...fecArgs];
      const dir = mkdtempSync(join(tmpdir(), "echo-sess-"));
      try {
        const enc = execFileSync(ECHO, args, { input: Buffer.from(bytes), stdio: ["pipe", "pipe", "ignore"] });
        const dec = execFileSync(ECHO, ["sdec2"], { input: enc, stdio: ["pipe", "pipe", "ignore"] });
        expect(dec.equals(Buffer.from(bytes))).toBe(true);
      } finally {
        rmSync(dir, { recursive: true, force: true });
      }
    },
  ),
);


// Boundary sizes: frame/header/block edges are where off-by-one bugs live.
const BOUNDARY = [0, 1, 2, 3, 7, 8, 15, 16, 31, 32, 63, 64, 95, 96, 127, 255, 256,
  511, 512, 1023, 1024, 2047, 2048, 4095, 4096, 4097];

propTest(
  "round-trips at boundary sizes for every profile",
  property(
    gen.constantFrom(...BOUNDARY),
    gen.int({ min: 1, max: 255 }),
    gen.constantFrom(...PROFILES),
    (len, fill, profile, cx) => {
      cx.collect(`len=${len}`);
      cx.collect(profile);
      const bytes = Buffer.alloc(len, fill);
      const dir = mkdtempSync(join(tmpdir(), "echo-bnd-"));
      try {
        const inp = join(dir, "in.bin");
        writeFileSync(inp, bytes);
        const enc = join(dir, "out.enc");
        execFileSync(ECHO, ["enc", inp, enc, profile], { stdio: "ignore" });
        const dec = join(dir, "out.dec");
        execFileSync(ECHO, ["dec", enc, dec], { stdio: "ignore" });
        expect(readFileSync(dec).equals(bytes)).toBe(true);
      } finally {
        rmSync(dir, { recursive: true, force: true });
      }
    },
  ),
);

// Robustness: the decoder must never crash (signal) or hang on corrupted
// streams - it may reject them (nonzero exit) or accept them.
import { spawnSync } from "node:child_process";

propTest(
  "dec never crashes on mutated streams",
  property(
    gen.array(gen.int({ min: 0, max: 255 }), { maxLength: 64 }),
    gen.constantFrom(...PROFILES),
    gen.int({ min: 1, max: 4 }),
    gen.int({ min: 0, max: 65535 }),
    (bytes, profile, nmut, seed, cx) => {
      cx.collect(profile);
      const dir = mkdtempSync(join(tmpdir(), "echo-mut-"));
      try {
        const inp = join(dir, "in.bin");
        writeFileSync(inp, Buffer.from(bytes));
        const enc = join(dir, "out.enc");
        const e = spawnSync(ECHO, ["enc", inp, enc, profile], { timeout: 20000 });
        if (e.status !== 0) return; // empty/short edge handled elsewhere
        const buf = readFileSync(enc);
        let s = seed >>> 0;
        for (let i = 0; i < nmut && buf.length > 0; i++) {
          s = (s * 1103515245 + 12345) >>> 0;
          buf[s % buf.length] ^= 1 << (s >>> 28);
        }
        const mut = join(dir, "mut.enc");
        writeFileSync(mut, buf);
        const d = spawnSync(ECHO, ["dec", mut, join(dir, "d.out")], { timeout: 20000 });
        expect(d.signal, "no-crash").toBe(null);
        expect(d.status === 0 || d.status === 1, "clean-exit").toBe(true);
      } finally {
        rmSync(dir, { recursive: true, force: true });
      }
    },
  ),
);

propTest(
  "encode is deterministic",
  property(
    gen.array(gen.int({ min: 0, max: 255 }), { maxLength: 128 }),
    gen.constantFrom(...PROFILES),
    (bytes, profile) => {
      const dir = mkdtempSync(join(tmpdir(), "echo-det-"));
      try {
        const inp = join(dir, "in.bin");
        writeFileSync(inp, Buffer.from(bytes));
        const a = join(dir, "a.enc"), b = join(dir, "b.enc");
        execFileSync(ECHO, ["enc", inp, a, profile], { stdio: "ignore" });
        execFileSync(ECHO, ["enc", inp, b, profile], { stdio: "ignore" });
        expect(readFileSync(a).equals(readFileSync(b)), "deterministic").toBe(true);
      } finally {
        rmSync(dir, { recursive: true, force: true });
      }
    },
  ),
);

propTest(
  "sdec2 never crashes on mutated session streams",
  property(
    gen.array(gen.int({ min: 0, max: 255 }), { maxLength: 300 }),
    gen.constantFrom(16, 64, 512),
    gen.constantFrom("none", "fec", "fecq", "fecma"),
    gen.int({ min: 1, max: 4 }),
    gen.int({ min: 0, max: 65535 }),
    (bytes, msg, fecMode, nmut, seed) => {
      const fecArgs: string[] =
        fecMode === "none" ? [] :
        fecMode === "fecma" ? ["fecma", "20"] : [fecMode, "8"];
      const enc = spawnSync(ECHO, ["senc2", String(msg), "fast", "sync", "1", ...fecArgs],
        { input: Buffer.from(bytes), timeout: 20000 });
      if (enc.status !== 0 || !enc.stdout || enc.stdout.length === 0) return;
      const buf = Buffer.from(enc.stdout);
      let s = seed >>> 0;
      for (let i = 0; i < nmut; i++) {
        s = (s * 1103515245 + 12345) >>> 0;
        buf[s % buf.length] ^= (1 << (s >>> 28)) & 0xff;
      }
      const d = spawnSync(ECHO, ["sdec2"], { input: buf, timeout: 20000 });
      expect(d.signal, "no-crash").toBe(null);
      expect(d.status === 0 || d.status === 1, "clean-exit").toBe(true);
    },
  ),
);

propTest(
  "parallel containers round-trip and are deterministic across thread counts",
  property(
    gen.array(gen.int({ min: 0, max: 255 }), { maxLength: 512 }),
    gen.constantFrom(1, 2, 4),
    (bytes, threads) => {
      const dir = mkdtempSync(join(tmpdir(), "echo-par-"));
      try {
        const inp = join(dir, "in.bin");
        writeFileSync(inp, Buffer.from(bytes));
        const out = join(dir, "p.enc");
        execFileSync(ECHO, ["encpt", inp, out, String(threads)], { stdio: "ignore" });
        const dec = join(dir, "p.dec");
        execFileSync(ECHO, ["decpt", out, dec], { stdio: "ignore" });
        expect(readFileSync(dec).equals(Buffer.from(bytes)), "encpt-roundtrip").toBe(true);
        const out4 = join(dir, "p4.enc");
        execFileSync(ECHO, ["encpt", inp, out4, "4"], { stdio: "ignore" });
        expect(readFileSync(out).equals(readFileSync(out4)), "deterministic").toBe(true);
      } finally {
        rmSync(dir, { recursive: true, force: true });
      }
    },
  ),
);
