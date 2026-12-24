/* Symbol renaming macros: compile zf5.c under a private namespace so the
 * ZF5 codec coexists with zfast.o / zfca.o.  Mirrors zfca_rename.h. */
#define ZF_compress ZF5_compress
#define ZF_compress_win ZF5_compress_win
#define ZF_compressBound ZF5_compressBound
#define ZF_compress_fmt ZF5_compress_fmt
#define ZF_decompress ZF5_decompress
#define ZF_decompress_scratch ZF5_decompress_scratch
#define ZF_totlit ZF5_totlit
#define ZF_warm ZF5_warm
#define ZF_error ZF5_error
#define ZF_init ZF5_init
