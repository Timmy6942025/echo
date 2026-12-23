/* Symbol renaming macros: compile zf6.c under a private namespace so the
 * ZF6 codec coexists with zfast.o / zfca.o / zf5.o.  Mirrors zf5_rename.h. */
#define ZF_compress ZF6_compress
#define ZF_compressBound ZF6_compressBound
#define ZF_compress_fmt ZF6_compress_fmt
#define ZF_decompress ZF6_decompress
#define ZF_error ZF6_error
#define ZF_init ZF6_init
