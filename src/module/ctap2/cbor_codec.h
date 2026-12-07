/**
 * @file cbor_codec.h
 * @brief Canonical CBOR encoder and decoder (RFC 7049 Section 3.9) for CTAP2.
 *
 * @details
 * Designed for strict MISRA-C:2012 compliance and hardware isolation:
 * - Zero dynamic memory allocation (`malloc`/`free` forbidden); operates strictly
 *   on caller-provided static buffers with explicit bounds checks.
 * - Non-recursive design: `cbor_skip_value()` uses a fixed-depth stack
 *   (`CBOR_MAX_NESTING_DEPTH`) to prevent stack overflow on RP2350.
 * - Hardware-independent: depends only on `app_error.h` and standard C11 headers.
 */

#ifndef CBOR_CODEC_H
#define CBOR_CODEC_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "app_error.h"

#ifdef __cplusplus
extern "C" {
#endif

/*--------------------------------------------------------------------
 * CBOR MAJOR TYPES & STATIC LIMITS (RFC 7049 / MISRA-C:2012)
 *--------------------------------------------------------------------*/

/** @brief Major Type 0: Unsigned integer */
#define CBOR_MT_UINT            (0U)
/** @brief Major Type 1: Negative integer (-1 - N) */
#define CBOR_MT_NINT            (1U)
/** @brief Major Type 2: Byte string */
#define CBOR_MT_BSTR            (2U)
/** @brief Major Type 3: UTF-8 text string */
#define CBOR_MT_TSTR            (3U)
/** @brief Major Type 4: Array of data items */
#define CBOR_MT_ARRAY           (4U)
/** @brief Major Type 5: Map of key-value pairs */
#define CBOR_MT_MAP             (5U)
/** @brief Major Type 7: Simple values and booleans */
#define CBOR_MT_SIMPLE          (7U)

/**
 * @brief Maximum container nesting depth supported when skipping CBOR values.
 * @note Bounded static depth eliminates recursion (MISRA-C Rule 17.2).
 */
#define CBOR_MAX_NESTING_DEPTH  (8U)

/*--------------------------------------------------------------------
 * ENCODER / DECODER CONTEXT STRUCTURES (STATIC BUFFER ONLY)
 *--------------------------------------------------------------------*/

/**
 * @brief Canonical CBOR encoder context writing into a caller-owned buffer.
 */
typedef struct {
    uint8_t *buf;       /**< Pointer to output buffer */
    size_t   capacity;  /**< Total output buffer capacity in bytes */
    size_t   offset;    /**< Current number of encoded bytes written */
} cbor_encoder_t;

/**
 * @brief CBOR decoder context reading sequentially from a read-only buffer.
 */
typedef struct {
    const uint8_t *buf;     /**< Pointer to input CBOR byte stream */
    size_t         len;     /**< Total valid length of input buffer in bytes */
    size_t         offset;  /**< Current read cursor position */
} cbor_decoder_t;

/*--------------------------------------------------------------------
 * INITIALIZATION & STATUS HELPERS
 *--------------------------------------------------------------------*/

/**
 * @brief Initialize a CBOR encoder over a caller-provided static buffer.
 * @param[out] enc      Pointer to encoder context.
 * @param[in]  buf      Output buffer (must not be NULL).
 * @param[in]  capacity Output buffer capacity in bytes.
 * @return app_err_t `APP_ERR_OK` on success, `APP_ERR_INVALID_PARAM` if NULL.
 */
app_err_t cbor_encoder_init(cbor_encoder_t *enc, uint8_t *buf, size_t capacity);

/**
 * @brief Return the total number of bytes encoded so far.
 * @param[in] enc Const pointer to encoder context.
 * @return size_t Encoded length in bytes (`0U` if `enc == NULL`).
 */
size_t cbor_encoder_len(const cbor_encoder_t *enc);

/**
 * @brief Initialize a CBOR decoder over an input buffer.
 * @param[out] dec Pointer to decoder context.
 * @param[in]  buf Input CBOR buffer (must not be NULL when `len > 0U`).
 * @param[in]  len Input length in bytes.
 * @return app_err_t `APP_ERR_OK` on success, `APP_ERR_INVALID_PARAM` on invalid args.
 */
app_err_t cbor_decoder_init(cbor_decoder_t *dec, const uint8_t *buf, size_t len);

/**
 * @brief Return the number of unread bytes remaining in the decoder.
 * @param[in] dec Const pointer to decoder context.
 * @return size_t Remaining bytes (`0U` if `dec == NULL` or exhausted).
 */
size_t cbor_decoder_remaining(const cbor_decoder_t *dec);

/*--------------------------------------------------------------------
 * CANONICAL CBOR ENCODER API
 *--------------------------------------------------------------------*/

/**
 * @brief Encode an unsigned integer (Major Type 0) in shortest canonical form.
 */
app_err_t cbor_encode_uint(cbor_encoder_t *enc, uint64_t val);

/**
 * @brief Encode a negative integer (Major Type 1, requires `val < 0`).
 */
app_err_t cbor_encode_nint(cbor_encoder_t *enc, int64_t val);

/**
 * @brief Encode a boolean value (`false` = `0xF4U`, `true` = `0xF5U`).
 */
app_err_t cbor_encode_bool(cbor_encoder_t *enc, bool val);

/**
 * @brief Encode a binary byte string (Major Type 2).
 */
app_err_t cbor_encode_bstr(cbor_encoder_t *enc, const uint8_t *data, size_t len);

/**
 * @brief Encode a null-terminated UTF-8 text string (Major Type 3).
 */
app_err_t cbor_encode_tstr(cbor_encoder_t *enc, const char *str);

/**
 * @brief Encode a CBOR array header (Major Type 4) with `count` elements following.
 */
app_err_t cbor_encode_array_header(cbor_encoder_t *enc, size_t count);

/**
 * @brief Encode a CBOR map header (Major Type 5) with `count` key-value pairs following.
 */
app_err_t cbor_encode_map_header(cbor_encoder_t *enc, size_t count);

/*--------------------------------------------------------------------
 * CANONICAL CBOR DECODER API
 *--------------------------------------------------------------------*/

/**
 * @brief Peek the Major Type of the next item without advancing `offset`.
 * @param[in]  dec            Const pointer to decoder context.
 * @param[out] out_major_type Major Type (`0..7`).
 */
app_err_t cbor_peek_major_type(const cbor_decoder_t *dec, uint8_t *out_major_type);

/**
 * @brief Decode an unsigned integer (Major Type 0).
 */
app_err_t cbor_decode_uint(cbor_decoder_t *dec, uint64_t *out_val);

/**
 * @brief Decode a negative integer (Major Type 1).
 */
app_err_t cbor_decode_nint(cbor_decoder_t *dec, int64_t *out_val);

/**
 * @brief Decode a boolean value (Major Type 7: `0xF4U` / `0xF5U`).
 */
app_err_t cbor_decode_bool(cbor_decoder_t *dec, bool *out_val);

/**
 * @brief Decode a byte string (Major Type 2) zero-copy into the input buffer.
 * @param[in,out] dec      Decoder context.
 * @param[out]    out_data Receives pointer to raw bytes inside `dec->buf`.
 * @param[out]    out_len  Receives byte string length in bytes.
 */
app_err_t cbor_decode_bstr(cbor_decoder_t *dec, const uint8_t **out_data, size_t *out_len);

/**
 * @brief Decode a text string (Major Type 3) zero-copy (not null-terminated).
 * @param[in,out] dec     Decoder context.
 * @param[out]    out_str Receives pointer to UTF-8 text inside `dec->buf`.
 * @param[out]    out_len Receives text length in bytes.
 */
app_err_t cbor_decode_tstr(cbor_decoder_t *dec, const char **out_str, size_t *out_len);

/**
 * @brief Decode a CBOR array header (Major Type 4) and return item count.
 */
app_err_t cbor_decode_array_header(cbor_decoder_t *dec, size_t *out_count);

/**
 * @brief Decode a CBOR map header (Major Type 5) and return key-value pair count.
 */
app_err_t cbor_decode_map_header(cbor_decoder_t *dec, size_t *out_count);

/**
 * @brief Skip one complete CBOR item (including nested maps and arrays).
 * @note Uses bounded iteration with a fixed-size depth stack (`CBOR_MAX_NESTING_DEPTH`);
 *       recursion is strictly avoided.
 */
app_err_t cbor_skip_value(cbor_decoder_t *dec);

#ifdef __cplusplus
}
#endif

#endif /* CBOR_CODEC_H */