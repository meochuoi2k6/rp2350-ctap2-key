/**
 * @file test_cbor_ctap2_host.c
 * @brief Host unit tests cho Canonical CBOR & CTAP2 (WP-03: TC-01..TC-06, WP-03B ClientPIN: TC-07..TC-10).
 */

#include <stdio.h>
#include <string.h>
#include "cbor_codec.h"
#include "ctap2.h"

#define TEST_BUF_SIZE           (256U)
#define TEST_CTAP2_MSG_BUF_SIZE (CTAP2_MAX_MSG_SIZE)
#define TEST_DEEP_NEST_LEN      (10U)
#define MOCK_MAX_CREDS          (8U)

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

/*--------------------------------------------------------------------
 * BỘ GIẢ LẬP PHẦN CỨNG MẬT MÃ (MOCK CRYPTO_IF_T CHO KIỂM THỬ TRÊN PC)
 *--------------------------------------------------------------------*/

/** @brief Kho lưu trữ bản ghi khóa giả lập trên RAM máy tính (thay cho ATECC608B / Flash) */
static crypto_credential_record_t s_mock_creds[MOCK_MAX_CREDS];
/** @brief Số lượng khóa hiện đang lưu trong kho giả lập */
static uint8_t                    s_mock_cred_count = 0U;
/** @brief Bộ đếm chữ ký giả lập (khởi tạo để lần tăng đầu tiên cho ra 0x01020304 dễ kiểm tra Big-Endian) */
static uint32_t                   s_mock_sign_counter = 0x01020303UL;
/** @brief Mã định danh AAGUID mẫu 16 bytes dùng để đối chiếu trong TC-03 và TC-04 */
static const uint8_t              s_test_aaguid[CTAP2_AAGUID_SIZE] = {
    0x52U, 0x50U, 0x32U, 0x33U, 0x35U, 0x30U, 0x2DU, 0x46U,
    0x49U, 0x44U, 0x4FU, 0x32U, 0x2DU, 0x4BU, 0x45U, 0x59U
};

/** @brief Trạng thái PIN giả lập (thay cho vùng Flash PIN của TV1) */
static bool    s_mock_pin_set     = false;
static uint8_t s_mock_pin_retries = CRYPTO_PIN_MAX_RETRIES;
static uint8_t s_mock_pin_hash[CRYPTO_PIN_HASH_SIZE];

static void mock_crypto_reset_state(void)
{
    (void)memset(s_mock_creds, 0, sizeof(s_mock_creds));
    s_mock_cred_count   = 0U;
    s_mock_sign_counter = 0x01020303UL;
    s_mock_pin_set      = false;
    s_mock_pin_retries  = CRYPTO_PIN_MAX_RETRIES;
    (void)memset(s_mock_pin_hash, 0, sizeof(s_mock_pin_hash));
}

static app_err_t mock_crypto_init(void)
{
    return APP_ERR_OK;
}

static bool mock_crypto_is_se_active(void)
{
    return false;
}

/**
 * @brief Hàm băm giả lập tất định 32 bytes (đảm bảo hai chuỗi rp.id khác nhau sinh 2 mã băm khác nhau).
 */
static app_err_t mock_crypto_sha256(const uint8_t *data,
                                    size_t         len,
                                    uint8_t        out_digest[CRYPTO_SHA256_DIGEST_SIZE])
{
    if ((out_digest == NULL) || ((data == NULL) && (len > 0U))) {
        return APP_ERR_INVALID_PARAM;
    }

    /* acc: biến tích lũy băm giả lập kiểu FNV-1a 32-bit nhân bản ra 32 bytes */
    uint32_t acc = 0x811C9DC5UL;
    for (size_t i = 0U; i < len; ++i) {
        acc ^= (uint32_t)data[i];
        acc *= 0x01000193UL;
    }

    for (size_t j = 0U; j < CRYPTO_SHA256_DIGEST_SIZE; ++j) {
        out_digest[j] = (uint8_t)(((acc >> ((j % 4U) * 8U)) ^ (uint32_t)j ^ (uint32_t)len) & 0xFFUL);
    }

    return APP_ERR_OK;
}

static app_err_t mock_crypto_hmac_sha256(const uint8_t *key,
                                         size_t         key_len,
                                         const uint8_t *data,
                                         size_t         data_len,
                                         uint8_t        out_mac[CRYPTO_SHA256_DIGEST_SIZE])
{
    /* HMAC giả lập có phụ thuộc khóa: băm dữ liệu rồi XOR với khóa (đủ để phân biệt khóa đúng/sai) */
    if ((key == NULL) || (key_len == 0U) || (mock_crypto_sha256(data, data_len, out_mac) != APP_ERR_OK)) {
        return APP_ERR_INVALID_PARAM;
    }
    for (size_t i = 0U; i < CRYPTO_SHA256_DIGEST_SIZE; ++i) {
        out_mac[i] = (uint8_t)(out_mac[i] ^ key[i % key_len]);
    }
    return APP_ERR_OK;
}

static app_err_t mock_crypto_random_bytes(uint8_t *out_buf, size_t len)
{
    if (out_buf == NULL) {
        return APP_ERR_INVALID_PARAM;
    }
    for (size_t i = 0U; i < len; ++i) {
        out_buf[i] = (uint8_t)(0xA0U + (uint8_t)(i & 0x1FU));
    }
    return APP_ERR_OK;
}

static app_err_t mock_crypto_next_sign_count(uint32_t *out_count)
{
    if (out_count == NULL) {
        return APP_ERR_INVALID_PARAM;
    }
    s_mock_sign_counter += 1UL;
    *out_count = s_mock_sign_counter;
    return APP_ERR_OK;
}

static app_err_t mock_crypto_generate_credential(const uint8_t               rp_id_hash[CRYPTO_SHA256_DIGEST_SIZE],
                                                 const uint8_t              *user_id,
                                                 uint8_t                     user_id_len,
                                                 const char                 *user_name,
                                                 bool                        resident_key,
                                                 crypto_credential_record_t *out_record)
{
    if ((rp_id_hash == NULL) || (user_id == NULL) || (out_record == NULL)) {
        return APP_ERR_INVALID_PARAM;
    }
    if (s_mock_cred_count >= MOCK_MAX_CREDS) {
        return APP_ERR_OVERFLOW;
    }

    /* rec: bản ghi khóa mới sinh ra với cred_id 16 bytes và tọa độ khóa công khai X=0x11.., Y=0x22.. */
    crypto_credential_record_t *rec = &s_mock_creds[s_mock_cred_count];
    (void)memset(rec, 0, sizeof(*rec));

    rec->cred_id_len = 16U;
    for (uint8_t i = 0U; i < rec->cred_id_len; ++i) {
        rec->cred_id[i] = (uint8_t)(0xC0U + (uint8_t)(s_mock_cred_count * 16U) + i);
    }

    (void)memcpy(rec->rp_id_hash, rp_id_hash, CRYPTO_SHA256_DIGEST_SIZE);
    rec->user_id_len = user_id_len;
    (void)memcpy(rec->user_id, user_id, (size_t)user_id_len);

    if (user_name != NULL) {
        size_t ulen = strlen(user_name);
        size_t copy_len = (ulen >= CRYPTO_USER_NAME_MAX_LEN) ? (CRYPTO_USER_NAME_MAX_LEN - 1U) : ulen;
        (void)memcpy(rec->user_name, user_name, copy_len);
        rec->user_name[copy_len] = '\0';
    }

    (void)memset(&rec->pubkey_xy[0], 0x11, 32U);
    (void)memset(&rec->pubkey_xy[32], 0x22, 32U);
    rec->slot_or_wrap_idx = (uint8_t)(s_mock_cred_count + 1U);
    rec->is_resident      = resident_key;

    s_mock_cred_count = (uint8_t)(s_mock_cred_count + 1U);
    *out_record = *rec;
    return APP_ERR_OK;
}

static app_err_t mock_crypto_find_credential(const uint8_t               rp_id_hash[CRYPTO_SHA256_DIGEST_SIZE],
                                             const uint8_t              *cred_id,
                                             uint8_t                     cred_id_len,
                                             uint16_t                    start_index,
                                             uint16_t                   *out_next_index,
                                             crypto_credential_record_t *out_record)
{
    if ((rp_id_hash == NULL) || (out_record == NULL)) {
        return APP_ERR_INVALID_PARAM;
    }

    for (uint16_t i = start_index; i < (uint16_t)s_mock_cred_count; ++i) {
        const crypto_credential_record_t *cand = &s_mock_creds[i];
        if (memcmp(cand->rp_id_hash, rp_id_hash, CRYPTO_SHA256_DIGEST_SIZE) != 0) {
            continue;
        }

        if (cred_id != NULL) {
            if ((cand->cred_id_len == cred_id_len) &&
                (memcmp(cand->cred_id, cred_id, (size_t)cred_id_len) == 0)) {
                *out_record = *cand;
                if (out_next_index != NULL) {
                    *out_next_index = (uint16_t)(i + 1U);
                }
                return APP_ERR_OK;
            }
        } else {
            if (cand->is_resident) {
                *out_record = *cand;
                if (out_next_index != NULL) {
                    *out_next_index = (uint16_t)(i + 1U);
                }
                return APP_ERR_OK;
            }
        }
    }

    return APP_ERR_NOT_FOUND;
}

static app_err_t mock_crypto_sign_with_credential(const crypto_credential_record_t *record,
                                                  const uint8_t                     digest[CRYPTO_SHA256_DIGEST_SIZE],
                                                  uint8_t                           out_raw_sig[CRYPTO_P256_RAW_SIG_SIZE])
{
    if ((record == NULL) || (digest == NULL) || (out_raw_sig == NULL)) {
        return APP_ERR_INVALID_PARAM;
    }

    /* Sinh chữ ký thô giả lập với byte đầu R[0]=0x85 (>=0x80) để kiểm tra luôn bọc DER thực tế */
    out_raw_sig[0] = 0x85U;
    for (size_t i = 1U; i < 32U; ++i) {
        out_raw_sig[i] = (uint8_t)(digest[i] ^ record->slot_or_wrap_idx);
    }
    out_raw_sig[32] = 0x7AU;
    for (size_t j = 1U; j < 32U; ++j) {
        out_raw_sig[32U + j] = digest[j];
    }
    return APP_ERR_OK;
}

static app_err_t mock_crypto_reset_all(void)
{
    s_mock_cred_count = 0U;
    (void)memset(s_mock_creds, 0, sizeof(s_mock_creds));
    return APP_ERR_OK;
}

/* ECDH giả lập: sharedSecret = H(khóa công khai của Host), bỏ qua priv -> Host tự tính được cùng giá trị */
static app_err_t mock_crypto_ecdh_keygen(uint8_t out_priv[CRYPTO_P256_PRIVKEY_SIZE],
                                         uint8_t out_pubkey_xy[CRYPTO_P256_PUBKEY_SIZE])
{
    (void)memset(out_priv, 0x11, CRYPTO_P256_PRIVKEY_SIZE);
    (void)memset(out_pubkey_xy, 0x33, CRYPTO_P256_PUBKEY_SIZE);
    return APP_ERR_OK;
}

static app_err_t mock_crypto_ecdh_shared_secret(const uint8_t priv[CRYPTO_P256_PRIVKEY_SIZE],
                                                const uint8_t peer_pubkey_xy[CRYPTO_P256_PUBKEY_SIZE],
                                                uint8_t out_shared_secret[CRYPTO_SHA256_DIGEST_SIZE])
{
    (void)priv;
    return mock_crypto_sha256(peer_pubkey_xy, CRYPTO_P256_PUBKEY_SIZE, out_shared_secret);
}

/* AES giả lập: XOR với khóa (mã hóa = giải mã), đủ để kiểm tra luồng dữ liệu ClientPIN */
static app_err_t mock_crypto_aes256_cbc_crypt(const uint8_t key[CRYPTO_AES256_KEY_SIZE],
                                              bool encrypt,
                                              const uint8_t *in_data,
                                              size_t len,
                                              uint8_t *out_data)
{
    (void)encrypt;
    for (size_t i = 0U; i < len; ++i) {
        out_data[i] = (uint8_t)(in_data[i] ^ key[i % CRYPTO_AES256_KEY_SIZE]);
    }
    return APP_ERR_OK;
}

static app_err_t mock_crypto_pin_get_state(bool *out_pin_set,
                                           uint8_t *out_retries,
                                           uint8_t out_pin_hash[CRYPTO_PIN_HASH_SIZE])
{
    *out_pin_set = s_mock_pin_set;
    *out_retries = s_mock_pin_retries;
    if (out_pin_hash != NULL) {
        (void)memcpy(out_pin_hash, s_mock_pin_hash, CRYPTO_PIN_HASH_SIZE);
    }
    return APP_ERR_OK;
}

static app_err_t mock_crypto_pin_set_state(bool pin_set,
                                           uint8_t retries,
                                           const uint8_t pin_hash[CRYPTO_PIN_HASH_SIZE])
{
    s_mock_pin_set     = pin_set;
    s_mock_pin_retries = retries;
    if (pin_hash != NULL) {
        (void)memcpy(s_mock_pin_hash, pin_hash, CRYPTO_PIN_HASH_SIZE);
    } else {
        (void)memset(s_mock_pin_hash, 0, CRYPTO_PIN_HASH_SIZE);
    }
    return APP_ERR_OK;
}

/** @brief Bảng hợp đồng Mock `crypto_if_t` truyền vào `ctap2_init` khi test trên máy tính */
static const crypto_if_t s_mock_crypto_if = {
    .init                  = mock_crypto_init,
    .is_hardware_se_active = mock_crypto_is_se_active,
    .sha256                = mock_crypto_sha256,
    .hmac_sha256           = mock_crypto_hmac_sha256,
    .random_bytes          = mock_crypto_random_bytes,
    .next_sign_count       = mock_crypto_next_sign_count,
    .generate_credential   = mock_crypto_generate_credential,
    .find_credential       = mock_crypto_find_credential,
    .sign_with_credential  = mock_crypto_sign_with_credential,
    .reset_all_credentials = mock_crypto_reset_all,
    .ecdh_keygen           = mock_crypto_ecdh_keygen,
    .ecdh_shared_secret    = mock_crypto_ecdh_shared_secret,
    .aes256_cbc_crypt      = mock_crypto_aes256_cbc_crypt,
    .pin_get_state         = mock_crypto_pin_get_state,
    .pin_set_state         = mock_crypto_pin_set_state
};

/*--------------------------------------------------------------------
 * KỊCH BẢN KIỂM THỬ TC-02..TC-06 CHO GIAO THỨC CTAP2
 *--------------------------------------------------------------------*/

/**
 * @brief TC-02: Kiểm thử 3 trường hợp góc của bộ bọc chữ ký ASN.1 DER (0x7F, 0x80, byte 0x00 dẫn đầu).
 */
static bool test_tc02_asn1_der_corner_cases(void)
{
    uint8_t raw_sig[CRYPTO_P256_RAW_SIG_SIZE];
    uint8_t der_out[CTAP2_DER_SIG_MAX_SIZE];
    size_t der_len = 0U;

    /* Vector 1: R[0] = 0x7F, S[0] = 0x7F -> không chèn 0x00, tổng chiều dài đúng 70 bytes */
    (void)memset(raw_sig, 0x11, sizeof(raw_sig));
    raw_sig[0]  = 0x7FU;
    raw_sig[32] = 0x7FU;
    TEST_ASSERT(ctap2_encode_der_sig(raw_sig, der_out, sizeof(der_out), &der_len) == APP_ERR_OK);
    TEST_ASSERT(der_len == 70U);
    TEST_ASSERT((der_out[0] == 0x30U) && (der_out[1] == 68U));
    TEST_ASSERT((der_out[2] == 0x02U) && (der_out[3] == 32U) && (der_out[4] == 0x7FU));

    /* Vector 2: R[0] = 0x80, S[0] = 0x80 -> chèn 0x00 ở đầu cả R và S, tổng chiều dài 72 bytes */
    raw_sig[0]  = 0x80U;
    raw_sig[32] = 0x80U;
    TEST_ASSERT(ctap2_encode_der_sig(raw_sig, der_out, sizeof(der_out), &der_len) == APP_ERR_OK);
    TEST_ASSERT(der_len == 72U);
    TEST_ASSERT((der_out[0] == 0x30U) && (der_out[1] == 70U));
    TEST_ASSERT((der_out[2] == 0x02U) && (der_out[3] == 33U) && (der_out[4] == 0x00U) && (der_out[5] == 0x80U));

    /* Vector 3: R có 2 byte 0x00 dẫn đầu rồi tới 0x55 -> cắt gọn R còn 30 bytes (tổng 68 bytes) */
    raw_sig[0]  = 0x00U;
    raw_sig[1]  = 0x00U;
    raw_sig[2]  = 0x55U;
    raw_sig[32] = 0x7FU;
    TEST_ASSERT(ctap2_encode_der_sig(raw_sig, der_out, sizeof(der_out), &der_len) == APP_ERR_OK);
    TEST_ASSERT(der_len == 68U);
    TEST_ASSERT((der_out[2] == 0x02U) && (der_out[3] == 30U) && (der_out[4] == 0x55U));

    return true;
}

/**
 * @brief TC-03: Kiểm thử lệnh authenticatorGetInfo (0x04) chứa đủ khóa 1, 3, 4, 5, 6, 7, 8.
 */
static bool test_tc03_get_info(void)
{
    mock_crypto_reset_state();
    ctap2_ctx_t ctx;
    TEST_ASSERT(ctap2_init(&ctx, &s_mock_crypto_if, s_test_aaguid) == APP_ERR_OK);

    const uint8_t req[1] = { CTAP2_CMD_GET_INFO };
    uint8_t resp[TEST_CTAP2_MSG_BUF_SIZE];
    uint16_t resp_len = 0U;
    bool need_up = true;

    TEST_ASSERT(ctap2_handle_cbor(&ctx, req, 1U, resp, &resp_len, &need_up) == APP_ERR_OK);
    TEST_ASSERT(need_up == false);
    TEST_ASSERT((resp_len > 1U) && (resp[0] == CTAP2_OK));

    cbor_decoder_t dec;
    size_t map_cnt = 0U;
    TEST_ASSERT(cbor_decoder_init(&dec, &resp[1], (size_t)resp_len - 1U) == APP_ERR_OK);
    TEST_ASSERT(cbor_decode_map_header(&dec, &map_cnt) == APP_ERR_OK);
    TEST_ASSERT(map_cnt == 7U);

    /* Kiểm tra tuần tự đủ 7 khóa theo thứ tự Canonical: 1 -> 3 -> 4 -> 5 -> 6 (pinProtocols) -> 7 -> 8 */
    const uint64_t expected_keys[7] = { 1ULL, 3ULL, 4ULL, 5ULL, 6ULL, 7ULL, 8ULL };
    for (size_t i = 0U; i < 7U; ++i) {
        uint64_t k = 0ULL;
        TEST_ASSERT(cbor_decode_uint(&dec, &k) == APP_ERR_OK);
        TEST_ASSERT(k == expected_keys[i]);
        if (k == 3ULL) {
            const uint8_t *aaguid_out = NULL;
            size_t aaguid_len = 0U;
            TEST_ASSERT(cbor_decode_bstr(&dec, &aaguid_out, &aaguid_len) == APP_ERR_OK);
            TEST_ASSERT((aaguid_len == CTAP2_AAGUID_SIZE) &&
                        (memcmp(aaguid_out, s_test_aaguid, CTAP2_AAGUID_SIZE) == 0));
        } else {
            TEST_ASSERT(cbor_skip_value(&dec) == APP_ERR_OK);
        }
    }
    TEST_ASSERT(cbor_decoder_remaining(&dec) == 0U);

    return true;
}

/**
 * @brief Hàm phụ trợ tạo gói yêu cầu MakeCredential chuẩn CBOR để tái sử dụng cho TC-04, TC-05, TC-06.
 */
static size_t build_make_cred_req(uint8_t       *out_req,
                                  size_t         cap,
                                  const char    *rp_id,
                                  const uint8_t *user_id,
                                  size_t         user_id_len,
                                  const char    *user_name,
                                  const uint8_t *exclude_id,
                                  size_t         exclude_id_len,
                                  bool           rk)
{
    uint8_t client_hash[CRYPTO_SHA256_DIGEST_SIZE];
    (void)memset(client_hash, 0x42, sizeof(client_hash));

    out_req[0] = CTAP2_CMD_MAKE_CREDENTIAL;
    cbor_encoder_t enc;
    (void)cbor_encoder_init(&enc, &out_req[1], cap - 1U);

    size_t pair_cnt = (exclude_id != NULL) ? 6U : 5U;
    (void)cbor_encode_map_header(&enc, pair_cnt);

    /* 1: clientDataHash */
    (void)cbor_encode_uint(&enc, 1ULL);
    (void)cbor_encode_bstr(&enc, client_hash, sizeof(client_hash));

    /* 2: rp */
    (void)cbor_encode_uint(&enc, 2ULL);
    (void)cbor_encode_map_header(&enc, 2U);
    (void)cbor_encode_tstr(&enc, "id");
    (void)cbor_encode_tstr(&enc, rp_id);
    (void)cbor_encode_tstr(&enc, "name");
    (void)cbor_encode_tstr(&enc, "Example RP");

    /* 3: user */
    (void)cbor_encode_uint(&enc, 3ULL);
    (void)cbor_encode_map_header(&enc, 2U);
    (void)cbor_encode_tstr(&enc, "id");
    (void)cbor_encode_bstr(&enc, user_id, user_id_len);
    (void)cbor_encode_tstr(&enc, "name");
    (void)cbor_encode_tstr(&enc, user_name);

    /* 4: pubKeyCredParams: [{"alg": -7, "type": "public-key"}] */
    (void)cbor_encode_uint(&enc, 4ULL);
    (void)cbor_encode_array_header(&enc, 1U);
    (void)cbor_encode_map_header(&enc, 2U);
    (void)cbor_encode_tstr(&enc, "alg");
    (void)cbor_encode_nint(&enc, -7LL);
    (void)cbor_encode_tstr(&enc, "type");
    (void)cbor_encode_tstr(&enc, "public-key");

    /* 5: excludeList (tùy chọn) */
    if (exclude_id != NULL) {
        (void)cbor_encode_uint(&enc, 5ULL);
        (void)cbor_encode_array_header(&enc, 1U);
        (void)cbor_encode_map_header(&enc, 2U);
        (void)cbor_encode_tstr(&enc, "id");
        (void)cbor_encode_bstr(&enc, exclude_id, exclude_id_len);
        (void)cbor_encode_tstr(&enc, "type");
        (void)cbor_encode_tstr(&enc, "public-key");
    }

    /* 7: options: {"rk": rk} */
    (void)cbor_encode_uint(&enc, 7ULL);
    (void)cbor_encode_map_header(&enc, 1U);
    (void)cbor_encode_tstr(&enc, "rk");
    (void)cbor_encode_bool(&enc, rk);

    return (1U + cbor_encoder_len(&enc));
}

/**
 * @brief TC-04: Kiểm thử MakeCredential, cờ flags=0x41, signCount Big-Endian và thứ tự 5 khóa COSE_Key.
 */
static bool test_tc04_make_credential_and_cose_key(void)
{
    mock_crypto_reset_state();
    ctap2_ctx_t ctx;
    TEST_ASSERT(ctap2_init(&ctx, &s_mock_crypto_if, s_test_aaguid) == APP_ERR_OK);

    const uint8_t uid[4] = { 0x01U, 0x02U, 0x03U, 0x04U };
    uint8_t req[TEST_CTAP2_MSG_BUF_SIZE];
    size_t req_len = build_make_cred_req(req, sizeof(req), "webauthn.io", uid, sizeof(uid), "alice", NULL, 0U, true);

    uint8_t resp[TEST_CTAP2_MSG_BUF_SIZE];
    uint16_t resp_len = 0U;
    bool need_up = false;

    TEST_ASSERT(ctap2_handle_cbor(&ctx, req, (uint16_t)req_len, resp, &resp_len, &need_up) == APP_ERR_OK);
    TEST_ASSERT(need_up == true);
    TEST_ASSERT(resp[0] == CTAP2_OK);

    /* Giải mã Map phản hồi: { 1: "none", 2: authData, 3: {} } */
    cbor_decoder_t dec;
    size_t map_cnt = 0U;
    TEST_ASSERT(cbor_decoder_init(&dec, &resp[1], (size_t)resp_len - 1U) == APP_ERR_OK);
    TEST_ASSERT(cbor_decode_map_header(&dec, &map_cnt) == APP_ERR_OK);
    TEST_ASSERT(map_cnt == 3U);

    uint64_t k = 0ULL;
    const char *fmt_str = NULL;
    size_t fmt_len = 0U;
    TEST_ASSERT((cbor_decode_uint(&dec, &k) == APP_ERR_OK) && (k == 1ULL));
    TEST_ASSERT(cbor_decode_tstr(&dec, &fmt_str, &fmt_len) == APP_ERR_OK);
    TEST_ASSERT((fmt_len == 4U) && (memcmp(fmt_str, "none", 4U) == 0));

    const uint8_t *auth_data = NULL;
    size_t auth_len = 0U;
    TEST_ASSERT((cbor_decode_uint(&dec, &k) == APP_ERR_OK) && (k == 2ULL));
    TEST_ASSERT(cbor_decode_bstr(&dec, &auth_data, &auth_len) == APP_ERR_OK);
    TEST_ASSERT(auth_len > (37U + 18U + 16U));

    /* Kiểm tra flags == 0x41 (AT | UP) và signCount == 0x01020304 ở định dạng Big-Endian */
    TEST_ASSERT(auth_data[32] == 0x41U);
    TEST_ASSERT((auth_data[33] == 0x01U) && (auth_data[34] == 0x02U) &&
                (auth_data[35] == 0x03U) && (auth_data[36] == 0x04U));

    /* Kiểm tra chiều dài CredID (16B Big-Endian: 0x00, 0x10) */
    TEST_ASSERT((auth_data[53] == 0x00U) && (auth_data[54] == 0x10U));

    /* Kiểm tra trực tiếp byte-by-byte thứ tự 5 khóa COSE_Key: 0x01 -> 0x03 -> 0x20 -> 0x21 -> 0x22 */
    const uint8_t *cose_ptr = &auth_data[55U + 16U];
    size_t cose_len = auth_len - (55U + 16U);
    TEST_ASSERT(cose_ptr[0] == 0xA5U); /* Map 5 phần tử */
    TEST_ASSERT((cose_ptr[1] == 0x01U) && (cose_ptr[2] == 0x02U)); /* 1: 2 (EC2) */
    TEST_ASSERT((cose_ptr[3] == 0x03U) && (cose_ptr[4] == 0x26U)); /* 3: -7 (ES256) */
    TEST_ASSERT((cose_ptr[5] == 0x20U) && (cose_ptr[6] == 0x01U)); /* -1: 1 (P-256) */
    TEST_ASSERT(cose_ptr[7] == 0x21U);                             /* -2: X */
    TEST_ASSERT(cose_ptr[7U + 1U + 2U + 32U] == 0x22U);            /* -3: Y */
    TEST_ASSERT(cose_len == 77U);

    return true;
}

/**
 * @brief TC-05: Kiểm thử excludeList (yêu cầu UP trước khi trả 0x19) và Silent Probing (options.up = false).
 */
static bool test_tc05_exclude_list_and_silent_probing(void)
{
    mock_crypto_reset_state();
    ctap2_ctx_t ctx;
    TEST_ASSERT(ctap2_init(&ctx, &s_mock_crypto_if, s_test_aaguid) == APP_ERR_OK);

    const uint8_t uid[4] = { 0x10U, 0x20U, 0x30U, 0x40U };
    uint8_t req[TEST_CTAP2_MSG_BUF_SIZE];
    uint8_t resp[TEST_CTAP2_MSG_BUF_SIZE];
    uint16_t resp_len = 0U;
    bool need_up = false;

    /* Bước 1: Đăng ký 1 khóa hợp lệ để có bản ghi trong Mock Store */
    size_t req_len = build_make_cred_req(req, sizeof(req), "webauthn.io", uid, sizeof(uid), "alice", NULL, 0U, false);
    TEST_ASSERT(ctap2_handle_cbor(&ctx, req, (uint16_t)req_len, resp, &resp_len, &need_up) == APP_ERR_OK);
    TEST_ASSERT(resp[0] == CTAP2_OK);

    /* Bước 2: Gửi lại MakeCredential có excludeList chứa đúng cred_id vừa tạo -> phải bật need_up=true & trả 0x19 */
    req_len = build_make_cred_req(req,
                                  sizeof(req),
                                  "webauthn.io",
                                  uid,
                                  sizeof(uid),
                                  "alice",
                                  s_mock_creds[0].cred_id,
                                  s_mock_creds[0].cred_id_len,
                                  false);
    need_up = false;
    TEST_ASSERT(ctap2_handle_cbor(&ctx, req, (uint16_t)req_len, resp, &resp_len, &need_up) == APP_ERR_OK);
    TEST_ASSERT(need_up == true);
    TEST_ASSERT((resp_len == 1U) && (resp[0] == CTAP2_ERR_CREDENTIAL_EXCLUDED));

    /* Bước 3: Gửi GetAssertion với allowList và options.up = false (Silent Pre-flight Probing) */
    uint8_t client_hash[CRYPTO_SHA256_DIGEST_SIZE];
    (void)memset(client_hash, 0x99, sizeof(client_hash));

    req[0] = CTAP2_CMD_GET_ASSERTION;
    cbor_encoder_t enc;
    TEST_ASSERT(cbor_encoder_init(&enc, &req[1], sizeof(req) - 1U) == APP_ERR_OK);
    TEST_ASSERT(cbor_encode_map_header(&enc, 4U) == APP_ERR_OK);
    TEST_ASSERT((cbor_encode_uint(&enc, 1ULL) == APP_ERR_OK) && (cbor_encode_tstr(&enc, "webauthn.io") == APP_ERR_OK));
    TEST_ASSERT((cbor_encode_uint(&enc, 2ULL) == APP_ERR_OK) &&
                (cbor_encode_bstr(&enc, client_hash, sizeof(client_hash)) == APP_ERR_OK));
    TEST_ASSERT((cbor_encode_uint(&enc, 3ULL) == APP_ERR_OK) && (cbor_encode_array_header(&enc, 1U) == APP_ERR_OK));
    TEST_ASSERT(cbor_encode_map_header(&enc, 2U) == APP_ERR_OK);
    TEST_ASSERT((cbor_encode_tstr(&enc, "id") == APP_ERR_OK) &&
                (cbor_encode_bstr(&enc, s_mock_creds[0].cred_id, s_mock_creds[0].cred_id_len) == APP_ERR_OK));
    TEST_ASSERT((cbor_encode_tstr(&enc, "type") == APP_ERR_OK) && (cbor_encode_tstr(&enc, "public-key") == APP_ERR_OK));
    TEST_ASSERT((cbor_encode_uint(&enc, 5ULL) == APP_ERR_OK) && (cbor_encode_map_header(&enc, 1U) == APP_ERR_OK));
    TEST_ASSERT((cbor_encode_tstr(&enc, "up") == APP_ERR_OK) && (cbor_encode_bool(&enc, false) == APP_ERR_OK));

    need_up = true;
    TEST_ASSERT(ctap2_handle_cbor(&ctx, req, (uint16_t)(1U + cbor_encoder_len(&enc)), resp, &resp_len, &need_up) == APP_ERR_OK);
    TEST_ASSERT(need_up == false);
    TEST_ASSERT(resp[0] == CTAP2_OK);

    /* Kiểm tra cờ flags trong authData của Silent Probing phải bằng 0x00 (tắt bit UP) */
    cbor_decoder_t dec;
    size_t map_cnt = 0U;
    TEST_ASSERT(cbor_decoder_init(&dec, &resp[1], (size_t)resp_len - 1U) == APP_ERR_OK);
    TEST_ASSERT(cbor_decode_map_header(&dec, &map_cnt) == APP_ERR_OK);
    uint64_t k = 0ULL;
    TEST_ASSERT((cbor_decode_uint(&dec, &k) == APP_ERR_OK) && (k == 1ULL));
    TEST_ASSERT(cbor_skip_value(&dec) == APP_ERR_OK);
    const uint8_t *auth_data = NULL;
    size_t auth_len = 0U;
    TEST_ASSERT((cbor_decode_uint(&dec, &k) == APP_ERR_OK) && (k == 2ULL));
    TEST_ASSERT(cbor_decode_bstr(&dec, &auth_data, &auth_len) == APP_ERR_OK);
    TEST_ASSERT((auth_len == 37U) && (auth_data[32] == 0x00U));

    return true;
}

/**
 * @brief TC-06: Kiểm thử GetAssertion nhiều Resident Keys + GetNextAssertion + Reset.
 */
static bool test_tc06_multi_rk_assertion_and_reset(void)
{
    mock_crypto_reset_state();
    ctap2_ctx_t ctx;
    TEST_ASSERT(ctap2_init(&ctx, &s_mock_crypto_if, s_test_aaguid) == APP_ERR_OK);

    const uint8_t uid1[2] = { 0xAAU, 0x01U };
    const uint8_t uid2[2] = { 0xBBU, 0x02U };
    uint8_t req[TEST_CTAP2_MSG_BUF_SIZE];
    uint8_t resp[TEST_CTAP2_MSG_BUF_SIZE];
    uint16_t resp_len = 0U;
    bool need_up = false;

    /* Tạo 2 Resident Keys ("alice" và "bob") cùng thuộc tên miền "webauthn.io" */
    size_t rlen1 = build_make_cred_req(req, sizeof(req), "webauthn.io", uid1, sizeof(uid1), "alice", NULL, 0U, true);
    TEST_ASSERT(ctap2_handle_cbor(&ctx, req, (uint16_t)rlen1, resp, &resp_len, &need_up) == APP_ERR_OK);
    TEST_ASSERT(resp[0] == CTAP2_OK);

    size_t rlen2 = build_make_cred_req(req, sizeof(req), "webauthn.io", uid2, sizeof(uid2), "bob", NULL, 0U, true);
    TEST_ASSERT(ctap2_handle_cbor(&ctx, req, (uint16_t)rlen2, resp, &resp_len, &need_up) == APP_ERR_OK);
    TEST_ASSERT(resp[0] == CTAP2_OK);

    /* Gửi GetAssertion không có allowList -> phải trả tài khoản 1 kèm numberOfCredentials = 2 */
    uint8_t client_hash[CRYPTO_SHA256_DIGEST_SIZE];
    (void)memset(client_hash, 0x77, sizeof(client_hash));
    req[0] = CTAP2_CMD_GET_ASSERTION;
    cbor_encoder_t enc;
    TEST_ASSERT(cbor_encoder_init(&enc, &req[1], sizeof(req) - 1U) == APP_ERR_OK);
    TEST_ASSERT(cbor_encode_map_header(&enc, 2U) == APP_ERR_OK);
    TEST_ASSERT((cbor_encode_uint(&enc, 1ULL) == APP_ERR_OK) && (cbor_encode_tstr(&enc, "webauthn.io") == APP_ERR_OK));
    TEST_ASSERT((cbor_encode_uint(&enc, 2ULL) == APP_ERR_OK) &&
                (cbor_encode_bstr(&enc, client_hash, sizeof(client_hash)) == APP_ERR_OK));

    TEST_ASSERT(ctap2_handle_cbor(&ctx, req, (uint16_t)(1U + cbor_encoder_len(&enc)), resp, &resp_len, &need_up) == APP_ERR_OK);
    TEST_ASSERT(need_up == true);
    TEST_ASSERT(resp[0] == CTAP2_OK);

    cbor_decoder_t dec;
    size_t map_cnt = 0U;
    TEST_ASSERT(cbor_decoder_init(&dec, &resp[1], (size_t)resp_len - 1U) == APP_ERR_OK);
    TEST_ASSERT(cbor_decode_map_header(&dec, &map_cnt) == APP_ERR_OK);
    TEST_ASSERT(map_cnt == 5U);

    uint64_t num_creds = 0ULL;
    for (size_t i = 0U; i < map_cnt; ++i) {
        uint64_t k = 0ULL;
        TEST_ASSERT(cbor_decode_uint(&dec, &k) == APP_ERR_OK);
        if (k == 5ULL) {
            TEST_ASSERT(cbor_decode_uint(&dec, &num_creds) == APP_ERR_OK);
        } else {
            TEST_ASSERT(cbor_skip_value(&dec) == APP_ERR_OK);
        }
    }
    TEST_ASSERT(num_creds == 2ULL);

    /* Gọi GetNextAssertion (0x08) -> trả tiếp bản ghi thứ 2 với need_up = false */
    const uint8_t next_req[1] = { CTAP2_CMD_GET_NEXT_ASSERTION };
    TEST_ASSERT(ctap2_handle_cbor(&ctx, next_req, 1U, resp, &resp_len, &need_up) == APP_ERR_OK);
    TEST_ASSERT(need_up == false);
    TEST_ASSERT(resp[0] == CTAP2_OK);

    /* Gọi GetNextAssertion thêm lần nữa khi đã hết cache -> phải trả 0x2E (NO_CREDENTIALS) */
    TEST_ASSERT(ctap2_handle_cbor(&ctx, next_req, 1U, resp, &resp_len, &need_up) == APP_ERR_OK);
    TEST_ASSERT(resp[0] == CTAP2_ERR_NO_CREDENTIALS);

    /* Gọi authenticatorReset (0x07) -> xóa toàn bộ khóa, truy vấn lại phải trả 0x2E */
    const uint8_t reset_req[1] = { CTAP2_CMD_RESET };
    TEST_ASSERT(ctap2_handle_cbor(&ctx, reset_req, 1U, resp, &resp_len, &need_up) == APP_ERR_OK);
    TEST_ASSERT((need_up == true) && (resp[0] == CTAP2_OK));
    TEST_ASSERT(s_mock_cred_count == 0U);

    return true;
}

/*--------------------------------------------------------------------
 * KỊCH BẢN KIỂM THỬ TC-07..TC-10 CHO CLIENTPIN (WP-03B)
 * Test đóng vai trình duyệt (Host): khóa công khai ECDH của Host cố định 0x5A..,
 * nên sharedSecret = mock_sha256(host_xy) ở cả hai phía.
 *--------------------------------------------------------------------*/

static void host_shared_secret(uint8_t ss[CRYPTO_SHA256_DIGEST_SIZE], uint8_t host_xy[CRYPTO_P256_PUBKEY_SIZE])
{
    (void)memset(host_xy, 0x5A, CRYPTO_P256_PUBKEY_SIZE);
    (void)mock_crypto_sha256(host_xy, CRYPTO_P256_PUBKEY_SIZE, ss);
}

/**
 * @brief Host gửi lệnh ClientPIN (0x06). `new_pin` dùng cho setPIN/changePIN, `cur_pin` cho changePIN/getPINToken.
 *        `bad_auth = true` cố tình làm hỏng pinAuth. Trả về byte trạng thái resp[0].
 */
static uint8_t host_client_pin(ctap2_ctx_t *ctx, uint64_t sub, const char *new_pin, const char *cur_pin,
                               bool bad_auth, uint8_t *resp, uint16_t *resp_len)
{
    uint8_t ss[CRYPTO_SHA256_DIGEST_SIZE];
    uint8_t xy[CRYPTO_P256_PUBKEY_SIZE];
    uint8_t mac_in[80];
    uint8_t mac[CRYPTO_SHA256_DIGEST_SIZE];
    uint8_t req[TEST_BUF_SIZE];
    uint8_t digest[CRYPTO_SHA256_DIGEST_SIZE];
    size_t mac_len = 0U;
    bool need_up = false;
    cbor_encoder_t enc;

    host_shared_secret(ss, xy);
    req[0] = CTAP2_CMD_CLIENT_PIN;
    (void)cbor_encoder_init(&enc, &req[1], sizeof(req) - 1U);
    size_t pairs = 2U + ((sub >= 3ULL) ? 1U : 0U) + ((new_pin != NULL) ? 2U : 0U) + ((cur_pin != NULL) ? 1U : 0U);
    (void)cbor_encode_map_header(&enc, pairs);
    (void)cbor_encode_uint(&enc, 1ULL);
    (void)cbor_encode_uint(&enc, 1ULL);
    (void)cbor_encode_uint(&enc, 2ULL);
    (void)cbor_encode_uint(&enc, sub);
    if (sub >= 3ULL) { /* 3: keyAgreement COSE_Key của Host */
        (void)cbor_encode_uint(&enc, 3ULL);
        (void)cbor_encode_map_header(&enc, 5U);
        (void)cbor_encode_uint(&enc, 1ULL);
        (void)cbor_encode_uint(&enc, 2ULL);
        (void)cbor_encode_uint(&enc, 3ULL);
        (void)cbor_encode_nint(&enc, -25LL);
        (void)cbor_encode_nint(&enc, -1LL);
        (void)cbor_encode_uint(&enc, 1ULL);
        (void)cbor_encode_nint(&enc, -2LL);
        (void)cbor_encode_bstr(&enc, &xy[0], 32U);
        (void)cbor_encode_nint(&enc, -3LL);
        (void)cbor_encode_bstr(&enc, &xy[32], 32U);
    }
    if (new_pin != NULL) { /* newPinEnc = AES(ss, PIN đệm 0x00 đủ 64B) */
        (void)memset(mac_in, 0, sizeof(mac_in));
        (void)memcpy(mac_in, new_pin, strlen(new_pin));
        (void)mock_crypto_aes256_cbc_crypt(ss, true, mac_in, 64U, mac_in);
        mac_len = 64U;
    }
    if (cur_pin != NULL) { /* pinHashEnc = AES(ss, LEFT(SHA-256(PIN), 16)) nối sau newPinEnc */
        (void)mock_crypto_sha256((const uint8_t *)cur_pin, strlen(cur_pin), digest);
        (void)mock_crypto_aes256_cbc_crypt(ss, true, digest, 16U, &mac_in[mac_len]);
    }
    if (new_pin != NULL) { /* 4: pinAuth = LEFT(HMAC(ss, newPinEnc [|| pinHashEnc]), 16) */
        (void)mock_crypto_hmac_sha256(ss, sizeof(ss), mac_in, mac_len + ((cur_pin != NULL) ? 16U : 0U), mac);
        mac[0] = (uint8_t)(mac[0] ^ (bad_auth ? 0xFFU : 0x00U));
        (void)cbor_encode_uint(&enc, 4ULL);
        (void)cbor_encode_bstr(&enc, mac, 16U);
        (void)cbor_encode_uint(&enc, 5ULL);
        (void)cbor_encode_bstr(&enc, mac_in, 64U);
    }
    if (cur_pin != NULL) {
        (void)cbor_encode_uint(&enc, 6ULL);
        (void)cbor_encode_bstr(&enc, &mac_in[mac_len], 16U);
    }
    (void)ctap2_handle_cbor(ctx, req, (uint16_t)(1U + cbor_encoder_len(&enc)), resp, resp_len, &need_up);
    return (need_up ? 0xEEU : resp[0]); /* ClientPIN không bao giờ được đòi chạm nút */
}

/** @brief Lấy pinToken: getPINToken rồi giải mã { 2: AES(ss, token) }. */
static bool host_get_pin_token(ctap2_ctx_t *ctx, const char *pin, uint8_t token[CTAP2_PIN_TOKEN_SIZE])
{
    uint8_t resp[TEST_CTAP2_MSG_BUF_SIZE];
    uint16_t resp_len = 0U;
    uint8_t ss[CRYPTO_SHA256_DIGEST_SIZE];
    uint8_t xy[CRYPTO_P256_PUBKEY_SIZE];
    TEST_ASSERT(host_client_pin(ctx, 5ULL, NULL, pin, false, resp, &resp_len) == CTAP2_OK);
    TEST_ASSERT((resp_len == 20U) && (resp[1] == 0xA1U) && (resp[2] == 0x02U) && (resp[3] == 0x50U));
    host_shared_secret(ss, xy);
    (void)mock_crypto_aes256_cbc_crypt(ss, false, &resp[4], CTAP2_PIN_TOKEN_SIZE, token);
    return true;
}

/** @brief Nối thêm pinAuth (key) và pinProtocol = 1 (key + 1) vào cuối Map yêu cầu (Map < 24 cặp). */
static size_t append_pin_auth(uint8_t *req, size_t len, uint64_t key, const uint8_t *token, const uint8_t *cdh)
{
    uint8_t mac[CRYPTO_SHA256_DIGEST_SIZE];
    cbor_encoder_t enc;
    (void)mock_crypto_hmac_sha256(token, CTAP2_PIN_TOKEN_SIZE, cdh, CRYPTO_SHA256_DIGEST_SIZE, mac);
    req[1] = (uint8_t)(req[1] + 2U);
    (void)cbor_encoder_init(&enc, &req[len], TEST_BUF_SIZE);
    (void)cbor_encode_uint(&enc, key);
    (void)cbor_encode_bstr(&enc, mac, 16U);
    (void)cbor_encode_uint(&enc, key + 1ULL);
    (void)cbor_encode_uint(&enc, 1ULL);
    return len + cbor_encoder_len(&enc);
}

/** @brief Đọc byte flags (authData[32]) từ phản hồi MakeCredential / GetAssertion (key 1 rồi key 2). */
static uint8_t resp_auth_flags(const uint8_t *resp, uint16_t resp_len)
{
    cbor_decoder_t dec;
    size_t cnt = 0U;
    uint64_t k = 0ULL;
    const uint8_t *ad = NULL;
    size_t ad_len = 0U;
    if ((cbor_decoder_init(&dec, &resp[1], (size_t)resp_len - 1U) != APP_ERR_OK) ||
        (cbor_decode_map_header(&dec, &cnt) != APP_ERR_OK) || (cbor_decode_uint(&dec, &k) != APP_ERR_OK) ||
        (cbor_skip_value(&dec) != APP_ERR_OK) || (cbor_decode_uint(&dec, &k) != APP_ERR_OK) ||
        (cbor_decode_bstr(&dec, &ad, &ad_len) != APP_ERR_OK) || (ad_len < 37U)) {
        return 0xFFU;
    }
    return ad[32];
}

/** @brief TC-07: getRetries = 8 khi chưa đặt PIN; getKeyAgreement trả COSE_Key alg = -25 đúng thứ tự Canonical. */
static bool test_tc07_get_retries_and_key_agreement(void)
{
    mock_crypto_reset_state();
    ctap2_ctx_t ctx;
    uint8_t resp[TEST_CTAP2_MSG_BUF_SIZE];
    uint16_t resp_len = 0U;
    /* Hợp đồng crypto thiếu hàm phải bị ctap2_init từ chối ngay */
    crypto_if_t incomplete = s_mock_crypto_if;
    incomplete.pin_get_state = NULL;
    TEST_ASSERT(ctap2_init(&ctx, &incomplete, s_test_aaguid) == APP_ERR_INVALID_PARAM);
    TEST_ASSERT(ctap2_init(&ctx, &s_mock_crypto_if, s_test_aaguid) == APP_ERR_OK);

    TEST_ASSERT(host_client_pin(&ctx, 1ULL, NULL, NULL, false, resp, &resp_len) == CTAP2_OK);
    TEST_ASSERT((resp_len == 4U) && (resp[1] == 0xA1U) && (resp[2] == 0x03U) && (resp[3] == 0x08U));

    TEST_ASSERT(host_client_pin(&ctx, 2ULL, NULL, NULL, false, resp, &resp_len) == CTAP2_OK);
    TEST_ASSERT((resp[1] == 0xA1U) && (resp[2] == 0x01U) && (resp[3] == 0xA5U));
    TEST_ASSERT((resp[4] == 0x01U) && (resp[5] == 0x02U));                       /* 1: 2 (EC2) */
    TEST_ASSERT((resp[6] == 0x03U) && (resp[7] == 0x38U) && (resp[8] == 0x18U)); /* 3: -25 */
    TEST_ASSERT((resp[9] == 0x20U) && (resp[10] == 0x01U));                      /* -1: 1 (P-256) */
    TEST_ASSERT((resp[11] == 0x21U) && (resp[46] == 0x22U));                     /* -2: X, -3: Y */
    TEST_ASSERT((resp_len == 81U) && (resp[13] == 0x20U) && (resp[14] == 0x33U));

    /* pinProtocol khác 1 phải bị từ chối */
    const uint8_t bad_proto[] = { CTAP2_CMD_CLIENT_PIN, 0xA2U, 0x01U, 0x02U, 0x02U, 0x01U };
    bool need_up = false;
    TEST_ASSERT(ctap2_handle_cbor(&ctx, bad_proto, (uint16_t)sizeof(bad_proto), resp, &resp_len, &need_up) == APP_ERR_OK);
    TEST_ASSERT(resp[0] == CTAP2_ERR_INVALID_PARAMETER);
    return true;
}

/** @brief TC-08: setPIN kiểm tra độ dài & pinAuth, không cho đặt lại; getPINToken giải mã ra đúng pinToken. */
static bool test_tc08_set_pin_and_get_pin_token(void)
{
    mock_crypto_reset_state();
    ctap2_ctx_t ctx;
    uint8_t resp[TEST_CTAP2_MSG_BUF_SIZE];
    uint16_t resp_len = 0U;
    uint8_t token[CTAP2_PIN_TOKEN_SIZE];
    TEST_ASSERT(ctap2_init(&ctx, &s_mock_crypto_if, s_test_aaguid) == APP_ERR_OK);

    TEST_ASSERT(host_client_pin(&ctx, 5ULL, NULL, "1234", false, resp, &resp_len) == CTAP2_ERR_PIN_NOT_SET);
    TEST_ASSERT(host_client_pin(&ctx, 3ULL, "123", NULL, false, resp, &resp_len) == CTAP2_ERR_PIN_POLICY_VIOLATION);
    TEST_ASSERT(host_client_pin(&ctx, 3ULL, "1234", NULL, true, resp, &resp_len) == CTAP2_ERR_PIN_AUTH_INVALID);
    TEST_ASSERT(s_mock_pin_set == false);

    TEST_ASSERT(host_client_pin(&ctx, 3ULL, "1234", NULL, false, resp, &resp_len) == CTAP2_OK);
    TEST_ASSERT((resp_len == 1U) && (s_mock_pin_set == true) && (s_mock_pin_retries == 8U));
    TEST_ASSERT(host_client_pin(&ctx, 3ULL, "5678", NULL, false, resp, &resp_len) == CTAP2_ERR_PIN_AUTH_INVALID);

    TEST_ASSERT(host_get_pin_token(&ctx, "1234", token));
    TEST_ASSERT(memcmp(token, ctx.pin_token, CTAP2_PIN_TOKEN_SIZE) == 0);
    return true;
}

/** @brief TC-09: sai 3 lần liên tiếp -> 0x34; phiên mới changePIN khôi phục retries = 8; hết retries -> 0x32. */
static bool test_tc09_brute_force_and_change_pin(void)
{
    mock_crypto_reset_state();
    ctap2_ctx_t ctx;
    uint8_t resp[TEST_CTAP2_MSG_BUF_SIZE];
    uint16_t resp_len = 0U;
    uint8_t token[CTAP2_PIN_TOKEN_SIZE];
    TEST_ASSERT(ctap2_init(&ctx, &s_mock_crypto_if, s_test_aaguid) == APP_ERR_OK);
    TEST_ASSERT(host_client_pin(&ctx, 3ULL, "1234", NULL, false, resp, &resp_len) == CTAP2_OK);

    TEST_ASSERT(host_client_pin(&ctx, 5ULL, NULL, "9999", false, resp, &resp_len) == CTAP2_ERR_PIN_INVALID);
    TEST_ASSERT(host_client_pin(&ctx, 5ULL, NULL, "9999", false, resp, &resp_len) == CTAP2_ERR_PIN_INVALID);
    TEST_ASSERT(host_client_pin(&ctx, 5ULL, NULL, "9999", false, resp, &resp_len) == CTAP2_ERR_PIN_AUTH_BLOCKED);
    /* Phiên bị khóa: kể cả PIN đúng cũng bị từ chối và không trừ thêm retries */
    TEST_ASSERT(host_client_pin(&ctx, 5ULL, NULL, "1234", false, resp, &resp_len) == CTAP2_ERR_PIN_AUTH_BLOCKED);
    TEST_ASSERT(s_mock_pin_retries == 5U);

    /* Rút cắm lại (init phiên mới, Flash giữ nguyên) -> changePIN với PIN cũ đúng */
    TEST_ASSERT(ctap2_init(&ctx, &s_mock_crypto_if, s_test_aaguid) == APP_ERR_OK);
    TEST_ASSERT(host_client_pin(&ctx, 4ULL, "5678", "0000", false, resp, &resp_len) == CTAP2_ERR_PIN_INVALID);
    TEST_ASSERT(host_client_pin(&ctx, 4ULL, "5678", "1234", true, resp, &resp_len) == CTAP2_ERR_PIN_AUTH_INVALID);
    TEST_ASSERT(host_client_pin(&ctx, 4ULL, "5678", "1234", false, resp, &resp_len) == CTAP2_OK);
    TEST_ASSERT(s_mock_pin_retries == 8U);
    TEST_ASSERT(host_get_pin_token(&ctx, "5678", token));
    TEST_ASSERT(host_client_pin(&ctx, 5ULL, NULL, "1234", false, resp, &resp_len) == CTAP2_ERR_PIN_INVALID);

    /* Còn 1 lần thử mà sai -> PIN_BLOCKED vĩnh viễn (tới khi Reset) */
    s_mock_pin_retries = 1U;
    TEST_ASSERT(host_client_pin(&ctx, 5ULL, NULL, "0000", false, resp, &resp_len) == CTAP2_ERR_PIN_BLOCKED);
    TEST_ASSERT(host_client_pin(&ctx, 5ULL, NULL, "5678", false, resp, &resp_len) == CTAP2_ERR_PIN_BLOCKED);
    return true;
}

/** @brief TC-10: cổng pinAuth cho MakeCredential/GetAssertion, cờ UV và Reset xóa PIN. */
static bool test_tc10_pin_auth_gate_and_uv_flag(void)
{
    mock_crypto_reset_state();
    ctap2_ctx_t ctx;
    uint8_t req[TEST_CTAP2_MSG_BUF_SIZE];
    uint8_t resp[TEST_CTAP2_MSG_BUF_SIZE];
    uint16_t resp_len = 0U;
    uint8_t token[CTAP2_PIN_TOKEN_SIZE];
    uint8_t cdh[CRYPTO_SHA256_DIGEST_SIZE];
    bool need_up = true;
    const uint8_t uid[2] = { 0x0AU, 0x0BU };
    TEST_ASSERT(ctap2_init(&ctx, &s_mock_crypto_if, s_test_aaguid) == APP_ERR_OK);
    TEST_ASSERT(host_client_pin(&ctx, 3ULL, "1234", NULL, false, resp, &resp_len) == CTAP2_OK);
    TEST_ASSERT(host_get_pin_token(&ctx, "1234", token));

    /* MakeCredential thiếu pinAuth -> 0x36, không đòi chạm nút */
    size_t len = build_make_cred_req(req, sizeof(req), "webauthn.io", uid, sizeof(uid), "alice", NULL, 0U, true);
    TEST_ASSERT(ctap2_handle_cbor(&ctx, req, (uint16_t)len, resp, &resp_len, &need_up) == APP_ERR_OK);
    TEST_ASSERT((resp[0] == CTAP2_ERR_PIN_REQUIRED) && (need_up == false));

    /* pinAuth tính bằng token sai -> 0x33 */
    (void)memset(cdh, 0x42, sizeof(cdh)); /* clientDataHash mà build_make_cred_req dùng */
    uint8_t wrong_token[CTAP2_PIN_TOKEN_SIZE];
    (void)memset(wrong_token, 0x00, sizeof(wrong_token));
    size_t bad_len = append_pin_auth(req, len, 8ULL, wrong_token, cdh);
    TEST_ASSERT(ctap2_handle_cbor(&ctx, req, (uint16_t)bad_len, resp, &resp_len, &need_up) == APP_ERR_OK);
    TEST_ASSERT(resp[0] == CTAP2_ERR_PIN_AUTH_INVALID);

    /* pinAuth đúng -> flags = AT | UV | UP = 0x45 */
    len = build_make_cred_req(req, sizeof(req), "webauthn.io", uid, sizeof(uid), "alice", NULL, 0U, true);
    len = append_pin_auth(req, len, 8ULL, token, cdh);
    TEST_ASSERT(ctap2_handle_cbor(&ctx, req, (uint16_t)len, resp, &resp_len, &need_up) == APP_ERR_OK);
    TEST_ASSERT((resp[0] == CTAP2_OK) && (need_up == true) && (resp_auth_flags(resp, resp_len) == 0x45U));

    /* GetAssertion: không pinAuth -> UP only (0x01); có pinAuth -> UP | UV (0x05) */
    (void)memset(cdh, 0x77, sizeof(cdh));
    cbor_encoder_t enc;
    req[0] = CTAP2_CMD_GET_ASSERTION;
    (void)cbor_encoder_init(&enc, &req[1], sizeof(req) - 1U);
    (void)cbor_encode_map_header(&enc, 2U);
    (void)cbor_encode_uint(&enc, 1ULL);
    (void)cbor_encode_tstr(&enc, "webauthn.io");
    (void)cbor_encode_uint(&enc, 2ULL);
    (void)cbor_encode_bstr(&enc, cdh, sizeof(cdh));
    len = 1U + cbor_encoder_len(&enc);
    TEST_ASSERT(ctap2_handle_cbor(&ctx, req, (uint16_t)len, resp, &resp_len, &need_up) == APP_ERR_OK);
    TEST_ASSERT((resp[0] == CTAP2_OK) && (resp_auth_flags(resp, resp_len) == 0x01U));
    len = append_pin_auth(req, len, 6ULL, token, cdh);
    TEST_ASSERT(ctap2_handle_cbor(&ctx, req, (uint16_t)len, resp, &resp_len, &need_up) == APP_ERR_OK);
    TEST_ASSERT((resp[0] == CTAP2_OK) && (resp_auth_flags(resp, resp_len) == 0x05U));

    /* Reset -> xóa PIN, MakeCredential không cần pinAuth nữa */
    const uint8_t reset_req[1] = { CTAP2_CMD_RESET };
    TEST_ASSERT(ctap2_handle_cbor(&ctx, reset_req, 1U, resp, &resp_len, &need_up) == APP_ERR_OK);
    TEST_ASSERT((resp[0] == CTAP2_OK) && (s_mock_pin_set == false) && (s_mock_pin_retries == 8U));
    len = build_make_cred_req(req, sizeof(req), "webauthn.io", uid, sizeof(uid), "alice", NULL, 0U, true);
    TEST_ASSERT(ctap2_handle_cbor(&ctx, req, (uint16_t)len, resp, &resp_len, &need_up) == APP_ERR_OK);
    TEST_ASSERT((resp[0] == CTAP2_OK) && (resp_auth_flags(resp, resp_len) == 0x41U));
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
    run_test("test_tc02_asn1_der_corner_cases", test_tc02_asn1_der_corner_cases);
    run_test("test_tc03_get_info", test_tc03_get_info);
    run_test("test_tc04_make_credential_and_cose_key", test_tc04_make_credential_and_cose_key);
    run_test("test_tc05_exclude_list_and_silent_probing", test_tc05_exclude_list_and_silent_probing);
    run_test("test_tc06_multi_rk_assertion_and_reset", test_tc06_multi_rk_assertion_and_reset);
    run_test("test_tc07_get_retries_and_key_agreement", test_tc07_get_retries_and_key_agreement);
    run_test("test_tc08_set_pin_and_get_pin_token", test_tc08_set_pin_and_get_pin_token);
    run_test("test_tc09_brute_force_and_change_pin", test_tc09_brute_force_and_change_pin);
    run_test("test_tc10_pin_auth_gate_and_uv_flag", test_tc10_pin_auth_gate_and_uv_flag);

    (void)printf("\nSummary: %lu/%lu passed\n",
                 (unsigned long)(s_tests_run - s_tests_failed),
                 (unsigned long)s_tests_run);

    return (s_tests_failed == 0U) ? 0 : 1;
}