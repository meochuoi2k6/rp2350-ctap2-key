/**
 * @file bus_i2c_if.h
 * @brief Hợp đồng trừu tượng cho tầng Bus Driver I2C (I2C Abstract Bus Interface).
 *
 * @details
 * Tại sao phải tách tầng Interface này khỏi `pico-sdk`?
 * - Theo nguyên tắc Dependency Rule của Kiến trúc 5 Tầng (`DEVICE DRIVER -> INTERFACE <- BUS DRIVER`),
 *   các Device Driver (`ssd1306.c` của OLED và `atecc608.c` của Secure Element) tuyệt đối không
 *   được `#include "hardware/i2c.h"` hay gọi trực tiếp `i2c0` của vi điều khiển `RP2350`.
 * - Toàn bộ giao tiếp I2C đi qua cấu trúc con trỏ hàm `bus_i2c_if_t`, giúp Device Driver có thể
 *   chạy Mock Unit Test trực tiếp trên PC (như mô phỏng màn hình OLED 128x64 ra terminal) và dễ
 *   dàng chuyển đổi giữa các dòng MCU mà không cần sửa code driver thiết bị.
 * - Tuân thủ `MISRA-C:2012`: dùng kiểu cố định `<stdint.h>` (`Dir 4.6`), `const` cho buffer ghi
 *   (`Rule 8.13`), `(void)` cho hàm không tham số (`Rule 8.2`), trả về mã lỗi chuẩn `app_err_t`
 *   (`Rule 17.7`), và bắt buộc mọi thao tác I2C phải có giới hạn `timeout_us` chống treo bus.
 */

#ifndef BUS_I2C_IF_H
#define BUS_I2C_IF_H

#include "app_error.h"

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/**
 * @brief Thời gian chờ tối đa mặc định cho một giao dịch I2C (10.000 us = 10 ms).
 * @note Luôn truyền timeout dương vào các hàm đọc/ghi để tránh treo vô thời hạn khi slave NACK
 *       hoặc đứt/chập dây SDA/SCL trên bo mạch.
 */
#define BUS_I2C_DEFAULT_TIMEOUT_US (10000U)

/**
 * @brief Bảng hợp đồng con trỏ hàm trừu tượng giao tiếp bus I2C phần cứng.
 * @note Phải được khai báo `static const bus_i2c_if_t` trong Bus Driver (`i2c_bus_rp2350.c`) để nằm
 *       trong vùng Flash (.rodata), tránh ghi đè con trỏ hàm trên RAM khi xảy ra lỗi bộ nhớ.
 */
typedef struct {
    /**
     * @brief Khởi tạo bộ điều khiển I2C vật lý và cấu hình chân GPIO (`I2C0`: GPIO 4 SDA, GPIO 5 SCL, 400 kHz).
     * @return app_err_t `APP_ERR_OK` nếu khởi tạo thành công, hoặc mã lỗi `app_err_t` tương ứng.
     */
    app_err_t (*init)(void);

    /**
     * @brief Ghi một mảng byte ra bus I2C với giới hạn thời gian chờ (chống treo MCU).
     * @param[in] addr_7bit  Địa chỉ slave 7-bit (ví dụ: `0x3CU` cho SSD1306, `0x60U` cho ATECC608B).
     * @param[in] data       Con trỏ chỉ đọc tới mảng dữ liệu cần truyền (`MISRA-C Rule 8.13`).
     * @param[in] len        Số byte cần truyền (phải lớn hơn `0U`).
     * @param[in] nostop     `true` để giữ bus chuẩn bị Repeated START, `false` để phát điều kiện STOP.
     * @param[in] timeout_us Thời gian timeout tối đa tính bằng micro-giây (nên dùng `BUS_I2C_DEFAULT_TIMEOUT_US`).
     * @return app_err_t `APP_ERR_OK` nếu nhận đủ ACK, `APP_ERR_TIMEOUT` nếu quá hạn, `APP_ERR_COMM` nếu NACK.
     */
    app_err_t (*write_timeout)(uint8_t addr_7bit, const uint8_t *data,
                               size_t len, bool nostop, uint32_t timeout_us);

    /**
     * @brief Đọc một mảng byte từ thiết bị slave I2C với giới hạn thời gian chờ.
     * @param[in]  addr_7bit  Địa chỉ slave 7-bit (ví dụ: `0x60U` cho ATECC608B).
     * @param[out] out_data   Bộ đệm đích nhận dữ liệu đọc về (không được `NULL`).
     * @param[in]  len        Số byte cần đọc (phải lớn hơn `0U`).
     * @param[in]  nostop     `true` nếu giữ bus cho giao dịch kế tiếp, `false` nếu phát STOP khi xong.
     * @param[in]  timeout_us Thời gian timeout tối đa tính bằng micro-giây.
     * @return app_err_t `APP_ERR_OK` nếu đọc đủ dữ liệu, `APP_ERR_COMM` nếu chip đang bận (NACK), `APP_ERR_TIMEOUT` nếu treo.
     */
    app_err_t (*read_timeout)(uint8_t addr_7bit, uint8_t *out_data,
                              size_t len, bool nostop, uint32_t timeout_us);

    /**
     * @brief Phát xung đánh thức đặc thù (Wake Pulse) bằng cách kéo chân SDA xuống LOW trong `low_duration_us`.
     * @details Dành riêng cho chip bảo mật `ATECC608B` (`DS40002239B` §2.3): yêu cầu kéo `SDA` thấp tối thiểu
     *          `60 us` (khuyến nghị `80 us`) trong khi `SCL` ở mức HIGH rồi khôi phục lại chế độ I2C.
     * @param[in] low_duration_us Độ rộng xung thấp tính bằng micro-giây (khuyến nghị `>= 60U`).
     * @return app_err_t `APP_ERR_OK` nếu phát xung và trả bus về I2C thành công.
     */
    app_err_t (*wake_pulse)(uint32_t low_duration_us);

    /**
     * @brief Phục hồi bus I2C bị treo (`9-Clock SCL Bus Recovery`) khi có slave giữ kẹt dây `SDA` ở mức LOW.
     * @details Chuyển tạm `SCL` sang GPIO Output để phát 9 xung clock ở `100 kHz` kèm điều kiện `STOP`, ép
     *          slave nhả đường `SDA` trước khi khởi tạo lại ngoại vi I2C phần cứng.
     * @return app_err_t `APP_ERR_OK` nếu dây `SDA` đã được giải phóng về mức HIGH bình thường.
     */
    app_err_t (*recover_bus)(void);
} bus_i2c_if_t;

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* BUS_I2C_IF_H */
