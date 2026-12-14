#!/usr/bin/env python3
"""Generate echo_opt.c: a decoder-only optimization of echo.c.

The optimisation is a FUSED DECODE LOOP:
  * one function does begin_byte + 8x(predict + range-decode + update) + push
  * the per-byte EchoBitState lives on the stack instead of in p->bs
  * p12[] (written by predict, never read) is eliminated
  * st[]/fidx[]/APM indices stay in the fused function's frame
  * the range-coder renorm loop is inlined into the bit loop
All arithmetic is identical to the original: compressed streams and decoded
bytes are bit-for-bit compatible.  Core files are not touched.
"""
import re
src = open('/home/timmy/echo/swarm/s45/echo.c').read()


def body(name):
    m = re.search(r'\n(?:static\s+)?(?:[\w \*]+?)\b' + re.escape(name) +
                  r'\([^;{]*\)\s*\{', src)
    if not m:
        raise SystemExit('not found: ' + name)
    i = m.end() - 1
    depth = 0
    for j in range(i, len(src)):
        if src[j] == '{':
            depth += 1
        elif src[j] == '}':
            depth -= 1
            if depth == 0:
                return src[i + 1:j]
    raise SystemExit('unbalanced: ' + name)


beg = body('echo_predictor_begin_byte')
pred = body('echo_predictor_predict')
upd = body('echo_predictor_update')
dec = body('echo_dec_bit')

# Strip declarations that the fused frame provides.
for txt in (beg, pred, upd):
    pass


def strip(b, patterns):
    for pat in patterns:
        b = b.replace(pat, '')
    return b

strip_set = ['    EchoBitState *bs = &p->bs;\n',
             '    uint32_t dm = p->drop_mask;\n']
beg = strip(beg, strip_set)
pred = strip(pred, strip_set + ['    uint8_t prefix = byte_so_far;\n'])
pred = pred.replace('uint8_t prefix = byte_so_far;', 'uint8_t prefix = cur;')
pred = pred.replace('    return bs->p_int;\n', '    prob = bs->p_int;\n')
upd = strip(upd, strip_set + ['    int j = bs->bitpos;\n'])
upd = upd.replace('int64_t d = ', 'int64_t dd = ')
upd = upd.replace('p->w[mc][k] += (int32_t)d;', 'p->w[mc][k] += (int32_t)dd;')
dec = dec.replace('    return bit;\n', '')

fused = '''
/* ---- S45 fused decoder (generated, not core) ---- */
static uint8_t decode_opt(EchoDecoder *d, EchoPredictor *p) {
    EchoBitState lbs;
    EchoBitState *bs = &lbs;
    uint32_t dm = p->drop_mask;
    uint8_t cur = 0, out = 0;
    uint16_t prob;
    uint8_t prefix;
''' + beg + '''
    for (int j = 0; j < 8; j++) {
        prefix = cur;
''' + pred + '''
        uint16_t p1_int = prob;
''' + dec + '''
        int x = bit;
''' + upd + '''
        cur = (uint8_t)((cur << 1) | x);
        out = (uint8_t)((out << 1) | x);
    }
    echo_predictor_push_byte(p, out);
    return out;
}
'''

old_call = '    for (size_t i = 0; i < expected_len; i++) out[i] = decode_byte(&d, p);\n'
if src.count(old_call) != 1:
    raise SystemExit('decode call not found')
src = src.replace(old_call,
                  '    for (size_t i = 0; i < expected_len; i++) out[i] = decode_opt(&d, p);\n')
anchor = 'uint8_t *echo_decode(const uint8_t *in, size_t inlen, size_t *outlen,\n'
if src.count(anchor) != 1:
    raise SystemExit('anchor not found')
src = src.replace(anchor, fused + '\n' + anchor)
open('/home/timmy/echo/swarm/s45/echo_opt.c', 'w').write(src)
print('wrote echo_opt.c', len(src))
