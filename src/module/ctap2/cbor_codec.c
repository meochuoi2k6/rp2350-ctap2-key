/**
 * @file cbor_codec.c
 * @brief Canonical CBOR encoder and decoder implementation (RFC 7049 Section 3.9, MISRA-C:2012).
 */

#include "cbor_codec.h"
#include <string.h>

#define CBOR_HEAD_MT_SHIFT      (5U)
#define CBOR_MAJOR_TYPE_MASK    (0x07U)
#define CBOR_HEAD_AI_MASK       (0x1FU)
#define CBOR_AI_MAX_DIRECT      (23U)
#define CBOR_AI_ONE_BYTE        (24U)
#define CBOR_AI_TWO_BYTES       (25U)
#define CBOR_AI_FOUR_BYTES      (26U)
#define CBOR_AI_EIGHT_BYTES     (27U)
#define CBOR_AI_FALSE           (20U)
#define CBOR_AI_TRUE            (21U)
#define CBOR_SIMPLE_DIRECT_MAX  (31U)
#define CBOR_MT_TAG             (6U)
#define CBOR_MAP_PAIR_FACTOR    (2U)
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

/**
 * @brief Read and validate a CBOR head, enforcing Canonical shortest-form encoding.
 */
static app_err_t cbor_read_head(cbor_decoder_t *dec,
                                uint8_t        *out_mt,
                                uint8_t        *out_ai,
                                uint64_t       *out_val)
{
    if ((dec == NULL) || (out_mt == NULL) || (out_ai == NULL) || (out_val == NULL) || (dec->buf == NULL)) {
        return APP_ERR_INVALID_PARAM;
    }

    if (dec->offset >= dec->len) {
        return APP_ERR_NOT_FOUND;
    }

    size_t saved_offset = dec->offset;
    uint8_t initial = dec->buf[dec->offset];
    dec->offset += 1U;

    uint8_t mt = (uint8_t)(((uint32_t)initial >> CBOR_HEAD_MT_SHIFT) & CBOR_MAJOR_TYPE_MASK);
    uint8_t ai = (uint8_t)(initial & CBOR_HEAD_AI_MASK);

    if (ai <= CBOR_AI_MAX_DIRECT) {
        *out_mt  = mt;
        *out_ai  = ai;
        *out_val = (uint64_t)ai;
        return APP_ERR_OK;
    }

    size_t extra_bytes = 0U;
    switch (ai) {
        case CBOR_AI_ONE_BYTE:
            extra_bytes = 1U;
            break;
        case CBOR_AI_TWO_BYTES:
            extra_bytes = 2U;
            break;
        case CBOR_AI_FOUR_BYTES:
            extra_bytes = 4U;
            break;
        case CBOR_AI_EIGHT_BYTES:
            extra_bytes = 8U;
            break;
        default:
            /* AI 28..30 reserved; AI 31 indefinite-length is forbidden in Canonical CBOR. */
            dec->offset = saved_offset;
            return APP_ERR_INVALID_PARAM;
    }

    if (extra_bytes > (dec->len - dec->offset)) {
        dec->offset = saved_offset;
        return APP_ERR_NOT_FOUND;
    }

    uint64_t val = 0U;
    for (size_t i = 0U; i < extra_bytes; ++i) {
        val = (val << CBOR_BITS_PER_BYTE) | (uint64_t)dec->buf[dec->offset + i];
    }
    dec->offset += extra_bytes;

    /* Reject non-shortest-form arguments (RFC 7049 Section 3.9). */
    bool non_canonical = false;
    if ((ai == CBOR_AI_ONE_BYTE) && (val <= CBOR_AI_MAX_DIRECT)) {
        non_canonical = true;
    } else if ((mt == CBOR_MT_SIMPLE) && (ai == CBOR_AI_ONE_BYTE) && (val <= CBOR_SIMPLE_DIRECT_MAX)) {
        non_canonical = true;
    } else if ((ai == CBOR_AI_TWO_BYTES) && (val <= CBOR_UINT8_MAX_VAL)) {
        non_canonical = true;
    } else if ((ai == CBOR_AI_FOUR_BYTES) && (val <= CBOR_UINT16_MAX_VAL)) {
        non_canonical = true;
    } else if ((ai == CBOR_AI_EIGHT_BYTES) && (val <= CBOR_UINT32_MAX_VAL)) {
        non_canonical = true;
    } else {
        non_canonical = false;
    }

    if (non_canonical) {
        dec->offset = saved_offset;
        return APP_ERR_INVALID_PARAM;
    }

    *out_mt  = mt;
    *out_ai  = ai;
    *out_val = val;
    return APP_ERR_OK;
}

/**
 * @brief Shared helper to decode Major Type 2 (bstr) or Major Type 3 (tstr) zero-copy.
 */
static app_err_t cbor_read_bytes_item(cbor_decoder_t *dec,
                                      uint8_t         expected_mt,
                                      const uint8_t **out_data,
                                      size_t         *out_len)
{
    if ((dec == NULL) || (out_data == NULL) || (out_len == NULL) || (dec->buf == NULL)) {
        return APP_ERR_INVALID_PARAM;
    }

    size_t saved_offset = dec->offset;
    uint8_t mt = 0U;
    uint8_t ai = 0U;
    uint64_t raw_len = 0U;

    app_err_t err = cbor_read_head(dec, &mt, &ai, &raw_len);
    (void)ai;
    if (err != APP_ERR_OK) {
        return err;
    }

    if (mt != expected_mt) {
        dec->offset = saved_offset;
        return APP_ERR_INVALID_PARAM;
    }

    if (raw_len > (uint64_t)(dec->len - dec->offset)) {
        dec->offset = saved_offset;
        return APP_ERR_NOT_FOUND;
    }

    size_t item_len = (size_t)raw_len;
    *out_data = &dec->buf[dec->offset];
    *out_len  = item_len;
    dec->offset += item_len;

    return APP_ERR_OK;
}

/**
 * @brief Shared helper to decode Major Type 4 (array) or Major Type 5 (map) header.
 */
static app_err_t cbor_read_container_header(cbor_decoder_t *dec,
                                            uint8_t         expected_mt,
                                            size_t         *out_count)
{
    if ((dec == NULL) || (out_count == NULL)) {
        return APP_ERR_INVALID_PARAM;
    }

    size_t saved_offset = dec->offset;
    uint8_t mt = 0U;
    uint8_t ai = 0U;
    uint64_t raw_count = 0U;

    app_err_t err = cbor_read_head(dec, &mt, &ai, &raw_count);
    (void)ai;
    if (err != APP_ERR_OK) {
        return err;
    }

    if (mt != expected_mt) {
        dec->offset = saved_offset;
        return APP_ERR_INVALID_PARAM;
    }

    /* Check size_t fit without triggering -Wtype-limits on 64-bit hosts. */
    size_t count = (size_t)raw_count;
    if ((uint64_t)count != raw_count) {
        dec->offset = saved_offset;
        return APP_ERR_OVERFLOW;
    }

    *out_count = count;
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

app_err_t cbor_decode_uint(cbor_decoder_t *dec, uint64_t *out_val)
{
    if ((dec == NULL) || (out_val == NULL)) {
        return APP_ERR_INVALID_PARAM;
    }

    size_t saved_offset = dec->offset;
    uint8_t mt = 0U;
    uint8_t ai = 0U;
    uint64_t val = 0U;

    app_err_t err = cbor_read_head(dec, &mt, &ai, &val);
    (void)ai;
    if (err != APP_ERR_OK) {
        return err;
    }

    if (mt != CBOR_MT_UINT) {
        dec->offset = saved_offset;
        return APP_ERR_INVALID_PARAM;
    }

    *out_val = val;
    return APP_ERR_OK;
}

app_err_t cbor_decode_nint(cbor_decoder_t *dec, int64_t *out_val)
{
    if ((dec == NULL) || (out_val == NULL)) {
        return APP_ERR_INVALID_PARAM;
    }

    size_t saved_offset = dec->offset;
    uint8_t mt = 0U;
    uint8_t ai = 0U;
    uint64_t val = 0U;

    app_err_t err = cbor_read_head(dec, &mt, &ai, &val);
    (void)ai;
    if (err != APP_ERR_OK) {
        return err;
    }

    if (mt != CBOR_MT_NINT) {
        dec->offset = saved_offset;
        return APP_ERR_INVALID_PARAM;
    }

    if (val > (uint64_t)INT64_MAX) {
        dec->offset = saved_offset;
        return APP_ERR_OVERFLOW;
    }

    *out_val = -1 - (int64_t)val;
    return APP_ERR_OK;
}

app_err_t cbor_decode_bool(cbor_decoder_t *dec, bool *out_val)
{
    if ((dec == NULL) || (out_val == NULL)) {
        return APP_ERR_INVALID_PARAM;
    }

    size_t saved_offset = dec->offset;
    uint8_t mt = 0U;
    uint8_t ai = 0U;
    uint64_t val = 0U;

    app_err_t err = cbor_read_head(dec, &mt, &ai, &val);
    (void)val;
    if (err != APP_ERR_OK) {
        return err;
    }

    if (mt != CBOR_MT_SIMPLE) {
        dec->offset = saved_offset;
        return APP_ERR_INVALID_PARAM;
    }

    if (ai == CBOR_AI_FALSE) {
        *out_val = false;
    } else if (ai == CBOR_AI_TRUE) {
        *out_val = true;
    } else {
        dec->offset = saved_offset;
        return APP_ERR_INVALID_PARAM;
    }

    return APP_ERR_OK;
}

app_err_t cbor_decode_bstr(cbor_decoder_t *dec, const uint8_t **out_data, size_t *out_len)
{
    return cbor_read_bytes_item(dec, CBOR_MT_BSTR, out_data, out_len);
}

app_err_t cbor_decode_tstr(cbor_decoder_t *dec, const char **out_str, size_t *out_len)
{
    if (out_str == NULL) {
        return APP_ERR_INVALID_PARAM;
    }

    const uint8_t *raw_ptr = NULL;
    app_err_t err = cbor_read_bytes_item(dec, CBOR_MT_TSTR, &raw_ptr, out_len);
    if (err != APP_ERR_OK) {
        return err;
    }

    /* MISRA-C:2012 Note: uint8_t and char share alignment 1 and character-type aliasing. */
    *out_str = (const char *)raw_ptr;
    return APP_ERR_OK;
}

app_err_t cbor_decode_array_header(cbor_decoder_t *dec, size_t *out_count)
{
    return cbor_read_container_header(dec, CBOR_MT_ARRAY, out_count);
}

app_err_t cbor_decode_map_header(cbor_decoder_t *dec, size_t *out_count)
{
    return cbor_read_container_header(dec, CBOR_MT_MAP, out_count);
}

app_err_t cbor_skip_value(cbor_decoder_t *dec)
{
    if ((dec == NULL) || (dec->buf == NULL)) {
        return APP_ERR_INVALID_PARAM;
    }

    size_t start_offset = dec->offset;
    /* Fixed-depth stack eliminates recursion per MISRA-C:2012 Rule 17.2. */
    uint64_t stack_remaining[CBOR_MAX_NESTING_DEPTH];
    size_t depth = 1U;
    stack_remaining[0] = 1U;

    while (depth > 0U) {
        uint8_t mt = 0U;
        uint8_t ai = 0U;
        uint64_t val = 0U;

        app_err_t err = cbor_read_head(dec, &mt, &ai, &val);
        (void)ai;
        if (err != APP_ERR_OK) {
            dec->offset = start_offset;
            return err;
        }

        stack_remaining[depth - 1U] -= 1U;
        uint64_t child_items = 0U;

        switch (mt) {
            case CBOR_MT_UINT:
            case CBOR_MT_NINT:
            case CBOR_MT_SIMPLE:
                break;

            case CBOR_MT_BSTR:
            case CBOR_MT_TSTR:
                if (val > (uint64_t)(dec->len - dec->offset)) {
                    dec->offset = start_offset;
                    return APP_ERR_NOT_FOUND;
                }
                dec->offset += (size_t)val;
                break;

            case CBOR_MT_ARRAY:
                child_items = val;
                break;

            case CBOR_MT_MAP:
                if (val > (UINT64_MAX / CBOR_MAP_PAIR_FACTOR)) {
                    dec->offset = start_offset;
                    return APP_ERR_OVERFLOW;
                }
                child_items = val * CBOR_MAP_PAIR_FACTOR;
                break;

            case CBOR_MT_TAG:
                child_items = 1U;
                break;

            default:
                dec->offset = start_offset;
                return APP_ERR_INVALID_PARAM;
        }

        if (child_items > 0U) {
            if (depth >= CBOR_MAX_NESTING_DEPTH) {
                dec->offset = start_offset;
                return APP_ERR_OVERFLOW;
            }
            stack_remaining[depth] = child_items;
            depth += 1U;
        }

        while ((depth > 0U) && (stack_remaining[depth - 1U] == 0U)) {
            depth -= 1U;
        }
    }

    return APP_ERR_OK;
}