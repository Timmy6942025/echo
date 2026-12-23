// B0 research-infrastructure properties: PTB1 block independence at real
// split sizes, structured ESP/2 frame corruption, a stateful ESP/2 session
// model, and roundtrip + corruption coverage for every shipped codec.
import { expect, test } from "bun:test";
import { gen, property } from "@anomaly/tear/pbt";
import { propTest } from "@anomaly/tear/pbt/bun";
import { mkdtempSync, writeFileSync, readFileSync, rmSync } from "node:fs";
import { execFileSync, spawnSync } from "node:child_process";
import { tmpdir } from "node:os";
import { join } from "node:path";

const ECHO = process.env.ECHO_BIN ?? join(import.meta.dir, "../../echo");

function withTmp<T>(prefix: string, fn: (dir: string) => T): T {
  const dir = mkdtempSync(join(tmpdir(), prefix));
  try {
    return fn(dir);
  } finally {
    rmSync(dir, { recursive: true, force: true });
  }
}

function runEcho(args: string[], input?: Buffer): Buffer {
  return execFileSync(ECHO, args, {
    input,
    stdio: input ? ["pipe", "pipe", "ignore"] : ["ignore", "pipe", "ignore"],
    maxBuffer: 64 * 1024 * 1024,
  }) as Buffer;
}

function runClean(args: string[], input?: Buffer) {
  const r = spawnSync(ECHO, args, {
    input,
    timeout: 20000,
    maxBuffer: 64 * 1024 * 1024,
  });
  expect(r.signal, "no crash").toBe(null);
  expect(r.status === 0 || r.status === 1, "clean exit").toBe(true);
  return { status: r.status, stdout: r.stdout ?? Buffer.alloc(0), stderr: r.stderr ?? Buffer.alloc(0) };
}

// ---------------------------------------------------------------------------
// Varints and ESP/2 frame parsing (v2 fixed, v3 compact, v4 lean headers).
// ---------------------------------------------------------------------------

function readVarint(buf: Buffer, pos: number): [number, number] {
  let v = 0;
  let shift = 0;
  let i = 0;
  while (i < 10) {
    if (pos + i >= buf.length) throw new Error("truncated varint");
    const b = buf[pos + i];
    i++;
    v += (b & 0x7f) * 2 ** shift;
    if (v > 1 << 28) throw new Error("varint too large");
    if ((b & 0x80) === 0) return [v, i];
    shift += 7;
  }
  throw new Error("varint too long");
}

function encodeVarint(v: number): Buffer {
  const out: number[] = [];
  do {
    let b = v & 0x7f;
    v = Math.floor(v / 128);
    if (v) b |= 0x80;
    out.push(b);
  } while (v);
  return Buffer.from(out);
}

type Frame = {
  start: number;
  end: number;
  version: 2 | 3 | 4;
  flags: number;
  seq: number;
  stream: number;
  profile: number;
  lanes: number;
  plainLen: number;
  clen: number;
  payloadOff: number;
  headerEnd: number;
  seqOff: number;
  seqLen: number;
  streamOff: number;
  streamLen: number;
  profileOff: number;
  flagsOff: number;
  plainLenOff: number;
  plainLenLen: number;
  clenOff: number;
  clenLen: number;
  crcOff: number;
  digestOff: number;
  raw: Buffer;
};

function parseFrame(buf: Buffer, start = 0): Frame {
  let pos = start;
  let version: 2 | 3 | 4;
  let flags: number;
  let seq = 0;
  let stream = 0;
  let profile = 0;
  let lanes = 1;
  let seqOff = 0;
  let seqLen = 0;
  let streamOff = 0;
  let streamLen = 0;
  let profileOff = -1;
  let flagsOff = start;
  if (buf[pos] === 0xec) {
    if (pos + 1 >= buf.length) throw new Error("truncated header");
    const ver = buf[pos + 1] >> 4;
    flags = buf[pos + 1] & 0x0f;
    flagsOff = start + 1;
    if (ver === 2) {
      version = 2;
      if (pos + 10 > buf.length) throw new Error("truncated v2 header");
      seqOff = start + 2;
      seqLen = 4;
      seq = buf.readUInt32BE(seqOff);
      streamOff = start + 6;
      streamLen = 2;
      stream = buf.readUInt16BE(streamOff);
      profileOff = start + 8;
      profile = buf[profileOff];
      lanes = (buf[start + 9] & 3) + 1;
      pos = start + 10;
    } else if (ver === 3) {
      version = 3;
      pos = start + 2;
      seqOff = pos;
      let n: number;
      [seq, n] = readVarint(buf, pos);
      seqLen = n;
      pos += n;
      streamOff = pos;
      [stream, n] = readVarint(buf, pos);
      streamLen = n;
      pos += n;
      if (pos >= buf.length) throw new Error("truncated v3 header");
      profileOff = pos;
      const pb = buf[pos++];
      profile = pb & 31;
      lanes = ((pb >> 5) & 3) + 1;
    } else {
      throw new Error(`bad version ${ver}`);
    }
  } else if ((buf[pos] & 0xf0) === 0xc0 || (buf[pos] & 0xf0) === 0xd0) {
    version = 4;
    flags = buf[pos] & 0x0f;
    flagsOff = start;
    const ext = (buf[pos] & 0xf0) === 0xd0;
    pos = start + 1;
    if (ext) {
      if (pos >= buf.length) throw new Error("truncated v4 profile");
      profileOff = pos;
      const pb = buf[pos++];
      profile = pb & 31;
      lanes = ((pb >> 5) & 3) + 1;
    } else {
      profile = 0;
      lanes = 1;
    }
    seqOff = pos;
    let n: number;
    [seq, n] = readVarint(buf, pos);
    seqLen = n;
    pos += n;
    streamOff = pos;
    [stream, n] = readVarint(buf, pos);
    streamLen = n;
    pos += n;
  } else {
    throw new Error(`bad magic 0x${buf[pos].toString(16)} at ${pos}`);
  }
  const headerEnd = pos;
  const plainLenOff = pos;
  let plainLen: number;
  let n1: number;
  [plainLen, n1] = readVarint(buf, pos);
  pos += n1;
  const clenOff = pos;
  let clen: number;
  let n2: number;
  [clen, n2] = readVarint(buf, pos);
  pos += n2;
  if (plainLen > 1 << 28 || clen > 1 << 28) throw new Error("length range");
  const payloadOff = pos;
  pos += clen;
  let crcOff = -1;
  let digestOff = -1;
  if (flags & 0x02) {
    crcOff = pos;
    pos += 4;
  }
  if (flags & 0x08) {
    digestOff = pos;
    pos += 8;
  }
  if (pos > buf.length) throw new Error("truncated frame");
  return {
    start,
    end: pos,
    version,
    flags,
    seq,
    stream,
    profile,
    lanes,
    plainLen,
    clen,
    payloadOff,
    headerEnd,
    seqOff,
    seqLen,
    streamOff,
    streamLen,
    profileOff,
    flagsOff,
    plainLenOff,
    plainLenLen: n1,
    clenOff,
    clenLen: n2,
    crcOff,
    digestOff,
    raw: buf.subarray(start, pos),
  };
}

function parseFrames(buf: Buffer): Frame[] {
  const frames: Frame[] = [];
  let pos = 0;
  while (pos < buf.length) {
    const f = parseFrame(buf, pos);
    frames.push(f);
    pos = f.end;
  }
  return frames;
}

function isParity(f: { profile: number }): boolean {
  return f.profile === 0xfe || f.profile === 0xfc || f.profile === 0xfb;
}

// ---------------------------------------------------------------------------
// PTB1 parallel container: block independence at real split sizes.
// ---------------------------------------------------------------------------

const PT_MINBLK = 256 * 1024;

function expectedPtGeometry(len: number, threads: number) {
  let nb = 1;
  if (len >= 2 * PT_MINBLK) {
    nb = Math.ceil(len / PT_MINBLK);
    if (nb > threads) nb = threads;
    if (nb > 64) nb = 64;
  }
  const bs = Math.ceil(len / nb);
  return { nb, bs };
}

type PtBlock = { clen: number; rlen: number; off: number };

function parsePtb1(buf: Buffer) {
  if (buf.length < 12 || buf.toString("latin1", 0, 4) !== "PTB1") {
    throw new Error("bad PTB1 magic");
  }
  const nb = buf.readUInt32BE(4);
  const total = buf.readUInt32BE(8);
  if (nb === 0 || nb > 64) throw new Error(`bad PTB1 block count ${nb}`);
  if (buf.length < 12 + 8 * nb) throw new Error("truncated PTB1 header");
  const blocks: PtBlock[] = [];
  let off = 12 + 8 * nb;
  for (let i = 0; i < nb; i++) {
    const clen = buf.readUInt32BE(12 + 8 * i);
    const rlen = buf.readUInt32BE(16 + 8 * i);
    if (clen === 0) throw new Error(`PTB1 block ${i} has clen 0`);
    blocks.push({ clen, rlen, off });
    off += clen;
  }
  if (off !== buf.length) throw new Error(`PTB1 length mismatch ${off} != ${buf.length}`);
  return { nb, total, blocks };
}

function makePtb1Single(block: PtBlock, payload: Buffer): Buffer {
  const hdr = Buffer.alloc(12 + 8);
  hdr.write("PTB1", 0, "latin1");
  hdr.writeUInt32BE(1, 4);
  hdr.writeUInt32BE(block.rlen, 8);
  hdr.writeUInt32BE(block.clen, 12);
  hdr.writeUInt32BE(block.rlen, 16);
  return Buffer.concat([hdr, payload]);
}

function makePtData(len: number, seed: number): Buffer {
  const pat = Buffer.alloc(256);
  for (let i = 0; i < 256; i++) pat[i] = (i * 37 + seed) & 0xff;
  const out = Buffer.allocUnsafe(len);
  for (let i = 0; i < len; i++) out[i] = pat[(i + (i >> 12)) & 255];
  return out;
}

propTest(
  "PTB1 blocks decode independently at real split sizes",
  property(
    gen.constantFrom(512 * 1024, 512 * 1024 + 1, 768 * 1024, 1024 * 1024),
    gen.constantFrom(1, 2, 3, 4),
    gen.int({ min: 0, max: 65535 }),
    (len, threads, seed, cx) => {
      const data = makePtData(len, seed);
      const { nb, bs } = expectedPtGeometry(len, threads);
      cx.collect(`len=${len}`);
      cx.collect(`threads=${threads}`);
      cx.collect(`nb=${nb}`);
      withTmp("echo-ptb-", (dir) => {
        const inp = join(dir, "in.bin");
        writeFileSync(inp, data);
        const enc = join(dir, "c.ptb");
        runEcho(["encpt", inp, enc, String(threads)]);
        const container = readFileSync(enc);
        const parsed = parsePtb1(container);
        expect(parsed.nb, "block count follows the split rule").toBe(nb);
        expect(parsed.total, "total raw length").toBe(len);
        let sum = 0;
        for (let i = 0; i < nb; i++) {
          const off = i * bs;
          const rlen = Math.min(bs, len - off);
          expect(parsed.blocks[i].rlen, `block ${i} raw length`).toBe(rlen);
          sum += parsed.blocks[i].rlen;
        }
        expect(sum, "raw lengths sum to total").toBe(len);

        const dec = join(dir, "d.out");
        runEcho(["decpt", enc, dec]);
        expect(readFileSync(dec).equals(data), "full container roundtrip").toBe(true);

        // One block per case decodes from its own compressed bytes alone;
        // the deterministic test below covers every block of a 4-block
        // container.
        const bi = seed % nb;
        const b = parsed.blocks[bi];
        const single = join(dir, `b${bi}.ptb`);
        writeFileSync(single, makePtb1Single(b, container.subarray(b.off, b.off + b.clen)));
        const out = join(dir, `b${bi}.out`);
        runEcho(["decpt", single, out]);
        const off = bi * bs;
        const rlen = Math.min(bs, len - off);
        expect(
          readFileSync(out).equals(data.subarray(off, off + rlen)),
          `block ${bi} decodes independently`,
        ).toBe(true);

        if (seed % 2 === 0) {
          const enc2 = join(dir, "c2.ptb");
          runEcho(["encpt", inp, enc2, String(threads)]);
          expect(readFileSync(enc2).equals(container), "deterministic for a thread count").toBe(true);
        }

        if (threads !== 4 && seed % 4 === 0) {
          const enc4 = join(dir, "c4.ptb");
          runEcho(["encpt", inp, enc4, "4"]);
          const p4 = parsePtb1(readFileSync(enc4));
          expect(p4.nb, "4-thread split").toBe(expectedPtGeometry(len, 4).nb);
          const dec4 = join(dir, "d4.out");
          runEcho(["decpt", enc4, dec4]);
          expect(readFileSync(dec4).equals(data), "cross-thread roundtrip").toBe(true);
        }

        if (nb > 1 && seed % 3 === 0) {
          // Header corruption is rejected cleanly; a sibling block still
          // decodes from its own bytes.
          const bad = Buffer.from(container);
          bad.writeUInt32BE(0, 12); // block 0 clen = 0
          const badPath = join(dir, "bad.ptb");
          writeFileSync(badPath, bad);
          const r = spawnSync(ECHO, ["decpt", badPath, join(dir, "bad.out")], { timeout: 20000 });
          expect(r.signal, "no crash on corrupt PTB1").toBe(null);
          expect(r.status, "corrupt PTB1 rejected").not.toBe(0);

          const b1 = parsed.blocks[1];
          const single1 = join(dir, "b1ok.ptb");
          writeFileSync(single1, makePtb1Single(b1, container.subarray(b1.off, b1.off + b1.clen)));
          const out1 = join(dir, "b1ok.out");
          runEcho(["decpt", single1, out1]);
          const off1 = bs;
          const rlen1 = Math.min(bs, len - off1);
          expect(readFileSync(out1).equals(data.subarray(off1, off1 + rlen1)),
            "block 1 unaffected by block 0 corruption").toBe(true);
        }

        if (len === 2 * PT_MINBLK) {
          const below = join(dir, "below.bin");
          writeFileSync(below, data.subarray(0, len - 1));
          const encb = join(dir, "below.ptb");
          runEcho(["encpt", below, encb, "4"]);
          expect(parsePtb1(readFileSync(encb)).nb, "below 2*PT_MINBLK stays one block").toBe(1);
        }
      });
    },
  ).withOptions({ maxRuns: 16 }),
);

test("PTB1 every block of a 1 MiB / 4-thread container decodes independently", () => {
  const len = 1024 * 1024;
  const data = makePtData(len, 0x5a5a);
  const { nb, bs } = expectedPtGeometry(len, 4);
  expect(nb).toBe(4);
  withTmp("echo-ptb-all-", (dir) => {
    const inp = join(dir, "in.bin");
    writeFileSync(inp, data);
    const enc = join(dir, "c.ptb");
    runEcho(["encpt", inp, enc, "4"]);
    const container = readFileSync(enc);
    const parsed = parsePtb1(container);
    expect(parsed.nb).toBe(nb);
    expect(parsed.total).toBe(len);
    const dec = join(dir, "d.out");
    runEcho(["decpt", enc, dec]);
    expect(readFileSync(dec).equals(data)).toBe(true);
    for (let i = 0; i < nb; i++) {
      const b = parsed.blocks[i];
      const single = join(dir, `b${i}.ptb`);
      writeFileSync(single, makePtb1Single(b, container.subarray(b.off, b.off + b.clen)));
      const out = join(dir, `b${i}.out`);
      runEcho(["decpt", single, out]);
      const off = i * bs;
      const rlen = Math.min(bs, len - off);
      expect(readFileSync(out).equals(data.subarray(off, off + rlen)),
        `block ${i} independent`).toBe(true);
    }
  });
});

// ---------------------------------------------------------------------------
// Structured ESP/2 frame corruption.
// ---------------------------------------------------------------------------

function expectedBefore(frames: Frame[], k: number, messages: Buffer[]): Buffer {
  const parts: Buffer[] = [];
  for (let i = 0; i < k; i++) {
    if (!isParity(frames[i])) parts.push(messages[frames[i].seq]);
  }
  return Buffer.concat(parts);
}

function expectedThrough(frames: Frame[], k: number, messages: Buffer[]): Buffer {
  const parts: Buffer[] = [];
  for (let i = 0; i <= k; i++) {
    if (!isParity(frames[i])) parts.push(messages[frames[i].seq]);
  }
  return Buffer.concat(parts);
}

function expectedAfterLossAt(frames: Frame[], k: number, messages: Buffer[]): Buffer {
  const parts: Buffer[] = [];
  for (let i = 0; i < k; i++) {
    if (!isParity(frames[i])) parts.push(messages[frames[i].seq]);
  }
  for (let j = k + 1; j < frames.length; j++) {
    const f = frames[j];
    if (!isParity(f) && (f.flags & 0x01)) {
      for (let t = j; t < frames.length; t++) {
        if (!isParity(frames[t])) parts.push(messages[frames[t].seq]);
      }
      break;
    }
  }
  return Buffer.concat(parts);
}

const CORRUPTIONS = [
  "bad-magic",
  "bad-version",
  "bad-profile",
  "truncate",
  "clen-overflow",
  "plainlen-huge",
  "digest-flip",
  "payload-flip",
  "crc-flag",
  "sync-flag",
  "seq-jump",
  "seq-old",
  "stream-mutate",
  "fin-flag",
  "parity-flip",
] as const;

propTest(
  "structured ESP/2 frame corruption is rejected or recovered per contract",
  property(
    gen.array(gen.int({ min: 0, max: 255 }), { maxLength: 200 }),
    gen.constantFrom(16, 64, 128),
    gen.constantFrom(0, 1, 2, 5),
    gen.constantFrom(0, 2, 3),
    gen.constantFrom("v2", "v3", "v4"),
    gen.constantFrom("none", "fec", "fecm", "fecq"),
    gen.constantFrom(...CORRUPTIONS),
    gen.int({ min: 0, max: 65535 }),
    (bytes, msg, sync, digest, hdr, fecMode, kind, seed, cx) => {
      const data = Buffer.from(bytes);
      const args = ["senc2", String(msg), "fast", "sync", String(sync), "digest", String(digest)];
      if (hdr === "v3") args.push("chdr");
      if (hdr === "v4") args.push("chdr4");
      if (fecMode !== "none") args.push(fecMode, "4");
      const stream = runEcho(args, data);
      const frames = parseFrames(stream);
      if (frames.length === 0) return;
      const messages = Array.from({ length: frames.filter((f) => !isParity(f)).length }, (_, i) =>
        data.subarray(i * msg, Math.min((i + 1) * msg, data.length)));
      cx.collect(`kind=${kind}`);
      cx.collect(`hdr=${hdr}`);
      cx.collect(`fec=${fecMode}`);

      // Pick a frame that supports the requested mutation.
      let k = seed % frames.length;
      if (kind === "digest-flip" || kind === "payload-flip") {
        const cand = frames.map((f, i) => ({ f, i })).filter(({ f }) => !isParity(f) && f.digestOff >= 0);
        if (cand.length === 0) return;
        k = cand[seed % cand.length].i;
      } else if (kind === "bad-profile") {
        const cand = frames.map((f, i) => ({ f, i })).filter(({ f }) => f.profileOff >= 0);
        if (cand.length === 0) return;
        k = cand[seed % cand.length].i;
      } else if (kind === "seq-jump" || kind === "seq-old") {
        const cand = frames.map((f, i) => ({ f, i })).filter(({ f }) =>
          !isParity(f) && (kind === "seq-jump" ? f.seq < 64 : f.seq >= 1));
        if (cand.length === 0) return;
        k = cand[seed % cand.length].i;
      } else if (kind === "parity-flip") {
        const cand = frames.map((f, i) => ({ f, i })).filter(({ f }) => isParity(f));
        if (cand.length === 0) return;
        k = cand[seed % cand.length].i;
      } else if (kind === "sync-flag") {
        // Only digest-protected frames have a deterministic outcome.
        const cand = frames.map((f, i) => ({ f, i })).filter(({ f }) => !isParity(f) && f.digestOff >= 0);
        if (cand.length === 0) return;
        k = cand[seed % cand.length].i;
      } else if (kind === "stream-mutate") {
        const cand = frames.map((f, i) => ({ f, i })).filter(({ f }) => f.streamLen === 1 || f.version === 2);
        if (cand.length === 0) return;
        k = cand[seed % cand.length].i;
      }
      const f = frames[k];
      const wire = Buffer.from(stream);
      let expected: Buffer | null = null;
      let cleanOnly = false;

      switch (kind) {
        case "bad-magic":
          wire[f.start] = 0x00;
          expected = expectedBefore(frames, k, messages);
          break;
        case "bad-version":
          if (f.version === 4) wire[f.start] = (wire[f.start] & 0x0f) | 0xe0;
          else wire[f.start + 1] = (wire[f.start + 1] & 0x0f) | 0x50;
          expected = expectedBefore(frames, k, messages);
          break;
        case "bad-profile":
          if (f.version === 2) wire[f.profileOff] = 0xff;
          else wire[f.profileOff] = (wire[f.profileOff] & 0xe0) | 24;
          expected = expectedBefore(frames, k, messages);
          break;
        case "truncate": {
          const cuts = [
            f.start,
            f.start + 1,
            f.headerEnd,
            f.payloadOff,
            f.payloadOff + Math.floor(f.clen / 2),
            f.end - 1,
          ];
          const cut = cuts[seed % cuts.length];
          if (cut <= f.start) {
            expected = expectedBefore(frames, k, messages);
            const out = runClean(["sdec2"], stream.subarray(0, cut)).stdout;
            expect(out.equals(expected), `truncate at frame ${k} start`).toBe(true);
            return;
          }
          const out = runClean(["sdec2"], stream.subarray(0, cut)).stdout;
          expect(out.equals(expectedBefore(frames, k, messages)),
            `truncate at ${cut} (frame ${k})`).toBe(true);
          return;
        }
        case "clen-overflow": {
          const repl = encodeVarint(f.clen + 1000);
          const mutated = Buffer.concat([
            stream.subarray(0, f.clenOff),
            repl,
            stream.subarray(f.clenOff + f.clenLen),
          ]);
          const out = runClean(["sdec2"], mutated).stdout;
          expect(out.equals(expectedBefore(frames, k, messages)), "clen overflow rejected").toBe(true);
          return;
        }
        case "plainlen-huge": {
          const repl = Buffer.from([0xff, 0xff, 0xff, 0xff, 0x7f]);
          const mutated = Buffer.concat([
            stream.subarray(0, f.plainLenOff),
            repl,
            stream.subarray(f.plainLenOff + f.plainLenLen),
          ]);
          const out = runClean(["sdec2"], mutated).stdout;
          expect(out.equals(expectedBefore(frames, k, messages)), "plain_len overflow rejected").toBe(true);
          return;
        }
        case "digest-flip":
          wire[f.digestOff + (seed % 8)] ^= 1 << (seed % 8);
          expected = expectedAfterLossAt(frames, k, messages);
          break;
        case "payload-flip":
          if (isParity(f)) {
            wire[f.payloadOff + (seed % f.clen)] ^= 1 << (seed % 8);
            expected = data;
          } else if (f.digestOff >= 0) {
            wire[f.payloadOff + (seed % f.clen)] ^= 1 << (seed % 8);
            // A flipped payload bit either changes the decoded plaintext
            // (digest mismatch -> lost until SYNC) or lands in range-coder
            // padding and decodes identically (digest matches -> full data).
            const lost = expectedAfterLossAt(frames, k, messages);
            const r = runClean(["sdec2"], wire);
            expect(
              r.stdout.equals(lost) || r.stdout.equals(data),
              `payload-flip on frame ${k} (${hdr}/${fecMode})`,
            ).toBe(true);
            return;
          } else {
            wire[f.payloadOff + (seed % f.clen)] ^= 1 << (seed % 8);
            cleanOnly = true;
          }
          break;
        case "crc-flag":
          wire[f.flagsOff] = (wire[f.flagsOff] & 0xf0) | ((f.flags ^ 0x02) & 0x0f);
          expected = expectedBefore(frames, k, messages);
          break;
        case "sync-flag":
          wire[f.flagsOff] = (wire[f.flagsOff] & 0xf0) | ((f.flags ^ 0x01) & 0x0f);
          // Frame 0 is the initial SYNC: the encoder reset the model before
          // it, so removing SYNC leaves the decoder's fresh model identical.
          expected = k === 0 ? data : expectedAfterLossAt(frames, k, messages);
          break;
        case "seq-jump": {
          const ns = f.seq + 64;
          if (f.version === 2) {
            wire.writeUInt32BE(ns >>> 0, f.seqOff);
          } else {
            const enc = encodeVarint(ns);
            if (enc.length !== f.seqLen) return;
            enc.copy(wire, f.seqOff);
          }
          if (isParity(f)) expected = data;
          else if (f.flags & 0x01) expected = expectedThrough(frames, k, messages);
          else expected = expectedAfterLossAt(frames, k, messages);
          break;
        }
        case "seq-old": {
          const ns = f.seq - 1;
          if (f.version === 2) {
            wire.writeUInt32BE(ns >>> 0, f.seqOff);
          } else {
            const enc = encodeVarint(ns);
            if (enc.length !== f.seqLen) return;
            enc.copy(wire, f.seqOff);
          }
          expected = isParity(f) ? data : expectedAfterLossAt(frames, k, messages);
          break;
        }
        case "stream-mutate":
          if (f.version === 2) wire.writeUInt16BE(0x1234, f.streamOff);
          else wire[f.streamOff] = 0x7f;
          expected = data;
          break;
        case "fin-flag":
          wire[f.flagsOff] = (wire[f.flagsOff] & 0xf0) | ((f.flags ^ 0x04) & 0x0f);
          expected = data;
          break;
        case "parity-flip":
          wire[f.payloadOff + (seed % f.clen)] ^= 1 << (seed % 8);
          expected = data;
          break;
      }

      const r = runClean(["sdec2"], wire);
      if (cleanOnly) {
        expect(r.stdout.length <= data.length, "corrupt payload output bounded").toBe(true);
        return;
      }
      expect(r.stdout.equals(expected!), `${kind} on frame ${k} (${hdr}/${fecMode})`).toBe(true);
    },
  ).withOptions({ maxRuns: 24 }),
);

// ---------------------------------------------------------------------------
// Stateful ESP/2 session model.
//
// Mirrors echo_session_recv/flush and the sdec2 loop: sequence tracking,
// reorder window, SYNC resets, digest failures, FEC P/Q repair, and the
// lost-until-SYNC state.  A scripted network (drops, duplicates, reorders,
// corruption, truncation) is applied to the encoder's wire frames and the
// decoder's output is compared byte-for-byte with the model's prediction.
// ---------------------------------------------------------------------------

type Seg = {
  raw: Buffer;
  version: 2 | 3 | 4;
  flags: number;
  seq: number;
  origSeq: number;
  stream: number;
  profile: number;
  lanes: number;
  plainLen: number;
  clen: number;
  payloadOff: number;
  crcOff: number;
  digestOff: number;
  seqOff: number;
  seqLen: number;
  flagsOff: number;
  corrupt: boolean;
  corruptParity: boolean;
  truncated: boolean;
};

function cloneSeg(f: Frame, origSeq: number): Seg {
  const base = f.start;
  return {
    raw: Buffer.from(f.raw),
    version: f.version,
    flags: f.flags,
    seq: f.seq,
    origSeq,
    stream: f.stream,
    profile: f.profile,
    lanes: f.lanes,
    plainLen: f.plainLen,
    clen: f.clen,
    payloadOff: f.payloadOff - base,
    crcOff: f.crcOff >= 0 ? f.crcOff - base : -1,
    digestOff: f.digestOff >= 0 ? f.digestOff - base : -1,
    seqOff: f.seqOff - base,
    seqLen: f.seqLen,
    flagsOff: f.flagsOff - base,
    corrupt: false,
    corruptParity: false,
    truncated: false,
  };
}

function cloneSegFromSeg(x: Seg): Seg {
  return { ...x, raw: Buffer.from(x.raw) };
}

type WireFrame = {
  raw: Buffer;
  version: 2 | 3 | 4;
  flags: number;
  seq: number;
  origSeq: number;
  stream: number;
  profile: number;
  lanes: number;
  plainLen: number;
  clen: number;
  payloadOff: number;
  crcOff: number;
  digestOff: number;
  corrupt: boolean;
  corruptParity: boolean;
};

function seqCmp(a: number, b: number): number {
  const d = (a - b) >>> 0;
  if (d === 0) return 0;
  return (d & 0x80000000) !== 0 ? -1 : 1;
}

function sameLens(a: number[], b: number[]): boolean {
  if (a.length !== b.length) return false;
  for (let i = 0; i < a.length; i++) if (a[i] !== b[i]) return false;
  return true;
}

class SessionModel {
  expectSeq = 0;
  lost = false;
  pending: (WireFrame | null)[] = new Array(64).fill(null);
  fecRing: (WireFrame | null)[] = new Array(16).fill(null);
  fecPendP: { gs: number; count: number; lens: number[] } | null = null;
  fecPendQ: { gs: number; count: number; lens: number[] } | null = null;
  out: Buffer[] = [];
  messages: Buffer[];
  originals: WireFrame[];
  seqToOrig = new Map<number, WireFrame>();

  constructor(messages: Buffer[], originals: WireFrame[]) {
    this.messages = messages;
    this.originals = originals;
    for (const f of originals) {
      if (!isParity(f)) this.seqToOrig.set(f.seq, f);
    }
  }

  clearPending() {
    this.pending.fill(null);
  }

  decodeOne(f: WireFrame): "ok" | "err" {
    if (f.flags & 0x01) {
      const wasLost = this.lost;
      this.lost = false;
      if (wasLost) this.clearPending();
    }
    if (f.corrupt) {
      this.lost = true;
      return "err";
    }
    this.out.push(this.messages[f.origSeq]);
    this.expectSeq = (this.expectSeq + 1) >>> 0;
    return "ok";
  }

  fecPresent(seq: number): boolean {
    const r = this.fecRing[seq % 16];
    if (r && r.seq === seq) return true;
    const p = this.pending[seq % 64];
    return !!(p && p.seq === seq);
  }

  frameForSeq(seq: number): WireFrame | null {
    return this.seqToOrig.get(seq) ?? null;
  }

  recv(f: WireFrame): "ok" | "wait" | "err" {
    if (isParity(f)) return this.recvParity(f);
    if (f.raw.length <= 65536) {
      this.fecRing[f.seq % 16] = f;
    }
    const sc = seqCmp(f.seq, this.expectSeq);
    if (sc < 0) return "err";
    if (f.flags & 0x02) return "err";
    if (this.lost && !(f.flags & 0x01)) return "err";
    if (sc > 0) {
      if (f.flags & 0x01) {
        this.lost = false;
        this.clearPending();
        this.expectSeq = f.seq;
        const dh: WireFrame = { ...f, flags: f.flags & ~0x01 };
        return this.decodeOne(dh) === "ok" ? "ok" : "err";
      }
      const delta = (f.seq - this.expectSeq) >>> 0;
      if (delta >= 64) {
        this.lost = true;
        return "err";
      }
      this.pending[f.seq % 64] = f;
      return "wait";
    }
    const slot = f.seq % 64;
    const p = this.pending[slot];
    if (p && p.seq === f.seq) this.pending[slot] = null;
    return this.decodeOne(f) === "ok" ? "ok" : "err";
  }

  flush(): "ok" | "wait" | "err" {
    if (this.lost) return "err";
    const slot = this.expectSeq % 64;
    const p = this.pending[slot];
    if (!p || p.seq !== this.expectSeq) return "wait";
    this.pending[slot] = null;
    return this.decodeOne(p) === "ok" ? "ok" : "err";
  }

  parseParityMeta(f: WireFrame): { gs: number; count: number; lens: number[] } | null {
    if (f.plainLen !== f.clen) return null;
    const pl = f.raw.subarray(f.payloadOff, f.payloadOff + f.clen);
    let gs: number;
    let count: number;
    let maxlen: number;
    const lens: number[] = [];
    if (f.profile === 0xfe) {
      if (pl.length < 8) return null;
      count = pl.readUInt32BE(0);
      maxlen = pl.readUInt32BE(4);
      if (count < 2 || count > 16) return null;
      if (maxlen === 0 || maxlen > 1 << 28) return null;
      if (pl.length < 8 + count * 8 + maxlen) return null;
      gs = pl.readUInt32BE(8);
      for (let i = 0; i < count; i++) {
        const s = pl.readUInt32BE(8 + i * 8);
        const l = pl.readUInt32BE(8 + i * 8 + 4);
        if (l === 0 || l > maxlen) return null;
        if (i > 0 && s !== ((gs + i) >>> 0)) return null;
        lens.push(l);
      }
    } else {
      if (pl.length < 9) return null;
      gs = pl.readUInt32BE(0);
      count = pl[4];
      maxlen = pl.readUInt32BE(5);
      if (count < 2 || count > 16) return null;
      if (maxlen === 0 || maxlen > 1 << 28) return null;
      let pos = 9;
      for (let i = 0; i < count; i++) {
        let v: number;
        let n: number;
        try {
          [v, n] = readVarint(pl, pos);
        } catch {
          return null;
        }
        if (v === 0 || v > maxlen) return null;
        lens.push(v);
        pos += n;
      }
      if (pos + maxlen > pl.length) return null;
    }
    return { gs, count, lens };
  }

  recvParity(f: WireFrame): "ok" | "wait" | "err" {
    if (f.corruptParity) return "wait";
    if (f.profile === 0xfe && this.lost) return "wait";
    const meta = this.parseParityMeta(f);
    if (!meta) return "wait";
    if (f.profile === 0xfe || f.profile === 0xfc) this.fecPendP = meta;
    else this.fecPendQ = meta;
    if (this.lost) return "wait";
    const missing: number[] = [];
    for (let i = 0; i < meta.count; i++) {
      if (!this.fecPresent((meta.gs + i) >>> 0)) missing.push(i);
    }
    if (missing.length === 2) {
      const other = f.profile === 0xfb ? this.fecPendP : this.fecPendQ;
      if (other && other.gs === meta.gs && other.count === meta.count &&
          sameLens(other.lens, meta.lens)) {
        const a = this.frameForSeq((meta.gs + missing[0]) >>> 0);
        const b = this.frameForSeq((meta.gs + missing[1]) >>> 0);
        if (!a || !b) return "wait";
        const stA = this.recv(a);
        if (stA === "ok" || stA === "wait") {
          const stB = this.recv(b);
          return stA === "ok" ? stB : stA;
        }
        return stA;
      }
      return "wait";
    }
    if (missing.length !== 1) return "wait";
    const orig = this.frameForSeq((meta.gs + missing[0]) >>> 0);
    if (!orig) return "wait";
    return this.recv(orig);
  }
}

function runModel(segs: Seg[], messages: Buffer[], originals: WireFrame[]): Buffer {
  const m = new SessionModel(messages, originals);
  for (const seg of segs) {
    if (seg.truncated) break;
    let f: Frame;
    try {
      f = parseFrame(seg.raw, 0);
    } catch {
      break;
    }
    if (f.end !== seg.raw.length) break;
    const wf: WireFrame = {
      raw: seg.raw,
      version: f.version,
      flags: f.flags,
      seq: f.seq,
      origSeq: seg.origSeq,
      stream: f.stream,
      profile: f.profile,
      lanes: f.lanes,
      plainLen: f.plainLen,
      clen: f.clen,
      payloadOff: f.payloadOff,
      crcOff: f.crcOff,
      digestOff: f.digestOff,
      corrupt: seg.corrupt,
      corruptParity: seg.corruptParity,
    };
    m.recv(wf);
    for (;;) {
      const fs = m.flush();
      if (fs !== "ok") break;
    }
  }
  return Buffer.concat(m.out);
}

const SESSION_OPS = [
  "drop",
  "dup",
  "swap",
  "move",
  "corrupt-digest",
  "drop-parity",
  "seq-jump",
  "sync-flag",
  "truncate",
] as const;

function applySessionOps(frames: Frame[], ops: readonly string[], seed: number, fecEnabled: boolean) {
  let segs: Seg[] = frames.map((f) => cloneSeg(f, f.seq));
  let s = (seed | 0) || 1;
  const rnd = (n: number) => {
    s ^= s << 13;
    s ^= s >>> 17;
    s ^= s << 5;
    return (s >>> 0) % n;
  };
  let destructive = false;
  let reordered = false;
  let stop = false;
  const applied: string[] = [];
  for (const op of ops) {
    if (segs.length === 0 || stop) break;
    // XOR/GF parity protects the original wire bytes: mutating a delivered
    // data frame would corrupt the reconstruction of its group siblings,
    // whose decoded plaintext the model cannot predict.  Keep data-frame
    // byte mutations to non-FEC sessions; FEC sessions still exercise
    // drops, duplicates, reordering, parity loss/corruption and truncation.
    if (fecEnabled && (op === "corrupt-digest" || op === "seq-jump" || op === "sync-flag")) {
      continue;
    }
    switch (op) {
      case "drop": {
        segs.splice(rnd(segs.length), 1);
        destructive = true;
        applied.push(op);
        break;
      }
      case "dup": {
        const i = rnd(segs.length);
        segs.splice(i + 1, 0, cloneSegFromSeg(segs[i]));
        applied.push(op);
        break;
      }
      case "swap": {
        if (segs.length < 2) break;
        const i = rnd(segs.length - 1);
        [segs[i], segs[i + 1]] = [segs[i + 1], segs[i]];
        reordered = true;
        applied.push(op);
        break;
      }
      case "move": {
        if (segs.length < 2) break;
        const i = rnd(segs.length);
        const j = Math.min(segs.length - 1, i + 1 + rnd(3));
        if (j === i) break;
        const [x] = segs.splice(i, 1);
        segs.splice(j, 0, x);
        reordered = true;
        applied.push(op);
        break;
      }
      case "corrupt-digest": {
        const cand = segs.filter((x) => !isParity(x) && x.digestOff >= 0 && !x.corrupt);
        if (!cand.length) break;
        const x = cand[rnd(cand.length)];
        x.raw[x.digestOff + rnd(8)] ^= 1 << rnd(8);
        x.corrupt = true;
        destructive = true;
        applied.push(op);
        break;
      }
      case "corrupt-parity": {
        const cand = segs.filter((x) => isParity(x) && !x.corruptParity && x.clen > 0);
        if (!cand.length) break;
        const x = cand[rnd(cand.length)];
        x.raw[x.payloadOff + rnd(x.clen)] ^= 1 << rnd(8);
        x.corruptParity = true;
        applied.push(op);
        break;
      }
      case "drop-parity": {
        const idx = segs.map((x, i) => (isParity(x) ? i : -1)).filter((i) => i >= 0);
        if (!idx.length) break;
        segs.splice(idx[rnd(idx.length)], 1);
        applied.push(op);
        break;
      }
      case "seq-jump": {
        const cand = segs.filter((x) => !isParity(x) && !x.corrupt && x.seq < 64);
        if (!cand.length) break;
        const x = cand[rnd(cand.length)];
        const ns = x.seq + 64;
        if (x.version === 2) {
          x.raw.writeUInt32BE(ns >>> 0, x.seqOff);
        } else {
          const enc = encodeVarint(ns);
          if (enc.length !== x.seqLen) break;
          enc.copy(x.raw, x.seqOff);
        }
        x.seq = ns;
        destructive = true;
        applied.push(op);
        break;
      }
      case "sync-flag": {
        const cand = segs.filter((x) => !isParity(x) && x.digestOff >= 0 && !x.corrupt);
        if (!cand.length) break;
        const x = cand[rnd(cand.length)];
        x.raw[x.flagsOff] ^= 0x01;
        x.flags ^= 0x01;
        // Removing SYNC from frame 0 is harmless: the encoder reset the
        // model before it, so the decoder's fresh model is identical.
        if (x.origSeq !== 0) {
          x.corrupt = true;
          destructive = true;
        }
        applied.push(op);
        break;
      }
      case "truncate": {
        const i = rnd(segs.length);
        if (rnd(2) === 0) {
          segs = segs.slice(0, i);
        } else {
          const x = segs[i];
          const cut = 1 + rnd(Math.max(1, x.raw.length - 1));
          x.raw = x.raw.subarray(0, cut);
          x.truncated = true;
          segs = segs.slice(0, i + 1);
        }
        destructive = true;
        stop = true;
        applied.push(op);
        break;
      }
    }
  }
  return { segs, destructive, reordered, applied };
}

propTest(
  "stateful ESP/2 session model matches sdec2 across event scripts",
  property(
    gen.array(gen.int({ min: 0, max: 255 }), { minLength: 64, maxLength: 300 }),
    gen.constantFrom(16, 32, 64, 128),
    gen.constantFrom(0, 1, 2, 3, 5, 8),
    gen.constantFrom(0, 2, 3, 5),
    gen.constantFrom("v2", "v3", "v4"),
    gen.constantFrom("none", "fec", "fecm", "fecq"),
    gen.array(gen.constantFrom(...SESSION_OPS), { minLength: 1, maxLength: 6 }),
    gen.int({ min: 0, max: 65535 }),
    (bytes, msg, sync, digest, hdr, fecMode, ops, seed, cx) => {
      const data = Buffer.from(bytes);
      const args = ["senc2", String(msg), "fast", "sync", String(sync), "digest", String(digest)];
      if (hdr === "v3") args.push("chdr");
      if (hdr === "v4") args.push("chdr4");
      if (fecMode !== "none") args.push(fecMode, "4");
      const stream = runEcho(args, data);
      const frames = parseFrames(stream);
      const dataFrames = frames.filter((f) => !isParity(f));
      const messages = dataFrames.map((f) =>
        data.subarray(f.seq * msg, Math.min((f.seq + 1) * msg, data.length)));
      const originals: WireFrame[] = frames.map((f) => ({
        raw: f.raw,
        version: f.version,
        flags: f.flags,
        seq: f.seq,
        origSeq: f.seq,
        stream: f.stream,
        profile: f.profile,
        lanes: f.lanes,
        plainLen: f.plainLen,
        clen: f.clen,
        payloadOff: f.payloadOff,
        crcOff: f.crcOff,
        digestOff: f.digestOff,
        corrupt: false,
        corruptParity: false,
      }));
      const { segs, destructive, reordered, applied } = applySessionOps(
        frames, ops, seed, fecMode !== "none");
      cx.collect(`hdr=${hdr}`);
      cx.collect(`fec=${fecMode}`);
      cx.collect(`ops=${applied.join(",")}`);
      const wire = Buffer.concat(segs.map((x) => x.raw));
      const modelOut = runModel(segs, messages, originals);
      const r = runClean(["sdec2"], wire);
      expect(
        r.stdout.equals(modelOut),
        `model mismatch: hdr=${hdr} fec=${fecMode} sync=${sync} digest=${digest} ` +
          `msg=${msg} ops=[${applied.join(",")}] seed=${seed}`,
      ).toBe(true);
      if (!destructive && (sync === 0 || !reordered)) {
        expect(r.stdout.equals(data), `lossless script [${applied.join(",")}]`).toBe(true);
      }
    },
  ).withOptions({ maxRuns: 24 }),
);

// FEC repair: single loss with P (fec/fecm/fecq) and double loss with P+Q
// (fecq).  The model test above covers the state machine; this property
// asserts the full-data outcome directly.
propTest(
  "FEC repairs single and double losses per parity group",
  property(
    gen.array(gen.int({ min: 0, max: 255 }), { minLength: 128, maxLength: 400 }),
    gen.constantFrom(16, 32, 64),
    gen.constantFrom(0, 8, 16),
    gen.constantFrom("fec", "fecm", "fecq"),
    gen.int({ min: 0, max: 65535 }),
    (bytes, msg, sync, fecMode, seed, cx) => {
      const data = Buffer.from(bytes);
      const enc = runEcho(
        ["senc2", String(msg), "fast", "sync", String(sync), fecMode, "4"],
        data,
      );
      const frames = parseFrames(enc);
      // Find a parity frame and its group metadata.  payloadOff is an
      // absolute offset into the encoded stream, so slice enc (not f.raw,
      // which is frame-local).
      let parityIdx = -1;
      let meta: { gs: number; count: number } | null = null;
      for (let i = 0; i < frames.length; i++) {
        const f = frames[i];
        if (!isParity(f)) continue;
        const pl = enc.subarray(f.payloadOff, f.payloadOff + f.clen);
        if (f.profile === 0xfe) {
          // u32 count | u32 maxlen | count x {u32 seq, u32 len} | xor
          if (pl.length < 8) continue;
          const count = pl.readUInt32BE(0);
          const maxlen = pl.readUInt32BE(4);
          if (count < 2 || count > 16 || maxlen === 0 ||
              pl.length < 8 + count * 8 + maxlen) continue;
          meta = { gs: pl.readUInt32BE(8), count };
        } else {
          // u32 group_start | u8 count | u32 maxlen | varint lens[] | xor
          if (pl.length < 9) continue;
          const count = pl[4];
          const maxlen = pl.readUInt32BE(5);
          if (count < 2 || count > 16 || maxlen === 0) continue;
          meta = { gs: pl.readUInt32BE(0), count };
        }
        parityIdx = i;
        break;
      }
      expect(parityIdx, `parity frame found (${fecMode}, msg=${msg}, sync=${sync})`)
        .toBeGreaterThanOrEqual(0);
      expect(meta, `parity metadata parsed (${fecMode})`).not.toBeNull();
      if (!meta) return;
      const group = frames
        .map((f, i) => ({ f, i }))
        .filter(({ f }) => !isParity(f) && f.seq >= meta!.gs && f.seq < meta!.gs + meta!.count);
      const victims = group.filter(({ f }) => (f.flags & 0x01) === 0);
      expect(victims.length, `non-SYNC victim in group (${fecMode}, msg=${msg}, sync=${sync})`)
        .toBeGreaterThan(0);
      if (victims.length === 0) return;
      const want = fecMode === "fecq" && victims.length >= 2 ? 2 : 1;
      const dropped = new Set<number>();
      let s = (seed | 0) || 1;
      while (dropped.size < want) {
        s ^= s << 13;
        s ^= s >>> 17;
        s ^= s << 5;
        dropped.add(victims[(s >>> 0) % victims.length].i);
      }
      cx.collect(`fec=${fecMode}`);
      cx.collect(`dropped=${dropped.size}`);
      const trimmed = Buffer.concat(
        frames.filter((_, i) => !dropped.has(i)).map((f) => f.raw),
      );
      const out = runClean(["sdec2"], trimmed).stdout;
      expect(out.equals(data), `repair ${dropped.size} loss(es) (${fecMode}, sync=${sync})`).toBe(true);

      if (fecMode === "fecq" && dropped.size === 2) {
        // With Q only (P dropped), two losses cannot be repaired.
        const pIdx = frames.findIndex((f) => f.profile === 0xfc);
        expect(pIdx, "compact P parity present for fecq").toBeGreaterThanOrEqual(0);
        if (pIdx >= 0) {
          const qOnly = Buffer.concat(
            frames.filter((f, i) => !dropped.has(i) && i !== pIdx).map((f) => f.raw),
          );
          const outQ = runClean(["sdec2"], qOnly).stdout;
          expect(outQ.equals(data), "Q alone cannot repair two losses").toBe(false);
        }
      }
    },
  ).withOptions({ maxRuns: 20 }),
);

// ---------------------------------------------------------------------------
// Every shipped codec: roundtrip and corrupted-stream no-crash.
// ---------------------------------------------------------------------------

const ALL_PROFILES = [
  "auto", "max", "fast", "lite", "byte", "lz", "turbo", "zfast", "local", "raw",
  "small", "numeric", "delta", "varint", "text", "long", "nci", "ncisg", "bin",
  "ppm", "ppmv2", "zf4", "zfca", "o5", "lzs", "lzsf", "adlz", "autofast",
  "elzaf:1024", "elzai:1024", "elzaib:1024", "zfblk:64", "bcj", "maxbcj", "zfastbcj",
  "neural", "prism",
];

function makeElfHeader(): Buffer {
  const h = Buffer.alloc(64);
  h[0] = 0x7f;
  h[1] = 0x45; // E
  h[2] = 0x4c; // L
  h[3] = 0x46; // F
  h[4] = 2; // 64-bit
  h[5] = 1; // little-endian
  h.writeUInt16LE(62, 18); // EM_X86_64
  return h;
}

propTest(
  "every shipped codec round-trips and rejects corrupted streams cleanly",
  property(
    gen.array(gen.int({ min: 0, max: 255 }), { maxLength: 128 }),
    gen.constantFrom(...ALL_PROFILES),
    gen.bool(),
    gen.int({ min: 1, max: 4 }),
    gen.int({ min: 0, max: 65535 }),
    (bytes, profile, elf, nmut, seed, cx) => {
      cx.collect(profile);
      const body = Buffer.from(bytes);
      const data = elf ? Buffer.concat([makeElfHeader(), body]) : body;
      withTmp("echo-codec-", (dir) => {
        const inp = join(dir, "in.bin");
        writeFileSync(inp, data);
        const enc = join(dir, "out.enc");
        runEcho(["enc", inp, enc, profile]);
        const dec = join(dir, "out.dec");
        runEcho(["dec", enc, dec]);
        expect(readFileSync(dec).equals(data), `${profile} roundtrip`).toBe(true);

        const buf = Buffer.from(readFileSync(enc));
        if (buf.length === 0) return;
        let s = (seed | 0) || 1;
        for (let i = 0; i < nmut; i++) {
          s ^= s << 13;
          s ^= s >>> 17;
          s ^= s << 5;
          const pos = (s >>> 0) % buf.length;
          buf[pos] ^= 1 << ((s >>> 8) & 7);
        }
        const mut = join(dir, "mut.enc");
        writeFileSync(mut, buf);
        const r = spawnSync(ECHO, ["dec", mut, join(dir, "mut.out")], { timeout: 20000 });
        expect(r.signal, `${profile} no crash on corrupt stream`).toBe(null);
        expect(r.status === 0 || r.status === 1, `${profile} clean exit`).toBe(true);
      });
    },
  ).withOptions({ maxRuns: 24 }),
);
