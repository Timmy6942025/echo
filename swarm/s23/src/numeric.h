#ifndef ECHO_NUMERIC_H
#define ECHO_NUMERIC_H

#include "echo.h"

/* Byte-level delta coder for smooth 16-bit little-endian numeric telemetry.
 * Codes only the sign of a +/-1 step (plus a rare escape), so a random walk
 * costs about one bit per value. Both endpoints derive the delta statistics
 * from the decoded values; zero model bytes are transmitted. */
#define ECHO_PROFILE_NUMERIC 3u
#define ECHO_PROFILE_RAW     4u
#define ECHO_PROFILE_AUTO    5u
#define ECHO_PROFILE_BYTE    6u
#define ECHO_PROFILE_LZ      7u
#define ECHO_PROFILE_AUTOFAST 8u
#define ECHO_PROFILE_LZS      9u

/* lanes = number of interleaved 16-bit value streams (1, 2 or 4).
 * echo_encode_numeric_auto tries each and returns the best encoding plus
 * the chosen lane count. */
uint8_t *echo_encode_numeric(const uint8_t *in, size_t inlen, size_t *outlen,
                             unsigned lanes);
uint8_t *echo_decode_numeric(const uint8_t *in, size_t inlen, size_t *outlen,
                             size_t expected_len, unsigned lanes);
size_t echo_numeric_size(const uint8_t *in, size_t inlen, unsigned lanes);
uint8_t *echo_encode_numeric_auto(const uint8_t *in, size_t inlen,
                                  size_t *outlen, unsigned *lanes_out);
#endif
