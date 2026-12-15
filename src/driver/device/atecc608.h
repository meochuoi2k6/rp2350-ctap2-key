/**
 * @file atecc608.h
 * @brief Device Driver non-blocking cho chip bảo mật `ATECC608A/ATECC608B` qua hợp đồng `bus_i2c_if_t`.
 *
 * @details
 * - Tuyệt đối không `#include` header của `pico-sdk` hay `TinyUSB` (tuân thủ kiến trúc 5 tầng).
 * - Hỗ trợ callback `yield_cb` trong khi chờ `t_WHI (1500 us)` hoặc chờ chip thực thi lệnh
 *   (`ATCA_GENKEY` lên tới `115 ms`, `ATCA_SIGN` `60 ms`) để `main()` liên tục bơm `tud_task()`
 *   và gửi `CTAPHID_KEEPALIVE` mà không bao giờ làm rớt kết nối USB.
 */

#ifndef ATECC608_H
#define ATECC608_H

#include "app_error.h"
#include "bus_i2c_if.h"
#include "board_bsp_if.h"
#include "atecc608_reg.h"

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/**
 * @brief Kiểu hàm callback nhường CPU cho superloop (`tud_task()` / `KEEPALIVE`) khi chờ ATECC608B.
 * @param[in] yield_ctx Con trỏ ngữ cảnh do người gọi truyền vào khi khởi tạo `atecc608_init()`.
 */
typedef void (*atecc608_yield_fn)(void *yield_ctx);

/**
 * @brief Context Struct lưu trạng thái thiết bị `ATECC608B` (không dùng biến toàn cục).
 */
typedef struct {
    const bus_i2c_if_t   *bus;                            /**< Con trỏ hợp đồng bus I2C */
    const board_bsp_if_t *bsp;                            /**< Con trỏ hợp đồng thời gian ms/us */
    atecc608_yield_fn     yield_cb;                       /**< Callback nhường CPU (có thể NULL) */
    void                 *yield_ctx;                      /**< Ngữ cảnh truyền cho yield_cb */
    uint8_t               i2c_addr;                       /**< Địa chỉ I2C 7-bit (0x60U) */
    uint8_t               revision[ATECC608_REV_SIZE];    /**< 4 bytes Device Revision từ ATCA_INFO */
    uint8_t               serial[ATECC608_SERIAL_SIZE];   /**< 9 bytes Serial Number đọc từ Config Zone */
    bool                  config_locked;                  /**< true nếu Config Zone đã khóa OTP */
    bool                  data_locked;                    /**< true nếu Data/OTP Zone đã khóa OTP */
    bool                  initialized;                    /**< true nếu đã phát hiện & Wake thành công */
} atecc608_t;

/**
 * @brief Tính mã kiểm tra toàn vẹn `CRC-16 (0x8005, bit-reflected)` theo chuẩn Microchip ATECC608B.
 * @param[in]  data    Dữ liệu tính từ byte `Count` tới hết phần `Data` (KHÔNG gồm `WordAddr 0x03`).
 * @param[in]  len     Độ dài dữ liệu cần tính CRC.
 * @param[out] crc_out Mảng 2 bytes nhận CRC-16 theo thứ tự Little-Endian (`LSB` trước, `MSB` sau).
 */
void atecc608_calc_crc16(const uint8_t *data, size_t len, uint8_t crc_out[2]);

/**
 * @brief Khởi tạo driver `ATECC608B`, đánh thức chip, đọc Revision, Serial và trạng thái Lock.
 * @param[out] dev       Con trỏ tới đối tượng ngữ cảnh `atecc608_t` cần khởi tạo.
 * @param[in]  bus       Hợp đồng giao tiếp bus `I2C` (`bus_i2c_if_t`).
 * @param[in]  bsp       Hợp đồng lấy thời gian hệ thống (`get_time_ms` / `get_time_us`).
 * @param[in]  i2c_addr  Địa chỉ I2C 7-bit (`0U` để dùng mặc định `ATECC608_I2C_ADDR_DEFAULT = 0x60U`).
 * @param[in]  yield_cb  Callback nhường CPU khi chờ chip xử lý (có thể `NULL`).
 * @param[in]  yield_ctx Ngữ cảnh truyền kèm khi gọi `yield_cb` (có thể `NULL`).
 * @return app_err_t `APP_ERR_OK` nếu phát hiện và đọc cấu hình chip thành công, ngược lại trả mã lỗi.
 * @note Tuyệt đối KHÔNG gọi lệnh `Lock` ở đây — an toàn 100% cho chip mới mua.
 */
app_err_t atecc608_init(
    atecc608_t *dev,
    const bus_i2c_if_t *bus,
    const board_bsp_if_t *bsp,
    uint8_t i2c_addr,
    atecc608_yield_fn yield_cb,
    void *yield_ctx);

/**
 * @brief Đánh thức `ATECC608B` (Wake pulse >= 60 us + t_WHI 1500 us + kiểm tra `0x04 0x11 0x33 0x43`).
 * @param[in] dev Con trỏ tới đối tượng `atecc608_t` đã cấu hình `bus` và `bsp`.
 * @return app_err_t `APP_ERR_OK` nếu chip phản hồi đúng chuỗi Wake, hoặc `APP_ERR_COMM`/`APP_ERR_TIMEOUT`.
 */
app_err_t atecc608_wake(const atecc608_t *dev);

/**
 * @brief Đưa `ATECC608B` về chế độ Idle (`0x02U`, giữ RNG seed và TempKey).
 * @param[in] dev Con trỏ tới đối tượng `atecc608_t`.
 * @return app_err_t `APP_ERR_OK` nếu gửi byte `0x02U` thành công.
 */
app_err_t atecc608_idle(const atecc608_t *dev);

/**
 * @brief Đưa `ATECC608B` về chế độ Sleep (`0x01U`, tiết kiệm năng lượng).
 * @param[in] dev Con trỏ tới đối tượng `atecc608_t`.
 * @return app_err_t `APP_ERR_OK` nếu gửi byte `0x01U` thành công.
 */
app_err_t atecc608_sleep(const atecc608_t *dev);

/**
 * @brief Gửi lệnh `ATCA_INFO (0x30)` đọc 4 bytes Revision thiết bị.
 * @param[in]  dev     Con trỏ tới đối tượng `atecc608_t`.
 * @param[out] out_rev Mảng 4 bytes nhận mã phiên bản silicon từ `ATECC608B`.
 * @return app_err_t `APP_ERR_OK` nếu đọc thành công.
 */
app_err_t atecc608_info(const atecc608_t *dev, uint8_t out_rev[ATECC608_REV_SIZE]);

/**
 * @brief Đọc 9 bytes Serial Number và trạng thái `config_locked` / `data_locked` từ Config Zone.
 * @param[in]  dev               Con trỏ tới đối tượng `atecc608_t`.
 * @param[out] out_serial        Mảng 9 bytes nhận Serial Number duy nhất của chip.
 * @param[out] out_config_locked Con trỏ nhận cờ `true` nếu Config Zone đã khóa OTP.
 * @param[out] out_data_locked   Con trỏ nhận cờ `true` nếu Data/OTP Zone đã khóa OTP.
 * @return app_err_t `APP_ERR_OK` nếu đọc đủ cả 4 word cấu hình thành công.
 */
app_err_t atecc608_read_config_info(
    const atecc608_t *dev,
    uint8_t out_serial[ATECC608_SERIAL_SIZE],
    bool *out_config_locked,
    bool *out_data_locked);

/**
 * @brief Sinh 32 bytes ngẫu nhiên từ bộ TRNG phần cứng bên trong `ATECC608B`.
 * @param[in]  dev      Con trỏ tới đối tượng `atecc608_t`.
 * @param[out] out_rand Mảng 32 bytes nhận chuỗi ngẫu nhiên phần cứng.
 * @return app_err_t `APP_ERR_OK` nếu thực thi `ATCA_RANDOM` thành công.
 */
app_err_t atecc608_random(const atecc608_t *dev, uint8_t out_rand[ATECC608_RANDOM_SIZE]);

/**
 * @brief Đọc bộ đếm đơn điệu phần cứng `Counter` (`counter_id` = `0U` hoặc `1U`).
 * @param[in]  dev        Con trỏ tới đối tượng `atecc608_t`.
 * @param[in]  counter_id Chỉ số bộ đếm phần cứng (`0U` hoặc `1U`).
 * @param[out] out_count  Con trỏ nhận giá trị 32-bit hiện tại của bộ đếm.
 * @return app_err_t `APP_ERR_OK` nếu đọc thành công, `APP_ERR_INVALID_PARAM` nếu `counter_id > 1U`.
 */
app_err_t atecc608_counter_read(const atecc608_t *dev, uint8_t counter_id, uint32_t *out_count);

/**
 * @brief Tăng (+1) và đọc bộ đếm đơn điệu phần cứng `Counter` (`counter_id` = `0U` hoặc `1U`).
 * @param[in]  dev        Con trỏ tới đối tượng `atecc608_t`.
 * @param[in]  counter_id Chỉ số bộ đếm phần cứng (`0U` hoặc `1U`).
 * @param[out] out_count  Con trỏ nhận giá trị 32-bit mới sau khi tăng.
 * @return app_err_t `APP_ERR_OK` nếu tăng thành công.
 */
app_err_t atecc608_counter_inc(const atecc608_t *dev, uint8_t counter_id, uint32_t *out_count);

/**
 * @brief Sinh cặp khóa ECC P-256 mới bên trong khe `slot_id` (`1..14`) và trả Public Key 64B.
 * @param[in]  dev           Con trỏ tới đối tượng `atecc608_t`.
 * @param[in]  slot_id       Chỉ số khe khóa riêng trên chip (`0..15`, khuyến nghị `1..14`).
 * @param[out] out_pubkey_xy Mảng 64 bytes nhận khóa công khai `X (32B) || Y (32B)`.
 * @return app_err_t `APP_ERR_OK` nếu sinh khóa trong silicon thành công.
 */
app_err_t atecc608_genkey(
    const atecc608_t *dev,
    uint8_t slot_id,
    uint8_t out_pubkey_xy[ATECC608_PUBKEY_SIZE]);

/**
 * @brief Nạp `digest` 32B vào `TempKey` (`NONCE`) rồi ký ECDSA P-256 bằng khóa tại `slot_id`.
 * @param[in]  dev         Con trỏ tới đối tượng `atecc608_t`.
 * @param[in]  slot_id     Chỉ số khe chứa Private Key trên chip (`0..15`).
 * @param[in]  digest      Mảng 32 bytes bản băm SHA-256 cần ký.
 * @param[out] out_raw_sig Mảng 64 bytes nhận chữ ký thô `R (32B) || S (32B)`.
 * @return app_err_t `APP_ERR_OK` nếu ký thành công.
 */
app_err_t atecc608_sign(
    const atecc608_t *dev,
    uint8_t slot_id,
    const uint8_t digest[ATECC608_DIGEST_SIZE],
    uint8_t out_raw_sig[ATECC608_RAW_SIG_SIZE]);

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* ATECC608_H */
