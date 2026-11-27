/**
 * @file bsp_rp2350.h
 * @brief Board Support Package (BSP) cho bo mạch Raspberry Pi Pico 2 (Vi điều khiển RP2350).
 *
 * @details
 * Module này là nơi duy nhất trong hệ thống tiếp xúc trực tiếp với thanh ghi GPIO/QSPI
 * và bộ định thời của `pico-sdk` trên chip `RP2350`, cung cấp thể hiện (instance) của
 * giao diện `board_bsp_if_t` cho các tầng bên trên.
 */

#ifndef BSP_RP2350_H
#define BSP_RP2350_H

#include "board_bsp_if.h"

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Chân GPIO nối với đèn Status LED trên bo mạch Raspberry Pi Pico 2 */
#define BSP_PIN_STATUS_LED      (25U)

/**
 * @brief Chân GPIO nối với nút nhấn phụ tùy chọn (Active-Low).
 * @note Theo Erratum RP2350-E9, bắt buộc dùng điện trở kéo lên nội (Internal Pull-up),
 *       tuyệt đối không dùng Internal Pull-down vì dòng rò 120uA sẽ treo mức cao!
 */
#define BSP_PIN_EXT_BUTTON      (14U)

/**
 * @brief Lấy con trỏ tới bảng giao diện BSP của bo mạch RP2350 (Pico 2).
 * @return const board_bsp_if_t* Con trỏ hằng trỏ tới đối tượng giao diện BSP.
 */
const board_bsp_if_t *bsp_rp2350_get_interface(void);

/**
 * @brief Đọc trực tiếp trạng thái nút BOOTSEL trên bo mạch Pico 2 (chạy hoàn toàn từ SRAM).
 * @return bool `true` nếu nút BOOTSEL đang được nhấn, `false` nếu đang nhả.
 */
bool bsp_rp2350_read_bootsel_ram(void);

#ifdef __cplusplus
}
#endif

#endif /* BSP_RP2350_H */
