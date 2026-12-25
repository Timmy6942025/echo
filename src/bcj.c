/* Reversible executable (BCJ) filters: x86 E8/E9, ARM, ARM-Thumb, ARM64,
 * VAX PC-relative longword displacements.
 *
 * The x86 filter is adapted from xz's src/liblzma/simple/x86.c and the ARM
 * filters from arm.c / armthumb.c / arm64.c (0BSD, authors Igor Pavlov,
 * Lasse Collin, Jia Tan).  Only the one-shot form is needed: the whole
 * frame payload is filtered with a start offset of zero, which is exactly
 * what the streaming coders do for a single chunk at offset 0.
 *
 * Detection is deliberately strict: only PE/ELF images and a.out VAX
 * executables (magic + PC-relative code density) are filtered, so every
 * other input stays byte-identical. */

#include "bcj.h"

#include <string.h>

static inline uint16_t rd16le(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static inline uint16_t rd16be(const uint8_t *p)
{
    return (uint16_t)(((uint16_t)p[0] << 8) | (uint16_t)p[1]);
}

static inline uint32_t rd32le(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static inline uint32_t rd32be(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

static inline void wr32le(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

/* ------------------------------------------------------------------ */
/* x86: CALL rel32 (E8) / JMP rel32 (E9)                                */
/* ------------------------------------------------------------------ */

#define x86_test_msbyte(b) ((((b) + 1) & 0xFE) == 0)

static size_t x86_code(uint32_t now_pos, int is_encoder,
                       uint8_t *buffer, size_t size)
{
    uint32_t prev_mask = 0;
    size_t prev_pos = 0;

    if (size <= 4)
        return 0;

    size -= 4;
    now_pos += 5;   /* rel32 is relative to the next instruction */

    size_t i;
    for (i = 0; i < size; ++i) {
        while ((buffer[i] & 0xFE) != 0xE8
                && (buffer[++i] & 0xFE) != 0xE8
                && (buffer[++i] & 0xFE) != 0xE8
                && (buffer[++i] & 0xFE) != 0xE8
                && (buffer[++i] & 0xFE) != 0xE8
                && ++i < size)
            ;

        if (i >= size) {
            i = size;
            break;
        }

        prev_pos = i - prev_pos;
        prev_mask = prev_pos > 3 ? 0 : prev_mask >> prev_pos;
        prev_pos = i;

        if (x86_test_msbyte(buffer[i + 4]) && (prev_mask == 0
                || (prev_mask <= 4 && prev_mask != 3
                    && !x86_test_msbyte(buffer[
                        i + 1 + (prev_mask >> 1)])))) {
            const uint32_t src = rd32le(buffer + i + 1);
            uint32_t pc = now_pos + (uint32_t)i;
            if (!is_encoder)
                pc = 0U - pc;
            uint32_t dest = src + pc;

            if (prev_mask != 0) {
                const uint32_t j = (prev_mask & 6) << 2;
                if (x86_test_msbyte(dest >> j)) {
                    dest ^= (UINT32_C(0x100) << j) - 1;
                    dest += pc;
                }
            }

            dest &= 0x01FFFFFF;
            dest |= 0U - (dest & 0x01000000);
            wr32le(buffer + i + 1, dest);
            i += 4;
        } else {
            prev_mask |= 1 << 3;
        }
    }

    prev_pos = i - prev_pos;
    (void)prev_mask;
    (void)prev_pos;
    return i;
}

/* ------------------------------------------------------------------ */
/* ARM (A32): BL with 0xEB at the top byte                              */
/* ------------------------------------------------------------------ */

static size_t arm_code(uint32_t now_pos, int is_encoder,
                       uint8_t *buffer, size_t size)
{
    size &= ~(size_t)3;
    size_t i;
    for (i = 0; i < size; i += 4) {
        if (buffer[i + 3] == 0xEB) {
            uint32_t src = ((uint32_t)buffer[i + 2] << 16)
                         | ((uint32_t)buffer[i + 1] << 8)
                         | (uint32_t)buffer[i + 0];
            src <<= 2;
            uint32_t dest;
            if (is_encoder)
                dest = now_pos + (uint32_t)i + 8 + src;
            else
                dest = src - (now_pos + (uint32_t)i + 8);
            dest >>= 2;
            buffer[i + 2] = (uint8_t)(dest >> 16);
            buffer[i + 1] = (uint8_t)(dest >> 8);
            buffer[i + 0] = (uint8_t)dest;
        }
    }
    return i;
}

/* ------------------------------------------------------------------ */
/* ARM-Thumb: BL/BLX pair                                               */
/* ------------------------------------------------------------------ */

static size_t armthumb_code(uint32_t now_pos, int is_encoder,
                            uint8_t *buffer, size_t size)
{
    if (size < 4)
        return 0;

    size -= 4;
    size_t i;
    for (i = 0; i <= size; i += 2) {
        if ((buffer[i + 1] & 0xF8) == 0xF0
                && (buffer[i + 3] & 0xF8) == 0xF8) {
            uint32_t src = (((uint32_t)buffer[i + 1] & 7) << 19)
                         | ((uint32_t)buffer[i + 0] << 11)
                         | (((uint32_t)buffer[i + 3] & 7) << 8)
                         | (uint32_t)buffer[i + 2];
            src <<= 1;
            uint32_t dest;
            if (is_encoder)
                dest = now_pos + (uint32_t)i + 4 + src;
            else
                dest = src - (now_pos + (uint32_t)i + 4);
            dest >>= 1;
            buffer[i + 1] = (uint8_t)(0xF0 | ((dest >> 19) & 0x7));
            buffer[i + 0] = (uint8_t)(dest >> 11);
            buffer[i + 3] = (uint8_t)(0xF8 | ((dest >> 8) & 0x7));
            buffer[i + 2] = (uint8_t)dest;
            i += 2;
        }
    }
    return i;
}

/* ------------------------------------------------------------------ */
/* ARM64: BL and ADRP immediates                                       */
/* ------------------------------------------------------------------ */

static size_t arm64_code(uint32_t now_pos, int is_encoder,
                         uint8_t *buffer, size_t size)
{
    size &= ~(size_t)3;
    size_t i;
    for (i = 0; i < size; i += 4) {
        uint32_t pc = now_pos + (uint32_t)i;
        uint32_t instr = rd32le(buffer + i);

        if ((instr >> 26) == 0x25) {
            /* BL: full 26-bit immediate. */
            const uint32_t src = instr;
            instr = 0x94000000;
            pc >>= 2;
            if (!is_encoder)
                pc = 0U - pc;
            instr |= (src + pc) & 0x03FFFFFF;
            wr32le(buffer + i, instr);
        } else if ((instr & 0x9F000000) == 0x90000000) {
            /* ADRP: page-relative, only +/-512 MiB converted. */
            const uint32_t src = ((instr >> 29) & 3)
                               | ((instr >> 3) & 0x001FFFFC);
            if ((src + 0x00020000) & 0x001C0000)
                continue;
            instr &= 0x9000001F;
            pc >>= 12;
            if (!is_encoder)
                pc = 0U - pc;
            const uint32_t dest = src + pc;
            instr |= (dest & 3) << 29;
            instr |= (dest & 0x0003FFFC) << 3;
            instr |= (0U - (dest & 0x00020000)) & 0x00E00000;
            wr32le(buffer + i, instr);
        }
    }
    return i;
}

/* ------------------------------------------------------------------ */
/* VAX: PC-relative longword displacement (mode E, register 15 = PC)    */
/* ------------------------------------------------------------------ */

/* A VAX PC-relative longword operand is the byte 0xEF followed by a
 * 32-bit little-endian displacement relative to the address after the
 * operand (i + 5).  Adding that address turns references to the same
 * string/function into identical absolute values.  The 0xEF byte is
 * left in place and the four displacement bytes are skipped, so the
 * decoder scans the same positions and subtracts the same address. */
static size_t vax_code(uint32_t now_pos, int is_encoder,
                       uint8_t *buffer, size_t size)
{
    size_t i = 0;
    while (i + 8 <= size) {
        uint64_t v;
        memcpy(&v, buffer + i, 8);
        uint64_t x = v ^ 0xEFEFEFEFEFEFEFEFull;
        uint64_t m = (x - 0x0101010101010101ull) & ~x & 0x8080808080808080ull;
        if (!m) { i += 8; continue; }
        i += (size_t)(__builtin_ctzll(m) >> 3);
        if (i + 4 >= size) break;
        uint32_t src;
        memcpy(&src, buffer + i + 1, 4);
        uint32_t pc = now_pos + (uint32_t)i + 5;
        uint32_t dest = is_encoder ? src + pc : src - pc;
        memcpy(buffer + i + 1, &dest, 4);
        i += 5;
    }
    while (i + 4 < size) {
        if (buffer[i] != 0xEF) { i++; continue; }
        uint32_t src;
        memcpy(&src, buffer + i + 1, 4);
        uint32_t pc = now_pos + (uint32_t)i + 5;
        uint32_t dest = is_encoder ? src + pc : src - pc;
        memcpy(buffer + i + 1, &dest, 4);
        i += 5;
    }
    return i;
}

/* VAX2: same transform restricted to the a.out text segment.  The header
 * (magic, a_text, a_data) is unchanged by the filter, so the decoder can
 * recover the text range from the stream bytes.  Only the new filter id
 * uses this; the original VAX filter keeps scanning the whole image. */
static size_t vax2_code(uint32_t now_pos, int is_encoder,
                        uint8_t *buffer, size_t size)
{
    if (size < 32) return 0;
    uint32_t magic = rd32le(buffer);
    if (magic != 0x107 && magic != 0x108 && magic != 0x10b) return 0;
    uint32_t text = rd32le(buffer + 4);
    size_t hdr = (magic == 0x10b) ? 1024 : 32;
    if (text < 64 || hdr > size || (size_t)text > size - hdr) return 0;
    return vax_code(now_pos + (uint32_t)hdr, is_encoder, buffer + hdr, text);
}

/* ------------------------------------------------------------------ */
/* SPARC: CALL disp30 (op=01)                                           */
/* ------------------------------------------------------------------ */

/* Adapted from xz's src/liblzma/simple/sparc.c (0BSD, authors Igor
 * Pavlov and Lasse Collin).  Only CALL instructions whose 30-bit word
 * displacement fits in +/-16 MiB are converted, so data words that
 * happen to start with 0x40/0x7F are left alone.  The filter is
 * reversible for targets in the low 32 MiB or the top 32 MiB of the
 * address space, which covers normal ELF text/PLT addresses. */
static inline int sparc_word_candidate(uint64_t v)
{
    uint64_t x = v ^ 0x4040404040404040ull;
    uint64_t y = v ^ 0x7F7F7F7F7F7F7F7Full;
    uint64_t m = (((x - 0x0101010101010101ull) & ~x)
                | ((y - 0x0101010101010101ull) & ~y))
               & 0x0000008000000080ull;
    return m != 0;
}

static inline void sparc_word(uint32_t now_pos, int is_encoder,
                              uint8_t *buffer, size_t j)
{
    if ((buffer[j] == 0x40 && (buffer[j + 1] & 0xC0) == 0x00)
            || (buffer[j] == 0x7F && (buffer[j + 1] & 0xC0) == 0xC0)) {
        uint32_t src = ((uint32_t)buffer[j + 0] << 24)
                     | ((uint32_t)buffer[j + 1] << 16)
                     | ((uint32_t)buffer[j + 2] << 8)
                     | (uint32_t)buffer[j + 3];
        src <<= 2;
        uint32_t dest;
        if (is_encoder)
            dest = now_pos + (uint32_t)j + src;
        else
            dest = src - (now_pos + (uint32_t)j);
        dest >>= 2;
        dest = (((0 - ((dest >> 22) & 1)) << 22) & 0x3FFFFFFF)
             | (dest & 0x3FFFFF)
             | 0x40000000;
        buffer[j + 0] = (uint8_t)(dest >> 24);
        buffer[j + 1] = (uint8_t)(dest >> 16);
        buffer[j + 2] = (uint8_t)(dest >> 8);
        buffer[j + 3] = (uint8_t)dest;
    }
}

static inline uint64_t rd64be(const uint8_t *p)
{
    return ((uint64_t)rd32be(p) << 32) | (uint64_t)rd32be(p + 4);
}

static void sparc_range(uint32_t now_pos, int is_encoder,
                        uint8_t *buffer, size_t size)
{
    size &= ~(size_t)3;
    size_t i = 0;
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
    /* Fast skip: only the high byte of each 4-byte word can start a
     * matching CALL, so check four words at a time with a SWAR zero-byte
     * test before touching the individual words. */
    while (i + 32 <= size) {
        uint64_t v0, v1, v2, v3;
        memcpy(&v0, buffer + i, 8);
        memcpy(&v1, buffer + i + 8, 8);
        memcpy(&v2, buffer + i + 16, 8);
        memcpy(&v3, buffer + i + 24, 8);
        if (!(sparc_word_candidate(v0) | sparc_word_candidate(v1)
                | sparc_word_candidate(v2) | sparc_word_candidate(v3))) {
            i += 32;
            continue;
        }
        for (int k = 0; k < 8; k++)
            sparc_word(now_pos, is_encoder, buffer, i + (size_t)k * 4);
        i += 32;
    }
    while (i + 8 <= size) {
        uint64_t v;
        memcpy(&v, buffer + i, 8);
        if (!sparc_word_candidate(v)) { i += 8; continue; }
        sparc_word(now_pos, is_encoder, buffer, i);
        sparc_word(now_pos, is_encoder, buffer, i + 4);
        i += 8;
    }
#endif
    for (; i < size; i += 4)
        sparc_word(now_pos, is_encoder, buffer, i);
}

/* Apply the SPARC filter to the ELF executable sections only.  The ELF
 * header and section header table are never inside an executable
 * section, so the encoder and decoder derive the same ranges from the
 * unmodified headers.  ELF files with missing or invalid section
 * headers are left untouched; non-ELF buffers use the whole range. */
static size_t sparc_code(uint32_t now_pos, int is_encoder,
                         uint8_t *buffer, size_t size)
{
    if (size >= 20 && buffer[0] == 0x7F && buffer[1] == 'E'
            && buffer[2] == 'L' && buffer[3] == 'F' && buffer[5] == 2) {
        int cls = buffer[4];
        uint64_t shoff, shentsize, shnum;
        if (cls == 1 && size >= 52) {
            shoff = rd32be(buffer + 32);
            shentsize = rd16be(buffer + 46);
            shnum = rd16be(buffer + 48);
        } else if (cls == 2 && size >= 64) {
            shoff = rd64be(buffer + 40);
            shentsize = rd16be(buffer + 58);
            shnum = rd16be(buffer + 60);
        } else {
            return 0;
        }
        uint64_t ehsize = cls == 1 ? 52 : 64;
        if (!(shoff && shentsize >= (cls == 1 ? 40u : 64u) && shnum &&
                shnum < 65536 && shoff <= size &&
                shnum <= (size - shoff) / shentsize))
            return 0;
        uint64_t sh_end = shoff + shnum * shentsize;
        for (uint64_t s = 0; s < shnum; s++) {
            const uint8_t *sh = buffer + shoff + s * shentsize;
            uint32_t type = rd32be(sh + 4);
            uint64_t flags, off, sz;
            if (cls == 1) {
                flags = rd32be(sh + 8);
                off = rd32be(sh + 16);
                sz = rd32be(sh + 20);
            } else {
                flags = rd64be(sh + 8);
                off = rd64be(sh + 24);
                sz = rd64be(sh + 32);
            }
            if (!(flags & 0x4) || type == 8 || sz == 0) continue;
            if (off > size || sz > size - off || (off & 3)) continue;
            if (off < ehsize || (off < sh_end && off + sz > shoff))
                continue;
            sparc_range(now_pos + (uint32_t)off, is_encoder,
                        buffer + off, (size_t)sz);
        }
        return 0;
    }
    sparc_range(now_pos, is_encoder, buffer, size);
    return 0;
}

/* ------------------------------------------------------------------ */
/* Public API                                                          */
/* ------------------------------------------------------------------ */

int bcj_detect(const uint8_t *in, size_t n)
{
    if (n >= 64 && in[0] == 'M' && in[1] == 'Z') {
        /* PE: e_lfanew at 0x3C, then "PE\0\0" and the machine field. */
        uint32_t off = rd32le(in + 0x3C);
        if ((size_t)off + 26 <= n && memcmp(in + off, "PE\0\0", 4) == 0) {
            switch (rd16le(in + off + 4)) {
            case 0x014C:   /* i386  */
            case 0x8664:   /* amd64 */
                return BCJ_FILTER_X86;
            case 0x01C0:   /* ARM   */
            case 0x01C2:   /* ARMNT */
            case 0x01C4:   /* ARMv7 */
                return BCJ_FILTER_ARM;
            case 0xAA64:   /* ARM64 */
                return BCJ_FILTER_ARM64;
            default:
                return BCJ_FILTER_NONE;
            }
        }
        return BCJ_FILTER_NONE;
    }

    if (n >= 20 && in[0] == 0x7F && in[1] == 'E'
            && in[2] == 'L' && in[3] == 'F') {
        int be = (in[5] == 2);
        uint16_t machine = be ? rd16be(in + 18) : rd16le(in + 18);
        switch (machine) {
        case 3:        /* EM_386     */
        case 62:       /* EM_X86_64  */
            return BCJ_FILTER_X86;
        case 40: {     /* EM_ARM     */
            /* Thumb code has the low entry bit set. */
            uint32_t entry = 0;
            if (n >= 28) {
                if (in[4] == 2)
                    entry = be ? rd32be(in + 24) : rd32le(in + 24);
                else
                    entry = be ? rd16be(in + 24) : rd16le(in + 24);
            }
            return (entry & 1) ? BCJ_FILTER_ARMT : BCJ_FILTER_ARM;
        }
        case 183:      /* EM_AARCH64 */
            return BCJ_FILTER_ARM64;
        default:
            return BCJ_FILTER_NONE;
        }
    }

    /* a.out VAX: 4.3BSD ZMAGIC/OMAGIC/NMAGIC header.  The header has no
     * machine field, so require a consistent text+data layout and a
     * VAX-like density of 0xEF PC-relative operands whose targets land
     * inside the image (obj1: 737 operands, 63% in range). */
    if (n >= 32) {
        uint32_t magic = rd32le(in);
        if (magic == 0x107 || magic == 0x108 || magic == 0x10b) {
            uint32_t text = rd32le(in + 4);
            uint32_t data = rd32le(in + 8);
            size_t hdr = (magic == 0x10b) ? 1024 : 32;
            if (text >= 64 && (size_t)text <= n && (size_t)data <= n &&
                n >= hdr && (size_t)text + (size_t)data <= n - hdr) {
                const uint8_t *code = in + hdr;
                size_t cnt = 0, inrange = 0;
                for (size_t i = 0; i + 4 < text; i++) {
                    if (code[i] != 0xEF) continue;
                    cnt++;
                    int32_t d = (int32_t)rd32le(code + i + 1);
                    int64_t tgt = (int64_t)(hdr + i + 1) + (int64_t)d;
                    if (tgt >= 0 && tgt < (int64_t)n) inrange++;
                }
                if (cnt >= 32 && inrange * 2 >= cnt)
                    return BCJ_FILTER_VAX;
            }
        }
    }

    return BCJ_FILTER_NONE;
}

int bcj_detect_sparc(const uint8_t *in, size_t n)
{
    if (n >= 20 && in[0] == 0x7F && in[1] == 'E'
            && in[2] == 'L' && in[3] == 'F' && in[5] == 2) {
        uint16_t machine = rd16be(in + 18);
        if (machine == 2 || machine == 18 || machine == 43)
            return BCJ_FILTER_SPARC;
    }
    return BCJ_FILTER_NONE;
}

static size_t bcj_code(int filter, uint32_t now_pos, int is_encoder,
                       uint8_t *buf, size_t n)
{
    switch (filter) {
    case BCJ_FILTER_X86:   return x86_code(now_pos, is_encoder, buf, n);
    case BCJ_FILTER_ARM:   return arm_code(now_pos, is_encoder, buf, n);
    case BCJ_FILTER_ARMT:  return armthumb_code(now_pos, is_encoder, buf, n);
    case BCJ_FILTER_ARM64: return arm64_code(now_pos, is_encoder, buf, n);
    case BCJ_FILTER_VAX:   return vax_code(now_pos, is_encoder, buf, n);
    case BCJ_FILTER_VAX2:  return vax2_code(now_pos, is_encoder, buf, n);
    case BCJ_FILTER_SPARC: return sparc_code(now_pos, is_encoder, buf, n);
    default:              return (size_t)-1;
    }
}

int bcj_encode(int filter, uint8_t *buf, size_t n)
{
    if (bcj_code(filter, 0, 1, buf, n) == (size_t)-1)
        return -1;
    return 0;
}

int bcj_decode(int filter, uint8_t *buf, size_t n)
{
    if (bcj_code(filter, 0, 0, buf, n) == (size_t)-1)
        return -1;
    return 0;
}

const char *bcj_name(int filter)
{
    switch (filter) {
    case BCJ_FILTER_X86:   return "x86";
    case BCJ_FILTER_ARM:   return "arm";
    case BCJ_FILTER_ARMT:  return "armt";
    case BCJ_FILTER_ARM64: return "arm64";
    case BCJ_FILTER_VAX:   return "vax";
    case BCJ_FILTER_VAX2:  return "vax2";
    case BCJ_FILTER_SPARC: return "sparc";
    default:              return "none";
    }
}
