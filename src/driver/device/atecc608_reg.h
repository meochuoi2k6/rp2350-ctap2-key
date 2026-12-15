/**
 * @file atecc608_reg.h
 * @brief Bảng hằng số giao thức & thanh ghi cấp thấp của chip bảo mật `ATECC608A/ATECC608B`.
 *
 * @details
 * Đối chiếu trực tiếp `Microchip ATECC608B Summary Datasheet (DS40002239B)` & `.agents/skills/atecc608-datasheet-spec`:
 * - Địa chỉ I2C 7-bit mặc định: `0x60U`.
 * - Định dạng gói gửi: `[WordAddr=0x03][Count][Opcode][Param1][Param2 LE (2B)][Data][CRC16 LE (2B)]`.
 * - Lưu ý quan trọng: Byte `WordAddr (0x03)` KHÔNG nằm trong `Count` và KHÔNG tính vào `CRC-16 (0x8005)`.
 * - An toàn OTP: Lệnh `ATCA_OP_LOCK (0x17U)` tuyệt đối không được phép tự gọi khi boot!
 */

#ifndef ATECC608_REG_H
#define ATECC608_REG_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/*--------------------------------------------------------------------
 * 1. ĐỊA CHỈ I2C, WORD ADDRESS & ĐỊNH THỜI WAKE PULSE
 *--------------------------------------------------------------------*/

/** @brief Địa chỉ I2C 7-bit mặc định của ATECC608A/B */
#define ATECC608_I2C_ADDR_DEFAULT       (0x60U)

/** @brief Giá trị Word Address điều khiển trạng thái bus & I/O của ATECC608B */
#define ATECC608_WORD_ADDR_RESET        (0x00U)
#define ATECC608_WORD_ADDR_SLEEP        (0x01U)
#define ATECC608_WORD_ADDR_IDLE         (0x02U)
#define ATECC608_WORD_ADDR_COMMAND      (0x03U)

/** @brief Thời gian kéo SDA thấp tối thiểu t_WLO >= 60 us (chọn 80 us an toàn) & chờ t_WHI = 1500 us */
#define ATECC608_WAKE_LOW_US            (80U)
#define ATECC608_WAKE_WHI_US            (1500U)

/** @brief Chuỗi 4 byte phản hồi Wake hợp lệ: Count=0x04, Status=0x11, CRC16_LE={0x33, 0x43} */
#define ATECC608_WAKE_RESP_LEN          (4U)
#define ATECC608_WAKE_BYTE_0            (0x04U)
#define ATECC608_WAKE_BYTE_1            (0x11U)
#define ATECC608_WAKE_BYTE_2            (0x33U)
#define ATECC608_WAKE_BYTE_3            (0x43U)

/** @brief Đa thức chuẩn CRC-16 bit-reflected của Microchip ATECC608B */
#define ATECC608_CRC16_POLY             (0x8005U)

/*--------------------------------------------------------------------
 * 2. MÃ LỆNH OPCODE & THỜI GIAN THỰC THI (DS40002239B)
 *--------------------------------------------------------------------*/

#define ATECC608_OP_READ                (0x02U)
#define ATECC608_OP_NONCE               (0x16U)
#define ATECC608_OP_RANDOM              (0x1BU)
#define ATECC608_OP_COUNTER             (0x24U)
#define ATECC608_OP_INFO                (0x30U)
#define ATECC608_OP_GENKEY              (0x40U)
#define ATECC608_OP_SIGN                (0x41U)
#define ATECC608_OP_SHA                 (0x47U)

/** @brief Param1 cho một số lệnh cốt lõi */
#define ATECC608_READ_ZONE_CONFIG       (0x00U)
#define ATECC608_NONCE_MODE_PASSTHROUGH (0x03U)
#define ATECC608_INFO_MODE_REVISION     (0x00U)
#define ATECC608_COUNTER_MODE_READ      (0x00U)
#define ATECC608_COUNTER_MODE_INC       (0x01U)
#define ATECC608_GENKEY_MODE_PRIVATE    (0x04U)
#define ATECC608_SIGN_MODE_EXTERNAL     (0x80U)

/** @brief Chỉ số từ 4-byte trong Config Zone cho Serial Number & Trạng thái Lock */
#define ATECC608_CFG_WORD_SN_0_3        (0x0000U)
#define ATECC608_CFG_WORD_SN_4_7        (0x0002U)
#define ATECC608_CFG_WORD_SN_8          (0x0003U)
#define ATECC608_CFG_WORD_LOCK_FLAGS    (0x0015U) /**< Word 21 (bytes 84..87): [2]=LockValue, [3]=LockConfig */
#define ATECC608_LOCK_UNLOCKED_VAL      (0x55U)

/** @brief Thời gian chờ điển hình & tối đa (ms) cho polling non-blocking */
#define ATECC608_EXEC_WAIT_INFO_MS      (2U)
#define ATECC608_EXEC_MAX_INFO_MS       (10U)
#define ATECC608_EXEC_WAIT_READ_MS      (2U)
#define ATECC608_EXEC_MAX_READ_MS       (10U)
#define ATECC608_EXEC_WAIT_NONCE_MS     (7U)
#define ATECC608_EXEC_MAX_NONCE_MS      (30U)
#define ATECC608_EXEC_WAIT_RANDOM_MS    (23U)
#define ATECC608_EXEC_MAX_RANDOM_MS     (50U)
#define ATECC608_EXEC_WAIT_COUNTER_MS   (20U)
#define ATECC608_EXEC_MAX_COUNTER_MS    (40U)
#define ATECC608_EXEC_WAIT_SIGN_MS      (50U)
#define ATECC608_EXEC_MAX_SIGN_MS       (80U)
#define ATECC608_EXEC_WAIT_GENKEY_MS    (65U)
#define ATECC608_EXEC_MAX_GENKEY_MS     (130U)

/** @brief Chu kỳ polling đọc phản hồi khi chip đang tính toán (2 ms / lần) */
#define ATECC608_POLL_INTERVAL_MS       (2U)

/** @brief Giới hạn kích thước gói truyền/nhận tĩnh (tránh cấp phát động) */
#define ATECC608_MAX_PACKET_SIZE        (96U)
#define ATECC608_SERIAL_SIZE            (9U)
#define ATECC608_REV_SIZE               (4U)
#define ATECC608_RANDOM_SIZE            (32U)
#define ATECC608_DIGEST_SIZE            (32U)
#define ATECC608_PUBKEY_SIZE            (64U)
#define ATECC608_RAW_SIG_SIZE           (64U)

/** @brief Mã trạng thái trả về trong gói 4 byte của ATECC608B */
#define ATECC608_STATUS_SUCCESS         (0x00U)

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* ATECC608_REG_H */
