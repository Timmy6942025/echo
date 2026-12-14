#!/usr/bin/env python3
"""V12 = V10 with a refill-free batched uniform literal path.

With a 64-bit bit buffer, br_fill can guarantee >=32 bits.  A group of
floor(32/L) uniform L-bit codes consumes at most 32 bits, so the whole
group can be decoded with one refill check and one wide store."""
from pathlib import Path
D = Path('/home/timmy/echo/swarm/s05')
s = (D / 'fastlz_v10.c').read_text()

old = '''        if (lt->uniform) {
            uint32_t L = lt->ulen, mask = (1u << L) - 1u;
            uint32_t k = 0;
            while (litlen - k >= 8) {
                uint8_t tmp[8];
                tmp[0] = br_uniform_sym(&br, lt, L, mask);
                tmp[1] = br_uniform_sym(&br, lt, L, mask);
                tmp[2] = br_uniform_sym(&br, lt, L, mask);
                tmp[3] = br_uniform_sym(&br, lt, L, mask);
                tmp[4] = br_uniform_sym(&br, lt, L, mask);
                tmp[5] = br_uniform_sym(&br, lt, L, mask);
                tmp[6] = br_uniform_sym(&br, lt, L, mask);
                tmp[7] = br_uniform_sym(&br, lt, L, mask);
                st64(dst + out + k, ld64(tmp));
                k += 8;
            }
            while (k < litlen)
                dst[out + k++] = br_uniform_sym(&br, lt, L, mask);
            out += litlen;
        } else {'''

new = '''        if (lt->uniform) {
            uint32_t L = lt->ulen, mask = (1u << L) - 1u;
            uint32_t grp = 32u / L;              /* >= 32 bits buffered */
            if (grp > 8u) grp = 8u;
            uint32_t k = 0;
            while (litlen - k >= grp) {
                if (br.n < 32) br_fill(&br);
                uint8_t tmp[8];
                switch (grp) {
                case 8:
                    tmp[7] = lt->symof[br.buf & mask]; br.buf >>= L; br.n -= (int)L;
                    tmp[6] = lt->symof[br.buf & mask]; br.buf >>= L; br.n -= (int)L;
                    tmp[5] = lt->symof[br.buf & mask]; br.buf >>= L; br.n -= (int)L;
                    tmp[4] = lt->symof[br.buf & mask]; br.buf >>= L; br.n -= (int)L;
                    tmp[3] = lt->symof[br.buf & mask]; br.buf >>= L; br.n -= (int)L;
                    tmp[2] = lt->symof[br.buf & mask]; br.buf >>= L; br.n -= (int)L;
                    tmp[1] = lt->symof[br.buf & mask]; br.buf >>= L; br.n -= (int)L;
                    tmp[0] = lt->symof[br.buf & mask]; br.buf >>= L; br.n -= (int)L;
                    st64(dst + out + k, ld64(tmp));
                    break;
                case 4:
                    tmp[3] = lt->symof[br.buf & mask]; br.buf >>= L; br.n -= (int)L;
                    tmp[2] = lt->symof[br.buf & mask]; br.buf >>= L; br.n -= (int)L;
                    tmp[1] = lt->symof[br.buf & mask]; br.buf >>= L; br.n -= (int)L;
                    tmp[0] = lt->symof[br.buf & mask]; br.buf >>= L; br.n -= (int)L;
                    st32(dst + out + k, ld32(tmp));
                    break;
                default: {
                    uint32_t j;
                    for (j = 0; j < grp; j++) {
                        tmp[j] = lt->symof[br.buf & mask];
                        br.buf >>= L; br.n -= (int)L;
                    }
                    for (j = 0; j < grp; j++) dst[out + k + j] = tmp[j];
                    break;
                }
                }
                k += grp;
            }
            while (k < litlen) {
                if (br.n < (int)L) br_fill(&br);
                dst[out + k++] = lt->symof[br.buf & mask];
                br.buf >>= L; br.n -= (int)L;
            }
            out += litlen;
        } else {'''
assert old in s
s = s.replace(old, new)
(D / 'fastlz_v12.c').write_text(s)
print('wrote fastlz_v12.c')
