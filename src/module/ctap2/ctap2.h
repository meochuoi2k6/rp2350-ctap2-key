/**
 * @file ctap2.h
 * @brief Giao diện lõi giao thức xác thực FIDO2 / CTAP2 (chuẩn FIDO CTAP v2.1).
 *
 * @details
 * File này thuộc tầng Nghiệp vụ (`src/module/ctap2/`) trong Kiến trúc 5 Tầng:
 * - Tuân thủ nghiêm ngặt chuẩn công nghiệp `MISRA-C:2012` (không cấp phát động `malloc`/`free`,
 *   không mảng độ dài biến động VLA, không gọi đệ quy).
 * - Cô lập phần cứng 100%: chỉ phụ thuộc `app_error.h`, `crypto_if.h` và `cbor_codec.h`;
 *   tuyệt đối không `#include` các thư viện `pico-sdk`, `TinyUSB` hay `mbedTLS`.
 */

#ifndef CTAP2_H
#define CTAP2_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "app_error.h"
#include "crypto_if.h"

#ifdef __cplusplus
extern "C" {
#endif

/*--------------------------------------------------------------------
 * MÃ LỆNH GIAO THỨC CTAP2 (FIDO CTAP v2.1 Mục 6)
 *--------------------------------------------------------------------*/

/** @brief Lệnh đăng ký cặp khóa Passkey mới (authenticatorMakeCredential) */
#define CTAP2_CMD_MAKE_CREDENTIAL       (0x01U)
/** @brief Lệnh xác thực đăng nhập bằng khóa đã có (authenticatorGetAssertion) */
#define CTAP2_CMD_GET_ASSERTION         (0x02U)
/** @brief Lệnh truy vấn thông tin & năng lực của khóa (authenticatorGetInfo) */
#define CTAP2_CMD_GET_INFO              (0x04U)
/** @brief Lệnh quản lý mã PIN & cấp pinToken (authenticatorClientPIN, pinProtocol = 1) */
#define CTAP2_CMD_CLIENT_PIN            (0x06U)
/** @brief Lệnh khôi phục cài đặt gốc, xóa toàn bộ khóa người dùng (authenticatorReset) */
#define CTAP2_CMD_RESET                 (0x07U)
/** @brief Lệnh lấy tiếp tài khoản khớp kế tiếp khi có nhiều Passkey (authenticatorGetNextAssertion) */
#define CTAP2_CMD_GET_NEXT_ASSERTION    (0x08U)

/*--------------------------------------------------------------------
 * MÃ TRẠNG THÁI & MÃ LỖI PHẢN HỒI CTAP2 (FIDO CTAP v2.1 Mục 8.2)
 *--------------------------------------------------------------------*/

/** @brief Thực thi lệnh thành công (byte đầu tiên của gói phản hồi = 0x00) */
#define CTAP2_OK                        (0x00U)
/** @brief Mã lệnh không tồn tại hoặc khóa không hỗ trợ lệnh này */
#define CTAP2_ERR_INVALID_COMMAND       (0x01U)
/** @brief Giá trị tham số không hợp lệ (ví dụ pinProtocol khác 1) */
#define CTAP2_ERR_INVALID_PARAMETER     (0x02U)
/** @brief Dữ liệu CBOR đầu vào bị hỏng, cụt byte hoặc sai chuẩn Canonical */
#define CTAP2_ERR_INVALID_CBOR          (0x12U)
/** @brief Thiếu tham số bắt buộc trong CBOR Map của lệnh */
#define CTAP2_ERR_MISSING_PARAMETER     (0x14U)
/** @brief Tài khoản đã tồn tại trong danh sách loại trừ excludeList (trả về sau khi chờ UP) */
#define CTAP2_ERR_CREDENTIAL_EXCLUDED   (0x19U)
/** @brief Thuật toán chữ ký trình duyệt yêu cầu không được hỗ trợ (chỉ hỗ trợ ES256 / -7) */
#define CTAP2_ERR_UNSUPPORTED_ALGORITHM (0x26U)
/** @brief Thao tác bị từ chối theo chính sách bảo mật */
#define CTAP2_ERR_OPERATION_DENIED      (0x27U)
/** @brief Bộ nhớ lưu trữ Resident Key đã đầy (hết 14 slot phần cứng / sector Flash) */
#define CTAP2_ERR_KEY_STORE_FULL        (0x28U)
/** @brief Tùy chọn trình duyệt yêu cầu không được hỗ trợ (ví dụ yêu cầu xác thực PIN/UV = true) */
#define CTAP2_ERR_UNSUPPORTED_OPTION    (0x2BU)
/** @brief Giá trị tùy chọn không hợp lệ đối với lệnh hiện tại */
#define CTAP2_ERR_INVALID_OPTION        (0x2CU)
/** @brief Giao dịch bị hủy giữa chừng bởi lệnh CTAPHID_CANCEL khi đang chờ bấm nút */
#define CTAP2_ERR_KEEPALIVE_CANCEL      (0x2DU)
/** @brief Không tìm thấy khóa nào khớp với allowList hoặc tên miền rp.id */
#define CTAP2_ERR_NO_CREDENTIALS        (0x2EU)
/** @brief Mã PIN sai (đối chiếu pinHash thất bại) */
#define CTAP2_ERR_PIN_INVALID           (0x31U)
/** @brief Hết 8 lần thử PIN, thiết bị khóa PIN vĩnh viễn tới khi Reset */
#define CTAP2_ERR_PIN_BLOCKED           (0x32U)
/** @brief pinAuth (HMAC 16B) không khớp */
#define CTAP2_ERR_PIN_AUTH_INVALID      (0x33U)
/** @brief Sai PIN 3 lần liên tiếp trong 1 phiên cấp nguồn, cần rút cắm lại khóa */
#define CTAP2_ERR_PIN_AUTH_BLOCKED      (0x34U)
/** @brief Thiết bị chưa đặt PIN */
#define CTAP2_ERR_PIN_NOT_SET           (0x35U)
/** @brief Đã đặt PIN nhưng yêu cầu thiếu pinAuth */
#define CTAP2_ERR_PIN_REQUIRED          (0x36U)
/** @brief PIN mới vi phạm chính sách độ dài (4..63 bytes) */
#define CTAP2_ERR_PIN_POLICY_VIOLATION  (0x37U)
/** @brief Lỗi nội bộ khác (ví dụ lỗi giao tiếp phần cứng mật mã) */
#define CTAP2_ERR_OTHER                 (0x7FU)

/*--------------------------------------------------------------------
 * HẰNG SỐ GIỚI HẠN BỘ ĐỆM, CỜ AUTHENTICATOR DATA & CHỮ KÝ DER
 *--------------------------------------------------------------------*/

/** @brief Độ dài mã định danh mẫu khóa phần cứng AAGUID: 16 bytes cố định */
#define CTAP2_AAGUID_SIZE               (16U)
/** @brief Kích thước bản tin CBOR tối đa mà khóa hỗ trợ (quảng bá trong GetInfo) */
#define CTAP2_MAX_MSG_SIZE              (1200U)
/** @brief Số lượng Credential tối đa chấp nhận trong một danh sách allowList / excludeList */
#define CTAP2_MAX_CRED_COUNT_IN_LIST    (8U)
/** @brief Độ dài tối đa của một Credential ID (bytes) */
#define CTAP2_MAX_CRED_ID_LEN           (64U)
/** @brief Sức chứa bộ đệm tạm lưu các tài khoản khớp cho lệnh GetNextAssertion */
#define CTAP2_MAX_ASSERTION_CACHE       (8U)
/** @brief Kích thước tối đa của chữ ký ECDSA P-256 sau khi bọc chuẩn ASN.1 DER (bytes) */
#define CTAP2_DER_SIG_MAX_SIZE          (72U)

/** @brief Kích thước pinToken và pinAuth (LEFT 16 bytes của HMAC-SHA256) theo pinProtocol 1 */
#define CTAP2_PIN_TOKEN_SIZE            (16U)
/** @brief Số lần sai PIN liên tiếp tối đa trong một phiên cấp nguồn */
#define CTAP2_PIN_MAX_CONSEC_FAILS      (3U)

/** @brief Bit 0 trong byte flags của authenticatorData: Người dùng hiện diện (User Present - UP) */
#define CTAP2_AUTH_FLAG_UP              (0x01U)
/** @brief Bit 2 trong byte flags của authenticatorData: Đã xác minh người dùng (User Verified - UV) */
#define CTAP2_AUTH_FLAG_UV              (0x04U)
/** @brief Bit 6 trong byte flags của authenticatorData: Có đính kèm dữ liệu khóa mới (Attested Data - AT) */
#define CTAP2_AUTH_FLAG_AT              (0x40U)

/*--------------------------------------------------------------------
 * CẤU TRÚC NGỮ CẢNH TRẠNG THÁI CTAP2 (CẤP PHÁT TĨNH 100%)
 *--------------------------------------------------------------------*/

/**
 * @brief Ngữ cảnh lưu trữ trạng thái làm việc của tầng CTAP2 và bộ đệm phiên đăng nhập đa tài khoản.
 */
typedef struct {
    const crypto_if_t          *crypto;
    /**< Con trỏ hằng trỏ tới bảng hợp đồng dịch vụ mật mã & lưu trữ khóa (`WP-01`) */

    uint8_t                     aaguid[CTAP2_AAGUID_SIZE];
    /**< Mảng 16 bytes lưu mã định danh dòng thiết bị (AAGUID) trả về trong GetInfo & MakeCredential */

    crypto_credential_record_t  assertion_cache[CTAP2_MAX_ASSERTION_CACHE];
    /**< Mảng tĩnh lưu tạm danh sách các bản ghi Passkey khớp với rp.id trong phiên GetAssertion */

    uint8_t                     assertion_client_data_hash[CRYPTO_SHA256_DIGEST_SIZE];
    /**< Bản sao `clientDataHash` (32B) của lệnh GetAssertion gốc để ký tiếp trong GetNextAssertion */

    uint8_t                     assertion_total;
    /**< Tổng số bản ghi Passkey tìm thấy đang lưu trong `assertion_cache` (`0..8`) */

    uint8_t                     assertion_next_idx;
    /**< Chỉ số phần tử tiếp theo trong `assertion_cache` sẽ được trả về khi gọi GetNextAssertion */

    uint8_t                     assertion_flags;
    /**< Cờ authData (`UP`/`UV`) của phiên GetAssertion gốc, dùng lại cho GetNextAssertion */

    uint8_t                     ecdh_priv[CRYPTO_P256_PRIVKEY_SIZE];
    /**< Khóa bí mật ECDH tạm (keyAgreement) của phiên cấp nguồn, xoay vòng khi Reset / sai PIN */

    uint8_t                     ecdh_pub_xy[CRYPTO_P256_PUBKEY_SIZE];
    /**< Khóa công khai ECDH tạm trả về trong getKeyAgreement */

    uint8_t                     pin_token[CTAP2_PIN_TOKEN_SIZE];
    /**< pinToken ngẫu nhiên sinh mỗi lần khởi động; Host dùng nó tính pinAuth = HMAC(pinToken, clientDataHash) */

    uint8_t                     pin_fail_count;
    /**< Số lần sai PIN liên tiếp trong phiên (`0..3`), chỉ nằm trên RAM nên rút cắm là xóa */

    bool                        pin_keys_ready;
    /**< `true` khi đã sinh được cặp khóa ECDH + pinToken (tầng crypto đã hỗ trợ ECDH) */

    bool                        initialized;
    /**< Cờ đánh dấu ngữ cảnh `ctap2_ctx_t` đã được khởi tạo hợp lệ hay chưa */
} ctap2_ctx_t;

/*--------------------------------------------------------------------
 * GIAO DIỆN HÀM CÔNG KHAI (PUBLIC CTAP2 API)
 *--------------------------------------------------------------------*/

/**
 * @brief Khởi tạo ngữ cảnh máy trạng thái CTAP2 và gắn kết hợp đồng mật mã.
 * @param[out] ctx    Con trỏ tới biến ngữ cảnh `ctap2_ctx_t` cần khởi tạo.
 * @param[in]  crypto Con trỏ tới bảng giao diện mật mã `crypto_if_t` (không được NULL).
 * @param[in]  aaguid Mảng 16 bytes chứa mã AAGUID của khóa (nếu truyền NULL sẽ mặc định điền 0x00).
 * @return app_err_t `APP_ERR_OK` nếu thành công, `APP_ERR_INVALID_PARAM` nếu `ctx` hoặc `crypto` bằng NULL.
 */
app_err_t ctap2_init(ctap2_ctx_t       *ctx,
                     const crypto_if_t *crypto,
                     const uint8_t      aaguid[CTAP2_AAGUID_SIZE]);

/**
 * @brief Chuyển đổi chữ ký ECDSA P-256 dạng thô 64 bytes (`R || S`) sang khung chuẩn `ASN.1 DER`.
 * @param[in]  raw_sig      Mảng 64 bytes chữ ký thô (`32B tọa độ R` nối tiếp `32B giá trị S`).
 * @param[out] out_der      Bộ đệm đích nhận chuỗi byte chữ ký chuẩn ASN.1 DER.
 * @param[in]  out_capacity Sức chứa tối đa của `out_der` (cần tối thiểu `CTAP2_DER_SIG_MAX_SIZE = 72B`).
 * @param[out] out_der_len  Con trỏ nhận chiều dài thực tế của chữ ký DER sau khi đóng gói (`8..72` bytes).
 * @return app_err_t `APP_ERR_OK` nếu đóng gói thành công, mã lỗi tương ứng nếu tham số NULL hoặc tràn bộ đệm.
 */
app_err_t ctap2_encode_der_sig(const uint8_t raw_sig[CRYPTO_P256_RAW_SIG_SIZE],
                               uint8_t      *out_der,
                               size_t        out_capacity,
                               size_t       *out_der_len);

/**
 * @brief Điểm vào chính xử lý gói tin yêu cầu CTAP2 CBOR và sinh gói phản hồi cho tầng CTAPHID.
 * @note Chữ ký hàm tương thích trực tiếp với callback `ctaphid_cbor_handler_fn` của gói `WP-02`.
 *       Bộ đệm `resp` do caller truyền vào BẮT BUỘC có kích thước tối thiểu `CTAP2_MAX_MSG_SIZE` (1200 bytes).
 * @param[in,out] ctx          Con trỏ tới ngữ cảnh CTAP2 đã khởi tạo.
 * @param[in]     req          Mảng byte yêu cầu nhận từ Host (`req[0]` là mã lệnh, `req[1..]` là tham số CBOR).
 * @param[in]     req_len      Tổng số byte của mảng yêu cầu `req`.
 * @param[out]    resp         Bộ đệm xuất kết quả phản hồi (`resp[0]` là mã trạng thái CTAP2, `resp[1..]` là CBOR).
 * @param[out]    out_resp_len Con trỏ nhận tổng số byte phản hồi thực tế đã ghi vào `resp`.
 * @param[out]    out_need_up  Con trỏ nhận cờ yêu cầu xác nhận nút nhấn (`true` nếu phải chờ bấm BOOTSEL mới gửi `resp`).
 * @return app_err_t `APP_ERR_OK` nếu đã ghi mã trạng thái CTAP2 hợp lệ vào `resp`, `APP_ERR_INVALID_PARAM` nếu con trỏ NULL.
 */
app_err_t ctap2_handle_cbor(ctap2_ctx_t   *ctx,
                            const uint8_t *req,
                            uint16_t       req_len,
                            uint8_t       *resp,
                            uint16_t      *out_resp_len,
                            bool          *out_need_up);

#ifdef __cplusplus
}
#endif

#endif /* CTAP2_H */
