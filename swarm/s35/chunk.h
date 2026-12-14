#ifndef CHUNK_H
#define CHUNK_H
#include <stddef.h>
#include <stdint.h>

/* ECHCHNK1 container (all integers little-endian):
 *
 *   0..7    magic "ECHCHNK1"
 *   8..15   original plaintext length (u64)
 *  16..19   chunk size (u32, 65536 here)
 *  20..23   chunk count (u32)
 *  24      mode: 1 = byte, persistent range-coder state
 *               2 = lz,   independent FLZ frame per chunk
 *  25      byte-coder config id (0 for lz)
 *  26      flags (bit0 = double-buffered reader used)
 *  27..31  reserved, zero
 *  32..    payload
 *
 * byte mode payload: one continuous range-coded stream; chunk boundaries are
 *                    invisible on the wire and only drive I/O.  Concatenating
 *                    the chunks reproduces the one-shot stream exactly.
 * lz mode payload:   nchunks records of [u32 clen][clen bytes], each an
 *                    independently decodable FLZ frame.  Chunks may be coded
 *                    in parallel and written in order.
 */
#define CHUNK_MAGIC "ECHCHNK1"
#define CHUNK_HDR   32
#define CHUNK_MODE_BYTE 1
#define CHUNK_MODE_LZ   2

typedef struct {
    double enc_secs;
    double dec_secs;
    size_t comp_size;
    size_t nchunks;
    size_t max_chunk_out;
    int rc;
} ChunkStats;

int chunk_encode_file(const char *inpath, const char *outpath,
                      int mode, size_t chunk_size, int pipelined,
                      ChunkStats *st);
int chunk_decode_file(const char *inpath, const char *outpath,
                      ChunkStats *st);
int chunk_header(const char *path, uint64_t *orig, size_t *chunk,
                 size_t *nchunks, int *mode, uint8_t *cfg);
const char *chunk_mode_name(int mode);

#endif
