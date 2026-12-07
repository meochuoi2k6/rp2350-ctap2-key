/**
 * @file cbor_codec.c
 * @brief Canonical CBOR encoder implementation (RFC 7049 Section 3.9, MISRA-C:2012).
 */

#include "cbor_codec.h"
#include <string.h>

#define CBOR_HEAD_MT_SHIFT      (5U)
#define CBOR_MAJOR_TYPE_MASK    (0x07U)
#define CBOR_AI_MAX_DIRECT      (23U)
#define CBOR_AI_ONE_BYTE        (24U)
#define CBOR_AI_TWO_BYTES       (25U)
#define CBOR_AI_FOUR_BYTES      (26U)
#define CBOR_AI_EIGHT_BYTES     (27U)
#define CBOR_AI_FALSE           (20U)
#define CBOR_AI_TRUE            (21U)
#define CBOR_UINT8_MAX_VAL      (0xFFU)
#define CBOR_UINT16_MAX_VAL     (0xFFFFU)
#define CBOR_UINT32_MAX_VAL     (0xFFFFFFFFUL)
#define CBOR_BYTE_MASK          (0xFFU)
#define CBOR_BITS_PER_BYTE      (8U)

/**
 * @brief Write a Canonical CBOR head (Major Type + shortest-form argument).
 */
static app_err_t cbor_write_head(cbor_encoder_t *enc, uint8_t major_type, uint64_t val)
{
    if ((enc == NULL) || (enc->buf == NULL)) {
        return APP_ERR_INVALID_PARAM;
    }

    uint8_t ai = 0U;
    size_t extra_bytes = 0U;

    if (val <= CBOR_AI_MAX_DIRECT) {
        ai = (uint8_t)val;
        extra_bytes = 0U;
    } else if (val <= CBOR_UINT8_MAX_VAL) {
        ai = CBOR_AI_ONE_BYTE;
        extra_bytes = 1U;
    } else if (val <= CBOR_UINT16_MAX_VAL) {
        ai = CBOR_AI_TWO_BYTES;
        extra_bytes = 2U;
    } else if (val <= CBOR_UINT32_MAX_VAL) {
        ai = CBOR_AI_FOUR_BYTES;
        extra_bytes = 4U;
    } else {
        ai = CBOR_AI_EIGHT_BYTES;
        extra_bytes = 8U;
    }

    size_t need = 1U + extra_bytes;
    if ((enc->offset > enc->capacity) || (need > (enc->capacity - enc->offset))) {
        return APP_ERR_OVERFLOW;
    }

    /* Cast to uint32_t before shifting to satisfy MISRA-C Rule 10.1. */
    uint8_t mt_prefix = (uint8_t)(((uint32_t)major_type & CBOR_MAJOR_TYPE_MASK) << CBOR_HEAD_MT_SHIFT);
    enc->buf[enc->offset] = (uint8_t)(mt_prefix | ai);
    enc->offset += 1U;

    /* Emit multi-byte CBOR integer arguments in Big-Endian (network) byte order. */
    for (size_t i = extra_bytes; i > 0U; --i) {
        uint32_t shift = (uint32_t)(i - 1U) * CBOR_BITS_PER_BYTE;
        enc->buf[enc->offset] = (uint8_t)((val >> shift) & CBOR_BYTE_MASK);
        enc->offset += 1U;
    }

    return APP_ERR_OK;
}

/**
 * @brief Shared helper to encode Major Type 2 (bstr) or Major Type 3 (tstr).
 */
static app_err_t cbor_write_bytes_item(cbor_encoder_t *enc,
                                       uint8_t         major_type,
                                       const void     *data,
                                       size_t          len)
{
    if ((enc == NULL) || (enc->buf == NULL) || ((data == NULL) && (len > 0U))) {
        return APP_ERR_INVALID_PARAM;
    }

    /* Roll back offset if the payload does not fit after writing the head. */
    size_t saved_offset = enc->offset;
    app_err_t err = cbor_write_head(enc, major_type, (uint64_t)len);
    if (err != APP_ERR_OK) {
        return err;
    }

    if (len > (enc->capacity - enc->offset)) {
        enc->offset = saved_offset;
        return APP_ERR_OVERFLOW;
    }

    if (len > 0U) {
        (void)memcpy(&enc->buf[enc->offset], data, len);
        enc->offset += len;
    }

    return APP_ERR_OK;
}

app_err_t cbor_encoder_init(cbor_encoder_t *enc, uint8_t *buf, size_t capacity)
{
    if ((enc == NULL) || (buf == NULL)) {
        return APP_ERR_INVALID_PARAM;
    }

    enc->buf      = buf;
    enc->capacity = capacity;
    enc->offset   = 0U;

    return APP_ERR_OK;
}

size_t cbor_encoder_len(const cbor_encoder_t *enc)
{
    if (enc == NULL) {
        return 0U;
    }

    return enc->offset;
}

app_err_t cbor_decoder_init(cbor_decoder_t *dec, const uint8_t *buf, size_t len)
{
    if ((dec == NULL) || ((buf == NULL) && (len > 0U))) {
        return APP_ERR_INVALID_PARAM;
    }

    dec->buf    = buf;
    dec->len    = len;
    dec->offset = 0U;

    return APP_ERR_OK;
}

size_t cbor_decoder_remaining(const cbor_decoder_t *dec)
{
    if ((dec == NULL) || (dec->offset >= dec->len)) {
        return 0U;
    }

    return (dec->len - dec->offset);
}

app_err_t cbor_peek_major_type(const cbor_decoder_t *dec, uint8_t *out_major_type)
{
    if ((dec == NULL) || (out_major_type == NULL) || (dec->buf == NULL)) {
        return APP_ERR_INVALID_PARAM;
    }

    if (dec->offset >= dec->len) {
        return APP_ERR_NOT_FOUND;
    }

    *out_major_type = (uint8_t)(((uint32_t)dec->buf[dec->offset] >> CBOR_HEAD_MT_SHIFT) & CBOR_MAJOR_TYPE_MASK);

    return APP_ERR_OK;
}

app_err_t cbor_encode_uint(cbor_encoder_t *enc, uint64_t val)
{
    return cbor_write_head(enc, CBOR_MT_UINT, val);
}

app_err_t cbor_encode_nint(cbor_encoder_t *enc, int64_t val)
{
    if (val >= 0) {
        return APP_ERR_INVALID_PARAM;
    }

    /* Compute (-1 - val) as -(val + 1) so even INT64_MIN cannot overflow signed arithmetic. */
    uint64_t encoded = (uint64_t)(-(val + 1));

    return cbor_write_head(enc, CBOR_MT_NINT, encoded);
}

app_err_t cbor_encode_bool(cbor_encoder_t *enc, bool val)
{
    uint64_t simple_val = val ? (uint64_t)CBOR_AI_TRUE : (uint64_t)CBOR_AI_FALSE;

    return cbor_write_head(enc, CBOR_MT_SIMPLE, simple_val);
}

app_err_t cbor_encode_bstr(cbor_encoder_t *enc, const uint8_t *data, size_t len)
{
    return cbor_write_bytes_item(enc, CBOR_MT_BSTR, data, len);
}

app_err_t cbor_encode_tstr(cbor_encoder_t *enc, const char *str)
{
    if (str == NULL) {
        return APP_ERR_INVALID_PARAM;
    }

    return cbor_write_bytes_item(enc, CBOR_MT_TSTR, str, strlen(str));
}

app_err_t cbor_encode_array_header(cbor_encoder_t *enc, size_t count)
{
    return cbor_write_head(enc, CBOR_MT_ARRAY, (uint64_t)count);
}

app_err_t cbor_encode_map_header(cbor_encoder_t *enc, size_t count)
{
    return cbor_write_head(enc, CBOR_MT_MAP, (uint64_t)count);
}