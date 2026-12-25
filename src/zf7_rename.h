/* Symbol renaming macros: compile zf7.c under a private namespace so the
 * ZF7 codec coexists with zfast.o / zfca.o / zf5.o / zf6.o.  Mirrors
 * zf6_rename.h. */
#define ZF_compress ZF7_compress
#define ZF_compressBound ZF7_compressBound
#define ZF_compress_fmt ZF7_compress_fmt
#define ZF_decompress ZF7_decompress
#define ZF_error ZF7_error
#define ZF_init ZF7_init
