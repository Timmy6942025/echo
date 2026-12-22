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
  "local", "raw", "small", "numeric", "delta", "varint", "helix:64",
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
    gen.constantFrom("none", "fec", "fecm", "fecq", "fecma", "chdr", "chdr4"),
    (bytes, msg, sync, fecMode, cx) => {
      cx.collect(`len=${bytes.length}`);
      cx.collect(fecMode);
      const fecArgs: string[] =
        fecMode === "none" ? [] :
        fecMode === "chdr" ? ["chdr"] :
        fecMode === "chdr4" ? ["chdr4"] :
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

propTest(
  "helix v5 containers round-trip across codecs and thread counts",
  property(
    gen.array(gen.int({ min: 0, max: 255 }), { maxLength: 8192 }),
    gen.constantFrom("helix:4", "helix:4:elza:2", "helix:4:elza:2:1", "helix:4:cm:2"),
    gen.constantFrom(1, 2, 4),
    (bytes, profile, threads) => {
      const dir = mkdtempSync(join(tmpdir(), "echo-v5-"));
      try {
        const inp = join(dir, "in.bin");
        writeFileSync(inp, Buffer.from(bytes));
        const enc = join(dir, "v5.enc");
        execFileSync(ECHO, ["enc", inp, enc, profile], { stdio: "ignore" });
        const dec = join(dir, "v5.dec");
        execFileSync(ECHO, ["dec", enc, dec, String(threads)], { stdio: "ignore" });
        expect(readFileSync(dec).equals(Buffer.from(bytes)), "v5-roundtrip").toBe(true);
        const enc2 = join(dir, "v5b.enc");
        execFileSync(ECHO, ["enc", inp, enc2, profile], { stdio: "ignore" });
        expect(readFileSync(enc).equals(readFileSync(enc2)), "deterministic").toBe(true);
      } finally {
        rmSync(dir, { recursive: true, force: true });
      }
    },
  ),
);

propTest(
  "helix v5 compressed streams never crash on mutation",
  property(
    gen.int({ min: 1, max: 4 }),
    gen.int({ min: 0, max: 65535 }),
    (nmut, seed) => {
      const dir = mkdtempSync(join(tmpdir(), "echo-v5mut-"));
      try {
        const inp = join(dir, "in.bin");
        const data = Buffer.alloc(6000);
        for (let i = 0; i < data.length; i++) data[i] = (i * 29 + 5) & 0xff;
        writeFileSync(inp, data);
        const enc = join(dir, "v5.enc");
        execFileSync(ECHO, ["enc", inp, enc, "helix:4:elza:2"], { stdio: "ignore" });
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

// ---------------------------------------------------------------------------
// Model-based loss/resync property for the ESP/2 session layer.
//
// The decoder's contract after a sequence gap: drop everything until the next
// SYNC frame, reset the model there, and continue.  We encode a multi-message
// session, delete one or two wire frames, and compare the decoder's output
// with an independent model of that contract (the same state machine as
// tests/stream_fuzz.py's expected_after_drop, for the v2 wire format).
type LossFrame = { start: number; end: number; seq: number; flags: number };

function readVarintLoss(buf: Buffer, pos: number): [number, number] {
  let v = 0, shift = 0, i = 0;
  for (;;) {
    const b = buf[pos + i];
    i++;
    v += (b & 0x7f) * 2 ** shift;
    if ((b & 0x80) === 0) return [v, i];
    shift += 7;
  }
}

// ESP/2 long header (no `chdr`): 10 bytes, then varint plain/clen, payload,
// optional CRC32C (robust wire only) and optional digest.
function parseFramesLoss(stream: Buffer): LossFrame[] {
  const frames: LossFrame[] = [];
  let pos = 0;
  while (pos < stream.length) {
    const start = pos;
    if (stream[pos] !== 0xec) throw new Error(`bad magic at ${pos}`);
    const flags = stream[pos + 1] & 0x0f;
    const seq = stream.readUInt32BE(pos + 2);
    pos += 10;
    const [, n1] = readVarintLoss(stream, pos);
    pos += n1;
    const [clen, n2] = readVarintLoss(stream, pos);
    pos += n2;
    pos += clen;
    if (flags & 0x02) pos += 4;
    if (flags & 0x08) pos += 8;
    frames.push({ start, end: pos, seq, flags });
  }
  return frames;
}

// Mirror of the decoder state machine: a seq gap enters "lost" until SYNC.
function expectedAfterDropLoss(messages: Buffer[], frames: LossFrame[], dropped: Set<number>): Buffer {
  const kept: Buffer[] = [];
  let seq = 0;
  let lost = false;
  for (let i = 0; i < frames.length; i++) {
    const f = frames[i];
    if (dropped.has(i)) continue;
    if (f.flags & 0x01) {
      lost = false;
      seq = f.seq;
    } else if (lost) {
      continue;
    } else if (f.seq !== seq) {
      lost = true;
      continue;
    }
    kept.push(messages[i]);
    seq++;
  }
  return Buffer.concat(kept);
}

propTest(
  "senc2/sdec2 loss recovery matches the SYNC-reset model",
  property(
    gen.array(gen.int({ min: 0, max: 255 }), { maxLength: 320 }),
    gen.constantFrom(16, 64, 128),
    gen.constantFrom(1, 2, 5),
    gen.int({ min: 0, max: 65535 }),
    (bytes, msg, sync, seed, cx) => {
      const data = Buffer.from(bytes);
      const stream = execFileSync(ECHO, ["senc2", String(msg), "fast", "sync", String(sync)],
        { input: data, stdio: ["pipe", "pipe", "ignore"] }) as Buffer;
      const frames = parseFramesLoss(stream);
      if (frames.length === 0) return;
      const messages = Array.from({ length: frames.length }, (_, i) =>
        data.subarray(i * msg, Math.min((i + 1) * msg, data.length)));
      const dropped = new Set<number>([seed % frames.length]);
      if (frames.length > 1 && seed % 3 === 0)
        dropped.add((seed * 7 + 3) % frames.length);
      cx.collect(`frames=${frames.length}`);
      cx.collect(`dropped=${dropped.size}`);
      const trimmed = Buffer.concat(frames
        .filter((_, i) => !dropped.has(i))
        .map((f) => stream.subarray(f.start, f.end)));
      const out = execFileSync(ECHO, ["sdec2"],
        { input: trimmed, stdio: ["pipe", "pipe", "ignore"] }) as Buffer;
      expect(out.equals(expectedAfterDropLoss(messages, frames, dropped)),
        `loss model, dropped=[${[...dropped]}]`).toBe(true);
    },
  ),
);

// ---------------------------------------------------------------------------
// FEC single-loss repair.
//
// ESP/2 parity frames (docs/SPEC.md, "ESP/2 XOR parity"): one parity frame per
// group of K data frames, stream 0xFFFF and profile 0xFE (fec), 0xFC/0xFB
// (fecm/fecq P/Q).  The decoder keeps the group's wire frames and, when exactly
// one member is missing, rebuilds that frame and feeds it through the normal
// receive path.  Verified against the shipped binary: dropping one non-SYNC
// data frame from a group whose parity is present restores the *full* original
// output for fec and fecq whenever the parity lands before the next SYNC, so
// the sync intervals here are multiples of the group size (or 0 = never).
type ESP2Frame = LossFrame & { stream: number; profile: number };

function parseFramesESP2(stream: Buffer): ESP2Frame[] {
  const frames: ESP2Frame[] = [];
  let pos = 0;
  while (pos < stream.length) {
    const start = pos;
    if (stream[pos] !== 0xec) throw new Error(`bad magic at ${pos}`);
    const flags = stream[pos + 1] & 0x0f;
    const seq = stream.readUInt32BE(pos + 2);
    const streamId = stream.readUInt16BE(pos + 6);
    const profile = stream[pos + 8];
    pos += 10;
    const [, n1] = readVarintLoss(stream, pos);
    pos += n1;
    const [clen, n2] = readVarintLoss(stream, pos);
    pos += n2;
    pos += clen;
    if (flags & 0x02) pos += 4;
    if (flags & 0x08) pos += 8;
    frames.push({ start, end: pos, seq, flags, stream: streamId, profile });
  }
  return frames;
}

propTest(
  "FEC repairs one lost data frame per parity group",
  property(
    gen.array(gen.int({ min: 0, max: 255 }), { minLength: 64, maxLength: 200 }),
    gen.constantFrom(16, 64, 128),
    gen.constantFrom(0, 8, 16, 32, 64),
    gen.constantFrom("fec", "fecq"),
    (bytes, msg, sync, fecMode, cx) => {
      const data = Buffer.from(bytes);
      if (data.length === 0) return;
      cx.collect(fecMode);
      cx.collect(`sync=${sync}`);
      const enc = execFileSync(
        ECHO,
        ["senc2", String(msg), "fast", "sync", String(sync), fecMode, "8"],
        { input: data, stdio: ["pipe", "pipe", "ignore"] },
      ) as Buffer;
      const frames = parseFramesESP2(enc);

      // First parity frame that closes a non-empty group.
      const group: number[] = [];
      let parity = -1;
      for (let i = 0; i < frames.length && parity < 0; i++) {
        if (frames[i].stream === 0xffff) {
          if (group.length > 0) parity = i;
        } else {
          group.push(i);
        }
      }
      if (parity < 0) return;
      const victim = group.find((i) => (frames[i].flags & 0x01) === 0);
      if (victim === undefined) return;
      cx.collect(`frames=${frames.length}`);
      cx.collect(`parityProfile=0x${frames[parity].profile.toString(16)}`);

      const trimmed = Buffer.concat(
        frames.filter((_, i) => i !== victim).map((f) => enc.subarray(f.start, f.end)),
      );
      const out = execFileSync(ECHO, ["sdec2"], {
        input: trimmed,
        stdio: ["pipe", "pipe", "ignore"],
      }) as Buffer;
      expect(
        out.equals(data),
        `repair after dropping seq ${frames[victim].seq} ` +
          `(${fecMode}, msg=${msg}, sync=${sync})`,
      ).toBe(true);
    },
  ),
);

// ---------------------------------------------------------------------------
// Predictor reset/reuse.
//
// sync 1 resets the model before every frame; sync 0 keeps one model after the
// initial SYNC.  Both must round-trip and encode deterministically.  Two
// streams concatenated into one sdec2 process: the second restarts at seq 0,
// which is old for the running decoder, so it is ignored rather than reusing
// (and corrupting) the first stream's predictor state.  After a lost frame the
// decoder discards until the next SYNC; after truncation it emits a prefix and
// must not crash.
propTest(
  "predictor reset: sync 1 vs 0, stream reuse, resync after loss/truncation",
  property(
    gen.array(gen.int({ min: 0, max: 255 }), { minLength: 300, maxLength: 600 }),
    gen.constantFrom(64, 128, 512),
    gen.constantFrom(0, 1),
    gen.int({ min: 0, max: 65535 }),
    (bytes, msg, sync, seed, cx) => {
      const data = Buffer.from(bytes);
      if (data.length === 0) return;
      cx.collect(`sync=${sync}`);
      cx.collect(`msg=${msg}`);
      const args = ["senc2", String(msg), "fast", "sync", String(sync)];
      const enc = execFileSync(ECHO, args, {
        input: data,
        stdio: ["pipe", "pipe", "ignore"],
      }) as Buffer;
      const enc2 = execFileSync(ECHO, args, {
        input: data,
        stdio: ["pipe", "pipe", "ignore"],
      }) as Buffer;
      expect(enc2.equals(enc), "encode is deterministic").toBe(true);

      const frames = parseFramesESP2(enc);
      const syncFlags = frames.filter((f) => f.flags & 0x01).length;
      expect(
        syncFlags,
        sync === 1 ? "every frame is SYNC" : "only the first frame is SYNC",
      ).toBe(sync === 1 ? frames.length : 1);

      const plain = execFileSync(ECHO, ["sdec2"], {
        input: enc,
        stdio: ["pipe", "pipe", "ignore"],
      }) as Buffer;
      expect(plain.equals(data), "round-trip").toBe(true);

      // Two senc2 streams back-to-back through one sdec2 process (enc2 is an
      // independent encoding of the same data, so it restarts at seq 0).
      const combined = spawnSync(ECHO, ["sdec2"], {
        input: Buffer.concat([enc, enc2]),
        timeout: 20000,
      });
      expect(combined.signal, "no-crash on concatenated streams").toBe(null);
      expect(combined.stdout.equals(data), "second stream does not corrupt the first").toBe(true);

      // Lose one frame: output must match the independent SYNC-reset model.
      if (frames.length > 1) {
        const drop = 1 + (seed % (frames.length - 1));
        const messages = frames.map((_, i) =>
          data.subarray(i * msg, Math.min((i + 1) * msg, data.length)));
        const trimmed = Buffer.concat(
          frames.filter((_, i) => i !== drop).map((f) => enc.subarray(f.start, f.end)),
        );
        const lost = spawnSync(ECHO, ["sdec2"], { input: trimmed, timeout: 20000 });
        expect(lost.signal, "no-crash after loss").toBe(null);
        expect(
          lost.stdout.equals(expectedAfterDropLoss(messages, frames, new Set([drop]))),
          `resync at next SYNC after dropping seq ${frames[drop].seq}`,
        ).toBe(true);
      }

      // Truncate at a frame boundary or inside the final frame (alternating by
      // seed): no crash, clean exit, and the output is a prefix of the input.
      const cut = seed % 2 === 0 ? frames[seed % frames.length].start : enc.length - 3;
      const t = spawnSync(ECHO, ["sdec2"], { input: enc.subarray(0, cut), timeout: 20000 });
      expect(t.signal, "no-crash on truncated stream").toBe(null);
      expect(t.status === 0 || t.status === 1, "clean exit on truncated stream").toBe(true);
      expect(
        data.subarray(0, t.stdout.length).equals(t.stdout),
        `truncated output is a prefix (cut=${cut})`,
      ).toBe(true);
    },
  ),
);
