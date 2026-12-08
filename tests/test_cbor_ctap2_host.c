/**
 * @file test_cbor_ctap2_host.c
 * @brief Host unit tests for Canonical CBOR codec (WP-03, TC-01 & boundary cases).
 */

#include <stdio.h>
#include <string.h>
#include "cbor_codec.h"

#define TEST_BUF_SIZE       (256U)
#define TEST_DEEP_NEST_LEN  (10U)

static uint32_t s_tests_run = 0U;
static uint32_t s_tests_failed = 0U;

#define TEST_ASSERT(cond)                                                       \
    do {                                                                        \
        if (!(cond)) {                                                          \
            (void)printf("  [FAIL] %s:%lu: %s\n",                               \
                         __FILE__, (unsigned long)__LINE__, #cond);             \
            return false;                                                       \
        }                                                                       \
    } while (0)

static bool test_cbor_canonical_integers(void)
{
    uint8_t buf[TEST_BUF_SIZE];
    cbor_encoder_t enc;
    cbor_decoder_t dec;

    const uint64_t uint_cases[] = {
        0ULL, 23ULL, 24ULL, 255ULL, 256ULL, 65535ULL, 65536ULL, 0xFFFFFFFFULL, 0x123456789ABCDEF0ULL
    };
    const size_t expected_uint_lens[] = { 1U, 1U, 2U, 2U, 3U, 3U, 5U, 5U, 9U };
    const size_t num_uint = sizeof(uint_cases) / sizeof(uint_cases[0]);

    for (size_t i = 0U; i < num_uint; ++i) {
        TEST_ASSERT(cbor_encoder_init(&enc, buf, sizeof(buf)) == APP_ERR_OK);
        TEST_ASSERT(cbor_encode_uint(&enc, uint_cases[i]) == APP_ERR_OK);
        TEST_ASSERT(cbor_encoder_len(&enc) == expected_uint_lens[i]);

        /* Verify exact wire vectors for key CTAP2 integers (0, 24, 256). */
        if (uint_cases[i] == 0ULL) {
            TEST_ASSERT(buf[0] == 0x00U);
        } else if (uint_cases[i] == 24ULL) {
            TEST_ASSERT((buf[0] == 0x18U) && (buf[1] == 0x18U));
        } else if (uint_cases[i] == 256ULL) {
            TEST_ASSERT((buf[0] == 0x19U) && (buf[1] == 0x01U) && (buf[2] == 0x00U));
        } else {
            /* Other cases verified by length and round-trip value below. */
        }

        uint64_t decoded = 0ULL;
        TEST_ASSERT(cbor_decoder_init(&dec, buf, cbor_encoder_len(&enc)) == APP_ERR_OK);
        TEST_ASSERT(cbor_decode_uint(&dec, &decoded) == APP_ERR_OK);
        TEST_ASSERT(decoded == uint_cases[i]);
        TEST_ASSERT(cbor_decoder_remaining(&dec) == 0U);
    }

    const int64_t nint_cases[] = { -1LL, -7LL, -24LL, -25LL, -1000LL, INT64_MIN };
    const size_t num_nint = sizeof(nint_cases) / sizeof(nint_cases[0]);

    for (size_t i = 0U; i < num_nint; ++i) {
        TEST_ASSERT(cbor_encoder_init(&enc, buf, sizeof(buf)) == APP_ERR_OK);
        TEST_ASSERT(cbor_encode_nint(&enc, nint_cases[i]) == APP_ERR_OK);

        /* COSE ES256 alg (-7) must encode to single byte 0x26. */
        if (nint_cases[i] == -7LL) {
            TEST_ASSERT((cbor_encoder_len(&enc) == 1U) && (buf[0] == 0x26U));
        }

        int64_t decoded = 0LL;
        TEST_ASSERT(cbor_decoder_init(&dec, buf, cbor_encoder_len(&enc)) == APP_ERR_OK);
        TEST_ASSERT(cbor_decode_nint(&dec, &decoded) == APP_ERR_OK);
        TEST_ASSERT(decoded == nint_cases[i]);
        TEST_ASSERT(cbor_decoder_remaining(&dec) == 0U);
    }

    return true;
}

static bool test_cbor_bool_and_strings(void)
{
    uint8_t buf[TEST_BUF_SIZE];
    cbor_encoder_t enc;
    cbor_decoder_t dec;
    const uint8_t sample_bytes[] = { 0xAAU, 0xBBU, 0xCCU, 0xDDU };

    TEST_ASSERT(cbor_encoder_init(&enc, buf, sizeof(buf)) == APP_ERR_OK);
    TEST_ASSERT(cbor_encode_bool(&enc, true) == APP_ERR_OK);
    TEST_ASSERT(cbor_encode_bool(&enc, false) == APP_ERR_OK);
    TEST_ASSERT(cbor_encode_bstr(&enc, sample_bytes, sizeof(sample_bytes)) == APP_ERR_OK);
    TEST_ASSERT(cbor_encode_bstr(&enc, NULL, 0U) == APP_ERR_OK);
    TEST_ASSERT(cbor_encode_tstr(&enc, "FIDO_2_0") == APP_ERR_OK);

    TEST_ASSERT(cbor_decoder_init(&dec, buf, cbor_encoder_len(&enc)) == APP_ERR_OK);

    bool b1 = false;
    bool b2 = true;
    TEST_ASSERT(cbor_decode_bool(&dec, &b1) == APP_ERR_OK);
    TEST_ASSERT(b1 == true);
    TEST_ASSERT(cbor_decode_bool(&dec, &b2) == APP_ERR_OK);
    TEST_ASSERT(b2 == false);

    const uint8_t *out_bstr = NULL;
    size_t out_bstr_len = 0U;
    TEST_ASSERT(cbor_decode_bstr(&dec, &out_bstr, &out_bstr_len) == APP_ERR_OK);
    TEST_ASSERT(out_bstr_len == sizeof(sample_bytes));
    TEST_ASSERT(memcmp(out_bstr, sample_bytes, sizeof(sample_bytes)) == 0);

    TEST_ASSERT(cbor_decode_bstr(&dec, &out_bstr, &out_bstr_len) == APP_ERR_OK);
    TEST_ASSERT(out_bstr_len == 0U);

    const char *out_tstr = NULL;
    size_t out_tstr_len = 0U;
    TEST_ASSERT(cbor_decode_tstr(&dec, &out_tstr, &out_tstr_len) == APP_ERR_OK);
    TEST_ASSERT(out_tstr_len == 8U);
    TEST_ASSERT(memcmp(out_tstr, "FIDO_2_0", 8U) == 0);
    TEST_ASSERT(cbor_decoder_remaining(&dec) == 0U);

    return true;
}

static bool test_cbor_nested_map_skip_value(void)
{
    uint8_t buf[TEST_BUF_SIZE];
    cbor_encoder_t enc;
    cbor_decoder_t dec;

    /* Encode outer map { 1: "webauthn.io", 2: { "rk": true, "nested": { "arr": [1, -7, "skip"], "empty": {} }, "flag": false }, 3: 42 }. */
    TEST_ASSERT(cbor_encoder_init(&enc, buf, sizeof(buf)) == APP_ERR_OK);
    TEST_ASSERT(cbor_encode_map_header(&enc, 3U) == APP_ERR_OK);

    TEST_ASSERT(cbor_encode_uint(&enc, 1ULL) == APP_ERR_OK);
    TEST_ASSERT(cbor_encode_tstr(&enc, "webauthn.io") == APP_ERR_OK);

    TEST_ASSERT(cbor_encode_uint(&enc, 2ULL) == APP_ERR_OK);
    TEST_ASSERT(cbor_encode_map_header(&enc, 3U) == APP_ERR_OK);
    TEST_ASSERT(cbor_encode_tstr(&enc, "rk") == APP_ERR_OK);
    TEST_ASSERT(cbor_encode_bool(&enc, true) == APP_ERR_OK);
    TEST_ASSERT(cbor_encode_tstr(&enc, "nested") == APP_ERR_OK);
    TEST_ASSERT(cbor_encode_map_header(&enc, 2U) == APP_ERR_OK);
    TEST_ASSERT(cbor_encode_tstr(&enc, "arr") == APP_ERR_OK);
    TEST_ASSERT(cbor_encode_array_header(&enc, 3U) == APP_ERR_OK);
    TEST_ASSERT(cbor_encode_uint(&enc, 1ULL) == APP_ERR_OK);
    TEST_ASSERT(cbor_encode_nint(&enc, -7LL) == APP_ERR_OK);
    TEST_ASSERT(cbor_encode_tstr(&enc, "skip") == APP_ERR_OK);
    TEST_ASSERT(cbor_encode_tstr(&enc, "empty") == APP_ERR_OK);
    TEST_ASSERT(cbor_encode_map_header(&enc, 0U) == APP_ERR_OK);
    TEST_ASSERT(cbor_encode_tstr(&enc, "flag") == APP_ERR_OK);
    TEST_ASSERT(cbor_encode_bool(&enc, false) == APP_ERR_OK);

    TEST_ASSERT(cbor_encode_uint(&enc, 3ULL) == APP_ERR_OK);
    TEST_ASSERT(cbor_encode_uint(&enc, 42ULL) == APP_ERR_OK);

    /* Decode outer map, skip key 2's 3-level nested map, and verify key 3. */
    TEST_ASSERT(cbor_decoder_init(&dec, buf, cbor_encoder_len(&enc)) == APP_ERR_OK);
    size_t map_count = 0U;
    TEST_ASSERT(cbor_decode_map_header(&dec, &map_count) == APP_ERR_OK);
    TEST_ASSERT(map_count == 3U);

    uint64_t key = 0ULL;
    const char *rp_id = NULL;
    size_t rp_len = 0U;
    TEST_ASSERT(cbor_decode_uint(&dec, &key) == APP_ERR_OK);
    TEST_ASSERT(key == 1ULL);
    TEST_ASSERT(cbor_decode_tstr(&dec, &rp_id, &rp_len) == APP_ERR_OK);
    TEST_ASSERT((rp_len == 11U) && (memcmp(rp_id, "webauthn.io", 11U) == 0));

    TEST_ASSERT(cbor_decode_uint(&dec, &key) == APP_ERR_OK);
    TEST_ASSERT(key == 2ULL);
    TEST_ASSERT(cbor_skip_value(&dec) == APP_ERR_OK);

    uint64_t trailing_val = 0ULL;
    TEST_ASSERT(cbor_decode_uint(&dec, &key) == APP_ERR_OK);
    TEST_ASSERT(key == 3ULL);
    TEST_ASSERT(cbor_decode_uint(&dec, &trailing_val) == APP_ERR_OK);
    TEST_ASSERT(trailing_val == 42ULL);
    TEST_ASSERT(cbor_decoder_remaining(&dec) == 0U);

    return true;
}

static bool test_cbor_boundary_and_malformed(void)
{
    uint8_t small_buf[3];
    cbor_encoder_t enc;
    cbor_decoder_t dec;

    /* Verify encoder overflow rollback when payload does not fit. */
    const uint8_t payload[4] = { 1U, 2U, 3U, 4U };
    TEST_ASSERT(cbor_encoder_init(&enc, small_buf, sizeof(small_buf)) == APP_ERR_OK);
    TEST_ASSERT(cbor_encode_bstr(&enc, payload, sizeof(payload)) == APP_ERR_OVERFLOW);
    TEST_ASSERT(cbor_encoder_len(&enc) == 0U);

    /* Reject non-canonical shortest-form encoding (0x18 0x05 instead of 0x05). */
    const uint8_t non_canonical[] = { 0x18U, 0x05U };
    uint64_t out_u = 0ULL;
    TEST_ASSERT(cbor_decoder_init(&dec, non_canonical, sizeof(non_canonical)) == APP_ERR_OK);
    TEST_ASSERT(cbor_decode_uint(&dec, &out_u) == APP_ERR_INVALID_PARAM);
    TEST_ASSERT(cbor_decoder_remaining(&dec) == sizeof(non_canonical));

    /* Reject indefinite-length map marker (0xBF). */
    const uint8_t indef_map[] = { 0xBFU, 0xFFU };
    size_t out_cnt = 0U;
    TEST_ASSERT(cbor_decoder_init(&dec, indef_map, sizeof(indef_map)) == APP_ERR_OK);
    TEST_ASSERT(cbor_decode_map_header(&dec, &out_cnt) == APP_ERR_INVALID_PARAM);

    /* Reject truncated uint16 stream (0x19 0x01). */
    const uint8_t truncated[] = { 0x19U, 0x01U };
    TEST_ASSERT(cbor_decoder_init(&dec, truncated, sizeof(truncated)) == APP_ERR_OK);
    TEST_ASSERT(cbor_decode_uint(&dec, &out_u) == APP_ERR_NOT_FOUND);

    /* Reject nesting deeper than CBOR_MAX_NESTING_DEPTH (9 nested 1-element arrays + uint). */
    const uint8_t deep_nest[TEST_DEEP_NEST_LEN] = {
        0x81U, 0x81U, 0x81U, 0x81U, 0x81U, 0x81U, 0x81U, 0x81U, 0x81U, 0x01U
    };
    TEST_ASSERT(cbor_decoder_init(&dec, deep_nest, sizeof(deep_nest)) == APP_ERR_OK);
    TEST_ASSERT(cbor_skip_value(&dec) == APP_ERR_OVERFLOW);
    TEST_ASSERT(cbor_decoder_remaining(&dec) == sizeof(deep_nest));

    return true;
}

static void run_test(const char *name, bool (*fn)(void))
{
    s_tests_run += 1U;
    if (fn()) {
        (void)printf("[PASS] %s\n", name);
    } else {
        s_tests_failed += 1U;
        (void)printf("[FAIL] %s\n", name);
    }
}

int main(void)
{
    run_test("test_cbor_canonical_integers", test_cbor_canonical_integers);
    run_test("test_cbor_bool_and_strings", test_cbor_bool_and_strings);
    run_test("test_cbor_nested_map_skip_value", test_cbor_nested_map_skip_value);
    run_test("test_cbor_boundary_and_malformed", test_cbor_boundary_and_malformed);

    (void)printf("\nSummary: %lu/%lu passed\n",
                 (unsigned long)(s_tests_run - s_tests_failed),
                 (unsigned long)s_tests_run);

    return (s_tests_failed == 0U) ? 0 : 1;
}