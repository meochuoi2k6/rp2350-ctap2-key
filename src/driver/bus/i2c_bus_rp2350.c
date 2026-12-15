/**
 * @file i2c_bus_rp2350.c
 * @brief Cài đặt Bus Driver `I2C0` (GPIO 4 SDA / GPIO 5 SCL, 400 kHz) cho `RP2350`.
 *
 * @details
 * Đặc điểm thiết kế nhúng an toàn (`MISRA-C:2012`):
 * 1. **Chống treo bus I2C:** Mọi giao dịch đọc/ghi đều dùng `i2c_write_timeout_us` và
 *    `i2c_read_timeout_us`, tuyệt đối không dùng hàm blocking vô thời hạn.
 * 2. **Xung đánh thức `Wake Pulse` cho `ATECC608B`:** Tạm chuyển `GPIO 4 (SDA)` sang chế độ GPIO
 *    kéo xuống `LOW` đủ `>= 60 us` (mặc định `80 us`) rồi thả về chế độ `GPIO_FUNC_I2C`.
 * 3. **Phục hồi treo bus `9-Clock SCL Recovery`:** Nếu slave giữ kẹt dây `SDA` ở mức `LOW`
 *    (ví dụ do reset MCU giữa chừng giao dịch I2C), driver phát 9 xung nhịp `SCL` ở `100 kHz`
 *    kèm điều kiện `STOP` để ép slave nhả đường truyền trước khi khởi tạo lại `i2c0`.
 */

#include "i2c_bus_rp2350.h"

#include "pico/stdlib.h"
#include "hardware/i2c.h"
#include "hardware/gpio.h"
#include "hardware/timer.h"

/*--------------------------------------------------------------------
 * HẰNG SỐ ĐỊNH THỜI & TRẠNG THÁI NỘI BỘ
 *--------------------------------------------------------------------*/

/** @brief Độ rộng xung đánh thức tối thiểu cho ATECC608B (t_WLO >= 60 us) */
#define I2C_WAKE_MIN_LOW_US     (60U)

/** @brief Nửa chu kỳ xung clock khi phục hồi bus ở 100 kHz (5 us HIGH / 5 us LOW) */
#define I2C_RECOVER_HALF_US     (5U)

/** @brief Số xung nhịp clock SCL cần phát theo chuẩn I2C để giải phóng slave kẹt SDA */
#define I2C_RECOVER_CLOCKS      (9U)

/** @brief Thời gian trễ ngắn ổn định mức logic sau khi trả chân về GPIO_FUNC_I2C */
#define I2C_PIN_SETTLE_US       (5U)

/** @brief Cờ đánh dấu ngoại vi I2C0 đã được khởi tạo */
static bool s_i2c_initialized = false;

/*--------------------------------------------------------------------
 * HÀM NỘI BỘ CẤU HÌNH CHÂN & ÁNH XẠ MÃ LỖI
 *--------------------------------------------------------------------*/

/**
 * @brief Cấu hình cặp chân `GPIO 4 (SDA)` và `GPIO 5 (SCL)` sang chức năng I2C0 kèm Pull-up.
 */
static void i2c_bus_configure_pins_i2c(void)
{
    gpio_set_function(I2C_BUS_RP2350_SDA_PIN, GPIO_FUNC_I2C);
    gpio_set_function(I2C_BUS_RP2350_SCL_PIN, GPIO_FUNC_I2C);
    gpio_pull_up(I2C_BUS_RP2350_SDA_PIN);
    gpio_pull_up(I2C_BUS_RP2350_SCL_PIN);
}

/**
 * @brief Chuyển đổi mã trả về của `pico-sdk` (`i2c_*_timeout_us`) sang `app_err_t`.
 * @param[in] rc           Giá trị trả về từ `pico-sdk` (số byte truyền/nhận hoặc mã âm `PICO_ERROR_*`).
 * @param[in] expected_len Số byte kỳ vọng truyền/nhận thành công.
 * @return app_err_t `APP_ERR_OK` nếu khớp độ dài, `APP_ERR_TIMEOUT` nếu quá hạn, `APP_ERR_COMM` nếu lỗi khác.
 */
static app_err_t i2c_bus_map_pico_result(int rc, size_t expected_len)
{
    if (rc == PICO_ERROR_TIMEOUT) {
        return APP_ERR_TIMEOUT;
    }
    if (rc < 0) {
        return APP_ERR_COMM;
    }
    if ((size_t)rc != expected_len) {
        return APP_ERR_COMM;
    }
    return APP_ERR_OK;
}

/*--------------------------------------------------------------------
 * TRIỂN KHAI 5 HÀM CỦA HỢP ĐỒNG `bus_i2c_if_t`
 *--------------------------------------------------------------------*/

static app_err_t i2c_bus_rp2350_recover_bus(void);

/**
 * @brief Khởi tạo khối phần cứng `I2C0` ở tốc độ `400 kHz` (tự phục hồi nếu `SDA` đang kẹt LOW).
 * @return app_err_t `APP_ERR_OK` khi hoàn tất cấu hình bus `I2C0`.
 */
static app_err_t i2c_bus_rp2350_init(void)
{
    bool sda_high = false;

    /* Kiểm tra trước xem dây SDA có đang bị slave kéo kẹt xuống mức LOW hay không */
    gpio_init(I2C_BUS_RP2350_SDA_PIN);
    gpio_set_dir(I2C_BUS_RP2350_SDA_PIN, GPIO_IN);
    gpio_pull_up(I2C_BUS_RP2350_SDA_PIN);
    busy_wait_us_32(I2C_PIN_SETTLE_US);
    sda_high = gpio_get(I2C_BUS_RP2350_SDA_PIN);

    if (!sda_high) {
        (void)i2c_bus_rp2350_recover_bus();
    }

    (void)i2c_init(i2c0, (uint)I2C_BUS_RP2350_BAUD_HZ);
    i2c_bus_configure_pins_i2c();
    busy_wait_us_32(I2C_PIN_SETTLE_US);

    s_i2c_initialized = true;
    return APP_ERR_OK;
}

/**
 * @brief Ghi dữ liệu ra `I2C0` với giới hạn timeout chống treo bus.
 * @param[in] addr_7bit  Địa chỉ I2C 7-bit của thiết bị đích (`0x3CU` cho OLED, `0x60U` cho ATECC608B).
 * @param[in] data       Con trỏ chỉ đọc tới mảng dữ liệu cần ghi.
 * @param[in] len        Số byte cần ghi (`> 0U`).
 * @param[in] nostop     `true` để giữ Repeated Start (không phát STOP), `false` để phát STOP cuối khung.
 * @param[in] timeout_us Thời gian chờ tối đa tính bằng micro-giây (`> 0U`).
 * @return app_err_t `APP_ERR_OK` nếu ghi đủ `len` byte, hoặc mã lỗi `APP_ERR_TIMEOUT` / `APP_ERR_COMM`.
 */
static app_err_t i2c_bus_rp2350_write_timeout(
    uint8_t addr_7bit,
    const uint8_t *data,
    size_t len,
    bool nostop,
    uint32_t timeout_us)
{
    int rc = 0;

    if (!s_i2c_initialized) {
        return APP_ERR_NOT_READY;
    }
    if ((data == NULL) || (len == 0U) || (timeout_us == 0U)) {
        return APP_ERR_INVALID_PARAM;
    }

    rc = i2c_write_timeout_us(i2c0, addr_7bit, data, len, nostop, (uint)timeout_us);
    if (rc == PICO_ERROR_TIMEOUT) {
        /* Xả TX FIFO bị kẹt trong DW_apb_i2c khi timeout bằng cách reset bus và ngoại vi I2C0 */
        (void)i2c_bus_rp2350_recover_bus();
    }
    return i2c_bus_map_pico_result(rc, len);
}

/**
 * @brief Đọc dữ liệu từ `I2C0` với giới hạn timeout chống treo bus.
 * @param[in]  addr_7bit  Địa chỉ I2C 7-bit của thiết bị đích.
 * @param[out] out_data   Bộ đệm nhận dữ liệu đọc về.
 * @param[in]  len        Số byte cần đọc (`> 0U`).
 * @param[in]  nostop     `true` để giữ bus (không phát STOP), `false` để kết thúc khung bằng STOP.
 * @param[in]  timeout_us Thời gian chờ tối đa tính bằng micro-giây (`> 0U`).
 * @return app_err_t `APP_ERR_OK` nếu đọc đủ `len` byte, hoặc mã lỗi `APP_ERR_TIMEOUT` / `APP_ERR_COMM`.
 */
static app_err_t i2c_bus_rp2350_read_timeout(
    uint8_t addr_7bit,
    uint8_t *out_data,
    size_t len,
    bool nostop,
    uint32_t timeout_us)
{
    int rc = 0;

    if (!s_i2c_initialized) {
        return APP_ERR_NOT_READY;
    }
    if ((out_data == NULL) || (len == 0U) || (timeout_us == 0U)) {
        return APP_ERR_INVALID_PARAM;
    }

    rc = i2c_read_timeout_us(i2c0, addr_7bit, out_data, len, nostop, (uint)timeout_us);
    if (rc == PICO_ERROR_TIMEOUT) {
        /* Xả TX FIFO bị kẹt trong DW_apb_i2c khi timeout bằng cách reset bus và ngoại vi I2C0 */
        (void)i2c_bus_rp2350_recover_bus();
    }
    return i2c_bus_map_pico_result(rc, len);
}

/**
 * @brief Phát xung đánh thức `Wake Pulse` (kéo `SDA` xuống LOW tối thiểu `60 us`) cho `ATECC608B`.
 * @param[in] low_duration_us Thời gian kéo `SDA` xuống mức LOW (us); tự động kẹp tối thiểu `60 us`.
 * @return app_err_t `APP_ERR_OK` nếu phát xung và trả chân về I2C0 thành công, `APP_ERR_NOT_READY` nếu chưa init.
 */
static app_err_t i2c_bus_rp2350_wake_pulse(uint32_t low_duration_us)
{
    uint32_t pulse_us = low_duration_us;

    if (!s_i2c_initialized) {
        return APP_ERR_NOT_READY;
    }

    if (pulse_us < I2C_WAKE_MIN_LOW_US) {
        pulse_us = I2C_WAKE_MIN_LOW_US;
    }

    /* Chuyển tạm SDA sang GPIO Output kéo thấp trong khi SCL vẫn được pull-up ở mức HIGH */
    gpio_init(I2C_BUS_RP2350_SDA_PIN);
    gpio_put(I2C_BUS_RP2350_SDA_PIN, false);
    gpio_set_dir(I2C_BUS_RP2350_SDA_PIN, GPIO_OUT);
    busy_wait_us_32(pulse_us);

    /* Thả nổi SDA lên HIGH (input + pull-up) rồi trả chân về bộ điều khiển I2C0 */
    gpio_set_dir(I2C_BUS_RP2350_SDA_PIN, GPIO_IN);
    gpio_pull_up(I2C_BUS_RP2350_SDA_PIN);
    busy_wait_us_32(I2C_PIN_SETTLE_US);

    i2c_bus_configure_pins_i2c();
    return APP_ERR_OK;
}

/**
 * @brief Phục hồi bus I2C bị kẹt bằng chuỗi `9 xung nhịp SCL + điều kiện STOP`.
 * @return app_err_t `APP_ERR_OK` nếu dây `SDA` đã được thả lên mức HIGH, `APP_ERR_COMM` nếu vẫn kẹt LOW.
 */
static app_err_t i2c_bus_rp2350_recover_bus(void)
{
    uint32_t pulse_idx = 0U;
    bool sda_released = false;

    gpio_init(I2C_BUS_RP2350_SDA_PIN);
    gpio_set_dir(I2C_BUS_RP2350_SDA_PIN, GPIO_IN);
    gpio_pull_up(I2C_BUS_RP2350_SDA_PIN);

    gpio_init(I2C_BUS_RP2350_SCL_PIN);
    gpio_put(I2C_BUS_RP2350_SCL_PIN, true);
    gpio_set_dir(I2C_BUS_RP2350_SCL_PIN, GPIO_OUT);
    gpio_pull_up(I2C_BUS_RP2350_SCL_PIN);
    busy_wait_us_32(I2C_RECOVER_HALF_US);

    /* Phát 9 xung clock ở ~100 kHz cho tới khi slave hoàn tất byte đang kẹt và nhả SDA */
    for (pulse_idx = 0U; pulse_idx < I2C_RECOVER_CLOCKS; pulse_idx++) {
        gpio_put(I2C_BUS_RP2350_SCL_PIN, false);
        busy_wait_us_32(I2C_RECOVER_HALF_US);
        gpio_put(I2C_BUS_RP2350_SCL_PIN, true);
        busy_wait_us_32(I2C_RECOVER_HALF_US);
    }

    /* Tạo điều kiện STOP chuẩn I2C: SDA LOW khi SCL LOW -> SCL HIGH -> SDA thả HIGH */
    gpio_put(I2C_BUS_RP2350_SCL_PIN, false);
    busy_wait_us_32(I2C_RECOVER_HALF_US);
    gpio_put(I2C_BUS_RP2350_SDA_PIN, false);
    gpio_set_dir(I2C_BUS_RP2350_SDA_PIN, GPIO_OUT);
    busy_wait_us_32(I2C_RECOVER_HALF_US);
    gpio_put(I2C_BUS_RP2350_SCL_PIN, true);
    busy_wait_us_32(I2C_RECOVER_HALF_US);
    gpio_set_dir(I2C_BUS_RP2350_SDA_PIN, GPIO_IN);
    gpio_pull_up(I2C_BUS_RP2350_SDA_PIN);
    busy_wait_us_32(I2C_RECOVER_HALF_US);

    sda_released = gpio_get(I2C_BUS_RP2350_SDA_PIN);

    /* Trả cả 2 chân về I2C0 và khởi tạo lại ngoại vi */
    (void)i2c_init(i2c0, (uint)I2C_BUS_RP2350_BAUD_HZ);
    i2c_bus_configure_pins_i2c();

    return sda_released ? APP_ERR_OK : APP_ERR_COMM;
}

/*--------------------------------------------------------------------
 * BẢNG HỢP ĐỒNG TĨNH BẤT BIẾN & HÀM XUẤT GIAO DIỆN
 *--------------------------------------------------------------------*/

static const bus_i2c_if_t s_i2c_bus_rp2350_if = {
    .init           = &i2c_bus_rp2350_init,
    .write_timeout  = &i2c_bus_rp2350_write_timeout,
    .read_timeout   = &i2c_bus_rp2350_read_timeout,
    .wake_pulse     = &i2c_bus_rp2350_wake_pulse,
    .recover_bus    = &i2c_bus_rp2350_recover_bus
};

/**
 * @brief Trả về con trỏ hằng tới giao diện hợp đồng `bus_i2c_if_t` dùng `I2C0` trên `RP2350`.
 * @return const bus_i2c_if_t* Con trỏ tới struct hằng `s_i2c_bus_rp2350_if`.
 */
const bus_i2c_if_t *i2c_bus_rp2350_get_interface(void)
{
    return &s_i2c_bus_rp2350_if;
}
