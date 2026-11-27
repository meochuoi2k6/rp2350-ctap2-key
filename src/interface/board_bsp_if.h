/**
 * @file board_bsp_if.h
 * @brief Hợp đồng trừu tượng phần cứng Board Support Package (BSP Interface).
 *
 * @details
 * Tại sao phải có tầng Interface này?
 * - Theo `embedded-architecture`, các module nghiệp vụ (`ctaphid`, `ctap2`, `ui_manager`)
 *   tuyệt đối không được gọi trực tiếp hàm của `pico-sdk` (như `to_ms_since_boot`,
 *   `gpio_put`, hay đọc thanh ghi QSPI `ioqspi_hw`).
 * - Bằng cách đóng gói đồng hồ hệ thống, đèn LED và nút nhấn vào cấu trúc con trỏ hàm
 *   `board_bsp_if_t`, tầng nghiệp vụ hoàn toàn độc lập với vi điều khiển `RP2350` và có
 *   thể chạy Unit Test / Mock Test trực tiếp trên máy tính PC (x86_64).
 */

#ifndef BOARD_BSP_IF_H
#define BOARD_BSP_IF_H

#include "app_error.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Giao diện trừu tượng các dịch vụ cấp bo mạch (Timebase, LED, User Presence Button).
 */
typedef struct {
    /**
     * @brief Khởi tạo phần cứng cơ bản trên bo mạch (GPIO LED, nút nhấn phụ).
     * @return app_err_t APP_ERR_OK nếu khởi tạo thành công.
     */
    app_err_t (*init)(void);

    /**
     * @brief Lấy thời gian hệ thống tính bằng mili-giây (ms) kể từ lúc khởi động.
     * @note Dùng cho các máy trạng thái non-blocking (KEEPALIVE 100ms, Timeout 500ms).
     * @return uint32_t Số mili-giây kể từ khi boot.
     */
    uint32_t (*get_time_ms)(void);

    /**
     * @brief Lấy thời gian hệ thống tính bằng micro-giây (us) kể từ lúc khởi động.
     * @note Dùng cho định thời chính xác cấp micro-giây (ví dụ: t_WHI = 1500us của ATECC608B).
     * @return uint64_t Số micro-giây kể từ khi boot.
     */
    uint64_t (*get_time_us)(void);

    /**
     * @brief Điều khiển bật/tắt đèn Status LED trên bo mạch (GPIO 25 trên Pico 2).
     * @param[in] on `true` để bật sáng LED, `false` để tắt LED.
     */
    void (*led_set)(bool on);

    /**
     * @brief Đảo trạng thái đèn Status LED hiện tại.
     */
    void (*led_toggle)(void);

    /**
     * @brief Đọc trạng thái nút xác nhận hiện diện người dùng (User Presence - BOOTSEL / GPIO 14).
     * @return bool `true` nếu người dùng đang nhấn nút, `false` nếu nhả nút.
     */
    bool (*button_read_raw)(void);
} board_bsp_if_t;

#ifdef __cplusplus
}
#endif

#endif /* BOARD_BSP_IF_H */
