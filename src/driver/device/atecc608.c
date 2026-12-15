/**
 * @file atecc608.c
 * @brief Cài đặt Device Driver `ATECC608A/ATECC608B` chuẩn Datasheet & `MISRA-C:2012`.
 *
 * @details
 * Quy trình thực thi mỗi lệnh với `ATECC608B`:
 * 1. **Wake:** Phát xung SDA LOW `80 us` qua `bus->wake_pulse()`, nhường CPU chờ đủ `1500 us`
 *    (`t_WHI`), đọc 4 bytes kiểm tra chính xác `0x04, 0x11, 0x33, 0x43`.
 * 2. **Gửi gói lệnh:** `[0x03][Count][Opcode][Param1][Param2 LE (2B)][Data][CRC16 LE (2B)]`,
 *    trong đó `CRC-16 (0x8005, bit-reflected)` chỉ tính từ byte `Count` trở đi (không gồm `0x03`).
 * 3. **Chờ & Polling không nghẽn:** Nhường CPU thông qua `yield_cb` (giữ `tud_task()` sống khỏe)
 *    trong khoảng `t_typ_ms`, sau đó poll đọc I2C mỗi `2 ms` tới `t_max_ms` (chip trả NACK khi
 *    đang bận và ACK ngay khi có kết quả).
 * 4. **Kiểm tra CRC-16 phản hồi** và đưa chip về `Idle (0x02U)`.
 */

#include "atecc608.h"

#include <string.h>

/*--------------------------------------------------------------------
 * HÀM TRỢ GIÚP NỘI BỘ (CRC-16, YIELD NON-BLOCKING, ĐÓNG GÓI LỆNH)
 *--------------------------------------------------------------------*/

/**
 * @brief Gọi callback nhường CPU nếu caller có cung cấp (giữ `tud_task()` chạy mượt).
 * @param[in] dev Con trỏ tới context `atecc608_t` chứa `yield_cb` và `yield_ctx`.
 */
static void atecc608_yield(const atecc608_t *dev)
{
    if ((dev != NULL) && (dev->yield_cb != NULL)) {
        dev->yield_cb(dev->yield_ctx);
    }
}

/**
 * @brief Chờ theo micro-giây trong khi vẫn nhường CPU qua `yield_cb` (chống nghẽn USB).
 * @param[in] dev      Con trỏ tới context `atecc608_t`.
 * @param[in] delay_us Thời gian cần chờ tính bằng micro-giây.
 */
static void atecc608_delay_us_yield(const atecc608_t *dev, uint32_t delay_us)
{
    uint64_t start_us = dev->bsp->get_time_us();

    while ((dev->bsp->get_time_us() - start_us) < (uint64_t)delay_us) {
        atecc608_yield(dev);
    }
}

/**
 * @brief Chờ theo mili-giây trong khi vẫn nhường CPU qua `yield_cb`.
 * @param[in] dev      Con trỏ tới context `atecc608_t`.
 * @param[in] delay_ms Thời gian cần chờ tính bằng mili-giây.
 */
static void atecc608_delay_ms_yield(const atecc608_t *dev, uint32_t delay_ms)
{
    uint32_t start_ms = dev->bsp->get_time_ms();

    while ((dev->bsp->get_time_ms() - start_ms) < delay_ms) {
        atecc608_yield(dev);
    }
}

/**
 * @brief Thực thi trọn vẹn một lệnh bất kỳ tới `ATECC608B` (Wake -> Send -> Poll -> Verify CRC -> Idle).
 * @param[in]  dev               Con trỏ tới context `atecc608_t`.
 * @param[in]  opcode            Mã lệnh ATECC608B (`0x02U`, `0x16U`, `0x1BU`, `0x24U`, `0x30U`, `0x40U`, `0x41U`).
 * @param[in]  param1            Tham số 1 byte (Zone / Mode).
 * @param[in]  param2            Tham số 2 bytes (Address / Slot ID, mã hóa Little-Endian).
 * @param[in]  tx_data           Dữ liệu payload gửi kèm lệnh (có thể `NULL` nếu `tx_data_len == 0U`).
 * @param[in]  tx_data_len       Độ dài `tx_data` tính bằng bytes.
 * @param[in]  wait_typ_ms       Thời gian thực thi điển hình (ms) chip xử lý trước khi bắt đầu poll.
 * @param[in]  wait_max_ms       Thời gian chờ tối đa (ms) trước khi báo `APP_ERR_TIMEOUT`.
 * @param[out] out_resp_data     Bộ đệm nhận phần dữ liệu trả về (có thể `NULL` nếu `expected_data_len == 0U`).
 * @param[in]  expected_data_len Số byte dữ liệu kỳ vọng nhận từ phản hồi (không tính Count và 2B CRC).
 * @return app_err_t `APP_ERR_OK` nếu lệnh thành công và CRC-16 khớp, hoặc mã lỗi `app_err_t` tương ứng.
 */
static app_err_t atecc608_exec_cmd(
    const atecc608_t *dev,
    uint8_t opcode,
    uint8_t param1,
    uint16_t param2,
    const uint8_t *tx_data,
    size_t tx_data_len,
    uint32_t wait_typ_ms,
    uint32_t wait_max_ms,
    uint8_t *out_resp_data,
    size_t expected_data_len)
{
    uint8_t tx_pkt[ATECC608_MAX_PACKET_SIZE];
    uint8_t rx_pkt[ATECC608_MAX_PACKET_SIZE];
    uint8_t count = 0U;
    size_t tx_total_len = 0U;
    size_t expected_rx_len = 0U;
    app_err_t err = APP_ERR_OK;
    uint32_t cmd_start_ms = 0U;
    bool got_response = false;
    uint8_t resp_count = 0U;
    uint8_t calc_crc[2];

    if ((dev == NULL) || (dev->bus == NULL) || (dev->bsp == NULL)) {
        return APP_ERR_INVALID_PARAM;
    }
    if ((tx_data == NULL) && (tx_data_len != 0U)) {
        return APP_ERR_INVALID_PARAM;
    }
    if ((out_resp_data == NULL) && (expected_data_len != 0U)) {
        return APP_ERR_INVALID_PARAM;
    }

    /* Count = 1(Count) + 1(Opcode) + 1(Param1) + 2(Param2) + Data + 2(CRC16) */
    if ((7U + tx_data_len) > (ATECC608_MAX_PACKET_SIZE - 1U)) {
        return APP_ERR_OVERFLOW;
    }
    expected_rx_len = 3U + expected_data_len; /* Count(1) + Data + CRC16(2) */
    if (expected_rx_len < 4U) {
        expected_rx_len = 4U;
    }
    if (expected_rx_len > ATECC608_MAX_PACKET_SIZE) {
        return APP_ERR_OVERFLOW;
    }

    count = (uint8_t)(7U + tx_data_len);
    tx_total_len = (size_t)count + 1U; /* Cộng thêm 1 byte WordAddr (0x03) ở đầu */

    tx_pkt[0] = ATECC608_WORD_ADDR_COMMAND;
    tx_pkt[1] = count;
    tx_pkt[2] = opcode;
    tx_pkt[3] = param1;
    /* Param2 luôn mã hóa Little-Endian theo datasheet (MISRA-C Rule 11.3) */
    tx_pkt[4] = (uint8_t)(param2 & 0xFFU);
    tx_pkt[5] = (uint8_t)((param2 >> 8U) & 0xFFU);

    if ((tx_data != NULL) && (tx_data_len != 0U)) {
        (void)memcpy(&tx_pkt[6], tx_data, tx_data_len);
    }

    /* CRC-16 chỉ tính từ byte Count (&tx_pkt[1]) tới hết Data, KHÔNG gồm WordAddr 0x03 */
    atecc608_calc_crc16(&tx_pkt[1], (size_t)count - 2U, &tx_pkt[6U + tx_data_len]);

    err = atecc608_wake(dev);
    if (err != APP_ERR_OK) {
        return err;
    }

    err = dev->bus->write_timeout(dev->i2c_addr, tx_pkt, tx_total_len,
                                  false, BUS_I2C_DEFAULT_TIMEOUT_US);
    if (err != APP_ERR_OK) {
        (void)atecc608_idle(dev);
        return err;
    }

    cmd_start_ms = dev->bsp->get_time_ms();
    if (wait_typ_ms > 0U) {
        atecc608_delay_ms_yield(dev, wait_typ_ms);
    }

    /* Poll I2C mỗi 2 ms cho tới khi chip ACK gói phản hồi hoặc vượt quá wait_max_ms */
    while ((dev->bsp->get_time_ms() - cmd_start_ms) <= wait_max_ms) {
        (void)memset(rx_pkt, 0, sizeof(rx_pkt));
        err = dev->bus->read_timeout(dev->i2c_addr, rx_pkt, expected_rx_len,
                                     false, BUS_I2C_DEFAULT_TIMEOUT_US);
        if (err == APP_ERR_OK) {
            got_response = true;
            break;
        }
        atecc608_delay_ms_yield(dev, ATECC608_POLL_INTERVAL_MS);
    }

    (void)atecc608_idle(dev);

    if (!got_response) {
        return APP_ERR_TIMEOUT;
    }

    resp_count = rx_pkt[0];
    if ((resp_count < 4U) || ((size_t)resp_count > expected_rx_len)) {
        return APP_ERR_COMM;
    }

    /* Xác thực CRC-16 trên toàn bộ gói nhận về từ [Count .. hết Data] */
    atecc608_calc_crc16(&rx_pkt[0], (size_t)resp_count - 2U, calc_crc);
    if ((calc_crc[0] != rx_pkt[resp_count - 2U]) ||
        (calc_crc[1] != rx_pkt[resp_count - 1U])) {
        return APP_ERR_CRC;
    }

    /* Nếu chip trả gói 4 byte chứa mã lỗi trạng thái (resp_count == 4 && expected_data_len != 1) */
    if (resp_count == 4U) {
        if (expected_data_len == 1U) {
            out_resp_data[0] = rx_pkt[1];
            return APP_ERR_OK;
        }
        if (rx_pkt[1] != ATECC608_STATUS_SUCCESS) {
            return APP_ERR_CRYPTO;
        }
        if (expected_data_len != 0U) {
            return APP_ERR_COMM;
        }
        return APP_ERR_OK;
    }

    if (((size_t)resp_count - 3U) != expected_data_len) {
        return APP_ERR_COMM;
    }

    if ((out_resp_data != NULL) && (expected_data_len != 0U)) {
        (void)memcpy(out_resp_data, &rx_pkt[1], expected_data_len);
    }

    return APP_ERR_OK;
}

/**
 * @brief Đọc 1 word (4 bytes) từ vùng Config Zone của `ATECC608B` (dùng lệnh `ATCA_READ 0x02`).
 * @param[in]  dev       Con trỏ tới context `atecc608_t`.
 * @param[in]  word_addr Địa chỉ Word (theo bội 4 bytes) trong Config Zone (mã hóa vào `Param2`).
 * @param[out] out_word  Mảng 4 bytes nhận dữ liệu word đọc được.
 * @return app_err_t `APP_ERR_OK` nếu đọc thành công, `APP_ERR_INVALID_PARAM` nếu `out_word == NULL`.
 */
static app_err_t atecc608_read_config_word(
    const atecc608_t *dev,
    uint16_t word_addr,
    uint8_t out_word[4])
{
    if (out_word == NULL) {
        return APP_ERR_INVALID_PARAM;
    }

    return atecc608_exec_cmd(dev,
                             ATECC608_OP_READ,
                             ATECC608_READ_ZONE_CONFIG,
                             word_addr,
                             NULL,
                             0U,
                             ATECC608_EXEC_WAIT_READ_MS,
                             ATECC608_EXEC_MAX_READ_MS,
                             out_word,
                             4U);
}

/*--------------------------------------------------------------------
 * API CÔNG KHAI CỦA DRIVER `ATECC608B`
 *--------------------------------------------------------------------*/

/**
 * @brief Tính mã kiểm tra toàn vẹn `CRC-16 (0x8005, bit-reflected)` theo chuẩn Microchip ATECC608B.
 * @param[in]  data    Dữ liệu tính từ byte `Count` tới hết phần `Data` (KHÔNG gồm `WordAddr 0x03`).
 * @param[in]  len     Độ dài dữ liệu cần tính CRC.
 * @param[out] crc_out Mảng 2 bytes nhận CRC-16 theo thứ tự Little-Endian (`LSB` trước, `MSB` sau).
 */
void atecc608_calc_crc16(const uint8_t *data, size_t len, uint8_t crc_out[2])
{
    uint16_t crc = 0x0000U;
    size_t i = 0U;

    if ((data == NULL) || (crc_out == NULL)) {
        return;
    }

    for (i = 0U; i < len; i++) {
        uint8_t bit_idx = 0U;
        for (bit_idx = 0U; bit_idx < 8U; bit_idx++) {
            uint8_t shift = (uint8_t)(1U << bit_idx);
            uint8_t data_bit = ((data[i] & shift) != 0U) ? 1U : 0U;
            uint8_t crc_bit = (uint8_t)(crc >> 15U);
            crc = (uint16_t)(crc << 1U);
            if (data_bit != crc_bit) {
                crc ^= ATECC608_CRC16_POLY;
            }
        }
    }

    /* Xuất Little-Endian: byte thấp (LSB) trước, byte cao (MSB) sau */
    crc_out[0] = (uint8_t)(crc & 0xFFU);
    crc_out[1] = (uint8_t)((crc >> 8U) & 0xFFU);
}

/**
 * @brief Đánh thức `ATECC608B` (Wake pulse >= 60 us + t_WHI 1500 us + kiểm tra `0x04 0x11 0x33 0x43`).
 * @param[in] dev Con trỏ tới đối tượng `atecc608_t` đã cấu hình `bus` và `bsp`.
 * @return app_err_t `APP_ERR_OK` nếu chip phản hồi đúng chuỗi Wake, hoặc `APP_ERR_COMM`/`APP_ERR_TIMEOUT`.
 */
app_err_t atecc608_wake(const atecc608_t *dev)
{
    uint8_t wake_resp[ATECC608_WAKE_RESP_LEN];
    app_err_t err = APP_ERR_OK;

    if ((dev == NULL) || (dev->bus == NULL) || (dev->bsp == NULL) ||
        (dev->bus->wake_pulse == NULL) || (dev->bus->read_timeout == NULL)) {
        return APP_ERR_INVALID_PARAM;
    }

    err = dev->bus->wake_pulse(ATECC608_WAKE_LOW_US);
    if (err != APP_ERR_OK) {
        return err;
    }

    /* Đợi t_WHI = 1500 us không chặn (vẫn nhường CPU cho tud_task()) */
    atecc608_delay_us_yield(dev, ATECC608_WAKE_WHI_US);

    (void)memset(wake_resp, 0, sizeof(wake_resp));
    err = dev->bus->read_timeout(dev->i2c_addr, wake_resp, ATECC608_WAKE_RESP_LEN,
                                 false, BUS_I2C_DEFAULT_TIMEOUT_US);
    if (err != APP_ERR_OK) {
        return err;
    }

    /* Chip có thể vừa sẵn sàng từ trạng thái Idle: vẫn chấp nhận gói 0x04,0x11,0x33,0x43 */
    if ((wake_resp[0] != ATECC608_WAKE_BYTE_0) ||
        (wake_resp[1] != ATECC608_WAKE_BYTE_1) ||
        (wake_resp[2] != ATECC608_WAKE_BYTE_2) ||
        (wake_resp[3] != ATECC608_WAKE_BYTE_3)) {
        return APP_ERR_COMM;
    }

    return APP_ERR_OK;
}

/**
 * @brief Đưa `ATECC608B` về chế độ Idle (`0x02U`, giữ RNG seed và TempKey).
 * @param[in] dev Con trỏ tới đối tượng `atecc608_t`.
 * @return app_err_t `APP_ERR_OK` nếu gửi byte `0x02U` thành công.
 */
app_err_t atecc608_idle(const atecc608_t *dev)
{
    uint8_t word_addr = ATECC608_WORD_ADDR_IDLE;

    if ((dev == NULL) || (dev->bus == NULL) || (dev->bus->write_timeout == NULL)) {
        return APP_ERR_INVALID_PARAM;
    }

    return dev->bus->write_timeout(dev->i2c_addr, &word_addr, 1U,
                                   false, BUS_I2C_DEFAULT_TIMEOUT_US);
}

/**
 * @brief Đưa `ATECC608B` về chế độ Sleep (`0x01U`, tiết kiệm năng lượng).
 * @param[in] dev Con trỏ tới đối tượng `atecc608_t`.
 * @return app_err_t `APP_ERR_OK` nếu gửi byte `0x01U` thành công.
 */
app_err_t atecc608_sleep(const atecc608_t *dev)
{
    uint8_t word_addr = ATECC608_WORD_ADDR_SLEEP;

    if ((dev == NULL) || (dev->bus == NULL) || (dev->bus->write_timeout == NULL)) {
        return APP_ERR_INVALID_PARAM;
    }

    return dev->bus->write_timeout(dev->i2c_addr, &word_addr, 1U,
                                   false, BUS_I2C_DEFAULT_TIMEOUT_US);
}

/**
 * @brief Gửi lệnh `ATCA_INFO (0x30)` đọc 4 bytes Revision thiết bị.
 * @param[in]  dev     Con trỏ tới đối tượng `atecc608_t`.
 * @param[out] out_rev Mảng 4 bytes nhận mã phiên bản silicon từ `ATECC608B`.
 * @return app_err_t `APP_ERR_OK` nếu đọc thành công.
 */
app_err_t atecc608_info(const atecc608_t *dev, uint8_t out_rev[ATECC608_REV_SIZE])
{
    if (out_rev == NULL) {
        return APP_ERR_INVALID_PARAM;
    }

    return atecc608_exec_cmd(dev,
                             ATECC608_OP_INFO,
                             ATECC608_INFO_MODE_REVISION,
                             0x0000U,
                             NULL,
                             0U,
                             ATECC608_EXEC_WAIT_INFO_MS,
                             ATECC608_EXEC_MAX_INFO_MS,
                             out_rev,
                             ATECC608_REV_SIZE);
}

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
    bool *out_data_locked)
{
    uint8_t w0[4];
    uint8_t w2[4];
    uint8_t w3[4];
    uint8_t w_lock[4];
    app_err_t err = APP_ERR_OK;

    if ((out_serial == NULL) || (out_config_locked == NULL) || (out_data_locked == NULL)) {
        return APP_ERR_INVALID_PARAM;
    }

    err = atecc608_read_config_word(dev, ATECC608_CFG_WORD_SN_0_3, w0);
    if (err != APP_ERR_OK) {
        return err;
    }
    err = atecc608_read_config_word(dev, ATECC608_CFG_WORD_SN_4_7, w2);
    if (err != APP_ERR_OK) {
        return err;
    }
    err = atecc608_read_config_word(dev, ATECC608_CFG_WORD_SN_8, w3);
    if (err != APP_ERR_OK) {
        return err;
    }
    err = atecc608_read_config_word(dev, ATECC608_CFG_WORD_LOCK_FLAGS, w_lock);
    if (err != APP_ERR_OK) {
        return err;
    }

    (void)memcpy(&out_serial[0], w0, 4U);
    (void)memcpy(&out_serial[4], w2, 4U);
    out_serial[8] = w3[0];

    /* Trong Config Zone: byte 86 (w_lock[2]) là LockValue, byte 87 (w_lock[3]) là LockConfig */
    *out_data_locked   = (w_lock[2] != ATECC608_LOCK_UNLOCKED_VAL);
    *out_config_locked = (w_lock[3] != ATECC608_LOCK_UNLOCKED_VAL);

    return APP_ERR_OK;
}

/**
 * @brief Sinh 32 bytes ngẫu nhiên từ bộ TRNG phần cứng bên trong `ATECC608B`.
 * @param[in]  dev      Con trỏ tới đối tượng `atecc608_t`.
 * @param[out] out_rand Mảng 32 bytes nhận chuỗi ngẫu nhiên phần cứng.
 * @return app_err_t `APP_ERR_OK` nếu thực thi `ATCA_RANDOM` thành công.
 */
app_err_t atecc608_random(const atecc608_t *dev, uint8_t out_rand[ATECC608_RANDOM_SIZE])
{
    if (out_rand == NULL) {
        return APP_ERR_INVALID_PARAM;
    }

    return atecc608_exec_cmd(dev,
                             ATECC608_OP_RANDOM,
                             0x00U,
                             0x0000U,
                             NULL,
                             0U,
                             ATECC608_EXEC_WAIT_RANDOM_MS,
                             ATECC608_EXEC_MAX_RANDOM_MS,
                             out_rand,
                             ATECC608_RANDOM_SIZE);
}

/**
 * @brief Đọc bộ đếm đơn điệu phần cứng `Counter` (`counter_id` = `0U` hoặc `1U`).
 * @param[in]  dev        Con trỏ tới đối tượng `atecc608_t`.
 * @param[in]  counter_id Chỉ số bộ đếm phần cứng (`0U` hoặc `1U`).
 * @param[out] out_count  Con trỏ nhận giá trị 32-bit hiện tại của bộ đếm.
 * @return app_err_t `APP_ERR_OK` nếu đọc thành công, `APP_ERR_INVALID_PARAM` nếu `counter_id > 1U`.
 */
app_err_t atecc608_counter_read(const atecc608_t *dev, uint8_t counter_id, uint32_t *out_count)
{
    uint8_t raw_le[4];
    app_err_t err = APP_ERR_OK;

    if ((out_count == NULL) || (counter_id > 1U)) {
        return APP_ERR_INVALID_PARAM;
    }

    err = atecc608_exec_cmd(dev,
                             ATECC608_OP_COUNTER,
                             ATECC608_COUNTER_MODE_READ,
                             (uint16_t)counter_id,
                             NULL,
                             0U,
                             ATECC608_EXEC_WAIT_COUNTER_MS,
                             ATECC608_EXEC_MAX_COUNTER_MS,
                             raw_le,
                             4U);
    if (err != APP_ERR_OK) {
        return err;
    }

    /* Ghép 4 bytes Little-Endian sang uint32_t bằng dịch bit (MISRA-C Rule 11.3) */
    *out_count = ((uint32_t)raw_le[0]) |
                 ((uint32_t)raw_le[1] << 8U) |
                 ((uint32_t)raw_le[2] << 16U) |
                 ((uint32_t)raw_le[3] << 24U);
    return APP_ERR_OK;
}

/**
 * @brief Tăng (+1) và đọc bộ đếm đơn điệu phần cứng `Counter` (`counter_id` = `0U` hoặc `1U`).
 * @param[in]  dev        Con trỏ tới đối tượng `atecc608_t`.
 * @param[in]  counter_id Chỉ số bộ đếm phần cứng (`0U` hoặc `1U`).
 * @param[out] out_count  Con trỏ nhận giá trị 32-bit mới sau khi tăng.
 * @return app_err_t `APP_ERR_OK` nếu tăng thành công.
 */
app_err_t atecc608_counter_inc(const atecc608_t *dev, uint8_t counter_id, uint32_t *out_count)
{
    uint8_t raw_le[4];
    app_err_t err = APP_ERR_OK;

    if ((out_count == NULL) || (counter_id > 1U)) {
        return APP_ERR_INVALID_PARAM;
    }

    err = atecc608_exec_cmd(dev,
                             ATECC608_OP_COUNTER,
                             ATECC608_COUNTER_MODE_INC,
                             (uint16_t)counter_id,
                             NULL,
                             0U,
                             ATECC608_EXEC_WAIT_COUNTER_MS,
                             ATECC608_EXEC_MAX_COUNTER_MS,
                             raw_le,
                             4U);
    if (err != APP_ERR_OK) {
        return err;
    }

    *out_count = ((uint32_t)raw_le[0]) |
                 ((uint32_t)raw_le[1] << 8U) |
                 ((uint32_t)raw_le[2] << 16U) |
                 ((uint32_t)raw_le[3] << 24U);
    return APP_ERR_OK;
}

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
    uint8_t out_pubkey_xy[ATECC608_PUBKEY_SIZE])
{
    if ((out_pubkey_xy == NULL) || (slot_id > 15U)) {
        return APP_ERR_INVALID_PARAM;
    }

    return atecc608_exec_cmd(dev,
                             ATECC608_OP_GENKEY,
                             ATECC608_GENKEY_MODE_PRIVATE,
                             (uint16_t)slot_id,
                             NULL,
                             0U,
                             ATECC608_EXEC_WAIT_GENKEY_MS,
                             ATECC608_EXEC_MAX_GENKEY_MS,
                             out_pubkey_xy,
                             ATECC608_PUBKEY_SIZE);
}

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
    uint8_t out_raw_sig[ATECC608_RAW_SIG_SIZE])
{
    app_err_t err = APP_ERR_OK;

    if ((digest == NULL) || (out_raw_sig == NULL) || (slot_id > 15U)) {
        return APP_ERR_INVALID_PARAM;
    }

    /* Bước 1: Nạp digest 32B vào thanh ghi TempKey của ATECC608B (Pass-through mode) */
    err = atecc608_exec_cmd(dev,
                             ATECC608_OP_NONCE,
                             ATECC608_NONCE_MODE_PASSTHROUGH,
                             0x0000U,
                             digest,
                             ATECC608_DIGEST_SIZE,
                             ATECC608_EXEC_WAIT_NONCE_MS,
                             ATECC608_EXEC_MAX_NONCE_MS,
                             NULL,
                             0U);
    if (err != APP_ERR_OK) {
        return err;
    }

    /* Bước 2: Ra lệnh cho ATECC608B ký lên TempKey bằng Private Key nằm chết trong slot_id */
    return atecc608_exec_cmd(dev,
                             ATECC608_OP_SIGN,
                             ATECC608_SIGN_MODE_EXTERNAL,
                             (uint16_t)slot_id,
                             NULL,
                             0U,
                             ATECC608_EXEC_WAIT_SIGN_MS,
                             ATECC608_EXEC_MAX_SIGN_MS,
                             out_raw_sig,
                             ATECC608_RAW_SIG_SIZE);
}

/**
 * @brief Khởi tạo driver `ATECC608B`, đánh thức chip, đọc Revision, Serial và trạng thái Lock.
 * @param[out] dev       Con trỏ tới đối tượng ngữ cảnh `atecc608_t` cần khởi tạo.
 * @param[in]  bus       Hợp đồng giao tiếp bus `I2C` (`bus_i2c_if_t`).
 * @param[in]  bsp       Hợp đồng lấy thời gian hệ thống (`get_time_ms` / `get_time_us`).
 * @param[in]  i2c_addr  Địa chỉ I2C 7-bit (`0U` để dùng mặc định `ATECC608_I2C_ADDR_DEFAULT = 0x60U`).
 * @param[in]  yield_cb  Callback nhường CPU khi chờ chip xử lý (có thể `NULL`).
 * @param[in]  yield_ctx Ngữ cảnh truyền kèm khi gọi `yield_cb` (có thể `NULL`).
 * @return app_err_t `APP_ERR_OK` nếu phát hiện và đọc cấu hình chip thành công, ngược lại trả mã lỗi.
 */
app_err_t atecc608_init(
    atecc608_t *dev,
    const bus_i2c_if_t *bus,
    const board_bsp_if_t *bsp,
    uint8_t i2c_addr,
    atecc608_yield_fn yield_cb,
    void *yield_ctx)
{
    app_err_t err = APP_ERR_OK;

    if ((dev == NULL) || (bus == NULL) || (bsp == NULL) ||
        (bsp->get_time_ms == NULL) || (bsp->get_time_us == NULL)) {
        return APP_ERR_INVALID_PARAM;
    }

    (void)memset(dev, 0, sizeof(*dev));
    dev->bus       = bus;
    dev->bsp       = bsp;
    dev->i2c_addr  = (i2c_addr != 0U) ? i2c_addr : ATECC608_I2C_ADDR_DEFAULT;
    dev->yield_cb  = yield_cb;
    dev->yield_ctx = yield_ctx;

    err = atecc608_info(dev, dev->revision);
    if (err != APP_ERR_OK) {
        return err;
    }

    err = atecc608_read_config_info(dev,
                                    dev->serial,
                                    &dev->config_locked,
                                    &dev->data_locked);
    if (err != APP_ERR_OK) {
        return err;
    }

    dev->initialized = true;
    return APP_ERR_OK;
}
