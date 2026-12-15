/**
 * @file i2c_bus_rp2350.h
 * @brief Bus Driver điều khiển ngoại vi `I2C0` phần cứng trên `RP2350 (Pico 2)`.
 *
 * @details
 * Lớp này nằm tại tầng Bus Driver (`src/driver/bus/`), đóng gói trực tiếp `hardware_i2c`
 * và `hardware_gpio` của `pico-sdk`, cung cấp hợp đồng chuẩn `bus_i2c_if_t` cho cả màn hình
 * `OLED SSD1306 (0x3C)` và chip bảo mật `ATECC608B (0x60)`.
 */

#ifndef I2C_BUS_RP2350_H
#define I2C_BUS_RP2350_H

#include "bus_i2c_if.h"

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/** @brief Chân GPIO nối tín hiệu SDA của bus I2C0 trên Pico 2 */
#define I2C_BUS_RP2350_SDA_PIN  (4U)

/** @brief Chân GPIO nối tín hiệu SCL của bus I2C0 trên Pico 2 */
#define I2C_BUS_RP2350_SCL_PIN  (5U)

/** @brief Tốc độ xung nhịp chuẩn của bus I2C0: 400 kHz (Fast Mode) */
#define I2C_BUS_RP2350_BAUD_HZ  (400000U)

/**
 * @brief Lấy con trỏ tới bảng hợp đồng điều khiển bus `I2C0` trên `RP2350`.
 * @return const bus_i2c_if_t* Con trỏ hằng trỏ tới struct tĩnh bất biến trong Flash (`.rodata`).
 */
const bus_i2c_if_t *i2c_bus_rp2350_get_interface(void);

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* I2C_BUS_RP2350_H */
