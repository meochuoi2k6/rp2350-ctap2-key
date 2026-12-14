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
 * HẰNG SỐ ĐỊNH DẠNG NHỊ PHÂN ASN.1 DER & GETINFO
 *--------------------------------------------------------------------*/

/** @brief Kích thước một thành phần chữ ký R hoặc S của đường cong P-256 (32 bytes) */
#define CTAP2_P256_COORD_SIZE           (32U)
/** @brief Nhãn ASN.1 DER cho cấu trúc SEQUENCE (0x30) */
#define CTAP2_DER_TAG_SEQUENCE          (0x30U)
/** @brief Nhãn ASN.1 DER cho kiểu số nguyên có dấu INTEGER (0x02) */
#define CTAP2_DER_TAG_INTEGER           (0x02U)
/** @brief Mặt nạ kiểm tra bit dấu cao nhất (MSB = bit 7) của một byte */
#define CTAP2_MSB_SIGN_MASK             (0x80U)

/** @brief Khóa Map số 1 của GetInfo: danh sách phiên bản giao thức (versions) */
#define CTAP2_INFO_KEY_VERSIONS         (1ULL)
/** @brief Khóa Map số 3 của GetInfo: mã định danh phần cứng 16B (aaguid) */
#define CTAP2_INFO_KEY_AAGUID           (3ULL)
/** @brief Khóa Map số 4 của GetInfo: bảng cờ năng lực thiết bị (options) */
#define CTAP2_INFO_KEY_OPTIONS          (4ULL)
/** @brief Khóa Map số 5 của GetInfo: kích thước bản tin tối đa (maxMsgSize) */
#define CTAP2_INFO_KEY_MAX_MSG_SIZE     (5ULL)
/** @brief Khóa Map số 7 của GetInfo: số khóa tối đa trong danh sách (maxCredentialCountInList) */
#define CTAP2_INFO_KEY_MAX_CRED_COUNT   (7ULL)
/** @brief Khóa Map số 8 của GetInfo: độ dài Credential ID tối đa (maxCredentialIdLength) */
#define CTAP2_INFO_KEY_MAX_CRED_ID_LEN  (8ULL)
/** @brief Tổng số cặp key-value trả về trong Map của lệnh authenticatorGetInfo */
#define CTAP2_INFO_MAP_PAIR_COUNT       (6U)
/** @brief Tổng số tùy chọn trả về trong Map con `options` của GetInfo ("rk", "up", "plat") */
#define CTAP2_INFO_OPTIONS_COUNT        (3U)

/*--------------------------------------------------------------------
 * HÀM NỘI BỘ BỌC CHỮ KÝ ASN.1 DER (STATIC HELPERS)
 *--------------------------------------------------------------------*/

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

/*--------------------------------------------------------------------
 * HÀM XỬ LÝ LỆNH AUTHENTICATOR GETINFO (0x04)
 *--------------------------------------------------------------------*/

/**
 * @brief Xử lý lệnh `authenticatorGetInfo (0x04)` trả về năng lực của khóa FIDO2.
 * @param[in]  ctx          Con trỏ hằng tới ngữ cảnh CTAP2 (dùng để đọc `ctx->aaguid`).
 * @param[in]  req_len      Độ dài gói yêu cầu (lệnh GetInfo chuẩn chỉ gồm đúng 1 byte mã lệnh).
 * @param[out] resp         Bộ đệm xuất phản hồi (`resp[0]` là status, `resp[1..]` là CBOR Map).
 * @param[out] out_resp_len Tổng số byte phản hồi đã ghi vào `resp`.
 * @return uint8_t Mã trạng thái CTAP2 (`CTAP2_OK` hoặc mã lỗi tương ứng).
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

    /* Ghi Map gồm 6 khóa sắp xếp tăng dần đúng chuẩn Canonical CBOR: 1 -> 3 -> 4 -> 5 -> 7 -> 8 */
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
     * Key 4 (options): Map 3 tùy chọn xếp theo thứ tự Canonical CBOR (chuỗi ngắn trước, rồi từ điển):
     * "rk" (2 ký tự) -> "up" (2 ký tự) -> "plat" (4 ký tự).
     */
    if ((cbor_encode_uint(&enc, CTAP2_INFO_KEY_OPTIONS) != APP_ERR_OK) ||
        (cbor_encode_map_header(&enc, CTAP2_INFO_OPTIONS_COUNT) != APP_ERR_OK) ||
        (cbor_encode_tstr(&enc, "rk") != APP_ERR_OK) ||
        (cbor_encode_bool(&enc, true) != APP_ERR_OK) ||
        (cbor_encode_tstr(&enc, "up") != APP_ERR_OK) ||
        (cbor_encode_bool(&enc, true) != APP_ERR_OK) ||
        (cbor_encode_tstr(&enc, "plat") != APP_ERR_OK) ||
        (cbor_encode_bool(&enc, false) != APP_ERR_OK)) {
        return CTAP2_ERR_OTHER;
    }

    /* Key 5 (maxMsgSize): 1200 bytes */
    if ((cbor_encode_uint(&enc, CTAP2_INFO_KEY_MAX_MSG_SIZE) != APP_ERR_OK) ||
        (cbor_encode_uint(&enc, (uint64_t)CTAP2_MAX_MSG_SIZE) != APP_ERR_OK)) {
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
 * CÀI ĐẶT GIAO DIỆN HÀM CÔNG KHAI (PUBLIC API)
 *--------------------------------------------------------------------*/

app_err_t ctap2_init(ctap2_ctx_t       *ctx,
                     const crypto_if_t *crypto,
                     const uint8_t      aaguid[CTAP2_AAGUID_SIZE])
{
    if ((ctx == NULL) || (crypto == NULL)) {
        return APP_ERR_INVALID_PARAM;
    }

    /* Xóa sạch toàn bộ vùng nhớ ngữ cảnh và bộ đệm GetNextAssertion về trạng thái 0 */
    (void)memset(ctx, 0, sizeof(*ctx));
    ctx->crypto = crypto;

    if (aaguid != NULL) {
        (void)memcpy(ctx->aaguid, aaguid, CTAP2_AAGUID_SIZE);
    }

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

    switch (cmd_byte) {
        case CTAP2_CMD_GET_INFO:
            status = ctap2_cmd_get_info(ctx, req_len, resp, out_resp_len);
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
