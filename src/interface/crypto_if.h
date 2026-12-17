/**
 * @file crypto_if.h
 * @brief Hợp đồng trừu tượng tầng Mật mã & Lưu trữ Khóa FIDO2/CTAP2 (Crypto & Credential Store Interface).
 *
 * @details
 * Tại sao phải có hợp đồng `crypto_if_t`?
 * - Theo kiến trúc 5 tầng, lõi giao thức `CTAP2` (`src/module/ctap2/`) không được biết khóa bí mật
 *   đang được xử lý bằng phần mềm (`RP2350` HW TRNG/SHA-256 + `mbedTLS` + Flash ở Phase 1) hay
 *   bằng chip bảo mật phần cứng (`ATECC608B` qua I2C `0x60` ở Phase 2).
 * - Nhờ `crypto_if_t`, hai giai đoạn dùng chung 100% logic `CTAP2` và người làm module `CTAP2` có thể
 *   tự chạy Mock Unit Test bằng `gcc` trên PC mà không cần phần cứng thật.
 *
 * Nguyên lý mật mã FIDO2 & Kiến trúc Lai (Hybrid Key Architecture):
 * - Đăng ký (`MakeCredential`): Sinh cặp khóa bất đối xứng `ECC P-256` gắn với `SHA256(rp.id)`:
 *   + Nếu `resident_key = true` (Passkey): lưu khóa riêng phần cứng vào `Slots 1..14` của `ATECC608B`
 *     (hoặc Flash sector ở Phase 1).
 *   + Nếu `resident_key = false` (Non-Resident Key): dùng khóa bí mật gốc ở `Slot 0` kết hợp
 *     `HMAC-SHA256` (Key Wrapping) để tạo khóa cho **không giới hạn** tài khoản mà không tốn slot.
 * - Đăng nhập (`GetAssertion`): Tính `digest = SHA256(authenticatorData || clientDataHash)` rồi dùng
 *   Private Key ký `ECDSA P-256` tạo chữ ký thô `64B (R || S)`, đồng thời tăng bộ đếm đơn điệu
 *   `signCount` (`Counter 0` phần cứng trên `ATECC608B` chống mòn Flash).
 */

#ifndef CRYPTO_IF_H
#define CRYPTO_IF_H

#include "app_error.h"

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/*--------------------------------------------------------------------
 * HẰNG SỐ KÍCH THƯỚC CỐ ĐỊNH (MISRA-C:2012 Dir 4.12 - KHÔNG DÙNG VLA)
 *--------------------------------------------------------------------*/

/** @brief Kích thước bản băm SHA-256 cố định: 32 bytes (256 bits) */
#define CRYPTO_SHA256_DIGEST_SIZE   (32U)

/** @brief Kích thước khóa công khai ECC P-256 chưa nén: 64 bytes (`X [32B] || Y [32B]`) */
#define CRYPTO_P256_PUBKEY_SIZE     (64U)

/** @brief Kích thước chữ ký ECDSA P-256 dạng thô: 64 bytes (`R [32B] || S [32B]`) trước khi bọc ASN.1 DER */
#define CRYPTO_P256_RAW_SIG_SIZE    (64U)

/** @brief Kích thước tối đa của Credential ID cấp phát tĩnh: 64 bytes */
#define CRYPTO_CRED_ID_MAX_SIZE     (64U)

/** @brief Độ dài tối đa tên miền Relying Party (`rp.id`, ví dụ `"webauthn.io"`): 64 bytes */
#define CRYPTO_RP_ID_MAX_LEN        (64U)

/** @brief Kích thước tối đa định danh người dùng (`user.id`): 64 bytes theo đặc tả WebAuthn */
#define CRYPTO_USER_ID_MAX_LEN      (64U)

/** @brief Độ dài tối đa tên hiển thị/đăng nhập (`user.name`, chuỗi kết thúc `'\0'`): 64 bytes */
#define CRYPTO_USER_NAME_MAX_LEN    (64U)

/** @brief Kích thước khóa bí mật ECC P-256: 32 bytes */
#define CRYPTO_P256_PRIVKEY_SIZE    (32U)

/** @brief Kích thước khóa AES-256 cho giao thức ClientPIN (pinProtocol = 1): 32 bytes */
#define CRYPTO_AES256_KEY_SIZE      (32U)

/** @brief Kích thước 1 khối dữ liệu AES-CBC: 16 bytes */
#define CRYPTO_AES_BLOCK_SIZE       (16U)

/** @brief Độ dài mã băm PIN lưu trong Flash theo chuẩn CTAP 2.0: LEFT(SHA-256(PIN), 16) */
#define CRYPTO_PIN_HASH_SIZE        (16U)

/** @brief Số lần nhập sai PIN tối đa trước khi khóa cứng thiết bị tới khi Reset */
#define CRYPTO_PIN_MAX_RETRIES      (8U)

/*--------------------------------------------------------------------
 * CẤU TRÚC BẢN GHI KHÓA & BẢNG HỢP ĐỒNG MẬT MÃ
 *--------------------------------------------------------------------*/

/**
 * @brief Bản ghi mô tả một tài khoản/khóa xác thực FIDO2 (cấp phát tĩnh 100%).
 */
typedef struct {
    uint8_t cred_id[CRYPTO_CRED_ID_MAX_SIZE];     /**< Mã định danh khóa gửi lên/nhận về từ trình duyệt */
    uint8_t cred_id_len;                          /**< Độ dài thực tế của `cred_id` (<= `CRYPTO_CRED_ID_MAX_SIZE`) */
    uint8_t rp_id_hash[CRYPTO_SHA256_DIGEST_SIZE];/**< Giá trị `SHA-256(rp.id)` trói khóa vào đúng website (chống Phishing) */
    uint8_t user_id[CRYPTO_USER_ID_MAX_LEN];      /**< Mã định danh người dùng `user.id` từ website */
    uint8_t user_id_len;                          /**< Độ dài thực tế của `user_id` (<= `CRYPTO_USER_ID_MAX_LEN`) */
    char    user_name[CRYPTO_USER_NAME_MAX_LEN];  /**< Tên tài khoản `user.name` (dùng trả về khi `GetAssertion` nhiều RK) */
    uint8_t pubkey_xy[CRYPTO_P256_PUBKEY_SIZE];   /**< Khóa công khai `ECC P-256` (`X [0..31] || Y [32..63]`) */
    uint8_t slot_or_wrap_idx;                     /**< Chỉ số Slot `ATECC608B` (`1..14`) hoặc chỉ số bản ghi Flash */
    bool    is_resident;                          /**< `true`: Resident Key lưu trên khóa; `false`: Non-Resident Key Wrapping */
} crypto_credential_record_t;

/**
 * @brief Bảng hợp đồng con trỏ hàm cung cấp toàn bộ dịch vụ mật mã và lưu trữ khóa cho tầng `CTAP2`.
 * @note Phải được định nghĩa `static const crypto_if_t` trong `crypto_hal_impl.c`.
 */
typedef struct {
    /**
     * @brief Khởi tạo khối mật mã (tự dò chip `ATECC608B` tại `0x60` hoặc kích hoạt nhánh `RP2350 + mbedTLS`).
     * @return app_err_t `APP_ERR_OK` nếu khởi tạo thành công.
     */
    app_err_t (*init)(void);

    /**
     * @brief Cho biết hệ thống hiện đang dùng Secure Element phần cứng (`ATECC608B`) hay nhánh Baseline.
     * @return bool `true` nếu đang chạy `ATECC608B`, `false` nếu đang chạy `RP2350 TRNG/SHA256 + mbedTLS`.
     */
    bool (*is_hardware_se_active)(void);

    /**
     * @brief Tính mã băm một chiều `SHA-256` (32 bytes) cho dữ liệu đầu vào (`rp.id`, `authData || clientDataHash`).
     * @param[in]  data       Con trỏ chỉ đọc tới dữ liệu cần băm (`MISRA-C Rule 8.13`).
     * @param[in]  len        Chiều dài dữ liệu tính bằng byte.
     * @param[out] out_digest Mảng nhận kết quả băm đúng 32 bytes.
     * @return app_err_t `APP_ERR_OK` nếu thành công, `APP_ERR_INVALID_PARAM` nếu tham số không hợp lệ.
     */
    app_err_t (*sha256)(const uint8_t *data, size_t len,
                        uint8_t out_digest[CRYPTO_SHA256_DIGEST_SIZE]);

    /**
     * @brief Tính mã xác thực thông điệp `HMAC-SHA256` (dùng cho Key Wrapping hoặc khóa nội bộ).
     * @param[in]  key      Khóa bí mật đầu vào.
     * @param[in]  key_len  Độ dài khóa bí mật (bytes).
     * @param[in]  data     Dữ liệu cần xác thực.
     * @param[in]  data_len Độ dài dữ liệu (bytes).
     * @param[out] out_mac  Mảng nhận kết quả HMAC đúng 32 bytes.
     * @return app_err_t `APP_ERR_OK` nếu thành công.
     */
    app_err_t (*hmac_sha256)(const uint8_t *key, size_t key_len,
                             const uint8_t *data, size_t data_len,
                             uint8_t out_mac[CRYPTO_SHA256_DIGEST_SIZE]);

    /**
     * @brief Sinh chuỗi byte ngẫu nhiên chất lượng mật mã (từ `RP2350` HW TRNG hoặc `ATECC608B` RNG).
     * @param[out] out_buf Bộ đệm đích nhận các byte ngẫu nhiên.
     * @param[in]  len     Số byte ngẫu nhiên cần sinh.
     * @return app_err_t `APP_ERR_OK` nếu sinh ngẫu nhiên thành công, `APP_ERR_CRYPTO` nếu lỗi phần cứng RNG.
     */
    app_err_t (*random_bytes)(uint8_t *out_buf, size_t len);

    /**
     * @brief Tăng đơn điệu (+1) và trả về bộ đếm chữ ký `signCount` 32-bit (chống nhân bản khóa).
     * @details Ở Phase 2, đọc từ `ATECC608B Counter 0` và chuyển sang dạng giá trị số học chuẩn để
     *          `ctap2.c` đóng gói Big-Endian vào `authenticatorData`, giúp tránh ghi mòn QSPI Flash.
     * @param[out] out_count Con trỏ nhận giá trị bộ đếm mới sau khi tăng.
     * @return app_err_t `APP_ERR_OK` nếu đọc/tăng thành công.
     */
    app_err_t (*next_sign_count)(uint32_t *out_count);

    /**
     * @brief Tạo mới một cặp khóa `ECC P-256` và bản ghi Credential cho lệnh `MakeCredential (0x01)`.
     * @param[in]  rp_id_hash   Giá trị băm `SHA-256(rp.id)` (32 bytes).
     * @param[in]  user_id      Con trỏ chỉ đọc tới `user.id` (tối đa 64 bytes).
     * @param[in]  user_id_len  Độ dài `user_id` thực tế.
     * @param[in]  user_name    Tên tài khoản (có thể `NULL` nếu website không cung cấp).
     * @param[in]  resident_key `true` để tạo Resident Key (Passkey), `false` để dùng Key Wrapping.
     * @param[out] out_record   Cấu trúc nhận lại `cred_id`, `pubkey_xy` (64B) và vị trí lưu khóa.
     * @return app_err_t `APP_ERR_OK` nếu tạo thành công, `APP_ERR_OVERFLOW` nếu hết slot lưu Resident Key.
     */
    app_err_t (*generate_credential)(const uint8_t rp_id_hash[CRYPTO_SHA256_DIGEST_SIZE],
                                     const uint8_t *user_id, uint8_t user_id_len,
                                     const char *user_name, bool resident_key,
                                     crypto_credential_record_t *out_record);

    /**
     * @brief Tra cứu bản ghi Credential khớp với `rp_id_hash` và/hoặc `cred_id` cho `GetAssertion` / `excludeList`.
     * @param[in]  rp_id_hash     Giá trị băm `SHA-256(rp.id)` (32 bytes).
     * @param[in]  cred_id        Con trỏ tới `cred_id` từ `allowList`/`excludeList`; truyền `NULL` để quét tất cả Resident Key của `rp_id_hash`.
     * @param[in]  cred_id_len    Độ dài `cred_id` (`0U` khi `cred_id == NULL`).
     * @param[in]  start_index    Vị trí bắt đầu tìm (truyền `0U` ở lần gọi đầu, dùng kèm `out_next_index` để lặp khi có nhiều Passkey).
     * @param[out] out_next_index Vị trí kế tiếp để gọi vòng lặp tiếp theo (có thể `NULL` nếu chỉ cần tìm 1 bản ghi).
     * @param[out] out_record     Bản ghi khóa tìm thấy để chuẩn bị ký hoặc kiểm tra trùng.
     * @return app_err_t `APP_ERR_OK` nếu tìm thấy, `APP_ERR_NOT_FOUND` nếu không có khóa phù hợp.
     */
    app_err_t (*find_credential)(const uint8_t rp_id_hash[CRYPTO_SHA256_DIGEST_SIZE],
                                 const uint8_t *cred_id, uint8_t cred_id_len,
                                 uint16_t start_index, uint16_t *out_next_index,
                                 crypto_credential_record_t *out_record);

    /**
     * @brief Ký `ECDSA P-256` lên bản băm `digest` 32 bytes bằng Private Key gắn với `record`.
     * @param[in]  record      Bản ghi khóa đã tìm thấy hoặc vừa tạo bởi `generate_credential`/`find_credential`.
     * @param[in]  digest      Bản băm 32 bytes cần ký (`SHA256(authenticatorData || clientDataHash)`).
     * @param[out] out_raw_sig Mảng nhận chữ ký thô 64 bytes (`R [0..31] || S [32..63]`).
     * @return app_err_t `APP_ERR_OK` nếu ký thành công, `APP_ERR_CRYPTO` nếu lỗi phần tử bảo mật/thuật toán.
     */
    app_err_t (*sign_with_credential)(const crypto_credential_record_t *record,
                                      const uint8_t digest[CRYPTO_SHA256_DIGEST_SIZE],
                                      uint8_t out_raw_sig[CRYPTO_P256_RAW_SIG_SIZE]);

    /**
     * @brief Xóa toàn bộ khóa người dùng đã lưu trữ (phục vụ lệnh `authenticatorReset 0x07`).
     * @note Tuyệt đối không xóa `Master Key Slot 0` hoặc `Attestation Slot 15` hay kích hoạt `ATCA_LOCK`!
     * @return app_err_t `APP_ERR_OK` nếu xóa thành công.
     */
    app_err_t (*reset_all_credentials)(void);

    /**
     * @brief Sinh cặp khóa tạm `ECDH P-256` (`priv [32B]`, `pubkey_xy [64B]`) cho `getKeyAgreement (0x02)`.
     * @param[out] out_priv      Mảng 32 bytes nhận khóa bí mật tạm thời `a` (`0 < a < n`).
     * @param[out] out_pubkey_xy Mảng 64 bytes nhận khóa công khai `X (32B) || Y (32B)`.
     * @return app_err_t `APP_ERR_OK` nếu sinh khóa thành công, `APP_ERR_CRYPTO` nếu lỗi ECDH/TRNG.
     */
    app_err_t (*ecdh_keygen)(uint8_t out_priv[CRYPTO_P256_PRIVKEY_SIZE],
                             uint8_t out_pubkey_xy[CRYPTO_P256_PUBKEY_SIZE]);

    /**
     * @brief Tính khóa dùng chung `sharedSecret = SHA-256(ECDH_X(priv, peer_pubkey_xy))` theo `pinProtocol = 1`.
     * @param[in]  priv              Khóa bí mật tạm 32 bytes của thiết bị.
     * @param[in]  peer_pubkey_xy    Khóa công khai 64 bytes (`X || Y`) từ Host (`keyAgreement`).
     * @param[out] out_shared_secret Mảng 32 bytes nhận `sharedSecret` dùng cho AES-256-CBC và HMAC.
     * @return app_err_t `APP_ERR_OK` nếu hợp lệ, `APP_ERR_INVALID_PARAM`/`APP_ERR_CRYPTO` nếu điểm công khai sai.
     */
    app_err_t (*ecdh_shared_secret)(const uint8_t priv[CRYPTO_P256_PRIVKEY_SIZE],
                                    const uint8_t peer_pubkey_xy[CRYPTO_P256_PUBKEY_SIZE],
                                    uint8_t out_shared_secret[CRYPTO_SHA256_DIGEST_SIZE]);

    /**
     * @brief Mã hóa hoặc giải mã `AES-256-CBC` với `IV = 16 bytes 0x00` chuẩn CTAP 2.0 `pinProtocol = 1`.
     * @param[in]  key      Khóa đối xứng AES-256 (32 bytes, thường là `sharedSecret`).
     * @param[in]  encrypt  `true` để mã hóa (Encrypt), `false` để giải mã (Decrypt).
     * @param[in]  in_data  Dữ liệu đầu vào (độ dài `len` bắt buộc là bội số dương của `16U`).
     * @param[in]  len      Kích thước dữ liệu tính bằng bytes (`len > 0U && (len % 16U) == 0U`).
     * @param[out] out_data Bộ đệm đầu ra kích thước tối thiểu `len` bytes.
     * @return app_err_t `APP_ERR_OK` nếu thành công, `APP_ERR_INVALID_PARAM` nếu độ dài không hợp lệ.
     */
    app_err_t (*aes256_cbc_crypt)(const uint8_t key[CRYPTO_AES256_KEY_SIZE],
                                  bool encrypt,
                                  const uint8_t *in_data,
                                  size_t len,
                                  uint8_t *out_data);

    /**
     * @brief Đọc trạng thái PIN hiện tại đã lưu bền vững trong vùng nhớ Flash.
     * @param[out] out_pin_set  Nhận `true` nếu thiết bị đã đặt PIN, `false` nếu chưa đặt PIN.
     * @param[out] out_retries  Nhận số lần thử PIN còn lại (`0..CRYPTO_PIN_MAX_RETRIES`, có thể `NULL`).
     * @param[out] out_pin_hash Mảng 16 bytes nhận `LEFT(SHA-256(PIN), 16)` (có thể `NULL` nếu chỉ hỏi cờ/retries).
     * @return app_err_t `APP_ERR_OK` nếu đọc thành công, `APP_ERR_NOT_READY` nếu HAL chưa khởi tạo.
     */
    app_err_t (*pin_get_state)(bool *out_pin_set,
                               uint8_t *out_retries,
                               uint8_t out_pin_hash[CRYPTO_PIN_HASH_SIZE]);

    /**
     * @brief Cập nhật trạng thái PIN (`pin_set`, `retries`, `pin_hash[16]`) và ghi bền vững xuống QSPI Flash.
     * @param[in] pin_set  `true` nếu đã thiết lập PIN; `false` để xóa PIN về trạng thái xuất xưởng.
     * @param[in] retries  Số lần thử PIN còn lại (`<= CRYPTO_PIN_MAX_RETRIES`).
     * @param[in] pin_hash Mảng 16 bytes `LEFT(SHA-256(PIN), 16)` (truyền `NULL` để giữ nguyên hoặc xóa khi `pin_set=false`).
     * @return app_err_t `APP_ERR_OK` nếu ghi Flash thành công.
     */
    app_err_t (*pin_set_state)(bool pin_set,
                               uint8_t retries,
                               const uint8_t pin_hash[CRYPTO_PIN_HASH_SIZE]);
} crypto_if_t;

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* CRYPTO_IF_H */
