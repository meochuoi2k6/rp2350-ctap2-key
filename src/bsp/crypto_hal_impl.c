/**
 * @file crypto_hal_impl.c
 * @brief Tầng điều phối Mật mã HAL (Phase 1B Baseline) trên RP2350 (Pico 2).
 */

#include "crypto_hal_impl.h"

#include <string.h>
#include <stdbool.h>

#include "pico/rand.h"
#include "pico/sha256.h"
#include "pico/flash.h"
#include "hardware/flash.h"
#include "hardware/regs/addressmap.h"

#include "mbedtls/ecp.h"
#include "mbedtls/ecdh.h"
#include "mbedtls/ecdsa.h"
#include "mbedtls/aes.h"
#include "mbedtls/platform_util.h"

/*--------------------------------------------------------------------
 * 1. HẰNG SỐ, CẤU TRÚC LƯU TRỮ & BIẾN TĨNH NỘI BỘ
 *--------------------------------------------------------------------*/

/** @brief Kích thước khối nội bộ (Block Size) của SHA-256 theo RFC 2104: 64 bytes */
#define CRYPTO_SHA256_BLOCK_SIZE        (64U)

/** @brief Kích thước mỗi tọa độ X/Y hoặc thành phần chữ ký R/S của P-256: 32 bytes */
#define CRYPTO_P256_COORD_SIZE          (32U)

/** @brief Kích thước của khóa bí mật gốc (256-bit) cho HMAC Key Wrapping (Slot 0) */
#define CRYPTO_MASTER_SECRET_SIZE       (32U)

/** @brief Số slot thực tế cho Resident Key (tương ứng Slots 1..14 của ATECC608B) */
#define CRYPTO_MAX_RK_SLOTS             (14U)

/** @brief Chữ ký nhận dạng đầu vùng nhớ ("FIDO") và phiên bản định dạng dữ liệu Flash */
#define CRYPTO_STORE_MAGIC              (0x4649444FUL)
/* Đổi layout thêm 20 byte PIN (pin_set, pin_retries, pin_pad, pin_hash) -> tăng từ 1U lên 2U
 * để bảng Flash v1 cũ tự khởi tạo lại sạch sẽ thay vì đọc nhầm byte rác. */
#define CRYPTO_STORE_VERSION            (2U)

/** @brief Kích thước vùng xóa: 2 sectors cuối cùng trên QSPI Flash (2 * 4096 = 8192 bytes) */
#define CRYPTO_FLASH_ERASE_SIZE         (2U * (uint32_t)FLASH_SECTOR_SIZE)

/** @brief Địa chỉ offset bắt đầu của vùng lưu trữ ở cuối QSPI Flash 4 MB của Pico 2 */
#define CRYPTO_FLASH_OFFSET             ((uint32_t)PICO_FLASH_SIZE_BYTES - CRYPTO_FLASH_ERASE_SIZE)

/** @brief Kích thước vùng ghi thực tế: 19 pages (4864 bytes >= 4636B), bội số FLASH_PAGE_SIZE (256B) */
#define CRYPTO_FLASH_PROG_SIZE          (19U * (uint32_t)FLASH_PAGE_SIZE)

/** @brief Kích thước Nonce, Tag và Credential ID cho cơ chế Non-Resident Key Wrapping (16B + 16B = 32B) */
#define CRYPTO_WRAP_NONCE_SIZE          (16U)
#define CRYPTO_WRAP_TAG_SIZE            (16U)
#define CRYPTO_WRAP_CRED_ID_SIZE        (CRYPTO_WRAP_NONCE_SIZE + CRYPTO_WRAP_TAG_SIZE)

/** @brief Độ dài Credential ID ngẫu nhiên cho Resident Key: 32 bytes */
#define CRYPTO_RK_CRED_ID_SIZE          (32U)

/** @brief Giá trị đánh dấu bản ghi thuộc dạng Non-Resident Key Wrapping */
#define CRYPTO_WRAP_IDX_MARKER          (0xFFU)

/** @brief Số lần thử tối đa khi sinh khóa ECC P-256 hợp lệ (1 <= d < n) */
#define CRYPTO_KEYGEN_MAX_RETRIES       (8U)

/** @brief Độ dài nhãn phân tách miền ("KEY" / "TAG") khi chạy HMAC Key Wrapping */
#define CRYPTO_DOMAIN_PREFIX_LEN        (3U)

/** @brief Thời gian chờ tối đa (1 giây) của flash_safe_execute() */
#define CRYPTO_FLASH_TIMEOUT_MS         (1000U)

/**
 * @brief Cấu trúc 1 khe lưu Resident Key (Passkey) cấp phát tĩnh (324 bytes/khe).
 */
typedef struct {
    uint8_t in_use;                                   /**< 1U nếu khe đang chứa khóa hợp lệ, 0U nếu trống */
    uint8_t cred_id_len;                              /**< Độ dài cred_id thực tế */
    uint8_t user_id_len;                              /**< Độ dài user_id thực tế */
    uint8_t reserved;                                 /**< Byte đệm căn chỉnh 4-byte */
    uint8_t cred_id[CRYPTO_CRED_ID_MAX_SIZE];         /**< Mã định danh Credential ID */
    uint8_t rp_id_hash[CRYPTO_SHA256_DIGEST_SIZE];    /**< SHA-256(rp.id) gắn chặt tên miền chống Phishing */
    uint8_t user_id[CRYPTO_USER_ID_MAX_LEN];          /**< Định danh user.id từ website */
    char    user_name[CRYPTO_USER_NAME_MAX_LEN];      /**< Tên tài khoản user.name (luôn kết thúc '\0') */
    uint8_t priv_key[CRYPTO_P256_PRIVKEY_SIZE];       /**< Khóa bí mật ECC P-256 (32B) */
    uint8_t pubkey_xy[CRYPTO_P256_PUBKEY_SIZE];       /**< Khóa công khai chưa nén X || Y (64B) */
} crypto_rk_slot_t;

/**
 * @brief Cấu trúc toàn bộ vùng lưu trữ bền vững ánh xạ lên 2 sector cuối của QSPI Flash (4636 bytes).
 */
typedef struct {
    uint32_t         magic;                                   /**< Hằng số nhận dạng 0x4649444FUL */
    uint32_t         version;                                 /**< Phiên bản định dạng dữ liệu (v2 có ClientPIN) */
    uint32_t         sign_count;                              /**< Bộ đếm đơn điệu chống nhân bản khóa */
    uint32_t         reserved;                                /**< Dự phòng căn chỉnh 4-byte */
    uint8_t          master_secret[CRYPTO_MASTER_SECRET_SIZE];/**< Khóa gốc cho HMAC Key Wrapping */
    crypto_rk_slot_t rk_slots[CRYPTO_MAX_RK_SLOTS];           /**< 14 khe lưu Resident Keys */
    uint8_t          pin_set;                                 /**< 1U nếu đã đặt ClientPIN, 0U nếu chưa đặt */
    uint8_t          pin_retries;                             /**< Số lần thử PIN còn lại (0..CRYPTO_PIN_MAX_RETRIES) */
    uint8_t          pin_pad[2];                              /**< Byte đệm căn chỉnh 4-byte */
    uint8_t          pin_hash[CRYPTO_PIN_HASH_SIZE];          /**< LEFT(SHA-256(PIN), 16) theo CTAP 2.0 pinProtocol=1 */
    uint8_t          checksum[CRYPTO_SHA256_DIGEST_SIZE];     /**< SHA-256 kiểm tra toàn vẹn các trường phía trên */
} crypto_flash_store_t;

/* Kiểm tra kích thước lúc biên dịch để đảm bảo không bao giờ ghi tràn vùng Flash đã quy hoạch */
_Static_assert(sizeof(crypto_flash_store_t) <= CRYPTO_FLASH_PROG_SIZE,
               "crypto_flash_store_t exceeds CRYPTO_FLASH_PROG_SIZE");
_Static_assert(CRYPTO_FLASH_PROG_SIZE <= CRYPTO_FLASH_ERASE_SIZE,
               "CRYPTO_FLASH_PROG_SIZE exceeds CRYPTO_FLASH_ERASE_SIZE");
_Static_assert((CRYPTO_FLASH_PROG_SIZE % (uint32_t)FLASH_PAGE_SIZE) == 0U,
               "CRYPTO_FLASH_PROG_SIZE must be a multiple of FLASH_PAGE_SIZE");

/** @brief Bản sao làm việc của vùng lưu trữ Flash đặt trong SRAM */
static crypto_flash_store_t s_store;

/**
 * @brief Bộ đệm trang ghi Flash đặt trong SRAM.
 * @details Khi `flash_range_program()` chạy, chip QSPI Flash bị ngắt chế độ XIP nên nguồn dữ liệu
 *          truyền vào bắt buộc phải nằm trong SRAM thay vì vùng nhớ Flash.
 */
static uint8_t s_flash_page_buf[CRYPTO_FLASH_PROG_SIZE];

/** @brief Bộ đệm dự phòng 1 khe RK trong SRAM khi ghi Flash lỗi (tránh cấp phát 324B trên stack) */
static crypto_rk_slot_t s_slot_backup;

/** @brief Con trỏ tới chip bảo mật phần cứng ATECC608B (NULL nếu chỉ chạy Baseline) */
static atecc608_t *s_se_dev = NULL;

/** @brief Cờ đánh dấu module Crypto HAL đã được khởi tạo hợp lệ */
static bool s_initialized = false;

/**
 * @brief Kiểm tra chip `ATECC608B` đã sẵn sàng vận hành thực tế cho ECDSA / Counter chưa.
 * @return bool `true` nếu chip đã khởi tạo và đã khóa cả `config_locked` & `data_locked`; ngược lại `false`.
 * @note Chip mới mua chưa Lock Config/Data Zone sẽ trả về `false` để tự fallback về RP2350 Baseline,
 *       vẫn giữ demo `se_info` / `se_rng` qua CLI mà không làm lỗi đăng nhập `webauthn.io`.
 */
static bool crypto_se_is_ready(void)
{
    return ((s_se_dev != NULL) &&
            s_se_dev->initialized &&
            s_se_dev->config_locked &&
            s_se_dev->data_locked);
}

/* Khai báo nguyên mẫu trước để các hàm trợ giúp ở Mục 2 gọi xuống được Mục 3 */
static app_err_t crypto_hal_random_bytes(uint8_t *out_buf, size_t len);
static app_err_t crypto_hal_sha256(const uint8_t *data, size_t len,
                                   uint8_t out_digest[CRYPTO_SHA256_DIGEST_SIZE]);
static app_err_t crypto_hal_hmac_sha256(const uint8_t *key, size_t key_len,
                                        const uint8_t *data, size_t data_len,
                                        uint8_t out_mac[CRYPTO_SHA256_DIGEST_SIZE]);

/*--------------------------------------------------------------------
 * 2. CÁC HÀM TRỢ GIÚP NỘI BỘ (mbedTLS P-256, QSPI Flash, Key Wrapping)
 *--------------------------------------------------------------------*/

/**
 * @brief So sánh hai mảng byte theo thời gian hằng (Constant-Time Comparison).
 * @details Tránh dùng `memcmp()` khi kiểm tra checksum/tag vì `memcmp()` dừng sớm ngay tại
 *          byte sai đầu tiên, dễ lộ thông tin qua kênh kề thời gian (Timing Side-Channel Attack).
 *
 * @param[in] a   Mảng thứ nhất.
 * @param[in] b   Mảng thứ hai.
 * @param[in] len Số byte cần đối chiếu.
 * @return bool `true` nếu hai mảng giống nhau từng byte, `false` nếu khác hoặc có con trỏ `NULL`.
 */
static bool crypto_const_time_eq(const uint8_t *a, const uint8_t *b, size_t len) {
    if ((a == NULL) || (b == NULL)) {
        return false;
    }

    uint8_t diff = 0U;
    for (size_t i = 0U; i < len; i++) {
        diff |= (uint8_t)(a[i] ^ b[i]);
    }

    return (diff == 0U);
}

/**
 * @brief Tính mã băm `SHA-256` bảo vệ toàn vẹn cho phần dữ liệu đứng trước trường `checksum`.
 *
 * @param[in]  store    Con trỏ tới cấu trúc dữ liệu Flash cần tính checksum.
 * @param[out] out_hash Mảng nhận mã băm SHA-256 (32 bytes).
 * @return app_err_t `APP_ERR_OK` nếu tính thành công, `APP_ERR_INVALID_PARAM` nếu con trỏ `NULL`.
 */
static app_err_t crypto_store_compute_checksum(const crypto_flash_store_t *store,
                                               uint8_t out_hash[CRYPTO_SHA256_DIGEST_SIZE]) {
    if((store == NULL) || (out_hash == NULL)) {
        return APP_ERR_INVALID_PARAM;
    }

    size_t payload_len = offsetof(crypto_flash_store_t, checksum);

    /* MISRA-C:2012 Deviation: Rule 11.3 (Advisory) - Chuyển con trỏ struct sang mảng byte thô
     * (alignment 1) để phần cứng SHA-256 băm tuần tự các trường cố định trước `checksum`. */
    return crypto_hal_sha256((const uint8_t *)store, payload_len, out_hash);
}

/**
 * @brief Đọc nguyên khối `crypto_flash_store_t` từ vùng ánh xạ XIP QSPI Flash vào `s_store` (SRAM).
 * @details Đọc qua con trỏ `const uint8_t *` rồi `memcpy` để tránh ép kiểu sai căn chỉnh bộ nhớ
 *          (`-Wcast-align` / `MISRA-C:2012 Rule 11.3`).
 */
static void crypto_store_load_from_flash(void) {
    uintptr_t flash_addr = (uintptr_t)XIP_BASE + (uintptr_t)CRYPTO_FLASH_OFFSET;

    /* MISRA-C:2012 Deviation: Rule 11.4 (Advisory) - Ép địa chỉ vật lý XIP Flash sang con trỏ byte chỉ đọc */
    const uint8_t *flash_ptr = (const uint8_t *)flash_addr;
    (void)memcpy(&s_store, flash_ptr, sizeof(s_store));
}

/**
 * @brief Callback xóa 2 sector cuối và nạp `s_flash_page_buf` (SRAM) xuống QSPI Flash.
 * @param[in] param Tham số ngữ cảnh tùy chọn từ `flash_safe_execute()` (không dùng).
 * @note Chỉ được gọi bên trong `flash_safe_execute()`, khi ngắt đã tắt và lõi kia đã khóa an toàn.
 */
static void crypto_flash_write_cb(void *param) {
    (void)param;
    flash_range_erase(CRYPTO_FLASH_OFFSET, CRYPTO_FLASH_ERASE_SIZE);
    flash_range_program(CRYPTO_FLASH_OFFSET, s_flash_page_buf, CRYPTO_FLASH_PROG_SIZE);
}

/**
 * @brief Cập nhật `checksum` và ghi bền vững toàn bộ `s_store` xuống QSPI Flash.
 * @details Đệm `0xFF` vào phần byte dư (trạng thái mặc định của NOR Flash sau khi xóa), thực thi
 *          an toàn qua `flash_safe_execute()`, sau đó gọi `mbedtls_platform_zeroize()` xóa sạch bản
 *          sao khóa bí mật trong `s_flash_page_buf`.
 *
 * @return app_err_t `APP_ERR_OK` nếu ghi thành công, `APP_ERR_CRYPTO` nếu `flash_safe_execute()` lỗi.
 */
static app_err_t crypto_store_save(void) {
    app_err_t err = crypto_store_compute_checksum(&s_store, s_store.checksum);
    if (err != APP_ERR_OK) {
        return err;
    }

    (void)memset(s_flash_page_buf, 0xFF, sizeof(s_flash_page_buf));
    (void)memcpy(s_flash_page_buf, &s_store, sizeof(s_store));

    int pico_rc = flash_safe_execute(&crypto_flash_write_cb, NULL, CRYPTO_FLASH_TIMEOUT_MS);
    mbedtls_platform_zeroize(s_flash_page_buf, sizeof(s_flash_page_buf));

    if(pico_rc != PICO_OK) {
        return APP_ERR_CRYPTO;
    } else {
        return APP_ERR_OK;
    }
}

/**
 * @brief Bộ thích nghi (Adapter) cung cấp entropy từ RP2350 Hardware TRNG cho thư viện `mbedTLS`.
 *
 * @details
 * `mbedTLS` yêu cầu callback RNG truyền vào `mbedtls_ecp_mul()` và `mbedtls_ecdsa_sign()`
 * để tạo điểm mù (blinding) chống tấn công phân tích công suất và sinh số ngẫu nhiên `k` an toàn.
 *
 * @note MISRA-C:2012 Deviation: Dir 4.6 & Rule 8.2 - Kiểu trả về `int` và tham số `unsigned char *`
 *       là chữ ký bắt buộc bởi API của thư viện ngoài `mbedTLS` (`0` = thành công, `< 0` = lỗi).
 *
 * @param[in]  ctx Ngữ cảnh RNG tùy chọn (không dùng trong Baseline, ép `(void)`).
 * @param[out] buf Bộ đệm đích nhận dữ liệu ngẫu nhiên.
 * @param[in]  len Số byte ngẫu nhiên cần lấy.
 * @return int `0` nếu thành công, mã lỗi âm `MBEDTLS_ERR_ECP_*` nếu thất bại.
 */
static int crypto_mbedtls_rng(void *ctx, unsigned char *buf, size_t len) {
    (void)ctx;
    if (len == 0U) {
        return 0;
    }
    if (buf == NULL) {
        return MBEDTLS_ERR_ECP_BAD_INPUT_DATA;
    }

    app_err_t err = crypto_hal_random_bytes((uint8_t *)buf, len);
    if(err != APP_ERR_OK) {
        return MBEDTLS_ERR_ECP_RANDOM_FAILED;
    }

    return 0;
}


/**
 * @brief Kiểm tra khóa riêng P-256 hợp lệ (`1 <= d < n`) và tính khóa công khai `Q = d * G`.
 *
 * @details
 * - Kiểm tra `mbedtls_ecp_check_privkey()` để loại bỏ trường hợp khóa `0` hoặc `>= n` (bậc đường cong).
 * - Truyền `&crypto_mbedtls_rng` vào `mbedtls_ecp_mul()` để kích hoạt kỹ thuật blinding tọa độ điểm EC.
 * - Dùng chuỗi `if (mbed_rc == 0)` thay cho `goto` (`MISRA-C:2012 Rule 15.1`) để cuối hàm luôn giải phóng
 *   `d_mpi`, `q_pt` và `grp` kể cả khi xảy ra lỗi.
 *
 * @param[in]  priv_key      Khóa bí mật ECC P-256 (32 bytes Big-Endian).
 * @param[out] out_pubkey_xy Mảng nhận khóa công khai chưa nén `64 bytes` (`X [0..31] || Y [32..63]`).
 * @return app_err_t `APP_ERR_OK` nếu hợp lệ và tính thành công, `APP_ERR_INVALID_PARAM` / `APP_ERR_CRYPTO` nếu lỗi.
 */
static app_err_t crypto_p256_derive_pubkey(const uint8_t priv_key[CRYPTO_P256_PRIVKEY_SIZE],
                                            uint8_t out_pubkey_xy[CRYPTO_P256_PUBKEY_SIZE]) {
    if((priv_key == NULL) || (out_pubkey_xy == NULL)) {
        return APP_ERR_INVALID_PARAM;
    }

    mbedtls_ecp_group grp;
    mbedtls_ecp_group_init(&grp);

    mbedtls_ecp_point q_pt;
    mbedtls_ecp_point_init(&q_pt);

    mbedtls_mpi d_mpi;
    mbedtls_mpi_init(&d_mpi);

    int mbed_rc = 0;
    app_err_t err = APP_ERR_CRYPTO;

    mbed_rc = mbedtls_ecp_group_load(&grp, MBEDTLS_ECP_DP_SECP256R1);
    if (mbed_rc == 0) {
        mbed_rc = mbedtls_mpi_read_binary(&d_mpi, priv_key, CRYPTO_P256_PRIVKEY_SIZE);
    }
    if (mbed_rc == 0) {
        mbed_rc = mbedtls_ecp_check_privkey(&grp, &d_mpi);
    }
    if (mbed_rc == 0) {
        mbed_rc = mbedtls_ecp_mul(&grp, &q_pt, &d_mpi, &grp.G, &crypto_mbedtls_rng, NULL);
    }
    if (mbed_rc == 0) {
        mbed_rc = mbedtls_mpi_write_binary(&q_pt.X, out_pubkey_xy, CRYPTO_P256_COORD_SIZE);
    }
    if (mbed_rc == 0) {
        mbed_rc = mbedtls_mpi_write_binary(&q_pt.Y, &out_pubkey_xy[CRYPTO_P256_COORD_SIZE], CRYPTO_P256_COORD_SIZE);
    }
    if (mbed_rc == 0) {
        err = APP_ERR_OK;
    }

    mbedtls_mpi_free(&d_mpi);
    mbedtls_ecp_point_free(&q_pt);
    mbedtls_ecp_group_free(&grp);
    return err;
}

/**
 * @brief Ký số `ECDSA P-256` lên bản băm 32-byte và xuất chữ ký thô `R (32B) || S (32B)`.
 *
 * @details
 * - Dùng dạng phẳng `if (mbed_rc == 0)` (không dùng `goto`, `MISRA-C:2012 Rule 15.1`) để luôn
 *   giải phóng `s_mpi`, `r_mpi`, `d_mpi`, `grp` kể cả khi xảy ra lỗi.
 * - Xuất trực tiếp hai số nguyên `R || S` Big-Endian để đồng bộ hợp đồng `crypto_if_t` với chip
 *   `ATECC608B` ở Phase 2B (việc đóng gói chuẩn `ASN.1 DER` thuộc trách nhiệm của tầng `ctap2.c`).
 *
 * @param[in]  priv_key    Khóa bí mật ECC P-256 (32 bytes Big-Endian).
 * @param[in]  digest      Bản băm SHA-256 (32 bytes) của `authenticatorData || clientDataHash`.
 * @param[out] out_raw_sig Mảng nhận chữ ký thô `64 bytes` (`R [0..31] || S [32..63]`).
 * @return app_err_t `APP_ERR_OK` nếu ký thành công.
 */
static app_err_t crypto_p256_sign_digest(
    const uint8_t priv_key[CRYPTO_P256_PRIVKEY_SIZE],
    const uint8_t digest[CRYPTO_SHA256_DIGEST_SIZE],
    uint8_t out_raw_sig[CRYPTO_P256_RAW_SIG_SIZE])
{
    mbedtls_ecp_group grp;
    mbedtls_mpi d_mpi;
    mbedtls_mpi r_mpi;
    mbedtls_mpi s_mpi;
    int mbed_rc = 0;
    app_err_t err = APP_ERR_CRYPTO;

    if ((priv_key == NULL) || (digest == NULL) || (out_raw_sig == NULL)) {
        return APP_ERR_INVALID_PARAM;
    }

    mbedtls_ecp_group_init(&grp);
    mbedtls_mpi_init(&d_mpi);
    mbedtls_mpi_init(&r_mpi);
    mbedtls_mpi_init(&s_mpi);

    mbed_rc = mbedtls_ecp_group_load(&grp, MBEDTLS_ECP_DP_SECP256R1);
    if (mbed_rc == 0) {
        mbed_rc = mbedtls_mpi_read_binary(&d_mpi, priv_key, CRYPTO_P256_PRIVKEY_SIZE);
    }
    if (mbed_rc == 0) {
        mbed_rc = mbedtls_ecp_check_privkey(&grp, &d_mpi);
    }
    if (mbed_rc == 0) {
        mbed_rc = mbedtls_ecdsa_sign(&grp, &r_mpi, &s_mpi, &d_mpi,
                                     digest, CRYPTO_SHA256_DIGEST_SIZE,
                                     &crypto_mbedtls_rng, NULL);
    }
    if (mbed_rc == 0) {
        mbed_rc = mbedtls_mpi_write_binary(&r_mpi, out_raw_sig, CRYPTO_P256_COORD_SIZE);
    }
    if (mbed_rc == 0) {
        mbed_rc = mbedtls_mpi_write_binary(&s_mpi,
                                           &out_raw_sig[CRYPTO_P256_COORD_SIZE],
                                           CRYPTO_P256_COORD_SIZE);
    }
    if (mbed_rc == 0) {
        err = APP_ERR_OK;
    }

    /* Luôn giải phóng & tự xóa các BigNum bí mật khỏi RAM bất kể thành công hay lỗi */
    mbedtls_mpi_free(&s_mpi);
    mbedtls_mpi_free(&r_mpi);
    mbedtls_mpi_free(&d_mpi);
    mbedtls_ecp_group_free(&grp);
    return err;
}

/**
 * @brief Sao chép an toàn chuỗi tên tài khoản `user_name` và luôn bảo đảm kết thúc bằng `'\0'`.
 * @param[out] dst Mảng đích kích thước cố định `CRYPTO_USER_NAME_MAX_LEN` (64 bytes).
 * @param[in]  src Chuỗi nguồn từ trình duyệt (có thể `NULL`).
 */
static void crypto_copy_user_name(char dst[CRYPTO_USER_NAME_MAX_LEN], const char *src) {
    size_t idx = 0U;

    (void)memset(dst, 0, CRYPTO_USER_NAME_MAX_LEN);

    if (src == NULL) {
        return;
    }

    while ((idx < (CRYPTO_USER_NAME_MAX_LEN - 1U)) && (src[idx] != '\0')) {
        dst[idx] = src[idx];
        idx++;
    }
    dst[idx] = '\0';
}

/**
 * @brief Hàm lõi dùng chung cho Key Wrapping: tính `HMAC-SHA256(master_secret, domain_tag[3] || rp_id_hash || nonce)`.
 * @param[in]  domain_tag Nhãn phân tách miền 3 ký tự (`"KEY"` hoặc `"TAG"`).
 * @param[in]  rp_id_hash Mã băm `SHA-256(rp.id)` 32 bytes của website.
 * @param[in]  nonce      Giá trị ngẫu nhiên 16 bytes gắn với credential.
 * @param[out] out_digest Bộ đệm 32 bytes nhận kết quả `HMAC-SHA256`.
 * @return app_err_t `APP_ERR_OK` nếu tính thành công, hoặc mã lỗi từ `crypto_hal_hmac_sha256`.
 * @details Tách miền mật mã tuyệt đối giữa `"KEY"` (suy dẫn Private Key) và `"TAG"` (mã xác thực
 *          gửi ra ngoài trong `cred_id`) đồng thời tránh lặp lại mã nguồn.
 */
static app_err_t crypto_hmac_with_domain(
    const char domain_tag[CRYPTO_DOMAIN_PREFIX_LEN],
    const uint8_t rp_id_hash[CRYPTO_SHA256_DIGEST_SIZE],
    const uint8_t nonce[CRYPTO_WRAP_NONCE_SIZE],
    uint8_t out_digest[CRYPTO_SHA256_DIGEST_SIZE])
{
    uint8_t input_buf[CRYPTO_DOMAIN_PREFIX_LEN + CRYPTO_SHA256_DIGEST_SIZE + CRYPTO_WRAP_NONCE_SIZE];
    app_err_t err = APP_ERR_OK;

    if ((domain_tag == NULL) || (rp_id_hash == NULL) || (nonce == NULL) || (out_digest == NULL)) {
        return APP_ERR_INVALID_PARAM;
    }

    input_buf[0] = (uint8_t)domain_tag[0];
    input_buf[1] = (uint8_t)domain_tag[1];
    input_buf[2] = (uint8_t)domain_tag[2];
    (void)memcpy(&input_buf[CRYPTO_DOMAIN_PREFIX_LEN], rp_id_hash, CRYPTO_SHA256_DIGEST_SIZE);
    (void)memcpy(&input_buf[CRYPTO_DOMAIN_PREFIX_LEN + CRYPTO_SHA256_DIGEST_SIZE],
                 nonce, CRYPTO_WRAP_NONCE_SIZE);

    err = crypto_hal_hmac_sha256(s_store.master_secret, CRYPTO_MASTER_SECRET_SIZE,
                                 input_buf, sizeof(input_buf), out_digest);

    mbedtls_platform_zeroize(input_buf, sizeof(input_buf));
    return err;
}

/**
 * @brief Suy dẫn khóa bí mật Non-Resident `priv_key` (32B) theo miền `"KEY"`.
 * @param[in]  rp_id_hash Mã băm `SHA-256(rp.id)` 32 bytes của website.
 * @param[in]  nonce      Giá trị ngẫu nhiên 16 bytes lấy từ `cred_id`.
 * @param[out] out_priv   Bộ đệm 32 bytes nhận khóa bí mật `ECC P-256` được tái tạo.
 * @return app_err_t `APP_ERR_OK` nếu suy dẫn thành công.
 */
static app_err_t crypto_derive_wrapped_privkey(
    const uint8_t rp_id_hash[CRYPTO_SHA256_DIGEST_SIZE],
    const uint8_t nonce[CRYPTO_WRAP_NONCE_SIZE],
    uint8_t out_priv[CRYPTO_P256_PRIVKEY_SIZE])
{
    static const char k_domain_key[CRYPTO_DOMAIN_PREFIX_LEN] = { 'K', 'E', 'Y' };

    return crypto_hmac_with_domain(k_domain_key, rp_id_hash, nonce, out_priv);
}

/**
 * @brief Tính thẻ xác thực `tag` (16B) cho `cred_id` dạng Key Wrapping theo miền `"TAG"`.
 * @param[in]  rp_id_hash Mã băm `SHA-256(rp.id)` 32 bytes của website.
 * @param[in]  nonce      Giá trị ngẫu nhiên 16 bytes đầu của `cred_id`.
 * @param[out] out_tag    Bộ đệm 16 bytes nhận thẻ xác thực MAC cắt gọn.
 * @return app_err_t `APP_ERR_OK` nếu tính thành công, `APP_ERR_INVALID_PARAM` nếu `out_tag == NULL`.
 */
static app_err_t crypto_compute_wrap_tag(
    const uint8_t rp_id_hash[CRYPTO_SHA256_DIGEST_SIZE],
    const uint8_t nonce[CRYPTO_WRAP_NONCE_SIZE],
    uint8_t out_tag[CRYPTO_WRAP_TAG_SIZE])
{
    static const char k_domain_tag[CRYPTO_DOMAIN_PREFIX_LEN] = { 'T', 'A', 'G' };
    uint8_t full_mac[CRYPTO_SHA256_DIGEST_SIZE];
    app_err_t err = APP_ERR_OK;

    if (out_tag == NULL) {
        return APP_ERR_INVALID_PARAM;
    }

    err = crypto_hmac_with_domain(k_domain_tag, rp_id_hash, nonce, full_mac);
    if (err == APP_ERR_OK) {
        (void)memcpy(out_tag, full_mac, CRYPTO_WRAP_TAG_SIZE);
    }

    mbedtls_platform_zeroize(full_mac, sizeof(full_mac));
    return err;
}

/**
 * @brief Đổ thông tin công khai từ khe Resident Key `s_store.rk_slots[slot_idx]` ra `out_record`.
 * @param[in]  slot_idx   Chỉ số khe Resident Key trong `s_store.rk_slots` (`0..13`).
 * @param[out] out_record Con trỏ tới cấu trúc `crypto_credential_record_t` nhận thông tin công khai.
 * @note Tuyệt đối không chép `priv_key` sang cấu trúc phản hồi cho tầng `CTAP2`.
 */
static void crypto_fill_record_from_slot(
    uint8_t slot_idx,
    crypto_credential_record_t *out_record)
{
    const crypto_rk_slot_t *slot = &s_store.rk_slots[slot_idx];

    (void)memset(out_record, 0, sizeof(*out_record));
    (void)memcpy(out_record->cred_id, slot->cred_id, slot->cred_id_len);
    out_record->cred_id_len = slot->cred_id_len;
    (void)memcpy(out_record->rp_id_hash, slot->rp_id_hash, CRYPTO_SHA256_DIGEST_SIZE);
    (void)memcpy(out_record->user_id, slot->user_id, slot->user_id_len);
    out_record->user_id_len = slot->user_id_len;
    (void)memcpy(out_record->user_name, slot->user_name, CRYPTO_USER_NAME_MAX_LEN);
    out_record->user_name[CRYPTO_USER_NAME_MAX_LEN - 1U] = '\0';
    (void)memcpy(out_record->pubkey_xy, slot->pubkey_xy, CRYPTO_P256_PUBKEY_SIZE);
    out_record->slot_or_wrap_idx = slot_idx;
    out_record->is_resident = true;
}


  


/*--------------------------------------------------------------------
 * 3. TRIỂN KHAI 15 HÀM HỢP ĐỒNG crypto_if_t & HÀM XUẤT GIAO DIỆN
 *--------------------------------------------------------------------*/

/**
 * @brief Khởi tạo khối Mật mã HAL Baseline: đọc dữ liệu bền vững từ QSPI Flash và kiểm tra toàn vẹn.
 *
 * @details
 * - Nạp `crypto_flash_store_t` từ 2 sector cuối Flash vào `s_store` (SRAM).
 * - Đối chiếu `magic` (`0x4649444FUL`), `version` (`2U`) và mã băm SHA-256 `checksum` bằng
 *   so sánh thời gian hằng `crypto_const_time_eq()`.
 * - Nếu Flash còn trắng (lần chạy đầu), khác phiên bản layout (`v1 -> v2`) hoặc dữ liệu hỏng,
 *   hàm tự khởi tạo kho mới, sinh `master_secret` 32-byte từ Hardware TRNG, đặt `sign_count = 0U`,
 *   `pin_set = 0U`, `pin_retries = CRYPTO_PIN_MAX_RETRIES (8U)` và ghi xuống Flash.
 *
 * @return app_err_t `APP_ERR_OK` nếu sẵn sàng hoạt động, `APP_ERR_CRYPTO` nếu lỗi TRNG/Flash.
 */
static app_err_t crypto_hal_init(void) {
    uint8_t calc_checksum[CRYPTO_SHA256_DIGEST_SIZE];
    app_err_t err = APP_ERR_OK;
    bool store_valid = false;

    if (s_initialized) {
        return APP_ERR_OK;
    }

    crypto_store_load_from_flash();

    if ((s_store.magic == CRYPTO_STORE_MAGIC) && (s_store.version == CRYPTO_STORE_VERSION)) {
        err = crypto_store_compute_checksum(&s_store, calc_checksum);
        if ((err == APP_ERR_OK) &&
            crypto_const_time_eq(calc_checksum, s_store.checksum, CRYPTO_SHA256_DIGEST_SIZE)) {
            store_valid = true;
        }
    }

    mbedtls_platform_zeroize(calc_checksum, sizeof(calc_checksum));

    if (!store_valid) {
        (void)memset(&s_store, 0, sizeof(s_store));
        s_store.magic = CRYPTO_STORE_MAGIC;
        s_store.version = CRYPTO_STORE_VERSION;
        s_store.sign_count = 0U;
        s_store.pin_set = 0U;
        s_store.pin_retries = CRYPTO_PIN_MAX_RETRIES;

        err = crypto_hal_random_bytes(s_store.master_secret, CRYPTO_MASTER_SECRET_SIZE);
        if (err != APP_ERR_OK) {
            return err;
        }

        err = crypto_store_save();
        if (err != APP_ERR_OK) {
            return err;
        }
    }

    s_initialized = true;
    return APP_ERR_OK;
}

/**
 * @brief Cho biết hệ thống đang dùng Secure Element phần cứng (`ATECC608B`) hay nhánh Baseline.
 * @return bool `true` nếu đang chạy `ATECC608B`, `false` nếu đang chạy `RP2350 HW TRNG/SHA-256 + mbedTLS`.
 */
static bool crypto_hal_is_hardware_se_active(void) {
    return crypto_se_is_ready();
}

/**
 * @brief Sinh chuỗi byte ngẫu nhiên từ `ATECC608B` TRNG (nếu sẵn sàng) hoặc `RP2350 Hardware TRNG`.
 *
 * @details
 * Mỗi lần gọi `get_rand_64()` thu được 8 bytes entropy phần cứng, sau đó tách dần từng byte
 * bằng phép dịch bit và mặt nạ `0xFFULL` thay vì ép kiểu con trỏ sang `uint64_t *` nhằm tuân thủ
 * `MISRA-C:2012 Rule 11.3` (tránh lỗi căn chỉnh bộ nhớ khi `out_buf` ở địa chỉ lẻ hoặc `len % 8 != 0`).
 *
 * @param[out] out_buf Bộ đệm đích nhận các byte ngẫu nhiên.
 * @param[in]  len     Số byte ngẫu nhiên cần sinh.
 * @return app_err_t `APP_ERR_OK` nếu thành công, `APP_ERR_INVALID_PARAM` nếu `out_buf == NULL`.
 */
static app_err_t crypto_hal_random_bytes(uint8_t *out_buf, size_t len) {
    if(out_buf==NULL) {
        return APP_ERR_INVALID_PARAM;
    }

    if(len==0U) {
        return APP_ERR_OK;
    }

    size_t offset = 0U;

    if (crypto_se_is_ready()) {
        uint8_t se_chunk[ATECC608_RANDOM_SIZE];
        while (offset < len) {
            if (atecc608_random(s_se_dev, se_chunk) != APP_ERR_OK) {
                break;
            }
            size_t copy_len = len - offset;
            if (copy_len > ATECC608_RANDOM_SIZE) {
                copy_len = ATECC608_RANDOM_SIZE;
            }
            (void)memcpy(&out_buf[offset], se_chunk, copy_len);
            offset += copy_len;
        }
        mbedtls_platform_zeroize(se_chunk, sizeof(se_chunk));
        if (offset == len) {
            return APP_ERR_OK;
        }
    }

    while(offset<len) {
        uint64_t rnd = get_rand_64();
        
        size_t chunk = len-offset;
        if(chunk>8U) {
            chunk = 8U;
        }

        for(size_t i=0U; i<chunk; i++){
            out_buf[offset + i] = (uint8_t)((rnd >> (i * 8U)) & 0xFFULL);
        }
        offset += chunk;
    }

    return APP_ERR_OK;
}

/**
 * @brief Tính mã băm một chiều `SHA-256` (32 bytes) bằng bộ tăng tốc phần cứng trên silicon `RP2350`.
 *
 * @details
 * - Cấu hình `SHA256_BIG_ENDIAN` để khớp thứ tự byte chuẩn của giao thức FIDO2/WebAuthn.
 * - Truyền `use_dma = false` để không chiếm dụng kênh DMA cho các bản tin ngắn.
 * - Luôn gọi `pico_sha256_finish()` để nhả khóa phần cứng SHA-256 và dùng `mbedtls_platform_zeroize()`
 *   xóa đệm kết quả tạm trên stack (chống trình biên dịch `-O2` tối ưu bỏ qua lệnh xóa).
 *
 * @param[in]  data       Dữ liệu cần băm (chỉ hợp lệ là `NULL` khi `len == 0U`).
 * @param[in]  len        Độ dài dữ liệu tính bằng byte.
 * @param[out] out_digest Mảng nhận kết quả băm đúng 32 bytes.
 * @return app_err_t `APP_ERR_OK` nếu thành công, `APP_ERR_INVALID_PARAM` hoặc `APP_ERR_CRYPTO` nếu lỗi.
 */
static app_err_t crypto_hal_sha256(const uint8_t *data, size_t len,
                                   uint8_t out_digest[CRYPTO_SHA256_DIGEST_SIZE]){
    if((out_digest == NULL) || ((data == NULL) && (len != 0U))){
        return APP_ERR_INVALID_PARAM;
    }

    pico_sha256_state_t state;
    sha256_result_t result;

    int pico_rc = pico_sha256_start_blocking(&state, SHA256_BIG_ENDIAN, false);
    if(pico_rc != PICO_OK) {
        return APP_ERR_CRYPTO;
    }

    if((data != NULL) && (len != 0U)) {
        pico_sha256_update_blocking(&state, data, len);
    }

    pico_sha256_finish(&state, &result);
    (void)memcpy(out_digest, result.bytes, CRYPTO_SHA256_DIGEST_SIZE);
    mbedtls_platform_zeroize(result.bytes, sizeof(result.bytes));

    return APP_ERR_OK;
}


/**
 * @brief Tính mã xác thực thông điệp `HMAC-SHA256` theo chuẩn `RFC 2104`.
 *
 * @details
 * Công thức: `HMAC(K, m) = SHA256((K' ^ opad) || SHA256((K' ^ ipad) || m))`, trong đó:
 * - Nếu `key_len > 64B`, băm khóa bằng `crypto_hal_sha256()` xuống `32B` rồi đệm `0x00U` đủ `64B`.
 * - Stream hai lượt (`ipad = 0x36U`, `opad = 0x5CU`) trực tiếp qua `pico_sha256_update_blocking()`
 *   để tiết kiệm Stack ($O(1)$ RAM) thay vì cấp phát mảng ghép nối lớn.
 * - Mọi bộ đệm trung gian chứa khóa (`key_block`, `ipad`, `opad`, `inner_result`, `outer_result`)
 *   đều được xóa sạch bằng `mbedtls_platform_zeroize()` trên cả nhánh thành công lẫn nhánh lỗi.
 *
 * @param[in]  key      Khóa bí mật đầu vào.
 * @param[in]  key_len  Độ dài khóa bí mật (bytes).
 * @param[in]  data     Dữ liệu cần xác thực.
 * @param[in]  data_len Độ dài dữ liệu (bytes).
 * @param[out] out_mac  Mảng nhận kết quả MAC đúng 32 bytes.
 * @return app_err_t `APP_ERR_OK` nếu thành công, `APP_ERR_INVALID_PARAM` hoặc `APP_ERR_CRYPTO` nếu lỗi.
 */
static app_err_t crypto_hal_hmac_sha256(const uint8_t *key, size_t key_len,
                                        const uint8_t *data, size_t data_len,
                                        uint8_t out_mac[CRYPTO_SHA256_DIGEST_SIZE]) {
    if((out_mac == NULL) || ((key == NULL) && (key_len != 0U)) || ((data == NULL) && (data_len != 0U))) {
        return APP_ERR_INVALID_PARAM;
    }

    uint8_t key_block[CRYPTO_SHA256_BLOCK_SIZE];
    (void)memset(key_block, 0, sizeof(key_block));
    if(key_len > CRYPTO_SHA256_BLOCK_SIZE) {
        app_err_t err = crypto_hal_sha256(key, key_len, key_block);
        if(err!=APP_ERR_OK) {
            mbedtls_platform_zeroize(key_block, sizeof(key_block));
            return err;
        }
    } else if(key_len != 0U) { 
        (void)memcpy(key_block, key, key_len);
    } else {
        /* Khóa rỗng 0 byte */ 
    }

    uint8_t ipad[CRYPTO_SHA256_BLOCK_SIZE];
    uint8_t opad[CRYPTO_SHA256_BLOCK_SIZE];

    for (size_t i = 0U; i < CRYPTO_SHA256_BLOCK_SIZE; i++) {
        ipad[i] = (uint8_t)(key_block[i] ^ 0x36U);
        opad[i] = (uint8_t)(key_block[i] ^ 0x5CU);
    }

    sha256_result_t inner_result;
    (void)memset(inner_result.bytes, 0, sizeof(inner_result.bytes));
    pico_sha256_state_t inner_state;

    int inner_pico_rc = pico_sha256_start_blocking(&inner_state, SHA256_BIG_ENDIAN, false);
    if(inner_pico_rc != PICO_OK) {
        mbedtls_platform_zeroize(key_block, sizeof(key_block));
        mbedtls_platform_zeroize(ipad, sizeof(ipad));
        mbedtls_platform_zeroize(opad, sizeof(opad));
        return APP_ERR_CRYPTO;
    }

    pico_sha256_update_blocking(&inner_state, ipad, CRYPTO_SHA256_BLOCK_SIZE);
    if ((data != NULL) && (data_len != 0U)) {
        pico_sha256_update_blocking(&inner_state, data, data_len);
    }

    pico_sha256_finish(&inner_state, &inner_result);


    sha256_result_t outer_result;
    (void)memset(outer_result.bytes, 0, sizeof(outer_result.bytes));
    pico_sha256_state_t outer_state;

    int outer_pico_rc = pico_sha256_start_blocking(&outer_state, SHA256_BIG_ENDIAN, false);
    if(outer_pico_rc != PICO_OK) {
        mbedtls_platform_zeroize(key_block, sizeof(key_block));
        mbedtls_platform_zeroize(ipad, sizeof(ipad));
        mbedtls_platform_zeroize(opad, sizeof(opad));
        mbedtls_platform_zeroize(inner_result.bytes, sizeof(inner_result.bytes));
        return APP_ERR_CRYPTO;
    }

    pico_sha256_update_blocking(&outer_state, opad, CRYPTO_SHA256_BLOCK_SIZE);
    pico_sha256_update_blocking(&outer_state, inner_result.bytes, CRYPTO_SHA256_DIGEST_SIZE);

    pico_sha256_finish(&outer_state, &outer_result);
    (void)memcpy(out_mac, outer_result.bytes, CRYPTO_SHA256_DIGEST_SIZE);

    mbedtls_platform_zeroize(key_block, sizeof(key_block));
    mbedtls_platform_zeroize(ipad, sizeof(ipad));
    mbedtls_platform_zeroize(opad, sizeof(opad));
    mbedtls_platform_zeroize(inner_result.bytes, sizeof(inner_result.bytes));
    mbedtls_platform_zeroize(outer_result.bytes, sizeof(outer_result.bytes));

    return APP_ERR_OK;
}

/**
 * @brief Tăng đơn điệu (+1) bộ đếm chữ ký `signCount` và lưu bền vững xuống QSPI Flash.
 *
 * @details
 * Bộ đếm `signCount` giúp website phát hiện khóa bị nhân bản (cloning) khi giá trị mới không
 * lớn hơn lần đăng nhập trước. Nếu ghi Flash thất bại, giá trị trên RAM sẽ được hoàn trả về
 * `prev_count` để giữ đồng bộ tuyệt đối giữa SRAM và Flash.
 *
 * @param[out] out_count Con trỏ nhận giá trị `signCount` mới sau khi đã tăng và lưu Flash.
 * @return app_err_t `APP_ERR_OK` nếu thành công, `APP_ERR_NOT_READY`, `APP_ERR_INVALID_PARAM`,
 *                   `APP_ERR_OVERFLOW` hoặc `APP_ERR_CRYPTO` nếu lỗi.
 */
static app_err_t crypto_hal_next_sign_count(uint32_t *out_count) {
    app_err_t err = APP_ERR_OK;
    uint32_t prev_count = 0U;

    if (!s_initialized) {
        return APP_ERR_NOT_READY;
    }
    if (out_count == NULL) {
        return APP_ERR_INVALID_PARAM;
    }

    /* Phase 2B: Nếu ATECC608B đã sẵn sàng, tăng Counter 0 phần cứng (0 lần ghi Flash!) */
    if (crypto_se_is_ready()) {
        err = atecc608_counter_inc(s_se_dev, 0U, out_count);
        if (err == APP_ERR_OK) {
            return APP_ERR_OK;
        }
    }

    if (s_store.sign_count == UINT32_MAX) {
        return APP_ERR_OVERFLOW;
    }

    prev_count = s_store.sign_count;
    s_store.sign_count = prev_count + 1U;

    err = crypto_store_save();
    if (err != APP_ERR_OK) {
        s_store.sign_count = prev_count;
        return err;
    }

    *out_count = s_store.sign_count;
    return APP_ERR_OK;
}

/**
 * @brief Xóa toàn bộ Resident Keys, xóa ClientPIN, đặt lại `sign_count = 0U` và xoay vòng `master_secret`.
 *
 * @details
 * - Sinh `new_secret` (32 bytes) bằng TRNG trước khi chạm vào `s_store` để tránh cấp phát bản sao
 *   `crypto_flash_store_t` (4.6 KB) lên stack (vì stack mặc định của RP2350 chỉ có 2 KB).
 * - Đặt lại `pin_set = 0U`, `pin_retries = CRYPTO_PIN_MAX_RETRIES (8U)` và xóa sạch `pin_hash`
 *   theo đúng đặc tả `authenticatorReset (0x07)`.
 * - Khi xoay vòng `master_secret` mới, toàn bộ các khóa Non-Resident Key Wrapping cũ lập tức bị
 *   vô hiệu hóa hoàn toàn.
 * - Nếu `crypto_store_save()` thất bại trước khi ghi Flash, gọi `crypto_store_load_from_flash()`
 *   để khôi phục bản hợp lệ trước đó từ QSPI Flash.
 *
 * @return app_err_t `APP_ERR_OK` nếu xóa và lưu Flash thành công.
 */
static app_err_t crypto_hal_reset_all_credentials(void) {
    uint8_t new_secret[CRYPTO_MASTER_SECRET_SIZE];
    app_err_t err = APP_ERR_OK;

    if (!s_initialized) {
        return APP_ERR_NOT_READY;
    }

    err = crypto_hal_random_bytes(new_secret, CRYPTO_MASTER_SECRET_SIZE);
    if (err != APP_ERR_OK) {
        mbedtls_platform_zeroize(new_secret, sizeof(new_secret));
        return err;
    }

    mbedtls_platform_zeroize(s_store.rk_slots, sizeof(s_store.rk_slots));
    s_store.sign_count = 0U;
    s_store.pin_set = 0U;
    s_store.pin_retries = CRYPTO_PIN_MAX_RETRIES;
    mbedtls_platform_zeroize(s_store.pin_hash, sizeof(s_store.pin_hash));
    (void)memcpy(s_store.master_secret, new_secret, CRYPTO_MASTER_SECRET_SIZE);
    mbedtls_platform_zeroize(new_secret, sizeof(new_secret));

    err = crypto_store_save();
    if (err != APP_ERR_OK) {
        crypto_store_load_from_flash();
    }

    return err;
}

/**
 * @brief Sinh mới cặp khóa `ECC P-256` và bản ghi Credential cho lệnh `authenticatorMakeCredential (0x01)`.
 * @param[in]  rp_id_hash   Mã băm `SHA-256(rp.id)` 32 bytes gắn khóa với đúng tên miền website.
 * @param[in]  user_id      Mảng định danh người dùng `user.id` (có thể `NULL` nếu `user_id_len == 0U`).
 * @param[in]  user_id_len  Độ dài `user_id` tính bằng bytes (`<= CRYPTO_USER_ID_MAX_LEN`).
 * @param[in]  user_name    Chuỗi tên đăng nhập `user.name` (có thể `NULL`).
 * @param[in]  resident_key `true` để lưu Resident Key xuống Flash/SE; `false` để dùng Key Wrapping.
 * @param[out] out_record   Cấu trúc nhận bản ghi Credential vừa tạo (chỉ gồm thông tin công khai).
 * @return app_err_t `APP_ERR_OK` nếu thành công, `APP_ERR_OVERFLOW` nếu hết 14 khe RK, hoặc mã lỗi khác.
 *
 * @details
 * - Nếu `resident_key == true`: quét 14 khe; nếu trùng `(rp_id_hash, user_id)` thì ghi đè theo
 *   chuẩn WebAuthn, ngược lại chọn khe trống đầu tiên (`APP_ERR_OVERFLOW` nếu đầy) và lưu Flash.
 * - Nếu `resident_key == false`: sinh `nonce (16B)`, dẫn xuất `priv_key` bằng `HMAC("KEY")` và
 *   tính `tag (16B)` bằng `HMAC("TAG")` ghép thành `cred_id (32B)` — không tốn slot và không ghi Flash.
 */
static app_err_t crypto_hal_generate_credential(
    const uint8_t rp_id_hash[CRYPTO_SHA256_DIGEST_SIZE],
    const uint8_t *user_id,
    uint8_t user_id_len,
    const char *user_name,
    bool resident_key,
    crypto_credential_record_t *out_record)
{
    uint8_t priv_key[CRYPTO_P256_PRIVKEY_SIZE];
    uint8_t pubkey_xy[CRYPTO_P256_PUBKEY_SIZE];
    app_err_t err = APP_ERR_CRYPTO;
    uint8_t attempt = 0U;

    if (!s_initialized) {
        return APP_ERR_NOT_READY;
    }
    if ((rp_id_hash == NULL) || (out_record == NULL) ||
        ((user_id == NULL) && (user_id_len != 0U)) ||
        (user_id_len > CRYPTO_USER_ID_MAX_LEN)) {
        return APP_ERR_INVALID_PARAM;
    }

    (void)memset(priv_key, 0, sizeof(priv_key));
    (void)memset(pubkey_xy, 0, sizeof(pubkey_xy));

    if (resident_key) {
        uint8_t slot_idx = 0U;
        uint8_t target_slot = CRYPTO_MAX_RK_SLOTS;
        uint8_t free_slot = CRYPTO_MAX_RK_SLOTS;
        crypto_rk_slot_t *dst_slot = NULL;
        bool key_ok = false;

        for (slot_idx = 0U; slot_idx < CRYPTO_MAX_RK_SLOTS; slot_idx++) {
            const crypto_rk_slot_t *cur = &s_store.rk_slots[slot_idx];

            if (cur->in_use == 0U) {
                if (free_slot == CRYPTO_MAX_RK_SLOTS) {
                    free_slot = slot_idx;
                }
            } else if ((cur->user_id_len == user_id_len) &&
                       crypto_const_time_eq(cur->rp_id_hash, rp_id_hash, CRYPTO_SHA256_DIGEST_SIZE) &&
                       ((user_id_len == 0U) ||
                        crypto_const_time_eq(cur->user_id, user_id, user_id_len))) {
                target_slot = slot_idx;
                break;
            } else {
                /* Khe đang chứa tài khoản khác */
            }
        }

        if (target_slot == CRYPTO_MAX_RK_SLOTS) {
            target_slot = free_slot;
        }
        if (target_slot >= CRYPTO_MAX_RK_SLOTS) {
            return APP_ERR_OVERFLOW;
        }

        if (crypto_se_is_ready()) {
            /* Phase 2B: Sinh khóa trực tiếp trong Slot (1..14) của ATECC608B; khóa riêng không rời chip */
            err = atecc608_genkey(s_se_dev, (uint8_t)(target_slot + 1U), pubkey_xy);
            if (err != APP_ERR_OK) {
                return err;
            }
            (void)memset(priv_key, 0, sizeof(priv_key));
        } else {
            for (attempt = 0U; attempt < CRYPTO_KEYGEN_MAX_RETRIES; attempt++) {
                err = crypto_hal_random_bytes(priv_key, CRYPTO_P256_PRIVKEY_SIZE);
                if (err != APP_ERR_OK) {
                    break;
                }
                err = crypto_p256_derive_pubkey(priv_key, pubkey_xy);
                if (err == APP_ERR_OK) {
                    key_ok = true;
                    break;
                }
            }

            if (!key_ok) {
                mbedtls_platform_zeroize(priv_key, sizeof(priv_key));
                return (err != APP_ERR_OK) ? err : APP_ERR_CRYPTO;
            }
        }

        dst_slot = &s_store.rk_slots[target_slot];
        s_slot_backup = *dst_slot;

        (void)memset(dst_slot, 0, sizeof(*dst_slot));
        err = crypto_hal_random_bytes(dst_slot->cred_id, CRYPTO_RK_CRED_ID_SIZE);
        if (err == APP_ERR_OK) {
            dst_slot->in_use = 1U;
            dst_slot->cred_id_len = CRYPTO_RK_CRED_ID_SIZE;
            dst_slot->user_id_len = user_id_len;
            (void)memcpy(dst_slot->rp_id_hash, rp_id_hash, CRYPTO_SHA256_DIGEST_SIZE);
            if ((user_id != NULL) && (user_id_len != 0U)) {
                (void)memcpy(dst_slot->user_id, user_id, user_id_len);
            }
            crypto_copy_user_name(dst_slot->user_name, user_name);
            (void)memcpy(dst_slot->priv_key, priv_key, CRYPTO_P256_PRIVKEY_SIZE);
            (void)memcpy(dst_slot->pubkey_xy, pubkey_xy, CRYPTO_P256_PUBKEY_SIZE);

            err = crypto_store_save();
        }

        if (err != APP_ERR_OK) {
            *dst_slot = s_slot_backup;
            mbedtls_platform_zeroize(&s_slot_backup, sizeof(s_slot_backup));
            mbedtls_platform_zeroize(priv_key, sizeof(priv_key));
            return err;
        }

        mbedtls_platform_zeroize(&s_slot_backup, sizeof(s_slot_backup));
        crypto_fill_record_from_slot(target_slot, out_record);
        mbedtls_platform_zeroize(priv_key, sizeof(priv_key));
        return APP_ERR_OK;
    } else {
        uint8_t nonce[CRYPTO_WRAP_NONCE_SIZE];
        uint8_t tag[CRYPTO_WRAP_TAG_SIZE];
        bool key_ok = false;

        (void)memset(nonce, 0, sizeof(nonce));
        (void)memset(tag, 0, sizeof(tag));

        for (attempt = 0U; attempt < CRYPTO_KEYGEN_MAX_RETRIES; attempt++) {
            err = crypto_hal_random_bytes(nonce, CRYPTO_WRAP_NONCE_SIZE);
            if (err != APP_ERR_OK) {
                break;
            }
            err = crypto_derive_wrapped_privkey(rp_id_hash, nonce, priv_key);
            if (err != APP_ERR_OK) {
                break;
            }
            err = crypto_p256_derive_pubkey(priv_key, pubkey_xy);
            if (err == APP_ERR_OK) {
                key_ok = true;
                break;
            }
        }

        if (key_ok) {
            err = crypto_compute_wrap_tag(rp_id_hash, nonce, tag);
        } else if (err == APP_ERR_OK) {
            err = APP_ERR_CRYPTO;
        } else {
            /* Giữ nguyên mã lỗi đã phát sinh */
        }

        if (err == APP_ERR_OK) {
            (void)memset(out_record, 0, sizeof(*out_record));
            (void)memcpy(out_record->cred_id, nonce, CRYPTO_WRAP_NONCE_SIZE);
            (void)memcpy(&out_record->cred_id[CRYPTO_WRAP_NONCE_SIZE], tag, CRYPTO_WRAP_TAG_SIZE);
            out_record->cred_id_len = CRYPTO_WRAP_CRED_ID_SIZE;
            (void)memcpy(out_record->rp_id_hash, rp_id_hash, CRYPTO_SHA256_DIGEST_SIZE);
            out_record->user_id_len = user_id_len;
            if ((user_id != NULL) && (user_id_len != 0U)) {
                (void)memcpy(out_record->user_id, user_id, user_id_len);
            }
            crypto_copy_user_name(out_record->user_name, user_name);
            (void)memcpy(out_record->pubkey_xy, pubkey_xy, CRYPTO_P256_PUBKEY_SIZE);
            out_record->slot_or_wrap_idx = CRYPTO_WRAP_IDX_MARKER;
            out_record->is_resident = false;
        }

        mbedtls_platform_zeroize(nonce, sizeof(nonce));
        mbedtls_platform_zeroize(tag, sizeof(tag));
        mbedtls_platform_zeroize(priv_key, sizeof(priv_key));
        return err;
    }
}

/**
 * @brief Tra cứu bản ghi Credential khớp với `rp_id_hash` và/hoặc `cred_id` (hỗ trợ cả RK và Key Wrapping).
 * @param[in]  rp_id_hash     Mã băm `SHA-256(rp.id)` 32 bytes của website đang đăng nhập.
 * @param[in]  cred_id        Mảng Credential ID từ `allowList` (truyền `NULL` nếu quét Passkey/RK).
 * @param[in]  cred_id_len    Độ dài `cred_id` tính bằng bytes (`0U` nếu `cred_id == NULL`).
 * @param[in]  start_index    Chỉ số slot bắt đầu quét (`0U` cho lần gọi đầu tiên).
 * @param[out] out_next_index Con trỏ nhận chỉ số slot kế tiếp để quét tiếp (có thể `NULL`).
 * @param[out] out_record     Cấu trúc nhận bản ghi Credential tìm thấy.
 * @return app_err_t `APP_ERR_OK` nếu tìm thấy, `APP_ERR_NOT_FOUND` nếu không có bản ghi khớp.
 * @details Khi `cred_id == NULL`, quét tuần tự các Resident Key từ `start_index` và cập nhật
 *          `out_next_index` để phục vụ lệnh `authenticatorGetNextAssertion (0x08)`.
 */
static app_err_t crypto_hal_find_credential(
    const uint8_t rp_id_hash[CRYPTO_SHA256_DIGEST_SIZE],
    const uint8_t *cred_id,
    uint8_t cred_id_len,
    uint16_t start_index,
    uint16_t *out_next_index,
    crypto_credential_record_t *out_record)
{
    uint16_t idx = 0U;

    if (!s_initialized) {
        return APP_ERR_NOT_READY;
    }
    if ((rp_id_hash == NULL) || (out_record == NULL) ||
        ((cred_id == NULL) && (cred_id_len != 0U)) ||
        (cred_id_len > CRYPTO_CRED_ID_MAX_SIZE)) {
        return APP_ERR_INVALID_PARAM;
    }

    for (idx = start_index; idx < (uint16_t)CRYPTO_MAX_RK_SLOTS; idx++) {
        const crypto_rk_slot_t *slot = &s_store.rk_slots[idx];

        if ((slot->in_use == 0U) ||
            !crypto_const_time_eq(slot->rp_id_hash, rp_id_hash, CRYPTO_SHA256_DIGEST_SIZE)) {
            continue;
        }

        if ((cred_id == NULL) || (cred_id_len == 0U) ||
            ((slot->cred_id_len == cred_id_len) &&
             crypto_const_time_eq(slot->cred_id, cred_id, cred_id_len))) {
            crypto_fill_record_from_slot((uint8_t)idx, out_record);
            if (out_next_index != NULL) {
                *out_next_index = (uint16_t)(idx + 1U);
            }
            return APP_ERR_OK;
        }
    }

    if ((start_index == 0U) && (cred_id != NULL) && (cred_id_len == CRYPTO_WRAP_CRED_ID_SIZE)) {
        uint8_t expected_tag[CRYPTO_WRAP_TAG_SIZE];
        uint8_t priv_key[CRYPTO_P256_PRIVKEY_SIZE];
        uint8_t pubkey_xy[CRYPTO_P256_PUBKEY_SIZE];
        app_err_t err = APP_ERR_OK;

        err = crypto_compute_wrap_tag(rp_id_hash, cred_id, expected_tag);
        if ((err == APP_ERR_OK) &&
            crypto_const_time_eq(expected_tag, &cred_id[CRYPTO_WRAP_NONCE_SIZE], CRYPTO_WRAP_TAG_SIZE)) {
            err = crypto_derive_wrapped_privkey(rp_id_hash, cred_id, priv_key);
            if (err == APP_ERR_OK) {
                err = crypto_p256_derive_pubkey(priv_key, pubkey_xy);
            }
            if (err == APP_ERR_OK) {
                (void)memset(out_record, 0, sizeof(*out_record));
                (void)memcpy(out_record->cred_id, cred_id, CRYPTO_WRAP_CRED_ID_SIZE);
                out_record->cred_id_len = CRYPTO_WRAP_CRED_ID_SIZE;
                (void)memcpy(out_record->rp_id_hash, rp_id_hash, CRYPTO_SHA256_DIGEST_SIZE);
                (void)memcpy(out_record->pubkey_xy, pubkey_xy, CRYPTO_P256_PUBKEY_SIZE);
                out_record->slot_or_wrap_idx = CRYPTO_WRAP_IDX_MARKER;
                out_record->is_resident = false;

                if (out_next_index != NULL) {
                    *out_next_index = (uint16_t)CRYPTO_MAX_RK_SLOTS;
                }
            }

            mbedtls_platform_zeroize(expected_tag, sizeof(expected_tag));
            mbedtls_platform_zeroize(priv_key, sizeof(priv_key));
            return err;
        }

        mbedtls_platform_zeroize(expected_tag, sizeof(expected_tag));
    }

    if (out_next_index != NULL) {
        *out_next_index = (uint16_t)CRYPTO_MAX_RK_SLOTS;
    }
    return APP_ERR_NOT_FOUND;
}

/**
 * @brief Ký `ECDSA P-256` lên bản băm 32-byte bằng khóa bí mật gắn với bản ghi `record`.
 * @param[in]  record      Bản ghi Credential đã được xác định từ `find_credential()`.
 * @param[in]  digest      Bản băm `SHA-256(authData || clientDataHash)` dài đúng 32 bytes.
 * @param[out] out_raw_sig Mảng 64 bytes nhận chữ ký thô `R (32B) || S (32B)`.
 * @return app_err_t `APP_ERR_OK` nếu ký thành công, `APP_ERR_NOT_FOUND` nếu khóa không hợp lệ.
 * @details Với khóa Non-Resident, luôn xác thực lại `tag` bằng thời gian hằng trước khi dẫn xuất
 *          `priv_key` để ký, và gọi `mbedtls_platform_zeroize()` xóa ngay khóa bí mật khỏi RAM.
 */
static app_err_t crypto_hal_sign_with_credential(
    const crypto_credential_record_t *record,
    const uint8_t digest[CRYPTO_SHA256_DIGEST_SIZE],
    uint8_t out_raw_sig[CRYPTO_P256_RAW_SIG_SIZE])
{
    if (!s_initialized) {
        return APP_ERR_NOT_READY;
    }
    if ((record == NULL) || (digest == NULL) || (out_raw_sig == NULL)) {
        return APP_ERR_INVALID_PARAM;
    }

    if (record->is_resident) {
        uint8_t slot_idx = record->slot_or_wrap_idx;
        const crypto_rk_slot_t *slot = NULL;

        if (slot_idx >= CRYPTO_MAX_RK_SLOTS) {
            return APP_ERR_INVALID_PARAM;
        }

        slot = &s_store.rk_slots[slot_idx];
        if ((slot->in_use == 0U) ||
            (slot->cred_id_len != record->cred_id_len) ||
            !crypto_const_time_eq(slot->rp_id_hash, record->rp_id_hash, CRYPTO_SHA256_DIGEST_SIZE) ||
            !crypto_const_time_eq(slot->cred_id, record->cred_id, record->cred_id_len)) {
            return APP_ERR_NOT_FOUND;
        }

        if (crypto_se_is_ready()) {
            return atecc608_sign(s_se_dev, (uint8_t)(slot_idx + 1U), digest, out_raw_sig);
        }

        return crypto_p256_sign_digest(slot->priv_key, digest, out_raw_sig);
    } else {
        uint8_t expected_tag[CRYPTO_WRAP_TAG_SIZE];
        uint8_t priv_key[CRYPTO_P256_PRIVKEY_SIZE];
        app_err_t err = APP_ERR_OK;

        if (record->cred_id_len != CRYPTO_WRAP_CRED_ID_SIZE) {
            return APP_ERR_INVALID_PARAM;
        }

        err = crypto_compute_wrap_tag(record->rp_id_hash, record->cred_id, expected_tag);
        if (err != APP_ERR_OK) {
            mbedtls_platform_zeroize(expected_tag, sizeof(expected_tag));
            return err;
        }

        if (!crypto_const_time_eq(expected_tag,
                                  &record->cred_id[CRYPTO_WRAP_NONCE_SIZE],
                                  CRYPTO_WRAP_TAG_SIZE)) {
            mbedtls_platform_zeroize(expected_tag, sizeof(expected_tag));
            return APP_ERR_NOT_FOUND;
        }
        mbedtls_platform_zeroize(expected_tag, sizeof(expected_tag));

        err = crypto_derive_wrapped_privkey(record->rp_id_hash, record->cred_id, priv_key);
        if (err == APP_ERR_OK) {
            err = crypto_p256_sign_digest(priv_key, digest, out_raw_sig);
        }

        mbedtls_platform_zeroize(priv_key, sizeof(priv_key));
        return err;
    }
}

/*--------------------------------------------------------------------
 * PHẦN MỞ RỘNG CLIENTPIN (0x06) — ECDH P-256, AES-256-CBC & PIN FLASH v2
 *--------------------------------------------------------------------*/

/**
 * @brief Sinh cặp khóa tạm `ECDH P-256` phục vụ lệnh `getKeyAgreement (0x02)` trong `ClientPIN`.
 *
 * @details
 * - Sử dụng `mbedtls_ecdh_gen_public()` kết hợp nguồn entropy phần cứng `crypto_mbedtls_rng` để sinh
 *   cặp khóa `(d, Q = d * G)` hợp lệ trên đường cong chuẩn `SECP256R1`.
 * - Kiểm tra điểm công khai khác điểm vô cực (`mbedtls_ecp_is_zero(&q_pt) == 0`) trước khi xuất
 *   tọa độ Big-Endian `d (32B)` và `X (32B) || Y (32B)`.
 * - Tuân thủ `MISRA-C:2012 Rule 15.1`: không dùng `goto`; mọi đường lỗi đều xóa trắng bộ đệm
 *   đầu ra và giải phóng toàn bộ ngữ cảnh `mbedTLS` trước khi thoát hàm.
 *
 * @param[out] out_priv      Bộ đệm 32 bytes nhận khóa bí mật tạm `d`.
 * @param[out] out_pubkey_xy Bộ đệm 64 bytes nhận khóa công khai `X [0..31] || Y [32..63]`.
 * @return app_err_t `APP_ERR_OK` nếu sinh khóa thành công, `APP_ERR_INVALID_PARAM` hoặc `APP_ERR_CRYPTO` nếu lỗi.
 */
static app_err_t crypto_hal_ecdh_keygen(
    uint8_t out_priv[CRYPTO_P256_PRIVKEY_SIZE],
    uint8_t out_pubkey_xy[CRYPTO_P256_PUBKEY_SIZE])
{
    mbedtls_ecp_group grp;
    mbedtls_mpi d_mpi;
    mbedtls_ecp_point q_pt;
    int mbed_rc = 0;
    app_err_t err = APP_ERR_CRYPTO;

    if ((out_priv == NULL) || (out_pubkey_xy == NULL)) {
        return APP_ERR_INVALID_PARAM;
    }

    mbedtls_ecp_group_init(&grp);
    mbedtls_mpi_init(&d_mpi);
    mbedtls_ecp_point_init(&q_pt);

    mbed_rc = mbedtls_ecp_group_load(&grp, MBEDTLS_ECP_DP_SECP256R1);
    if (mbed_rc == 0) {
        mbed_rc = mbedtls_ecdh_gen_public(&grp, &d_mpi, &q_pt, &crypto_mbedtls_rng, NULL);
    }
    if ((mbed_rc == 0) && (mbedtls_ecp_is_zero(&q_pt) != 0)) {
        mbed_rc = MBEDTLS_ERR_ECP_INVALID_KEY;
    }
    if (mbed_rc == 0) {
        mbed_rc = mbedtls_mpi_write_binary(&d_mpi, out_priv, CRYPTO_P256_PRIVKEY_SIZE);
    }
    if (mbed_rc == 0) {
        mbed_rc = mbedtls_mpi_write_binary(&q_pt.X, out_pubkey_xy, CRYPTO_P256_COORD_SIZE);
    }
    if (mbed_rc == 0) {
        mbed_rc = mbedtls_mpi_write_binary(&q_pt.Y,
                                           &out_pubkey_xy[CRYPTO_P256_COORD_SIZE],
                                           CRYPTO_P256_COORD_SIZE);
    }

    if (mbed_rc == 0) {
        err = APP_ERR_OK;
    } else {
        mbedtls_platform_zeroize(out_priv, CRYPTO_P256_PRIVKEY_SIZE);
        mbedtls_platform_zeroize(out_pubkey_xy, CRYPTO_P256_PUBKEY_SIZE);
    }

    mbedtls_ecp_point_free(&q_pt);
    mbedtls_mpi_free(&d_mpi);
    mbedtls_ecp_group_free(&grp);
    return err;
}

/**
 * @brief Tính khóa dùng chung `sharedSecret = SHA-256(ECDH_X(priv, peer_pubkey_xy))` theo `pinProtocol = 1`.
 *
 * @details
 * - Kiểm tra `mbedtls_ecp_check_privkey()` cho khóa bí mật `priv` và BẮT BUỘC gọi
 *   `mbedtls_ecp_check_pubkey(&grp, &peer_pt)` trước khi nhân điểm nhằm chống tấn công đường cong
 *   không hợp lệ (**Invalid-Curve Attack**), trả về `APP_ERR_INVALID_PARAM` nếu điểm công khai sai.
 * - Truyền `&crypto_mbedtls_rng` vào `mbedtls_ecdh_compute_shared()` để kích hoạt kỹ thuật blinding
 *   tọa độ chiếu chống tấn công kênh kề công suất.
 * - Theo đặc tả CTAP 2.0 `pinProtocol = 1`, chỉ xuất tọa độ `X` (32B Big-Endian) của điểm chung rồi
 *   băm qua phần cứng `RP2350 SHA-256` thành `sharedSecret` 32B, cuối cùng xóa trắng `z_buf` khỏi stack.
 *
 * @param[in]  priv              Khóa bí mật tạm 32 bytes của thiết bị.
 * @param[in]  peer_pubkey_xy    Khóa công khai 64 bytes (`X || Y`) từ Host (`keyAgreement`).
 * @param[out] out_shared_secret Bộ đệm 32 bytes nhận `sharedSecret`.
 * @return app_err_t `APP_ERR_OK` nếu hợp lệ, `APP_ERR_INVALID_PARAM` nếu điểm công khai sai,
 *                   hoặc `APP_ERR_CRYPTO` nếu lỗi tính toán ECDH/SHA-256.
 */
static app_err_t crypto_hal_ecdh_shared_secret(
    const uint8_t priv[CRYPTO_P256_PRIVKEY_SIZE],
    const uint8_t peer_pubkey_xy[CRYPTO_P256_PUBKEY_SIZE],
    uint8_t out_shared_secret[CRYPTO_SHA256_DIGEST_SIZE])
{
    mbedtls_ecp_group grp;
    mbedtls_ecp_point peer_pt;
    mbedtls_mpi d_mpi;
    mbedtls_mpi z_mpi;
    uint8_t z_buf[CRYPTO_P256_COORD_SIZE];
    int mbed_rc = 0;
    bool pubkey_invalid = false;
    app_err_t err = APP_ERR_CRYPTO;

    if ((priv == NULL) || (peer_pubkey_xy == NULL) || (out_shared_secret == NULL)) {
        return APP_ERR_INVALID_PARAM;
    }

    (void)memset(z_buf, 0, sizeof(z_buf));
    mbedtls_ecp_group_init(&grp);
    mbedtls_ecp_point_init(&peer_pt);
    mbedtls_mpi_init(&d_mpi);
    mbedtls_mpi_init(&z_mpi);

    mbed_rc = mbedtls_ecp_group_load(&grp, MBEDTLS_ECP_DP_SECP256R1);
    if (mbed_rc == 0) {
        mbed_rc = mbedtls_mpi_read_binary(&d_mpi, priv, CRYPTO_P256_PRIVKEY_SIZE);
    }
    if (mbed_rc == 0) {
        mbed_rc = mbedtls_ecp_check_privkey(&grp, &d_mpi);
    }
    if (mbed_rc == 0) {
        mbed_rc = mbedtls_mpi_read_binary(&peer_pt.X, peer_pubkey_xy, CRYPTO_P256_COORD_SIZE);
    }
    if (mbed_rc == 0) {
        mbed_rc = mbedtls_mpi_read_binary(&peer_pt.Y,
                                          &peer_pubkey_xy[CRYPTO_P256_COORD_SIZE],
                                          CRYPTO_P256_COORD_SIZE);
    }
    if (mbed_rc == 0) {
        mbed_rc = mbedtls_mpi_lset(&peer_pt.Z, 1);
    }
    if (mbed_rc == 0) {
        /* Kiểm tra điểm công khai của Host thực sự thuộc SECP256R1 để chống Invalid-Curve Attack */
        mbed_rc = mbedtls_ecp_check_pubkey(&grp, &peer_pt);
        if (mbed_rc != 0) {
            pubkey_invalid = true;
        }
    }
    if (mbed_rc == 0) {
        mbed_rc = mbedtls_ecdh_compute_shared(&grp, &z_mpi, &peer_pt, &d_mpi,
                                              &crypto_mbedtls_rng, NULL);
    }
    if (mbed_rc == 0) {
        mbed_rc = mbedtls_mpi_write_binary(&z_mpi, z_buf, CRYPTO_P256_COORD_SIZE);
    }
    if (mbed_rc == 0) {
        err = crypto_hal_sha256(z_buf, sizeof(z_buf), out_shared_secret);
    }

    if ((err != APP_ERR_OK) && pubkey_invalid) {
        err = APP_ERR_INVALID_PARAM;
    }

    mbedtls_platform_zeroize(z_buf, sizeof(z_buf));
    mbedtls_mpi_free(&z_mpi);
    mbedtls_mpi_free(&d_mpi);
    mbedtls_ecp_point_free(&peer_pt);
    mbedtls_ecp_group_free(&grp);
    return err;
}

/**
 * @brief Mã hóa hoặc giải mã `AES-256-CBC` với `IV = 16 bytes 0x00` chuẩn CTAP 2.0 `pinProtocol = 1`.
 *
 * @details
 * - Đặc tả CTAP 2.0 `pinProtocol = 1` không đệm PKCS#7 nên độ dài `len` bắt buộc là bội số dương của
 *   `16 bytes` (`CRYPTO_AES_BLOCK_SIZE`).
 * - Hàm luôn tạo mảng cục bộ `iv[16]` bằng 0 cho mỗi lần gọi vì `mbedtls_aes_crypt_cbc()` sẽ cập nhật
 *   trực tiếp vector `iv` theo từng khối CBC; sau khi xong luôn xóa sạch `iv` và giải phóng `aes_ctx`.
 *
 * @param[in]  key      Khóa đối xứng AES-256 (32 bytes, thường là `sharedSecret`).
 * @param[in]  encrypt  `true` để mã hóa (Encrypt), `false` để giải mã (Decrypt).
 * @param[in]  in_data  Dữ liệu đầu vào (độ dài `len` là bội số dương của `16U`).
 * @param[in]  len      Kích thước dữ liệu tính bằng bytes.
 * @param[out] out_data Bộ đệm đầu ra kích thước tối thiểu `len` bytes.
 * @return app_err_t `APP_ERR_OK` nếu thành công, `APP_ERR_INVALID_PARAM` nếu tham số/độ dài sai,
 *                   hoặc `APP_ERR_CRYPTO` nếu lỗi thư viện AES.
 */
static app_err_t crypto_hal_aes256_cbc_crypt(
    const uint8_t key[CRYPTO_AES256_KEY_SIZE],
    bool encrypt,
    const uint8_t *in_data,
    size_t len,
    uint8_t *out_data)
{
    mbedtls_aes_context aes_ctx;
    uint8_t iv[CRYPTO_AES_BLOCK_SIZE];
    int mbed_rc = 0;
    app_err_t err = APP_ERR_CRYPTO;

    if ((key == NULL) || (in_data == NULL) || (out_data == NULL) ||
        (len == 0U) || ((len % CRYPTO_AES_BLOCK_SIZE) != 0U)) {
        return APP_ERR_INVALID_PARAM;
    }

    (void)memset(iv, 0, sizeof(iv));
    mbedtls_aes_init(&aes_ctx);

    if (encrypt) {
        mbed_rc = mbedtls_aes_setkey_enc(&aes_ctx, key, (unsigned int)(CRYPTO_AES256_KEY_SIZE * 8U));
    } else {
        mbed_rc = mbedtls_aes_setkey_dec(&aes_ctx, key, (unsigned int)(CRYPTO_AES256_KEY_SIZE * 8U));
    }

    if (mbed_rc == 0) {
        int aes_mode = encrypt ? MBEDTLS_AES_ENCRYPT : MBEDTLS_AES_DECRYPT;
        mbed_rc = mbedtls_aes_crypt_cbc(&aes_ctx, aes_mode, len, iv, in_data, out_data);
    }

    if (mbed_rc == 0) {
        err = APP_ERR_OK;
    }

    mbedtls_platform_zeroize(iv, sizeof(iv));
    mbedtls_aes_free(&aes_ctx);
    return err;
}

/**
 * @brief Đọc trạng thái ClientPIN hiện tại đã lưu bền vững trong vùng nhớ QSPI Flash `s_store`.
 *
 * @param[out] out_pin_set  Nhận `true` nếu thiết bị đã đặt PIN, `false` nếu chưa đặt PIN.
 * @param[out] out_retries  Nhận số lần thử PIN còn lại (`0..CRYPTO_PIN_MAX_RETRIES`, có thể `NULL`).
 * @param[out] out_pin_hash Bộ đệm 16 bytes nhận `LEFT(SHA-256(PIN), 16)` (có thể `NULL`).
 * @return app_err_t `APP_ERR_OK` nếu thành công, `APP_ERR_NOT_READY` nếu HAL chưa khởi tạo,
 *                   `APP_ERR_INVALID_PARAM` nếu `out_pin_set == NULL`.
 */
static app_err_t crypto_hal_pin_get_state(
    bool *out_pin_set,
    uint8_t *out_retries,
    uint8_t out_pin_hash[CRYPTO_PIN_HASH_SIZE])
{
    if (!s_initialized) {
        return APP_ERR_NOT_READY;
    }
    if (out_pin_set == NULL) {
        return APP_ERR_INVALID_PARAM;
    }

    *out_pin_set = (s_store.pin_set != 0U);
    if (out_retries != NULL) {
        *out_retries = s_store.pin_retries;
    }
    if (out_pin_hash != NULL) {
        (void)memcpy(out_pin_hash, s_store.pin_hash, CRYPTO_PIN_HASH_SIZE);
    }

    return APP_ERR_OK;
}

/**
 * @brief Cập nhật trạng thái ClientPIN (`pin_set`, `retries`, `pin_hash[16]`) vào `s_store` và ghi Flash.
 *
 * @details
 * - Kiểm tra `retries <= CRYPTO_PIN_MAX_RETRIES (8U)` và từ chối bật `pin_set = true` lần đầu mà
 *   truyền `pin_hash == NULL`.
 * - Lưu bản sao dự phòng gọn nhẹ 18 bytes (`prev_pin_set`, `prev_retries`, `prev_pin_hash[16]`) trên
 *   stack để khôi phục đồng bộ `s_store` nếu thao tác ghi Flash `crypto_store_save()` thất bại, tránh
 *   cấp phát bản sao toàn bộ struct 4.6 KB lên stack; cuối hàm xóa trắng bản sao dự phòng trên stack.
 *
 * @param[in] pin_set  `true` nếu đã thiết lập PIN; `false` để xóa PIN về trạng thái xuất xưởng.
 * @param[in] retries  Số lần thử PIN còn lại (`<= CRYPTO_PIN_MAX_RETRIES`).
 * @param[in] pin_hash Mảng 16 bytes `LEFT(SHA-256(PIN), 16)` (hoặc `NULL` khi giữ nguyên/xóa PIN).
 * @return app_err_t `APP_ERR_OK` nếu ghi Flash thành công, hoặc mã lỗi `app_err_t` nếu tham số/Flash lỗi.
 */
static app_err_t crypto_hal_pin_set_state(
    bool pin_set,
    uint8_t retries,
    const uint8_t pin_hash[CRYPTO_PIN_HASH_SIZE])
{
    uint8_t prev_pin_set = 0U;
    uint8_t prev_retries = 0U;
    uint8_t prev_pin_hash[CRYPTO_PIN_HASH_SIZE];
    app_err_t err = APP_ERR_OK;

    if (!s_initialized) {
        return APP_ERR_NOT_READY;
    }
    if ((retries > CRYPTO_PIN_MAX_RETRIES) ||
        (pin_set && (s_store.pin_set == 0U) && (pin_hash == NULL))) {
        return APP_ERR_INVALID_PARAM;
    }

    prev_pin_set = s_store.pin_set;
    prev_retries = s_store.pin_retries;
    (void)memcpy(prev_pin_hash, s_store.pin_hash, CRYPTO_PIN_HASH_SIZE);

    s_store.pin_set = pin_set ? 1U : 0U;
    s_store.pin_retries = retries;
    if (!pin_set) {
        mbedtls_platform_zeroize(s_store.pin_hash, sizeof(s_store.pin_hash));
    } else if (pin_hash != NULL) {
        (void)memcpy(s_store.pin_hash, pin_hash, CRYPTO_PIN_HASH_SIZE);
    } else {
        /* Giữ nguyên pin_hash hiện có khi chỉ cập nhật lại bộ đếm retries */
    }

    err = crypto_store_save();
    if (err != APP_ERR_OK) {
        s_store.pin_set = prev_pin_set;
        s_store.pin_retries = prev_retries;
        (void)memcpy(s_store.pin_hash, prev_pin_hash, CRYPTO_PIN_HASH_SIZE);
    }

    mbedtls_platform_zeroize(prev_pin_hash, sizeof(prev_pin_hash));
    return err;
}

/*--------------------------------------------------------------------
 * BẢNG HỢP ĐỒNG TĨNH BẤT BIẾN & HÀM XUẤT GIAO DIỆN
 *--------------------------------------------------------------------*/

static const crypto_if_t s_crypto_hal_if = {
    .init                   = &crypto_hal_init,
    .is_hardware_se_active  = &crypto_hal_is_hardware_se_active,
    .sha256                 = &crypto_hal_sha256,
    .hmac_sha256            = &crypto_hal_hmac_sha256,
    .random_bytes           = &crypto_hal_random_bytes,
    .next_sign_count        = &crypto_hal_next_sign_count,
    .generate_credential    = &crypto_hal_generate_credential,
    .find_credential        = &crypto_hal_find_credential,
    .sign_with_credential   = &crypto_hal_sign_with_credential,
    .reset_all_credentials  = &crypto_hal_reset_all_credentials,
    .ecdh_keygen            = &crypto_hal_ecdh_keygen,
    .ecdh_shared_secret     = &crypto_hal_ecdh_shared_secret,
    .aes256_cbc_crypt       = &crypto_hal_aes256_cbc_crypt,
    .pin_get_state          = &crypto_hal_pin_get_state,
    .pin_set_state          = &crypto_hal_pin_set_state
};

/**
 * @brief Gắn đối tượng chip bảo mật `ATECC608B` đã khởi tạo vào lớp Crypto HAL.
 * @param[in] se_dev Con trỏ tới context `atecc608_t` của `ATECC608B` (có thể `NULL` để tắt SE).
 */
void crypto_hal_attach_se(atecc608_t *se_dev) {
    s_se_dev = se_dev;
}

/**
 * @brief Lấy con trỏ tới bảng hợp đồng mật mã `crypto_if_t` cho tầng `CTAP2`.
 * @return const crypto_if_t* Con trỏ tới struct hằng `s_crypto_hal_if`.
 */
const crypto_if_t *crypto_hal_get_interface(void) {
    return &s_crypto_hal_if;
}


  
