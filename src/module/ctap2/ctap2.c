/**
 * @file ctap2.c
 * @brief Cài đặt máy trạng thái giao thức xác thực FIDO2 / CTAP2 (chuẩn MISRA-C:2012).
 *
 * @details
 * Tầng nghiệp vụ thuần C11:
 * - Giải mã yêu cầu và đóng gói phản hồi thông qua `cbor_codec.h`.
 * - Thực thi các phép băm, sinh khóa, ký số hoàn toàn qua con trỏ hợp đồng `crypto_if_t`.
 */

#include "ctap2.h"
#include "cbor_codec.h"
#include <string.h>

/*--------------------------------------------------------------------
 * HẰNG SỐ ĐỊNH DẠNG NHỊ PHÂN ASN.1 DER, COSE_KEY & AUTHENTICATOR DATA
 *--------------------------------------------------------------------*/

/** @brief Kích thước một tọa độ X/Y hoặc thành phần chữ ký R/S của đường cong P-256 (32 bytes) */
#define CTAP2_P256_COORD_SIZE           (32U)
/** @brief Nhãn ASN.1 DER cho cấu trúc SEQUENCE (0x30) */
#define CTAP2_DER_TAG_SEQUENCE          (0x30U)
/** @brief Nhãn ASN.1 DER cho kiểu số nguyên có dấu INTEGER (0x02) */
#define CTAP2_DER_TAG_INTEGER           (0x02U)
/** @brief Mặt nạ kiểm tra bit dấu cao nhất (MSB = bit 7) của một byte */
#define CTAP2_MSB_SIGN_MASK             (0x80U)

/** @brief Kích thước phần đầu cố định của authenticatorData: 32B rpIdHash + 1B flags + 4B signCount */
#define CTAP2_AUTHDATA_BASE_SIZE        (37U)
/** @brief Kích thước tối đa của mảng nhị phân authenticatorData (bytes) */
#define CTAP2_AUTHDATA_MAX_SIZE         (256U)

/** @brief Số lượng cặp khóa-giá trị bắt buộc trong cấu trúc khóa công khai COSE_Key */
#define CTAP2_COSE_KEY_PAIR_COUNT       (5U)
/** @brief COSE Key Label 1 (kty): loại khóa mật mã */
#define CTAP2_COSE_KEY_LABEL_KTY        (1ULL)
/** @brief COSE Key Label 3 (alg): mã thuật toán chữ ký số */
#define CTAP2_COSE_KEY_LABEL_ALG        (3ULL)
/** @brief COSE Key Label -1 (crv): mã đường cong Elliptic */
#define CTAP2_COSE_KEY_LABEL_CRV        (-1LL)
/** @brief COSE Key Label -2 (x): tọa độ X 32 bytes của khóa công khai */
#define CTAP2_COSE_KEY_LABEL_X          (-2LL)
/** @brief COSE Key Label -3 (y): tọa độ Y 32 bytes của khóa công khai */
#define CTAP2_COSE_KEY_LABEL_Y          (-3LL)
/** @brief Giá trị COSE kty = 2: Elliptic Curve 2 tọa độ (EC2) */
#define CTAP2_COSE_KTY_EC2              (2ULL)
/** @brief Giá trị COSE alg = -7: thuật toán ECDSA P-256 với SHA-256 (ES256) */
#define CTAP2_COSE_ALG_ES256            (-7LL)
/** @brief Giá trị COSE crv = 1: đường cong chuẩn NIST P-256 */
#define CTAP2_COSE_CRV_P256             (1ULL)
/** @brief Giá trị COSE alg = -25: ECDH-ES + HKDF-256 (khóa keyAgreement của ClientPIN) */
#define CTAP2_COSE_ALG_ECDH_ES_HKDF256  (-25LL)

/*--------------------------------------------------------------------
 * HẰNG SỐ KHÓA CBOR CỦA LỆNH GETINFO & MAKECREDENTIAL
 *--------------------------------------------------------------------*/

/** @brief Khóa Map số 1 của GetInfo: danh sách phiên bản giao thức (versions) */
#define CTAP2_INFO_KEY_VERSIONS         (1ULL)
/** @brief Khóa Map số 3 của GetInfo: mã định danh phần cứng 16B (aaguid) */
#define CTAP2_INFO_KEY_AAGUID           (3ULL)
/** @brief Khóa Map số 4 của GetInfo: bảng cờ năng lực thiết bị (options) */
#define CTAP2_INFO_KEY_OPTIONS          (4ULL)
/** @brief Khóa Map số 5 của GetInfo: kích thước bản tin tối đa (maxMsgSize) */
#define CTAP2_INFO_KEY_MAX_MSG_SIZE     (5ULL)
/** @brief Khóa Map số 6 của GetInfo: danh sách pinProtocols hỗ trợ ([1]) */
#define CTAP2_INFO_KEY_PIN_PROTOCOLS    (6ULL)
/** @brief Khóa Map số 7 của GetInfo: số khóa tối đa trong danh sách (maxCredentialCountInList) */
#define CTAP2_INFO_KEY_MAX_CRED_COUNT   (7ULL)
/** @brief Khóa Map số 8 của GetInfo: độ dài Credential ID tối đa (maxCredentialIdLength) */
#define CTAP2_INFO_KEY_MAX_CRED_ID_LEN  (8ULL)
/** @brief Tổng số cặp key-value trả về trong Map của lệnh authenticatorGetInfo */
#define CTAP2_INFO_MAP_PAIR_COUNT       (7U)
/** @brief Tổng số tùy chọn trong Map con `options` của GetInfo ("rk", "up", "plat", "clientPin") */
#define CTAP2_INFO_OPTIONS_COUNT        (4U)

/** @brief Khóa tham số 1 của MakeCredential: clientDataHash (32 bytes) */
#define CTAP2_MC_REQ_CLIENT_DATA_HASH   (1ULL)
/** @brief Khóa tham số 2 của MakeCredential: thông tin Relying Party (rp) */
#define CTAP2_MC_REQ_RP                 (2ULL)
/** @brief Khóa tham số 3 của MakeCredential: thông tin tài khoản người dùng (user) */
#define CTAP2_MC_REQ_USER               (3ULL)
/** @brief Khóa tham số 4 của MakeCredential: danh sách thuật toán hỗ trợ (pubKeyCredParams) */
#define CTAP2_MC_REQ_PUBKEY_PARAMS      (4ULL)
/** @brief Khóa tham số 5 của MakeCredential: danh sách khóa loại trừ (excludeList) */
#define CTAP2_MC_REQ_EXCLUDE_LIST       (5ULL)
/** @brief Khóa tham số 7 của MakeCredential: bảng tùy chọn (options: rk, uv) */
#define CTAP2_MC_REQ_OPTIONS            (7ULL)
/** @brief Khóa tham số 8/9 của MakeCredential: pinAuth (16B) & pinProtocol */
#define CTAP2_MC_REQ_PIN_AUTH           (8ULL)
#define CTAP2_MC_REQ_PIN_PROTOCOL       (9ULL)

/** @brief Khóa phản hồi 1 của MakeCredential: định dạng chứng thực (fmt) */
#define CTAP2_MC_RESP_FMT               (1ULL)
/** @brief Khóa phản hồi 2 của MakeCredential: dữ liệu xác thực nhị phân (authData) */
#define CTAP2_MC_RESP_AUTH_DATA         (2ULL)
/** @brief Khóa phản hồi 3 của MakeCredential: đối tượng chứng thực (attStmt) */
#define CTAP2_MC_RESP_ATT_STMT          (3ULL)
/** @brief Số cặp key-value trong Map phản hồi của MakeCredential */
#define CTAP2_MC_RESP_MAP_COUNT         (3U)

/** @brief Khóa tham số 1 của GetAssertion: chuỗi tên miền rpId */
#define CTAP2_GA_REQ_RP_ID              (1ULL)
/** @brief Khóa tham số 2 của GetAssertion: clientDataHash (32 bytes) */
#define CTAP2_GA_REQ_CLIENT_DATA_HASH   (2ULL)
/** @brief Khóa tham số 3 của GetAssertion: danh sách khóa cho phép (allowList) */
#define CTAP2_GA_REQ_ALLOW_LIST         (3ULL)
/** @brief Khóa tham số 5 của GetAssertion: bảng tùy chọn (options: up, uv) */
#define CTAP2_GA_REQ_OPTIONS            (5ULL)
/** @brief Khóa tham số 6/7 của GetAssertion: pinAuth (16B) & pinProtocol */
#define CTAP2_GA_REQ_PIN_AUTH           (6ULL)
#define CTAP2_GA_REQ_PIN_PROTOCOL       (7ULL)

/** @brief Khóa phản hồi 1 của GetAssertion: mô tả khóa đã khớp (credential) */
#define CTAP2_GA_RESP_CREDENTIAL        (1ULL)
/** @brief Khóa phản hồi 2 của GetAssertion: dữ liệu xác thực 37B (authData) */
#define CTAP2_GA_RESP_AUTH_DATA         (2ULL)
/** @brief Khóa phản hồi 3 của GetAssertion: chữ ký số ASN.1 DER (signature) */
#define CTAP2_GA_RESP_SIGNATURE         (3ULL)
/** @brief Khóa phản hồi 4 của GetAssertion: thông tin tài khoản Resident Key (user) */
#define CTAP2_GA_RESP_USER              (4ULL)
/** @brief Khóa phản hồi 5 của GetAssertion: tổng số tài khoản khớp (numberOfCredentials) */
#define CTAP2_GA_RESP_NUM_CREDS         (5ULL)

/*--------------------------------------------------------------------
 * CẤU TRÚC TẠM LƯU MÔ TẢ KHÓA ZERO-COPY (CREDENTIAL DESCRIPTOR)
 *--------------------------------------------------------------------*/

/**
 * @brief Lưu tham chiếu zero-copy tới một phần tử `"public-key"` trong excludeList / allowList.
 */
typedef struct {
    const uint8_t *id_ptr;  /**< Con trỏ trỏ trực tiếp vào vùng byte `cred_id` trong gói CBOR đầu vào */
    uint8_t        id_len;  /**< Độ dài của `cred_id` (1..64 bytes) */
    bool           valid;   /**< Cờ đánh dấu phần tử này là loại `"public-key"` có độ dài hợp lệ */
} ctap2_cred_desc_t;

/*--------------------------------------------------------------------
 * HÀM NỘI BỘ TIỆN ÍCH CHUỖI, ASN.1 DER, COSE_KEY & AUTHDATA
 *--------------------------------------------------------------------*/

/**
 * @brief So sánh chuỗi ký tự CBOR zero-copy (không có '\0') với một chuỗi hằng C.
 * @param[in] str_ptr Con trỏ tới chuỗi ký tự giải mã từ CBOR.
 * @param[in] str_len Độ dài thực tế của chuỗi CBOR.
 * @param[in] literal Chuỗi hằng C kết thúc bằng '\0' cần đối chiếu.
 * @return bool `true` nếu khớp hoàn toàn cả độ dài lẫn nội dung từng ký tự.
 */
static bool ctap2_tstr_equals(const char *str_ptr, size_t str_len, const char *literal)
{
    /* lit_len: độ dài của chuỗi hằng C cần so sánh */
    size_t lit_len = strlen(literal);
    if ((str_ptr == NULL) || (str_len != lit_len)) {
        return false;
    }

    return (memcmp(str_ptr, literal, lit_len) == 0);
}

/**
 * @brief Tính toán lát cắt chuẩn ASN.1 INTEGER cho một thành phần 32-byte (R hoặc S).
 * @param[in]  raw_comp        Con trỏ tới mảng 32 bytes nguyên gốc của R hoặc S.
 * @param[out] out_trim_offset Vị trí bắt đầu sau khi đã cắt bỏ các byte 0x00 thừa ở đầu.
 * @param[out] out_trim_len    Số byte còn lại sau khi cắt 0x00 thừa (luôn >= 1 byte).
 * @param[out] out_need_pad    Cờ báo cần chèn thêm 1 byte 0x00 phía trước nếu bit dấu >= 0x80.
 */
static void ctap2_prepare_der_integer(const uint8_t raw_comp[CTAP2_P256_COORD_SIZE],
                                      size_t       *out_trim_offset,
                                      size_t       *out_trim_len,
                                      bool         *out_need_pad)
{
    /* start_idx: vị trí byte khác 0 đầu tiên (giữ lại ít nhất byte cuối cùng nếu cả 32B đều bằng 0) */
    size_t start_idx = 0U;
    while ((start_idx < (CTAP2_P256_COORD_SIZE - 1U)) && (raw_comp[start_idx] == 0x00U)) {
        start_idx += 1U;
    }

    /* trimmed_len: độ dài thực của số nguyên sau khi bỏ các byte 0x00 vô nghĩa ở đầu */
    size_t trimmed_len = CTAP2_P256_COORD_SIZE - start_idx;
    /* need_zero_pad: bằng true nếu MSB của byte đầu bằng 1 (tránh bị ASN.1 hiểu nhầm thành số âm) */
    bool need_zero_pad = ((raw_comp[start_idx] & CTAP2_MSB_SIGN_MASK) != 0U);

    *out_trim_offset = start_idx;
    *out_trim_len    = trimmed_len;
    *out_need_pad    = need_zero_pad;
}

/**
 * @brief Mã hóa khóa công khai ECC P-256 thành cấu trúc `COSE_Key` chuẩn Canonical CBOR.
 * @note Thứ tự 5 khóa bắt buộc theo giá trị byte mã hóa CBOR (RFC 7049 §3.9):
 *       1 (0x01) -> 3 (0x03) -> -1 (0x20) -> -2 (0x21) -> -3 (0x22).
 * @param[in,out] enc       Con trỏ tới bộ mã hóa CBOR đang mở trên vùng nhớ authData.
 * @param[in]     pubkey_xy Mảng 64 bytes khóa công khai (`X [0..31] || Y [32..63]`).
 * @param[in]     alg       Mã thuật toán COSE (`-7` ES256 cho credential, `-25` ECDH-ES+HKDF-256 cho ClientPIN).
 * @return app_err_t `APP_ERR_OK` nếu thành công, mã lỗi nếu tràn buffer.
 */
static app_err_t ctap2_encode_cose_key(cbor_encoder_t *enc,
                                       const uint8_t   pubkey_xy[CRYPTO_P256_PUBKEY_SIZE],
                                       int64_t         alg)
{
    if (cbor_encode_map_header(enc, CTAP2_COSE_KEY_PAIR_COUNT) != APP_ERR_OK) {
        return APP_ERR_OVERFLOW;
    }

    /* Cặp 1: Key 1 (kty = 0x01) -> 2 (EC2) */
    if ((cbor_encode_uint(enc, CTAP2_COSE_KEY_LABEL_KTY) != APP_ERR_OK) ||
        (cbor_encode_uint(enc, CTAP2_COSE_KTY_EC2) != APP_ERR_OK)) {
        return APP_ERR_OVERFLOW;
    }

    /* Cặp 2: Key 3 (alg = 0x03) -> -7 (ES256 = 0x26) hoặc -25 (ECDH = 0x38 0x18) */
    if ((cbor_encode_uint(enc, CTAP2_COSE_KEY_LABEL_ALG) != APP_ERR_OK) ||
        (cbor_encode_nint(enc, alg) != APP_ERR_OK)) {
        return APP_ERR_OVERFLOW;
    }

    /* Cặp 3: Key -1 (crv = 0x20) -> 1 (P-256) */
    if ((cbor_encode_nint(enc, CTAP2_COSE_KEY_LABEL_CRV) != APP_ERR_OK) ||
        (cbor_encode_uint(enc, CTAP2_COSE_CRV_P256) != APP_ERR_OK)) {
        return APP_ERR_OVERFLOW;
    }

    /* Cặp 4: Key -2 (x = 0x21) -> 32 bytes đầu của pubkey_xy */
    if ((cbor_encode_nint(enc, CTAP2_COSE_KEY_LABEL_X) != APP_ERR_OK) ||
        (cbor_encode_bstr(enc, &pubkey_xy[0], CTAP2_P256_COORD_SIZE) != APP_ERR_OK)) {
        return APP_ERR_OVERFLOW;
    }

    /* Cặp 5: Key -3 (y = 0x22) -> 32 bytes sau của pubkey_xy */
    if ((cbor_encode_nint(enc, CTAP2_COSE_KEY_LABEL_Y) != APP_ERR_OK) ||
        (cbor_encode_bstr(enc, &pubkey_xy[CTAP2_P256_COORD_SIZE], CTAP2_P256_COORD_SIZE) != APP_ERR_OK)) {
        return APP_ERR_OVERFLOW;
    }

    return APP_ERR_OK;
}

/**
 * @brief Đóng gói cấu trúc nhị phân `authenticatorData` (Big-Endian) cho MakeCredential & GetAssertion.
 * @param[in]  ctx          Con trỏ ngữ cảnh CTAP2 (chứa `aaguid`).
 * @param[in]  rp_id_hash   Mảng 32 bytes giá trị băm `SHA-256(rp.id)`.
 * @param[in]  flags        Byte cờ trạng thái (`UP = 0x01`, `AT = 0x40`).
 * @param[in]  sign_count   Giá trị bộ đếm chữ ký 32-bit (sẽ chuyển sang 4 bytes Big-Endian).
 * @param[in]  attested_rec Con trỏ tới bản ghi khóa mới tạo (truyền `NULL` nếu không bật cờ `AT`).
 * @param[out] out_buf      Bộ đệm đích chứa dữ liệu `authenticatorData`.
 * @param[in]  out_cap      Dung lượng tối đa của `out_buf`.
 * @param[out] out_len      Chiều dài thực tế của `authenticatorData` đã tạo.
 * @return app_err_t `APP_ERR_OK` nếu đóng gói thành công.
 */
static app_err_t ctap2_build_auth_data(const ctap2_ctx_t                *ctx,
                                       const uint8_t                     rp_id_hash[CRYPTO_SHA256_DIGEST_SIZE],
                                       uint8_t                           flags,
                                       uint32_t                          sign_count,
                                       const crypto_credential_record_t *attested_rec,
                                       uint8_t                          *out_buf,
                                       size_t                            out_cap,
                                       size_t                           *out_len)
{
    if (out_cap < CTAP2_AUTHDATA_BASE_SIZE) {
        return APP_ERR_OVERFLOW;
    }

    /* Bytes 0..31: rpIdHash (32 bytes) */
    (void)memcpy(&out_buf[0], rp_id_hash, CRYPTO_SHA256_DIGEST_SIZE);

    /* Byte 32: cờ trạng thái flags (UP / UV / AT) */
    out_buf[32] = flags;

    /* Bytes 33..36: bộ đếm signCount ghi theo thứ tự Big-Endian (byte cao trước, byte thấp sau) */
    out_buf[33] = (uint8_t)((sign_count >> 24U) & 0xFFU);
    out_buf[34] = (uint8_t)((sign_count >> 16U) & 0xFFU);
    out_buf[35] = (uint8_t)((sign_count >> 8U) & 0xFFU);
    out_buf[36] = (uint8_t)(sign_count & 0xFFU);

    /* pos: tổng số byte đã ghi vào out_buf tính tới thời điểm hiện tại */
    size_t pos = CTAP2_AUTHDATA_BASE_SIZE;

    /* Nếu có bản ghi khóa đính kèm (cờ AT bật trong MakeCredential) thì nối thêm Attested Data */
    if (attested_rec != NULL) {
        /* cred_len: độ dài thực tế của Credential ID mới tạo */
        size_t cred_len = (size_t)attested_rec->cred_id_len;
        /* fixed_ext_len: 16B AAGUID + 2B chiều dài CredID + cred_len bytes CredID */
        size_t fixed_ext_len = CTAP2_AAGUID_SIZE + 2U + cred_len;

        if ((cred_len == 0U) || (cred_len > CRYPTO_CRED_ID_MAX_SIZE) ||
            (fixed_ext_len > (out_cap - pos))) {
            return APP_ERR_OVERFLOW;
        }

        /* Ghi 16 bytes AAGUID */
        (void)memcpy(&out_buf[pos], ctx->aaguid, CTAP2_AAGUID_SIZE);
        pos += CTAP2_AAGUID_SIZE;

        /* Ghi 2 bytes độ dài Credential ID theo chuẩn Big-Endian */
        uint16_t cred_len_u16 = (uint16_t)cred_len;
        out_buf[pos] = (uint8_t)((cred_len_u16 >> 8U) & 0xFFU);
        pos += 1U;
        out_buf[pos] = (uint8_t)(cred_len_u16 & 0xFFU);
        pos += 1U;

        /* Ghi mảng byte Credential ID */
        (void)memcpy(&out_buf[pos], attested_rec->cred_id, cred_len);
        pos += cred_len;

        /* cose_enc: bộ mã hóa CBOR đặt nối tiếp ngay sau Credential ID để ghi COSE_Key */
        cbor_encoder_t cose_enc;
        if (cbor_encoder_init(&cose_enc, &out_buf[pos], out_cap - pos) != APP_ERR_OK) {
            return APP_ERR_OVERFLOW;
        }
        if (ctap2_encode_cose_key(&cose_enc, attested_rec->pubkey_xy, CTAP2_COSE_ALG_ES256) != APP_ERR_OK) {
            return APP_ERR_OVERFLOW;
        }
        pos += cbor_encoder_len(&cose_enc);
    }

    *out_len = pos;
    return APP_ERR_OK;
}

/**
 * @brief Giải mã một phần tử Map `PublicKeyCredentialDescriptor` (`{"type": "public-key", "id": bstr}`).
 * @param[in,out] dec      Bộ giải mã CBOR đang đứng trước một phần tử Descriptor Map.
 * @param[out]    out_desc Cấu trúc nhận thông tin con trỏ `id_ptr`, `id_len` và cờ `valid`.
 * @return uint8_t `CTAP2_OK` nếu cú pháp CBOR hợp lệ, hoặc `CTAP2_ERR_INVALID_CBOR` nếu sai kiểu.
 */
static uint8_t ctap2_parse_cred_descriptor(cbor_decoder_t    *dec,
                                           ctap2_cred_desc_t *out_desc)
{
    out_desc->id_ptr = NULL;
    out_desc->id_len = 0U;
    out_desc->valid  = false;

    /* pair_count: số cặp key-value bên trong Map của một Credential Descriptor */
    size_t pair_count = 0U;
    if (cbor_decode_map_header(dec, &pair_count) != APP_ERR_OK) {
        return CTAP2_ERR_INVALID_CBOR;
    }

    bool has_type = false;
    bool is_pubkey_type = false;
    bool has_id = false;
    const uint8_t *raw_id = NULL;
    size_t raw_id_len = 0U;

    for (size_t i = 0U; i < pair_count; ++i) {
        /* field_name, field_len: tên trường dạng chuỗi ("type", "id", "transports"...) */
        const char *field_name = NULL;
        size_t field_len = 0U;
        if (cbor_decode_tstr(dec, &field_name, &field_len) != APP_ERR_OK) {
            return CTAP2_ERR_INVALID_CBOR;
        }

        if (ctap2_tstr_equals(field_name, field_len, "type")) {
            const char *type_str = NULL;
            size_t type_len = 0U;
            if (cbor_decode_tstr(dec, &type_str, &type_len) != APP_ERR_OK) {
                return CTAP2_ERR_INVALID_CBOR;
            }
            has_type = true;
            is_pubkey_type = ctap2_tstr_equals(type_str, type_len, "public-key");
        } else if (ctap2_tstr_equals(field_name, field_len, "id")) {
            if (cbor_decode_bstr(dec, &raw_id, &raw_id_len) != APP_ERR_OK) {
                return CTAP2_ERR_INVALID_CBOR;
            }
            has_id = true;
        } else {
            /* Bỏ qua an toàn các trường mở rộng không dùng như "transports" */
            if (cbor_skip_value(dec) != APP_ERR_OK) {
                return CTAP2_ERR_INVALID_CBOR;
            }
        }
    }

    if ((!has_type) || (!has_id)) {
        return CTAP2_ERR_MISSING_PARAMETER;
    }

    if (is_pubkey_type && (raw_id_len > 0U) && (raw_id_len <= CRYPTO_CRED_ID_MAX_SIZE)) {
        out_desc->id_ptr = raw_id;
        out_desc->id_len = (uint8_t)raw_id_len;
        out_desc->valid  = true;
    }

    return CTAP2_OK;
}

/**
 * @brief Giải mã danh sách `excludeList` hoặc `allowList` thành mảng các Descriptor tĩnh.
 * @param[in,out] dec            Bộ giải mã CBOR đang đứng ở Array Header của danh sách.
 * @param[out]    out_list       Mảng tĩnh tối đa `CTAP2_MAX_CRED_COUNT_IN_LIST` phần tử nhận kết quả.
 * @param[out]    out_valid_cnt  Số lượng Descriptor hợp lệ đã trích xuất được vào `out_list`.
 * @return uint8_t `CTAP2_OK` nếu cấu trúc CBOR hợp lệ.
 */
static uint8_t ctap2_parse_cred_list(cbor_decoder_t    *dec,
                                     ctap2_cred_desc_t  out_list[CTAP2_MAX_CRED_COUNT_IN_LIST],
                                     size_t            *out_valid_cnt)
{
    /* list_len: tổng số phần tử trình duyệt gửi trong mảng excludeList / allowList */
    size_t list_len = 0U;
    if (cbor_decode_array_header(dec, &list_len) != APP_ERR_OK) {
        return CTAP2_ERR_INVALID_CBOR;
    }

    size_t saved_cnt = 0U;
    for (size_t i = 0U; i < list_len; ++i) {
        ctap2_cred_desc_t desc;
        uint8_t st = ctap2_parse_cred_descriptor(dec, &desc);
        if (st != CTAP2_OK) {
            return st;
        }
        if (desc.valid && (saved_cnt < CTAP2_MAX_CRED_COUNT_IN_LIST)) {
            out_list[saved_cnt] = desc;
            saved_cnt += 1U;
        }
    }

    *out_valid_cnt = saved_cnt;
    return CTAP2_OK;
}

/*--------------------------------------------------------------------
 * AUTHENTICATOR CLIENTPIN (0x06) — pinProtocol 1 (CTAP 2.0 §5.5)
 * PIN không bao giờ đi rõ trên USB: Host lấy khóa ECDH tạm (getKeyAgreement), tính
 * sharedSecret = SHA-256((a*B).x), mã hóa PIN bằng AES-256-CBC(IV=0) và chứng minh danh tính
 * bằng pinAuth = LEFT(HMAC-SHA256(key, data), 16). Flash chỉ lưu LEFT(SHA-256(PIN), 16).
 *--------------------------------------------------------------------*/

#define CTAP2_PIN_PROTOCOL_V1           (1ULL)
#define CTAP2_PIN_REQ_PROTOCOL          (1ULL)  /* Key yêu cầu: pinProtocol */
#define CTAP2_PIN_REQ_SUB_CMD           (2ULL)  /* subCommand */
#define CTAP2_PIN_REQ_KEY_AGREEMENT     (3ULL)  /* COSE_Key ECDH của Host */
#define CTAP2_PIN_REQ_PIN_AUTH          (4ULL)  /* pinAuth 16B */
#define CTAP2_PIN_REQ_NEW_PIN_ENC       (5ULL)  /* newPinEnc 64B */
#define CTAP2_PIN_REQ_PIN_HASH_ENC      (6ULL)  /* pinHashEnc 16B */
#define CTAP2_PIN_SUB_GET_RETRIES       (1ULL)
#define CTAP2_PIN_SUB_GET_KEY_AGREEMENT (2ULL)
#define CTAP2_PIN_SUB_SET_PIN           (3ULL)
#define CTAP2_PIN_SUB_CHANGE_PIN        (4ULL)
#define CTAP2_PIN_SUB_GET_PIN_TOKEN     (5ULL)
#define CTAP2_PIN_ENC_SIZE              (64U)   /* PIN đệm 0x00 đủ 64B -> PIN dài 4..63B */
#define CTAP2_PIN_MIN_LEN               (4U)

/** @brief pinAuth / pinProtocol đính kèm trong MakeCredential & GetAssertion (zero-copy). */
typedef struct {
    const uint8_t *pin_auth;
    size_t         pin_auth_len;
    bool           has_pin_auth;
    uint64_t       protocol;      /* 0 = Host không gửi */
} ctap2_pin_param_t;

/** @brief Tham số đã giải mã của lệnh ClientPIN; các bstr là con trỏ zero-copy vào gói CBOR. */
typedef struct {
    uint64_t       protocol;
    uint64_t       sub_cmd;
    uint8_t        peer_xy[CRYPTO_P256_PUBKEY_SIZE];
    bool           has_peer;
    const uint8_t *pin_auth;     size_t pin_auth_len;
    const uint8_t *new_pin_enc;  size_t new_pin_enc_len;
    const uint8_t *pin_hash_enc; size_t pin_hash_enc_len;
} ctap2_pin_req_t;

static uint8_t ctap2_parse_pin_param(cbor_decoder_t *dec, bool is_pin_auth, ctap2_pin_param_t *p)
{
    app_err_t e = is_pin_auth ? cbor_decode_bstr(dec, &p->pin_auth, &p->pin_auth_len)
                              : cbor_decode_uint(dec, &p->protocol);
    p->has_pin_auth = p->has_pin_auth || (is_pin_auth && (e == APP_ERR_OK));
    return (e == APP_ERR_OK) ? CTAP2_OK : CTAP2_ERR_INVALID_CBOR;
}

/** @brief Sinh lại cặp ECDH tạm + pinToken (lúc khởi động, Reset, nhập sai PIN). */
static bool ctap2_pin_regen_keys(ctap2_ctx_t *ctx)
{
    ctx->pin_keys_ready =
        (ctx->crypto->ecdh_keygen(ctx->ecdh_priv, ctx->ecdh_pub_xy) == APP_ERR_OK) &&
        (ctx->crypto->random_bytes(ctx->pin_token, CTAP2_PIN_TOKEN_SIZE) == APP_ERR_OK);
    return ctx->pin_keys_ready;
}

static bool ctap2_pin_is_set(const ctap2_ctx_t *ctx)
{
    bool pin_set = false;
    uint8_t retries = 0U;
    return (ctx->crypto->pin_get_state(&pin_set, &retries, NULL) == APP_ERR_OK) && pin_set;
}

/** @brief So sánh 16B thời gian hằng (không thoát sớm) để chống tấn công đo thời gian. */
static bool ctap2_equal16(const uint8_t *a, const uint8_t *b)
{
    uint8_t diff = 0U;
    for (size_t i = 0U; i < CTAP2_PIN_TOKEN_SIZE; ++i) {
        diff |= (uint8_t)(a[i] ^ b[i]);
    }
    return (diff == 0U);
}

/**
 * @brief Xóa bí mật khỏi RAM. Ghi qua con trỏ `volatile` để compiler (-O2) không coi là
 *        "ghi vô ích" rồi bỏ đi (dead-store elimination) như với memset thường trước khi thoát hàm.
 */
static void ctap2_secure_zero(uint8_t *buf, size_t len)
{
    volatile uint8_t *p = buf;
    for (size_t i = 0U; i < len; ++i) {
        p[i] = 0U;
    }
}

/** @brief Kiểm tra `mac == LEFT(HMAC-SHA256(key, a || b), 16)` (b có thể rỗng). */
static bool ctap2_hmac16_ok(const ctap2_ctx_t *ctx, const uint8_t *key, size_t key_len,
                            const uint8_t *a, size_t a_len, const uint8_t *b, size_t b_len,
                            const uint8_t *mac)
{
    uint8_t msg[CTAP2_PIN_ENC_SIZE + CRYPTO_PIN_HASH_SIZE]; /* lớn nhất: newPinEnc || pinHashEnc */
    uint8_t full[CRYPTO_SHA256_DIGEST_SIZE];
    if ((a_len + b_len) > sizeof(msg)) {
        return false;
    }
    (void)memcpy(&msg[0], a, a_len);
    if (b_len > 0U) {
        (void)memcpy(&msg[a_len], b, b_len);
    }
    return (ctx->crypto->hmac_sha256(key, key_len, msg, a_len + b_len, full) == APP_ERR_OK) &&
           ctap2_equal16(full, mac);
}

/**
 * @brief Cổng User Verification chung cho MakeCredential (`pin_required = true`) & GetAssertion.
 *        pinAuth hợp lệ = LEFT(HMAC(pinToken, clientDataHash), 16) -> `*out_uv = true` (bật cờ UV).
 */
static uint8_t ctap2_check_pin_auth(const ctap2_ctx_t *ctx, const ctap2_pin_param_t *p,
                                    const uint8_t *client_data_hash, bool pin_required,
                                    bool *out_uv, bool *out_need_up)
{
    bool pin_set = ctap2_pin_is_set(ctx);
    *out_uv = false;
    if (!p->has_pin_auth) {
        return (pin_required && pin_set) ? CTAP2_ERR_PIN_REQUIRED : CTAP2_OK;
    }
    if (p->pin_auth_len == 0U) { /* pinAuth rỗng = trình duyệt nhờ "chạm để chọn khóa" */
        *out_need_up = true;
        return pin_set ? CTAP2_ERR_PIN_INVALID : CTAP2_ERR_PIN_NOT_SET;
    }
    if (p->protocol != CTAP2_PIN_PROTOCOL_V1) {
        return (p->protocol == 0ULL) ? CTAP2_ERR_MISSING_PARAMETER : CTAP2_ERR_INVALID_PARAMETER;
    }
    if (!pin_set) {
        return CTAP2_ERR_PIN_NOT_SET;
    }
    *out_uv = ctx->pin_keys_ready && (p->pin_auth_len == CTAP2_PIN_TOKEN_SIZE) &&
              ctap2_hmac16_ok(ctx, ctx->pin_token, CTAP2_PIN_TOKEN_SIZE, client_data_hash,
                              CRYPTO_SHA256_DIGEST_SIZE, NULL, 0U, p->pin_auth);
    return *out_uv ? CTAP2_OK : CTAP2_ERR_PIN_AUTH_INVALID;
}

/** @brief Đọc COSE_Key ECDH của Host: chỉ lấy X (-2) và Y (-3), bỏ qua kty/alg/crv. */
static uint8_t ctap2_parse_peer_cose(cbor_decoder_t *dec, uint8_t out_xy[CRYPTO_P256_PUBKEY_SIZE])
{
    size_t pairs = 0U;
    uint8_t found = 0U; /* bit0 = có X, bit1 = có Y */
    if (cbor_decode_map_header(dec, &pairs) != APP_ERR_OK) {
        return CTAP2_ERR_INVALID_CBOR;
    }
    for (size_t i = 0U; i < pairs; ++i) {
        uint8_t mt = 0U;
        int64_t label = 0LL;
        const uint8_t *coord = NULL;
        size_t coord_len = 0U;
        /* Bước 1 - đọc nhãn: chỉ cần nhãn âm (-2 = X, -3 = Y). Nhãn dương (1 kty, 3 alg) thì bỏ qua
         * nhãn và để label = 0, nên Bước 2 sẽ rơi vào nhánh bỏ qua giá trị đi kèm. */
        if (cbor_peek_major_type(dec, &mt) != APP_ERR_OK) {
            return CTAP2_ERR_INVALID_CBOR;
        }
        if (mt == CBOR_MT_NINT) {
            if (cbor_decode_nint(dec, &label) != APP_ERR_OK) {
                return CTAP2_ERR_INVALID_CBOR;
            }
        } else if (cbor_skip_value(dec) != APP_ERR_OK) {
            return CTAP2_ERR_INVALID_CBOR;
        } else {
            /* Nhãn dương đã bỏ qua, label vẫn = 0 */
        }
        /* Bước 2 - xử lý giá trị */
        if ((label == CTAP2_COSE_KEY_LABEL_X) || (label == CTAP2_COSE_KEY_LABEL_Y)) {
            bool is_x = (label == CTAP2_COSE_KEY_LABEL_X);
            if ((cbor_decode_bstr(dec, &coord, &coord_len) != APP_ERR_OK) || (coord_len != CTAP2_P256_COORD_SIZE)) {
                return CTAP2_ERR_INVALID_CBOR;
            }
            (void)memcpy(&out_xy[is_x ? 0U : CTAP2_P256_COORD_SIZE], coord, CTAP2_P256_COORD_SIZE);
            found = (uint8_t)(found | (is_x ? 1U : 2U));
        } else if (cbor_skip_value(dec) != APP_ERR_OK) {
            return CTAP2_ERR_INVALID_CBOR;
        } else {
            /* crv hoặc nhãn khác: đã bỏ qua */
        }
    }
    return (found == 3U) ? CTAP2_OK : CTAP2_ERR_MISSING_PARAMETER;
}

static uint8_t ctap2_parse_pin_req(const uint8_t *buf, size_t len, ctap2_pin_req_t *rq)
{
    cbor_decoder_t dec;
    size_t pairs = 0U;
    (void)memset(rq, 0, sizeof(*rq));
    if ((len == 0U) || (cbor_decoder_init(&dec, buf, len) != APP_ERR_OK) ||
        (cbor_decode_map_header(&dec, &pairs) != APP_ERR_OK)) {
        return CTAP2_ERR_INVALID_CBOR;
    }
    for (size_t i = 0U; i < pairs; ++i) {
        uint64_t key = 0ULL;
        app_err_t e = cbor_decode_uint(&dec, &key);
        uint8_t st = CTAP2_OK;
        if (e == APP_ERR_OK) {
            switch (key) {
                case CTAP2_PIN_REQ_PROTOCOL:     e = cbor_decode_uint(&dec, &rq->protocol); break;
                case CTAP2_PIN_REQ_SUB_CMD:      e = cbor_decode_uint(&dec, &rq->sub_cmd); break;
                case CTAP2_PIN_REQ_PIN_AUTH:     e = cbor_decode_bstr(&dec, &rq->pin_auth, &rq->pin_auth_len); break;
                case CTAP2_PIN_REQ_NEW_PIN_ENC:  e = cbor_decode_bstr(&dec, &rq->new_pin_enc, &rq->new_pin_enc_len); break;
                case CTAP2_PIN_REQ_PIN_HASH_ENC: e = cbor_decode_bstr(&dec, &rq->pin_hash_enc, &rq->pin_hash_enc_len); break;
                case CTAP2_PIN_REQ_KEY_AGREEMENT:
                    st = ctap2_parse_peer_cose(&dec, rq->peer_xy);
                    rq->has_peer = (st == CTAP2_OK);
                    break;
                default:                         e = cbor_skip_value(&dec); break;
            }
        }
        if ((e != APP_ERR_OK) || (st != CTAP2_OK)) {
            return (st != CTAP2_OK) ? st : CTAP2_ERR_INVALID_CBOR;
        }
    }
    if ((rq->protocol == 0ULL) || (rq->sub_cmd == 0ULL)) {
        return CTAP2_ERR_MISSING_PARAMETER;
    }
    return (rq->protocol == CTAP2_PIN_PROTOCOL_V1) ? CTAP2_OK : CTAP2_ERR_INVALID_PARAMETER;
}

/** @brief Giải mã newPinEnc, kiểm tra độ dài 4..63B, lưu LEFT(SHA-256(PIN), 16) và retries = 8. */
static uint8_t ctap2_pin_store_new(const ctap2_ctx_t *ctx, const uint8_t *ss, const uint8_t *new_pin_enc)
{
    uint8_t pin_buf[CTAP2_PIN_ENC_SIZE];
    uint8_t digest[CRYPTO_SHA256_DIGEST_SIZE];
    size_t pin_len = 0U;
    uint8_t st = CTAP2_ERR_OTHER;
    if (ctx->crypto->aes256_cbc_crypt(ss, false, new_pin_enc, CTAP2_PIN_ENC_SIZE, pin_buf) == APP_ERR_OK) {
        while ((pin_len < CTAP2_PIN_ENC_SIZE) && (pin_buf[pin_len] != 0x00U)) {
            pin_len += 1U;
        }
        st = ((pin_len < CTAP2_PIN_MIN_LEN) || (pin_len >= CTAP2_PIN_ENC_SIZE)) ? CTAP2_ERR_PIN_POLICY_VIOLATION
           : (((ctx->crypto->sha256(pin_buf, pin_len, digest) == APP_ERR_OK) &&
               (ctx->crypto->pin_set_state(true, CRYPTO_PIN_MAX_RETRIES, digest) == APP_ERR_OK)) ? CTAP2_OK : CTAP2_ERR_OTHER);
    }
    ctap2_secure_zero(pin_buf, sizeof(pin_buf)); /* xóa PIN rõ và hash PIN khỏi RAM */
    ctap2_secure_zero(digest, sizeof(digest));
    return st;
}

/**
 * @brief Đối chiếu pinHashEnc với pinHash trong Flash. Hai tầng chống dò PIN:
 *        hết 8 lần (Flash) -> PIN_BLOCKED; sai 3 lần liên tiếp trong phiên (RAM) -> PIN_AUTH_BLOCKED.
 */
static uint8_t ctap2_pin_verify(ctap2_ctx_t *ctx, const uint8_t *ss, const uint8_t *pin_hash_enc,
                                uint8_t retries, const uint8_t *stored_hash)
{
    uint8_t dec_hash[CRYPTO_PIN_HASH_SIZE];
    if (retries == 0U) {
        return CTAP2_ERR_PIN_BLOCKED;
    }
    if (ctx->pin_fail_count >= CTAP2_PIN_MAX_CONSEC_FAILS) {
        return CTAP2_ERR_PIN_AUTH_BLOCKED;
    }
    /* Trừ retries và ghi Flash TRƯỚC khi so: rút điện giữa chừng cũng không được thử miễn phí */
    uint8_t left = (uint8_t)(retries - 1U);
    bool io_ok = (ctx->crypto->pin_set_state(true, left, stored_hash) == APP_ERR_OK) &&
                 (ctx->crypto->aes256_cbc_crypt(ss, false, pin_hash_enc, CRYPTO_PIN_HASH_SIZE, dec_hash) == APP_ERR_OK);
    bool match = io_ok && ctap2_equal16(dec_hash, stored_hash);
    ctap2_secure_zero(dec_hash, sizeof(dec_hash));
    if (!io_ok) {
        return CTAP2_ERR_OTHER;
    }
    if (!match) {
        ctx->pin_fail_count = (uint8_t)(ctx->pin_fail_count + 1U);
        (void)ctap2_pin_regen_keys(ctx); /* đổi keyAgreement: Host phải xin khóa mới */
        return (left == 0U) ? CTAP2_ERR_PIN_BLOCKED
             : ((ctx->pin_fail_count >= CTAP2_PIN_MAX_CONSEC_FAILS) ? CTAP2_ERR_PIN_AUTH_BLOCKED : CTAP2_ERR_PIN_INVALID);
    }
    ctx->pin_fail_count = 0U;
    return (ctx->crypto->pin_set_state(true, CRYPTO_PIN_MAX_RETRIES, stored_hash) == APP_ERR_OK) ? CTAP2_OK : CTAP2_ERR_OTHER;
}

/** @brief Thân xử lý 3 lệnh con cần sharedSecret `ss` (do hàm vỏ cấp và xóa): setPIN, changePIN, getPINToken. */
static uint8_t ctap2_pin_secure_body(ctap2_ctx_t *ctx, const ctap2_pin_req_t *rq, bool pin_set,
                                     uint8_t retries, const uint8_t *stored_hash, cbor_encoder_t *enc,
                                     uint8_t ss[CRYPTO_SHA256_DIGEST_SIZE])
{
    uint8_t token_enc[CTAP2_PIN_TOKEN_SIZE];
    bool is_set    = (rq->sub_cmd == CTAP2_PIN_SUB_SET_PIN);
    bool need_new  = (rq->sub_cmd != CTAP2_PIN_SUB_GET_PIN_TOKEN); /* setPIN, changePIN */
    bool need_hash = !is_set;                                      /* changePIN, getPINToken */

    if ((!rq->has_peer) ||
        (need_new && ((rq->new_pin_enc_len != CTAP2_PIN_ENC_SIZE) || (rq->pin_auth_len != CTAP2_PIN_TOKEN_SIZE))) ||
        (need_hash && (rq->pin_hash_enc_len != CRYPTO_PIN_HASH_SIZE))) {
        return CTAP2_ERR_MISSING_PARAMETER;
    }
    if (is_set == pin_set) { /* setPIN khi đã có PIN / đổi-lấy token khi chưa có PIN */
        return is_set ? CTAP2_ERR_PIN_AUTH_INVALID : CTAP2_ERR_PIN_NOT_SET;
    }
    if (ctx->crypto->ecdh_shared_secret(ctx->ecdh_priv, rq->peer_xy, ss) != APP_ERR_OK) {
        return CTAP2_ERR_OTHER;
    }
    /* setPIN: pinAuth = HMAC(ss, newPinEnc); changePIN: HMAC(ss, newPinEnc || pinHashEnc) */
    if (need_new && (!ctap2_hmac16_ok(ctx, ss, CRYPTO_SHA256_DIGEST_SIZE, rq->new_pin_enc, CTAP2_PIN_ENC_SIZE,
                                      rq->pin_hash_enc, need_hash ? CRYPTO_PIN_HASH_SIZE : 0U, rq->pin_auth))) {
        return CTAP2_ERR_PIN_AUTH_INVALID;
    }
    uint8_t st = is_set ? CTAP2_OK : ctap2_pin_verify(ctx, ss, rq->pin_hash_enc, retries, stored_hash);
    if ((st != CTAP2_OK) || need_new) {
        return (st != CTAP2_OK) ? st : ctap2_pin_store_new(ctx, ss, rq->new_pin_enc);
    }
    /* getPINToken: trả { 2: AES(ss, pinToken) } */
    if ((ctx->crypto->aes256_cbc_crypt(ss, true, ctx->pin_token, CTAP2_PIN_TOKEN_SIZE, token_enc) != APP_ERR_OK) ||
        (cbor_encode_map_header(enc, 1U) != APP_ERR_OK) || (cbor_encode_uint(enc, 2ULL) != APP_ERR_OK) ||
        (cbor_encode_bstr(enc, token_enc, sizeof(token_enc)) != APP_ERR_OK)) {
        return CTAP2_ERR_OTHER;
    }
    return CTAP2_OK;
}

/** @brief Vỏ bọc: cấp vùng nhớ sharedSecret và luôn xóa nó dù thân hàm thoát ở nhánh nào. */
static uint8_t ctap2_pin_secure_cmd(ctap2_ctx_t *ctx, const ctap2_pin_req_t *rq, bool pin_set,
                                    uint8_t retries, const uint8_t *stored_hash, cbor_encoder_t *enc)
{
    uint8_t ss[CRYPTO_SHA256_DIGEST_SIZE];
    uint8_t st = ctap2_pin_secure_body(ctx, rq, pin_set, retries, stored_hash, enc, ss);
    ctap2_secure_zero(ss, sizeof(ss));
    return st;
}

/** @brief Lệnh `authenticatorClientPIN (0x06)`: không cần chạm nút (UP). */
static uint8_t ctap2_cmd_client_pin(ctap2_ctx_t *ctx, const uint8_t *cbor_buf, size_t cbor_len,
                                    uint8_t *resp, uint16_t *out_resp_len)
{
    ctap2_pin_req_t rq;
    bool pin_set = false;
    uint8_t retries = 0U;
    uint8_t stored_hash[CRYPTO_PIN_HASH_SIZE];
    cbor_encoder_t enc;
    uint8_t st = ctap2_parse_pin_req(cbor_buf, cbor_len, &rq);
    if (st != CTAP2_OK) {
        return st;
    }
    if (((!ctx->pin_keys_ready) && (!ctap2_pin_regen_keys(ctx))) ||
        (ctx->crypto->pin_get_state(&pin_set, &retries, stored_hash) != APP_ERR_OK) ||
        (cbor_encoder_init(&enc, &resp[1], (size_t)CTAP2_MAX_MSG_SIZE - 1U) != APP_ERR_OK)) {
        ctap2_secure_zero(stored_hash, sizeof(stored_hash));
        return CTAP2_ERR_OTHER;
    }
    switch (rq.sub_cmd) {
        case CTAP2_PIN_SUB_GET_RETRIES: /* { 3: retries } */
            st = ((cbor_encode_map_header(&enc, 1U) == APP_ERR_OK) && (cbor_encode_uint(&enc, 3ULL) == APP_ERR_OK) &&
                  (cbor_encode_uint(&enc, (uint64_t)retries) == APP_ERR_OK)) ? CTAP2_OK : CTAP2_ERR_OTHER;
            break;
        case CTAP2_PIN_SUB_GET_KEY_AGREEMENT: /* { 1: COSE_Key(alg = -25) } */
            st = ((cbor_encode_map_header(&enc, 1U) == APP_ERR_OK) && (cbor_encode_uint(&enc, 1ULL) == APP_ERR_OK) &&
                  (ctap2_encode_cose_key(&enc, ctx->ecdh_pub_xy, CTAP2_COSE_ALG_ECDH_ES_HKDF256) == APP_ERR_OK))
                 ? CTAP2_OK : CTAP2_ERR_OTHER;
            break;
        case CTAP2_PIN_SUB_SET_PIN:
        case CTAP2_PIN_SUB_CHANGE_PIN:
        case CTAP2_PIN_SUB_GET_PIN_TOKEN:
            st = ctap2_pin_secure_cmd(ctx, &rq, pin_set, retries, stored_hash, &enc);
            break;
        default:
            st = CTAP2_ERR_INVALID_PARAMETER;
            break;
    }
    ctap2_secure_zero(stored_hash, sizeof(stored_hash)); /* hash PIN đọc từ Flash */
    if (st == CTAP2_OK) {
        resp[0] = CTAP2_OK;
        *out_resp_len = (uint16_t)(1U + cbor_encoder_len(&enc)); /* setPIN/changePIN: chỉ 1 byte trạng thái */
    }
    return st;
}

/*--------------------------------------------------------------------
 * HÀM XỬ LÝ LỆNH AUTHENTICATOR GETINFO (0x04)
 *--------------------------------------------------------------------*/

/**
 * @brief Xử lý lệnh `authenticatorGetInfo (0x04)` trả về năng lực của khóa FIDO2.
 */
static uint8_t ctap2_cmd_get_info(const ctap2_ctx_t *ctx,
                                  uint16_t           req_len,
                                  uint8_t           *resp,
                                  uint16_t          *out_resp_len)
{
    /* Lệnh GetInfo không nhận tham số CBOR đi kèm; nếu có byte thừa thì từ chối */
    if (req_len != 1U) {
        return CTAP2_ERR_INVALID_CBOR;
    }

    /* enc: bộ mã hóa CBOR ghi trực tiếp từ vị trí resp[1] (dành resp[0] cho byte trạng thái) */
    cbor_encoder_t enc;
    if (cbor_encoder_init(&enc, &resp[1], (size_t)CTAP2_MAX_MSG_SIZE - 1U) != APP_ERR_OK) {
        return CTAP2_ERR_OTHER;
    }

    /* Ghi Map gồm 7 khóa sắp xếp tăng dần đúng chuẩn Canonical CBOR: 1 -> 3 -> 4 -> 5 -> 6 -> 7 -> 8 */
    if (cbor_encode_map_header(&enc, CTAP2_INFO_MAP_PAIR_COUNT) != APP_ERR_OK) {
        return CTAP2_ERR_OTHER;
    }

    /* Key 1 (versions): mảng 1 phần tử ["FIDO_2_0"] */
    if ((cbor_encode_uint(&enc, CTAP2_INFO_KEY_VERSIONS) != APP_ERR_OK) ||
        (cbor_encode_array_header(&enc, 1U) != APP_ERR_OK) ||
        (cbor_encode_tstr(&enc, "FIDO_2_0") != APP_ERR_OK)) {
        return CTAP2_ERR_OTHER;
    }

    /* Key 3 (aaguid): chuỗi 16 bytes định danh mẫu phần cứng khóa bảo mật */
    if ((cbor_encode_uint(&enc, CTAP2_INFO_KEY_AAGUID) != APP_ERR_OK) ||
        (cbor_encode_bstr(&enc, ctx->aaguid, CTAP2_AAGUID_SIZE) != APP_ERR_OK)) {
        return CTAP2_ERR_OTHER;
    }

    /*
     * Key 4 (options): 4 tùy chọn theo thứ tự Canonical CBOR (chuỗi ngắn trước, cùng độ dài thì từ điển):
     * "rk" -> "up" -> "plat" -> "clientPin". Đã có ClientPIN/UV nên bật lại "rk" = true (Passkey);
     * "clientPin" = true/false cho trình duyệt biết đã đặt PIN chưa (false -> trình duyệt mời đặt PIN).
     */
    if ((cbor_encode_uint(&enc, CTAP2_INFO_KEY_OPTIONS) != APP_ERR_OK) ||
        (cbor_encode_map_header(&enc, CTAP2_INFO_OPTIONS_COUNT) != APP_ERR_OK) ||
        (cbor_encode_tstr(&enc, "rk") != APP_ERR_OK) ||
        (cbor_encode_bool(&enc, true) != APP_ERR_OK) ||
        (cbor_encode_tstr(&enc, "up") != APP_ERR_OK) ||
        (cbor_encode_bool(&enc, true) != APP_ERR_OK) ||
        (cbor_encode_tstr(&enc, "plat") != APP_ERR_OK) ||
        (cbor_encode_bool(&enc, false) != APP_ERR_OK) ||
        (cbor_encode_tstr(&enc, "clientPin") != APP_ERR_OK) ||
        (cbor_encode_bool(&enc, ctap2_pin_is_set(ctx)) != APP_ERR_OK)) {
        return CTAP2_ERR_OTHER;
    }

    /* Key 5 (maxMsgSize): 1200 bytes */
    if ((cbor_encode_uint(&enc, CTAP2_INFO_KEY_MAX_MSG_SIZE) != APP_ERR_OK) ||
        (cbor_encode_uint(&enc, (uint64_t)CTAP2_MAX_MSG_SIZE) != APP_ERR_OK)) {
        return CTAP2_ERR_OTHER;
    }

    /* Key 6 (pinProtocols): chỉ hỗ trợ pinProtocol = 1 */
    if ((cbor_encode_uint(&enc, CTAP2_INFO_KEY_PIN_PROTOCOLS) != APP_ERR_OK) ||
        (cbor_encode_array_header(&enc, 1U) != APP_ERR_OK) ||
        (cbor_encode_uint(&enc, CTAP2_PIN_PROTOCOL_V1) != APP_ERR_OK)) {
        return CTAP2_ERR_OTHER;
    }

    /* Key 7 (maxCredentialCountInList): tối đa 8 khóa trong một danh sách */
    if ((cbor_encode_uint(&enc, CTAP2_INFO_KEY_MAX_CRED_COUNT) != APP_ERR_OK) ||
        (cbor_encode_uint(&enc, (uint64_t)CTAP2_MAX_CRED_COUNT_IN_LIST) != APP_ERR_OK)) {
        return CTAP2_ERR_OTHER;
    }

    /* Key 8 (maxCredentialIdLength): tối đa 64 bytes cho mỗi Credential ID */
    if ((cbor_encode_uint(&enc, CTAP2_INFO_KEY_MAX_CRED_ID_LEN) != APP_ERR_OK) ||
        (cbor_encode_uint(&enc, (uint64_t)CTAP2_MAX_CRED_ID_LEN) != APP_ERR_OK)) {
        return CTAP2_ERR_OTHER;
    }

    resp[0] = CTAP2_OK;
    *out_resp_len = (uint16_t)(1U + cbor_encoder_len(&enc));
    return CTAP2_OK;
}

/*--------------------------------------------------------------------
 * HÀM XỬ LÝ LỆNH AUTHENTICATOR MAKECREDENTIAL (0x01)
 *--------------------------------------------------------------------*/

/**
 * @brief Giải mã Map con `rp` (Key 2) của lệnh MakeCredential để lấy tên miền `rp.id`.
 */
static uint8_t ctap2_parse_rp_entity(cbor_decoder_t *dec,
                                     const char    **out_rp_id,
                                     size_t         *out_rp_id_len)
{
    /* rp_pairs: số lượng trường bên trong Map rp (ví dụ "id", "name", "icon") */
    size_t rp_pairs = 0U;
    if (cbor_decode_map_header(dec, &rp_pairs) != APP_ERR_OK) {
        return CTAP2_ERR_INVALID_CBOR;
    }

    bool found_id = false;
    for (size_t i = 0U; i < rp_pairs; ++i) {
        const char *k_str = NULL;
        size_t k_len = 0U;
        if (cbor_decode_tstr(dec, &k_str, &k_len) != APP_ERR_OK) {
            return CTAP2_ERR_INVALID_CBOR;
        }

        if (ctap2_tstr_equals(k_str, k_len, "id")) {
            if (cbor_decode_tstr(dec, out_rp_id, out_rp_id_len) != APP_ERR_OK) {
                return CTAP2_ERR_INVALID_CBOR;
            }
            if ((*out_rp_id_len == 0U) || (*out_rp_id_len > CRYPTO_RP_ID_MAX_LEN)) {
                return CTAP2_ERR_INVALID_CBOR;
            }
            found_id = true;
        } else {
            if (cbor_skip_value(dec) != APP_ERR_OK) {
                return CTAP2_ERR_INVALID_CBOR;
            }
        }
    }

    return found_id ? CTAP2_OK : CTAP2_ERR_MISSING_PARAMETER;
}

/**
 * @brief Giải mã Map con `user` (Key 3) của MakeCredential để lấy `user.id` và `user.name`.
 */
static uint8_t ctap2_parse_user_entity(cbor_decoder_t *dec,
                                       const uint8_t **out_user_id,
                                       size_t         *out_user_id_len,
                                       char            out_user_name[CRYPTO_USER_NAME_MAX_LEN])
{
    (void)memset(out_user_name, 0, CRYPTO_USER_NAME_MAX_LEN);

    /* user_pairs: số lượng trường bên trong Map user ("id", "name", "displayName"...) */
    size_t user_pairs = 0U;
    if (cbor_decode_map_header(dec, &user_pairs) != APP_ERR_OK) {
        return CTAP2_ERR_INVALID_CBOR;
    }

    bool found_id = false;
    for (size_t i = 0U; i < user_pairs; ++i) {
        const char *k_str = NULL;
        size_t k_len = 0U;
        if (cbor_decode_tstr(dec, &k_str, &k_len) != APP_ERR_OK) {
            return CTAP2_ERR_INVALID_CBOR;
        }

        if (ctap2_tstr_equals(k_str, k_len, "id")) {
            if (cbor_decode_bstr(dec, out_user_id, out_user_id_len) != APP_ERR_OK) {
                return CTAP2_ERR_INVALID_CBOR;
            }
            if ((*out_user_id_len == 0U) || (*out_user_id_len > CRYPTO_USER_ID_MAX_LEN)) {
                return CTAP2_ERR_INVALID_CBOR;
            }
            found_id = true;
        } else if (ctap2_tstr_equals(k_str, k_len, "name")) {
            /* name_ptr, name_len: chuỗi tên tài khoản (cắt gọn an toàn để chừa 1 byte '\0') */
            const char *name_ptr = NULL;
            size_t name_len = 0U;
            if (cbor_decode_tstr(dec, &name_ptr, &name_len) != APP_ERR_OK) {
                return CTAP2_ERR_INVALID_CBOR;
            }
            size_t copy_len = (name_len >= CRYPTO_USER_NAME_MAX_LEN)
                              ? (CRYPTO_USER_NAME_MAX_LEN - 1U)
                              : name_len;
            if (copy_len > 0U) {
                (void)memcpy(out_user_name, name_ptr, copy_len);
            }
            out_user_name[copy_len] = '\0';
        } else {
            if (cbor_skip_value(dec) != APP_ERR_OK) {
                return CTAP2_ERR_INVALID_CBOR;
            }
        }
    }

    return found_id ? CTAP2_OK : CTAP2_ERR_MISSING_PARAMETER;
}

/**
 * @brief Giải mã mảng `pubKeyCredParams` (Key 4) kiểm tra xem trình duyệt có chấp nhận ES256 (-7) không.
 */
static uint8_t ctap2_parse_pubkey_params(cbor_decoder_t *dec, bool *out_es256_supported)
{
    *out_es256_supported = false;

    /* param_cnt: số phần tử thuật toán trong mảng pubKeyCredParams */
    size_t param_cnt = 0U;
    if (cbor_decode_array_header(dec, &param_cnt) != APP_ERR_OK) {
        return CTAP2_ERR_INVALID_CBOR;
    }

    for (size_t i = 0U; i < param_cnt; ++i) {
        size_t map_len = 0U;
        if (cbor_decode_map_header(dec, &map_len) != APP_ERR_OK) {
            return CTAP2_ERR_INVALID_CBOR;
        }

        bool has_type = false;
        bool is_pubkey = false;
        bool has_alg = false;
        bool is_es256 = false;

        for (size_t j = 0U; j < map_len; ++j) {
            const char *k_str = NULL;
            size_t k_len = 0U;
            if (cbor_decode_tstr(dec, &k_str, &k_len) != APP_ERR_OK) {
                return CTAP2_ERR_INVALID_CBOR;
            }

            if (ctap2_tstr_equals(k_str, k_len, "type")) {
                const char *t_str = NULL;
                size_t t_len = 0U;
                if (cbor_decode_tstr(dec, &t_str, &t_len) != APP_ERR_OK) {
                    return CTAP2_ERR_INVALID_CBOR;
                }
                has_type = true;
                is_pubkey = ctap2_tstr_equals(t_str, t_len, "public-key");
            } else if (ctap2_tstr_equals(k_str, k_len, "alg")) {
                /* mt: kiểm tra Major Type của alg vì trình duyệt có thể gửi số âm (-7) hoặc số dương */
                uint8_t mt = 0U;
                if (cbor_peek_major_type(dec, &mt) != APP_ERR_OK) {
                    return CTAP2_ERR_INVALID_CBOR;
                }
                if (mt == CBOR_MT_NINT) {
                    int64_t alg_val = 0LL;
                    if (cbor_decode_nint(dec, &alg_val) != APP_ERR_OK) {
                        return CTAP2_ERR_INVALID_CBOR;
                    }
                    has_alg = true;
                    is_es256 = (alg_val == CTAP2_COSE_ALG_ES256);
                } else if (mt == CBOR_MT_UINT) {
                    uint64_t alg_u = 0ULL;
                    if (cbor_decode_uint(dec, &alg_u) != APP_ERR_OK) {
                        return CTAP2_ERR_INVALID_CBOR;
                    }
                    (void)alg_u;
                    has_alg = true;
                } else {
                    return CTAP2_ERR_INVALID_CBOR;
                }
            } else {
                if (cbor_skip_value(dec) != APP_ERR_OK) {
                    return CTAP2_ERR_INVALID_CBOR;
                }
            }
        }

        if ((!has_type) || (!has_alg)) {
            return CTAP2_ERR_MISSING_PARAMETER;
        }
        if (is_pubkey && is_es256) {
            *out_es256_supported = true;
        }
    }

    return CTAP2_OK;
}

/**
 * @brief Xử lý lệnh `authenticatorMakeCredential (0x01)` tạo cặp khóa Passkey mới.
 */
static uint8_t ctap2_cmd_make_credential(ctap2_ctx_t   *ctx,
                                         const uint8_t *cbor_buf,
                                         size_t         cbor_len,
                                         uint8_t       *resp,
                                         uint16_t      *out_resp_len,
                                         bool          *out_need_up)
{
    if (cbor_len == 0U) {
        return CTAP2_ERR_MISSING_PARAMETER;
    }

    /* dec: bộ giải mã đọc Map tham số của lệnh MakeCredential */
    cbor_decoder_t dec;
    size_t map_pairs = 0U;
    if ((cbor_decoder_init(&dec, cbor_buf, cbor_len) != APP_ERR_OK) ||
        (cbor_decode_map_header(&dec, &map_pairs) != APP_ERR_OK)) {
        return CTAP2_ERR_INVALID_CBOR;
    }

    /* Các biến thu thập tham số giải mã từ gói yêu cầu của trình duyệt */
    const uint8_t *client_data_hash = NULL;
    size_t client_hash_len = 0U;
    const char *rp_id_str = NULL;
    size_t rp_id_len = 0U;
    const uint8_t *user_id_ptr = NULL;
    size_t user_id_len = 0U;
    char user_name_buf[CRYPTO_USER_NAME_MAX_LEN];
    (void)memset(user_name_buf, 0, sizeof(user_name_buf));

    /* Cờ đánh dấu sự hiện diện của 4 tham số bắt buộc (1, 2, 3, 4) */
    bool has_client_hash = false;
    bool has_rp = false;
    bool has_user = false;
    bool has_pubkey_params = false;
    bool es256_supported = false;
    bool resident_key = false;

    /* exclude_list, exclude_cnt: mảng lưu các Credential ID cần kiểm tra trùng lặp */
    ctap2_cred_desc_t exclude_list[CTAP2_MAX_CRED_COUNT_IN_LIST];
    size_t exclude_cnt = 0U;

    /* pin_param: pinAuth / pinProtocol (Key 8 / 9) phục vụ cổng kiểm tra UV */
    ctap2_pin_param_t pin_param;
    (void)memset(&pin_param, 0, sizeof(pin_param));

    for (size_t i = 0U; i < map_pairs; ++i) {
        uint64_t key = 0ULL;
        if (cbor_decode_uint(&dec, &key) != APP_ERR_OK) {
            return CTAP2_ERR_INVALID_CBOR;
        }

        uint8_t st = CTAP2_OK;
        switch (key) {
            case CTAP2_MC_REQ_CLIENT_DATA_HASH:
                if (cbor_decode_bstr(&dec, &client_data_hash, &client_hash_len) != APP_ERR_OK) {
                    return CTAP2_ERR_INVALID_CBOR;
                }
                if (client_hash_len != CRYPTO_SHA256_DIGEST_SIZE) {
                    return CTAP2_ERR_INVALID_CBOR;
                }
                has_client_hash = true;
                break;

            case CTAP2_MC_REQ_RP:
                st = ctap2_parse_rp_entity(&dec, &rp_id_str, &rp_id_len);
                if (st != CTAP2_OK) {
                    return st;
                }
                has_rp = true;
                break;

            case CTAP2_MC_REQ_USER:
                st = ctap2_parse_user_entity(&dec, &user_id_ptr, &user_id_len, user_name_buf);
                if (st != CTAP2_OK) {
                    return st;
                }
                has_user = true;
                break;

            case CTAP2_MC_REQ_PUBKEY_PARAMS:
                st = ctap2_parse_pubkey_params(&dec, &es256_supported);
                if (st != CTAP2_OK) {
                    return st;
                }
                has_pubkey_params = true;
                break;

            case CTAP2_MC_REQ_EXCLUDE_LIST:
                st = ctap2_parse_cred_list(&dec, exclude_list, &exclude_cnt);
                if (st != CTAP2_OK) {
                    return st;
                }
                break;

            case CTAP2_MC_REQ_OPTIONS: {
                /* opt_pairs: số tùy chọn bên trong Map options ("rk", "uv", "up"...) */
                size_t opt_pairs = 0U;
                if (cbor_decode_map_header(&dec, &opt_pairs) != APP_ERR_OK) {
                    return CTAP2_ERR_INVALID_CBOR;
                }
                for (size_t j = 0U; j < opt_pairs; ++j) {
                    const char *opt_key = NULL;
                    size_t opt_len = 0U;
                    bool opt_val = false;
                    if ((cbor_decode_tstr(&dec, &opt_key, &opt_len) != APP_ERR_OK) ||
                        (cbor_decode_bool(&dec, &opt_val) != APP_ERR_OK)) {
                        return CTAP2_ERR_INVALID_CBOR;
                    }
                    if (ctap2_tstr_equals(opt_key, opt_len, "rk")) {
                        resident_key = opt_val;
                    } else if (ctap2_tstr_equals(opt_key, opt_len, "uv")) {
                        if (opt_val) {
                            return CTAP2_ERR_UNSUPPORTED_OPTION;
                        }
                    } else if (ctap2_tstr_equals(opt_key, opt_len, "up")) {
                        return CTAP2_ERR_INVALID_OPTION;
                    } else {
                        if (opt_val) {
                            return CTAP2_ERR_UNSUPPORTED_OPTION;
                        }
                    }
                }
                break;
            }

            case CTAP2_MC_REQ_PIN_AUTH:
            case CTAP2_MC_REQ_PIN_PROTOCOL:
                if (ctap2_parse_pin_param(&dec, (key == CTAP2_MC_REQ_PIN_AUTH), &pin_param) != CTAP2_OK) {
                    return CTAP2_ERR_INVALID_CBOR;
                }
                break;

            default:
                /* Bỏ qua các trường mở rộng không dùng (extensions...) */
                if (cbor_skip_value(&dec) != APP_ERR_OK) {
                    return CTAP2_ERR_INVALID_CBOR;
                }
                break;
        }
    }

    if ((!has_client_hash) || (!has_rp) || (!has_user) || (!has_pubkey_params)) {
        return CTAP2_ERR_MISSING_PARAMETER;
    }

    /* Cổng UV: đã đặt PIN thì MakeCredential bắt buộc có pinAuth hợp lệ (CTAP 2.0 §5.1 bước 6) */
    bool uv = false;
    uint8_t pin_st = ctap2_check_pin_auth(ctx, &pin_param, client_data_hash, true, &uv, out_need_up);
    if (pin_st != CTAP2_OK) {
        return pin_st;
    }

    if (!es256_supported) {
        return CTAP2_ERR_UNSUPPORTED_ALGORITHM;
    }

    /* rp_id_hash: mảng 32 bytes kết quả băm SHA-256 của chuỗi tên miền rp.id */
    uint8_t rp_id_hash[CRYPTO_SHA256_DIGEST_SIZE];
    if (ctx->crypto->sha256((const uint8_t *)rp_id_str, rp_id_len, rp_id_hash) != APP_ERR_OK) {
        return CTAP2_ERR_OTHER;
    }

    /*
     * Kiểm tra danh sách excludeList:
     * Theo đặc tả bảo mật FIDO2, nếu khóa đã tồn tại trong excludeList, BẮT BUỘC vẫn bật
     * `*out_need_up = true` để chờ người dùng chạm nút rồi mới trả lỗi `0x19` (chống dò lén danh tính).
     */
    for (size_t i = 0U; i < exclude_cnt; ++i) {
        crypto_credential_record_t existing_rec;
        app_err_t find_err = ctx->crypto->find_credential(rp_id_hash,
                                                          exclude_list[i].id_ptr,
                                                          exclude_list[i].id_len,
                                                          0U,
                                                          NULL,
                                                          &existing_rec);
        if (find_err == APP_ERR_OK) {
            *out_need_up = true;
            return CTAP2_ERR_CREDENTIAL_EXCLUDED;
        }
    }

    /* new_record: bản ghi nhận cặp khóa ECC P-256 và Credential ID vừa sinh từ tầng mật mã */
    crypto_credential_record_t new_record;
    app_err_t gen_err = ctx->crypto->generate_credential(rp_id_hash,
                                                         user_id_ptr,
                                                         (uint8_t)user_id_len,
                                                         user_name_buf,
                                                         resident_key,
                                                         &new_record);
    if (gen_err == APP_ERR_OVERFLOW) {
        return CTAP2_ERR_KEY_STORE_FULL;
    }
    if (gen_err != APP_ERR_OK) {
        return CTAP2_ERR_OTHER;
    }

    /* sign_count: giá trị bộ đếm chữ ký mới tăng đơn điệu */
    uint32_t sign_count = 0U;
    if (ctx->crypto->next_sign_count(&sign_count) != APP_ERR_OK) {
        return CTAP2_ERR_OTHER;
    }

    /* auth_data, auth_data_len: mảng nhị phân authenticatorData chứa cờ AT | UP (0x41) và COSE_Key */
    uint8_t auth_data[CTAP2_AUTHDATA_MAX_SIZE];
    size_t auth_data_len = 0U;
    uint8_t auth_flags = (uint8_t)(CTAP2_AUTH_FLAG_AT | CTAP2_AUTH_FLAG_UP | (uv ? CTAP2_AUTH_FLAG_UV : 0U));
    if (ctap2_build_auth_data(ctx,
                              rp_id_hash,
                              auth_flags,
                              sign_count,
                              &new_record,
                              auth_data,
                              sizeof(auth_data),
                              &auth_data_len) != APP_ERR_OK) {
        return CTAP2_ERR_OTHER;
    }

    /* Đóng gói Map phản hồi MakeCredential: { 1: "none", 2: authData, 3: {} } */
    cbor_encoder_t enc;
    if ((cbor_encoder_init(&enc, &resp[1], (size_t)CTAP2_MAX_MSG_SIZE - 1U) != APP_ERR_OK) ||
        (cbor_encode_map_header(&enc, CTAP2_MC_RESP_MAP_COUNT) != APP_ERR_OK) ||
        (cbor_encode_uint(&enc, CTAP2_MC_RESP_FMT) != APP_ERR_OK) ||
        (cbor_encode_tstr(&enc, "none") != APP_ERR_OK) ||
        (cbor_encode_uint(&enc, CTAP2_MC_RESP_AUTH_DATA) != APP_ERR_OK) ||
        (cbor_encode_bstr(&enc, auth_data, auth_data_len) != APP_ERR_OK) ||
        (cbor_encode_uint(&enc, CTAP2_MC_RESP_ATT_STMT) != APP_ERR_OK) ||
        (cbor_encode_map_header(&enc, 0U) != APP_ERR_OK)) {
        return CTAP2_ERR_OTHER;
    }

    *out_need_up  = true;
    resp[0]       = CTAP2_OK;
    *out_resp_len = (uint16_t)(1U + cbor_encoder_len(&enc));
    return CTAP2_OK;
}

/*--------------------------------------------------------------------
 * HÀM XỬ LÝ GETASSERTION (0x02), GETNEXTASSERTION (0x08) & RESET (0x07)
 *--------------------------------------------------------------------*/

/**
 * @brief Ký xác thực trên một bản ghi khóa và đóng gói CBOR Map phản hồi cho GetAssertion / GetNextAssertion.
 * @param[in]  ctx                Ngữ cảnh CTAP2 (chứa hợp đồng `crypto` và `assertion_client_data_hash`).
 * @param[in]  rec                Bản ghi khóa dùng để ký phản hồi này.
 * @param[in]  auth_flags         Byte cờ authData (`UP = 0x01`, `UV = 0x04`).
 * @param[in]  include_cred_count `true` nếu cần đính kèm khóa 5 (`numberOfCredentials`).
 * @param[in]  total_creds        Tổng số khóa khớp tìm được trong phiên GetAssertion.
 * @param[out] resp               Bộ đệm xuất gói phản hồi CTAP2.
 * @param[out] out_resp_len       Chiều dài phản hồi thực tế đã ghi vào `resp`.
 * @return uint8_t `CTAP2_OK` nếu ký và đóng gói thành công.
 */
static uint8_t ctap2_build_assertion_response(const ctap2_ctx_t                *ctx,
                                              const crypto_credential_record_t *rec,
                                              uint8_t                           auth_flags,
                                              bool                              include_cred_count,
                                              uint8_t                           total_creds,
                                              uint8_t                          *resp,
                                              uint16_t                         *out_resp_len)
{
    /* sign_count: bộ đếm chữ ký 32-bit mới tăng từ phần cứng / bộ nhớ */
    uint32_t sign_count = 0U;
    if (ctx->crypto->next_sign_count(&sign_count) != APP_ERR_OK) {
        return CTAP2_ERR_OTHER;
    }

    /* auth_data, auth_data_len: 37 bytes dữ liệu xác thực (không bật cờ AT trong GetAssertion) */
    uint8_t auth_data[CTAP2_AUTHDATA_BASE_SIZE];
    size_t auth_data_len = 0U;
    if (ctap2_build_auth_data(ctx,
                              rec->rp_id_hash,
                              auth_flags,
                              sign_count,
                              NULL,
                              auth_data,
                              sizeof(auth_data),
                              &auth_data_len) != APP_ERR_OK) {
        return CTAP2_ERR_OTHER;
    }

    /* sign_payload: mảng tĩnh 69 bytes ghép nối `authData (37B) || clientDataHash (32B)` để đưa vào hàm băm */
    uint8_t sign_payload[CTAP2_AUTHDATA_BASE_SIZE + CRYPTO_SHA256_DIGEST_SIZE];
    (void)memcpy(&sign_payload[0], auth_data, CTAP2_AUTHDATA_BASE_SIZE);
    (void)memcpy(&sign_payload[CTAP2_AUTHDATA_BASE_SIZE],
                 ctx->assertion_client_data_hash,
                 CRYPTO_SHA256_DIGEST_SIZE);

    /* msg_digest: bản băm SHA-256 (32B) của dữ liệu cần ký số ECDSA P-256 */
    uint8_t msg_digest[CRYPTO_SHA256_DIGEST_SIZE];
    if (ctx->crypto->sha256(sign_payload, sizeof(sign_payload), msg_digest) != APP_ERR_OK) {
        return CTAP2_ERR_OTHER;
    }

    /* raw_sig: chữ ký thô 64 bytes (R || S); der_sig: chữ ký sau khi bọc chuẩn ASN.1 DER */
    uint8_t raw_sig[CRYPTO_P256_RAW_SIG_SIZE];
    uint8_t der_sig[CTAP2_DER_SIG_MAX_SIZE];
    size_t der_sig_len = 0U;
    if (ctx->crypto->sign_with_credential(rec, msg_digest, raw_sig) != APP_ERR_OK) {
        return CTAP2_ERR_OTHER;
    }
    if (ctap2_encode_der_sig(raw_sig, der_sig, sizeof(der_sig), &der_sig_len) != APP_ERR_OK) {
        return CTAP2_ERR_OTHER;
    }

    /* include_user: đính kèm trường user (Key 4) khi khóa là Resident Key có lưu user_id */
    bool include_user = (rec->is_resident && (rec->user_id_len > 0U));
    /* resp_pairs: tổng số cặp key-value trong Map phản hồi (cơ bản 3 cặp + user + numberOfCredentials) */
    size_t resp_pairs = 3U + (include_user ? 1U : 0U) + (include_cred_count ? 1U : 0U);

    cbor_encoder_t enc;
    if ((cbor_encoder_init(&enc, &resp[1], (size_t)CTAP2_MAX_MSG_SIZE - 1U) != APP_ERR_OK) ||
        (cbor_encode_map_header(&enc, resp_pairs) != APP_ERR_OK)) {
        return CTAP2_ERR_OTHER;
    }

    /* Key 1 (credential): Map {"id": cred_id, "type": "public-key"} ("id" 2 ký tự đứng trước "type" 4 ký tự) */
    if ((cbor_encode_uint(&enc, CTAP2_GA_RESP_CREDENTIAL) != APP_ERR_OK) ||
        (cbor_encode_map_header(&enc, 2U) != APP_ERR_OK) ||
        (cbor_encode_tstr(&enc, "id") != APP_ERR_OK) ||
        (cbor_encode_bstr(&enc, rec->cred_id, (size_t)rec->cred_id_len) != APP_ERR_OK) ||
        (cbor_encode_tstr(&enc, "type") != APP_ERR_OK) ||
        (cbor_encode_tstr(&enc, "public-key") != APP_ERR_OK)) {
        return CTAP2_ERR_OTHER;
    }

    /* Key 2 (authData): 37 bytes dữ liệu xác thực */
    if ((cbor_encode_uint(&enc, CTAP2_GA_RESP_AUTH_DATA) != APP_ERR_OK) ||
        (cbor_encode_bstr(&enc, auth_data, auth_data_len) != APP_ERR_OK)) {
        return CTAP2_ERR_OTHER;
    }

    /* Key 3 (signature): chữ ký số đã bọc ASN.1 DER */
    if ((cbor_encode_uint(&enc, CTAP2_GA_RESP_SIGNATURE) != APP_ERR_OK) ||
        (cbor_encode_bstr(&enc, der_sig, der_sig_len) != APP_ERR_OK)) {
        return CTAP2_ERR_OTHER;
    }

    /* Key 4 (user - tùy chọn cho Resident Key): {"id": user_id, ["name": user_name]} */
    if (include_user) {
        bool has_uname = (rec->user_name[0] != '\0');
        size_t user_fields = has_uname ? 2U : 1U;
        if ((cbor_encode_uint(&enc, CTAP2_GA_RESP_USER) != APP_ERR_OK) ||
            (cbor_encode_map_header(&enc, user_fields) != APP_ERR_OK) ||
            (cbor_encode_tstr(&enc, "id") != APP_ERR_OK) ||
            (cbor_encode_bstr(&enc, rec->user_id, (size_t)rec->user_id_len) != APP_ERR_OK)) {
            return CTAP2_ERR_OTHER;
        }
        if (has_uname) {
            if ((cbor_encode_tstr(&enc, "name") != APP_ERR_OK) ||
                (cbor_encode_tstr(&enc, rec->user_name) != APP_ERR_OK)) {
                return CTAP2_ERR_OTHER;
            }
        }
    }

    /* Key 5 (numberOfCredentials - chỉ trả khi có >= 2 tài khoản khớp ở lệnh GetAssertion đầu tiên) */
    if (include_cred_count) {
        if ((cbor_encode_uint(&enc, CTAP2_GA_RESP_NUM_CREDS) != APP_ERR_OK) ||
            (cbor_encode_uint(&enc, (uint64_t)total_creds) != APP_ERR_OK)) {
            return CTAP2_ERR_OTHER;
        }
    }

    resp[0]       = CTAP2_OK;
    *out_resp_len = (uint16_t)(1U + cbor_encoder_len(&enc));
    return CTAP2_OK;
}

/**
 * @brief Xử lý lệnh `authenticatorGetAssertion (0x02)` xác thực đăng nhập Passkey.
 */
static uint8_t ctap2_cmd_get_assertion(ctap2_ctx_t   *ctx,
                                       const uint8_t *cbor_buf,
                                       size_t         cbor_len,
                                       uint8_t       *resp,
                                       uint16_t      *out_resp_len,
                                       bool          *out_need_up)
{
    if (cbor_len == 0U) {
        return CTAP2_ERR_MISSING_PARAMETER;
    }

    cbor_decoder_t dec;
    size_t map_pairs = 0U;
    if ((cbor_decoder_init(&dec, cbor_buf, cbor_len) != APP_ERR_OK) ||
        (cbor_decode_map_header(&dec, &map_pairs) != APP_ERR_OK)) {
        return CTAP2_ERR_INVALID_CBOR;
    }

    /* Các biến thu thập tham số giải mã từ gói GetAssertion */
    const char *rp_id_str = NULL;
    size_t rp_id_len = 0U;
    const uint8_t *client_data_hash = NULL;
    size_t client_hash_len = 0U;

    bool has_rp_id = false;
    bool has_client_hash = false;
    bool has_allow_list = false;
    /* option_up: mặc định bằng true theo đặc tả FIDO2; bằng false khi trình duyệt Silent Probing */
    bool option_up = true;

    /* allow_list, allow_cnt: danh sách các Credential ID trình duyệt chỉ định tìm kiếm */
    ctap2_cred_desc_t allow_list[CTAP2_MAX_CRED_COUNT_IN_LIST];
    size_t allow_cnt = 0U;

    /* pin_param: pinAuth / pinProtocol (Key 6 / 7) */
    ctap2_pin_param_t pin_param;
    (void)memset(&pin_param, 0, sizeof(pin_param));

    for (size_t i = 0U; i < map_pairs; ++i) {
        uint64_t key = 0ULL;
        if (cbor_decode_uint(&dec, &key) != APP_ERR_OK) {
            return CTAP2_ERR_INVALID_CBOR;
        }

        switch (key) {
            case CTAP2_GA_REQ_RP_ID:
                if (cbor_decode_tstr(&dec, &rp_id_str, &rp_id_len) != APP_ERR_OK) {
                    return CTAP2_ERR_INVALID_CBOR;
                }
                if ((rp_id_len == 0U) || (rp_id_len > CRYPTO_RP_ID_MAX_LEN)) {
                    return CTAP2_ERR_INVALID_CBOR;
                }
                has_rp_id = true;
                break;

            case CTAP2_GA_REQ_CLIENT_DATA_HASH:
                if (cbor_decode_bstr(&dec, &client_data_hash, &client_hash_len) != APP_ERR_OK) {
                    return CTAP2_ERR_INVALID_CBOR;
                }
                if (client_hash_len != CRYPTO_SHA256_DIGEST_SIZE) {
                    return CTAP2_ERR_INVALID_CBOR;
                }
                has_client_hash = true;
                break;

            case CTAP2_GA_REQ_ALLOW_LIST: {
                uint8_t st = ctap2_parse_cred_list(&dec, allow_list, &allow_cnt);
                if (st != CTAP2_OK) {
                    return st;
                }
                has_allow_list = true;
                break;
            }

            case CTAP2_GA_REQ_OPTIONS: {
                size_t opt_pairs = 0U;
                if (cbor_decode_map_header(&dec, &opt_pairs) != APP_ERR_OK) {
                    return CTAP2_ERR_INVALID_CBOR;
                }
                for (size_t j = 0U; j < opt_pairs; ++j) {
                    const char *opt_key = NULL;
                    size_t opt_len = 0U;
                    bool opt_val = false;
                    if ((cbor_decode_tstr(&dec, &opt_key, &opt_len) != APP_ERR_OK) ||
                        (cbor_decode_bool(&dec, &opt_val) != APP_ERR_OK)) {
                        return CTAP2_ERR_INVALID_CBOR;
                    }
                    if (ctap2_tstr_equals(opt_key, opt_len, "up")) {
                        option_up = opt_val;
                    } else if (ctap2_tstr_equals(opt_key, opt_len, "uv")) {
                        if (opt_val) {
                            return CTAP2_ERR_UNSUPPORTED_OPTION;
                        }
                    } else if (ctap2_tstr_equals(opt_key, opt_len, "rk")) {
                        return CTAP2_ERR_INVALID_OPTION;
                    } else {
                        if (opt_val) {
                            return CTAP2_ERR_UNSUPPORTED_OPTION;
                        }
                    }
                }
                break;
            }

            case CTAP2_GA_REQ_PIN_AUTH:
            case CTAP2_GA_REQ_PIN_PROTOCOL:
                if (ctap2_parse_pin_param(&dec, (key == CTAP2_GA_REQ_PIN_AUTH), &pin_param) != CTAP2_OK) {
                    return CTAP2_ERR_INVALID_CBOR;
                }
                break;

            default:
                if (cbor_skip_value(&dec) != APP_ERR_OK) {
                    return CTAP2_ERR_INVALID_CBOR;
                }
                break;
        }
    }

    if ((!has_rp_id) || (!has_client_hash)) {
        return CTAP2_ERR_MISSING_PARAMETER;
    }

    /* Cổng UV: GetAssertion không bắt buộc pinAuth (thiếu thì chỉ tắt cờ UV, CTAP 2.0 §5.2 bước 5) */
    bool uv = false;
    uint8_t pin_st = ctap2_check_pin_auth(ctx, &pin_param, client_data_hash, false, &uv, out_need_up);
    if (pin_st != CTAP2_OK) {
        return pin_st;
    }

    /* rp_id_hash: giá trị băm SHA-256(rpId) để tìm kiếm khóa tương ứng với tên miền */
    uint8_t rp_id_hash[CRYPTO_SHA256_DIGEST_SIZE];
    if (ctx->crypto->sha256((const uint8_t *)rp_id_str, rp_id_len, rp_id_hash) != APP_ERR_OK) {
        return CTAP2_ERR_OTHER;
    }

    /* matched_cnt: số lượng bản ghi khóa khớp đã nạp vào bộ đệm ctx->assertion_cache */
    uint8_t matched_cnt = 0U;

    if (has_allow_list) {
        for (size_t i = 0U; i < allow_cnt; ++i) {
            if (matched_cnt >= CTAP2_MAX_ASSERTION_CACHE) {
                break;
            }
            if (ctx->crypto->find_credential(rp_id_hash,
                                             allow_list[i].id_ptr,
                                             allow_list[i].id_len,
                                             0U,
                                             NULL,
                                             &ctx->assertion_cache[matched_cnt]) == APP_ERR_OK) {
                matched_cnt += 1U;
            }
        }
    } else {
        /* Không có allowList: quét toàn bộ Resident Keys lưu trên thiết bị cho rp_id_hash */
        uint16_t cursor = 0U;
        while (matched_cnt < CTAP2_MAX_ASSERTION_CACHE) {
            uint16_t next_cursor = 0U;
            app_err_t ferr = ctx->crypto->find_credential(rp_id_hash,
                                                          NULL,
                                                          0U,
                                                          cursor,
                                                          &next_cursor,
                                                          &ctx->assertion_cache[matched_cnt]);
            if (ferr != APP_ERR_OK) {
                break;
            }
            matched_cnt += 1U;
            if (next_cursor <= cursor) {
                break;
            }
            cursor = next_cursor;
        }
    }

    /* Không tìm thấy khóa nào: trả ngay mã 0x2E với out_need_up = false (không bắt chờ bấm nút) */
    if (matched_cnt == 0U) {
        *out_need_up = false;
        return CTAP2_ERR_NO_CREDENTIALS;
    }

    /* Lưu ngữ cảnh phiên đăng nhập để phục vụ lệnh GetNextAssertion nếu matched_cnt > 1 */
    (void)memcpy(ctx->assertion_client_data_hash, client_data_hash, CRYPTO_SHA256_DIGEST_SIZE);
    ctx->assertion_total    = matched_cnt;
    ctx->assertion_next_idx = 1U;
    ctx->assertion_flags    = (uint8_t)((option_up ? CTAP2_AUTH_FLAG_UP : 0U) | (uv ? CTAP2_AUTH_FLAG_UV : 0U));

    /* Nếu trình duyệt gửi Silent Probing (options.up == false) thì trả kết quả ngay không cần bấm nút */
    *out_need_up = option_up;

    return ctap2_build_assertion_response(ctx,
                                          &ctx->assertion_cache[0],
                                          ctx->assertion_flags,
                                          (matched_cnt > 1U),
                                          matched_cnt,
                                          resp,
                                          out_resp_len);
}

/**
 * @brief Xử lý lệnh `authenticatorGetNextAssertion (0x08)` trả về tài khoản khớp kế tiếp từ cache.
 */
static uint8_t ctap2_cmd_get_next_assertion(ctap2_ctx_t *ctx,
                                            uint16_t     req_len,
                                            uint8_t     *resp,
                                            uint16_t    *out_resp_len)
{
    if (req_len != 1U) {
        return CTAP2_ERR_INVALID_CBOR;
    }

    /* Nếu không có phiên đa tài khoản đang mở hoặc đã duyệt hết danh sách cache thì trả 0x2E */
    if ((ctx->assertion_total <= 1U) || (ctx->assertion_next_idx >= ctx->assertion_total)) {
        ctx->assertion_total    = 0U;
        ctx->assertion_next_idx = 0U;
        return CTAP2_ERR_NO_CREDENTIALS;
    }

    /* idx: chỉ số của bản ghi khóa tiếp theo sẽ được ký và trả về */
    uint8_t idx = ctx->assertion_next_idx;
    ctx->assertion_next_idx = (uint8_t)(idx + 1U);

    return ctap2_build_assertion_response(ctx,
                                          &ctx->assertion_cache[idx],
                                          ctx->assertion_flags,
                                          false,
                                          0U,
                                          resp,
                                          out_resp_len);
}

/**
 * @brief Xử lý lệnh `authenticatorReset (0x07)` xóa toàn bộ khóa người dùng sau khi xác nhận UP.
 */
static uint8_t ctap2_cmd_reset(ctap2_ctx_t *ctx,
                               uint16_t     req_len,
                               uint8_t     *resp,
                               uint16_t    *out_resp_len,
                               bool        *out_need_up)
{
    if (req_len != 1U) {
        return CTAP2_ERR_INVALID_CBOR;
    }

    if (ctx->crypto->reset_all_credentials() != APP_ERR_OK) {
        return CTAP2_ERR_OTHER;
    }

    /* Xóa PIN về trạng thái xuất xưởng; NOT_READY = tầng crypto chưa có Flash PIN thì coi như không có gì để xóa */
    app_err_t pin_err = ctx->crypto->pin_set_state(false, CRYPTO_PIN_MAX_RETRIES, NULL);
    if ((pin_err != APP_ERR_OK) && (pin_err != APP_ERR_NOT_READY)) {
        return CTAP2_ERR_OTHER;
    }
    ctx->pin_fail_count = 0U;
    (void)ctap2_pin_regen_keys(ctx);

    *out_need_up  = true;
    resp[0]       = CTAP2_OK;
    *out_resp_len = 1U;
    return CTAP2_OK;
}

/*--------------------------------------------------------------------
 * CÀI ĐẶT GIAO DIỆN HÀM CÔNG KHAI (PUBLIC API)
 *--------------------------------------------------------------------*/

app_err_t ctap2_init(ctap2_ctx_t       *ctx,
                     const crypto_if_t *crypto,
                     const uint8_t      aaguid[CTAP2_AAGUID_SIZE])
{
    /*
     * Xác nhận hợp đồng crypto_if_t MỘT LẦN tại đây: đủ 13 hàm mà tầng CTAP2 dùng thì mọi chỗ gọi
     * phía sau không cần kiểm tra NULL nữa (MISRA-C Dir 4.1 - ngăn lỗi null dereference lúc chạy).
     */
    if ((ctx == NULL) || (crypto == NULL) ||
        (crypto->sha256 == NULL) || (crypto->hmac_sha256 == NULL) || (crypto->random_bytes == NULL) ||
        (crypto->next_sign_count == NULL) || (crypto->generate_credential == NULL) ||
        (crypto->find_credential == NULL) || (crypto->sign_with_credential == NULL) ||
        (crypto->reset_all_credentials == NULL) || (crypto->ecdh_keygen == NULL) ||
        (crypto->ecdh_shared_secret == NULL) || (crypto->aes256_cbc_crypt == NULL) ||
        (crypto->pin_get_state == NULL) || (crypto->pin_set_state == NULL)) {
        return APP_ERR_INVALID_PARAM;
    }

    /* Xóa sạch toàn bộ vùng nhớ ngữ cảnh và bộ đệm GetNextAssertion về trạng thái 0 */
    (void)memset(ctx, 0, sizeof(*ctx));
    ctx->crypto = crypto;

    if (aaguid != NULL) {
        (void)memcpy(ctx->aaguid, aaguid, CTAP2_AAGUID_SIZE);
    }

    /* Sinh keyAgreement + pinToken cho phiên cấp nguồn; lỗi (crypto chưa hỗ trợ ECDH) thì thử lại khi gọi 0x06 */
    (void)ctap2_pin_regen_keys(ctx);

    ctx->initialized = true;
    return APP_ERR_OK;
}

app_err_t ctap2_encode_der_sig(const uint8_t raw_sig[CRYPTO_P256_RAW_SIG_SIZE],
                               uint8_t      *out_der,
                               size_t        out_capacity,
                               size_t       *out_der_len)
{
    if ((raw_sig == NULL) || (out_der == NULL) || (out_der_len == NULL)) {
        return APP_ERR_INVALID_PARAM;
    }

    /* r_off, r_trim_len, r_pad: thông số cắt gọt cho thành phần R (32 bytes đầu của raw_sig) */
    size_t r_off = 0U;
    size_t r_trim_len = 0U;
    bool   r_pad = false;
    ctap2_prepare_der_integer(&raw_sig[0], &r_off, &r_trim_len, &r_pad);

    /* s_off, s_trim_len, s_pad: thông số cắt gọt cho thành phần S (32 bytes sau của raw_sig) */
    size_t s_off = 0U;
    size_t s_trim_len = 0U;
    bool   s_pad = false;
    ctap2_prepare_der_integer(&raw_sig[CTAP2_P256_COORD_SIZE], &s_off, &s_trim_len, &s_pad);

    /* r_int_len, s_int_len: độ dài phần thân của từng thẻ INTEGER (gồm cả byte đệm 0x00 nếu có) */
    size_t r_int_len = r_trim_len + (r_pad ? 1U : 0U);
    size_t s_int_len = s_trim_len + (s_pad ? 1U : 0U);

    /* seq_body_len: tổng chiều dài bên trong SEQUENCE = (2 + lenR) + (2 + lenS) */
    size_t seq_body_len = 2U + r_int_len + 2U + s_int_len;
    /* total_der_len: tổng kích thước gói DER hoàn chỉnh = 2 bytes header SEQUENCE + seq_body_len */
    size_t total_der_len = 2U + seq_body_len;

    if (out_capacity < total_der_len) {
        return APP_ERR_OVERFLOW;
    }

    /* pos: con trỏ chỉ số ghi tuần tự vào mảng out_der */
    size_t pos = 0U;
    out_der[pos] = CTAP2_DER_TAG_SEQUENCE;
    pos += 1U;
    out_der[pos] = (uint8_t)seq_body_len;
    pos += 1U;

    /* Ghi khối INTEGER thứ nhất: tọa độ R */
    out_der[pos] = CTAP2_DER_TAG_INTEGER;
    pos += 1U;
    out_der[pos] = (uint8_t)r_int_len;
    pos += 1U;
    if (r_pad) {
        out_der[pos] = 0x00U;
        pos += 1U;
    }
    (void)memcpy(&out_der[pos], &raw_sig[r_off], r_trim_len);
    pos += r_trim_len;

    /* Ghi khối INTEGER thứ hai: giá trị S */
    out_der[pos] = CTAP2_DER_TAG_INTEGER;
    pos += 1U;
    out_der[pos] = (uint8_t)s_int_len;
    pos += 1U;
    if (s_pad) {
        out_der[pos] = 0x00U;
        pos += 1U;
    }
    (void)memcpy(&out_der[pos], &raw_sig[CTAP2_P256_COORD_SIZE + s_off], s_trim_len);
    pos += s_trim_len;

    *out_der_len = pos;
    return APP_ERR_OK;
}

app_err_t ctap2_handle_cbor(ctap2_ctx_t   *ctx,
                            const uint8_t *req,
                            uint16_t       req_len,
                            uint8_t       *resp,
                            uint16_t      *out_resp_len,
                            bool          *out_need_up)
{
    if ((ctx == NULL) || (!ctx->initialized) || (ctx->crypto == NULL) ||
        (req == NULL) || (resp == NULL) || (out_resp_len == NULL) || (out_need_up == NULL)) {
        return APP_ERR_INVALID_PARAM;
    }

    /* Mặc định phản hồi 1 byte mã lỗi và không yêu cầu chờ nhấn nút nếu lệnh thất bại sớm */
    *out_need_up  = false;
    *out_resp_len = 1U;

    if (req_len == 0U) {
        resp[0] = CTAP2_ERR_INVALID_COMMAND;
        return APP_ERR_OK;
    }

    /* cmd_byte: mã lệnh CTAP2 nằm tại byte đầu tiên của gói yêu cầu */
    uint8_t cmd_byte = req[0];
    /* status: mã kết quả thực thi CTAP2 sẽ ghi vào resp[0] */
    uint8_t status = CTAP2_ERR_INVALID_COMMAND;

    /* Theo đặc tả CTAP2, mọi lệnh mới ngoài GetNextAssertion đều xóa phiên cache assertion cũ */
    if (cmd_byte != CTAP2_CMD_GET_NEXT_ASSERTION) {
        ctx->assertion_total    = 0U;
        ctx->assertion_next_idx = 0U;
    }

    switch (cmd_byte) {
        case CTAP2_CMD_MAKE_CREDENTIAL:
            status = ctap2_cmd_make_credential(ctx,
                                               &req[1],
                                               (size_t)req_len - 1U,
                                               resp,
                                               out_resp_len,
                                               out_need_up);
            break;

        case CTAP2_CMD_GET_ASSERTION:
            status = ctap2_cmd_get_assertion(ctx,
                                             &req[1],
                                             (size_t)req_len - 1U,
                                             resp,
                                             out_resp_len,
                                             out_need_up);
            break;

        case CTAP2_CMD_GET_INFO:
            status = ctap2_cmd_get_info(ctx, req_len, resp, out_resp_len);
            break;

        case CTAP2_CMD_CLIENT_PIN:
            status = ctap2_cmd_client_pin(ctx, &req[1], (size_t)req_len - 1U, resp, out_resp_len);
            break;

        case CTAP2_CMD_RESET:
            status = ctap2_cmd_reset(ctx, req_len, resp, out_resp_len, out_need_up);
            break;

        case CTAP2_CMD_GET_NEXT_ASSERTION:
            status = ctap2_cmd_get_next_assertion(ctx, req_len, resp, out_resp_len);
            break;

        default:
            status = CTAP2_ERR_INVALID_COMMAND;
            break;
    }

    if (status != CTAP2_OK) {
        resp[0] = status;
        *out_resp_len = 1U;
    }

    return APP_ERR_OK;
}
