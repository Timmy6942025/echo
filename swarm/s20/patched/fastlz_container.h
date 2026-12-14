#ifndef FASTLZ_CONTAINER_H
#define FASTLZ_CONTAINER_H

#include <stddef.h>
#include <stdint.h>

/* Compact container around the UNMODIFIED FastLZ bitstream.
 *
 * Standard FLZ1 container: 10-byte header + five (sym,len) tables, each
 * prefixed by a 16-bit count.  For a 40-byte message that is 60-180 bytes
 * of framing before a single payload bit.  This wrapper keeps the entropy
 * coder byte-for-byte unchanged and replaces only the container:
 *
 *   byte0 = 0x10|mode        mode 0 = raw, 1 = own tables, 2 = shared tables
 *   varint(rawlen)
 *   mode 0: raw bytes
 *   mode 1: flags, reps, five varint-count (sym,len) tables, FLZ bitstream
 *   mode 2: FLZ bitstream only (table set supplied by caller/batch)
 *
 * A table set caches the reconstructed FLZ1 header so a batch pays for
 * Huffman tables once, not once per message.
 */
#define FLCB_MODE_RAW    0
#define FLCB_MODE_OWN    1
#define FLCB_MODE_SHARED 2

typedef struct {
    uint8_t  hdr[4096];   /* reconstructed FLZ1 header (magic..tables) */
    size_t   hdr_len;
    uint8_t  lens[5][256];/* code lengths of the cached table set */
    uint8_t  flags, reps;
    int      valid;
} FLCBTableSet;

size_t FLCB_compress(const uint8_t *src, size_t n, uint8_t *dst, size_t cap,
                     FLCBTableSet *ts);
size_t FLCB_decompress(const uint8_t *src, size_t n, uint8_t *dst, size_t cap,
                       FLCBTableSet *ts);
const char *FLCB_error(void);

#endif
