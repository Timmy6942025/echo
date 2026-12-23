/* Symbol renaming macros: compile zfast.c a second time with the cache-aware
 * MAXDEC configuration under a private namespace so both codecs coexist.
 * Mirrors sm_rename.h / txt_rename.h. */
#define ZF_compress ZFCA_compress
#define ZF_compressBound ZFCA_compressBound
#define ZF_compress_fmt ZFCA_compress_fmt
#define ZF_decompress ZFCA_decompress
#define ZF_error ZFCA_error
#define ZF_init ZFCA_init
