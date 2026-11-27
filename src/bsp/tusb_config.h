/**
 * @file tusb_config.h
 * @brief Cấu hình thư viện TinyUSB cho thiết bị USB Composite (`HID FIDO2` + `CDC Serial`).
 *
 * @details
 * File này được thư viện `TinyUSB` tự động `#include` lúc biên dịch để bật các lớp USB
 * cần thiết và cấp phát tĩnh toàn bộ bộ đệm FIFO theo chuẩn `MISRA-C:2012 Dir 4.12`:
 * - Interface 0 (`CFG_TUD_HID = 1U`): Kênh HID FIDO2/CTAP2 (`Usage Page 0xF1D0`), gói cố định
 *   64 bytes giúp trình duyệt Chrome/Edge/Firefox giao tiếp trực tiếp không cần cài driver.
 * - Interface 1 & 2 (`CFG_TUD_CDC = 1U`): Cổng COM ảo (`CDC ACM`) in log debug và chạy CLI
 *   kiểm thử qua USB mà không cần mạch chuyển USB-UART rời.
 */

#ifndef TUSB_CONFIG_H
#define TUSB_CONFIG_H

#ifdef __cplusplus
extern "C" {
#endif

/*--------------------------------------------------------------------
 * CẤU HÌNH CHUNG CỦA TINYUSB (COMMON CONFIGURATION)
 *--------------------------------------------------------------------*/

/** @brief Cổng USB vật lý 0 trên RP2350 chạy chế độ Device, tốc độ Full-Speed (12 Mbps) */
#define CFG_TUSB_RHPORT0_MODE       (OPT_MODE_DEVICE | OPT_MODE_FULL_SPEED)

#ifndef CFG_TUSB_OS
/** @brief Bare-metal trên pico-sdk (Superloop non-blocking không dùng RTOS) */
#define CFG_TUSB_OS                 OPT_OS_PICO
#endif

#ifndef CFG_TUSB_MEM_SECTION
#define CFG_TUSB_MEM_SECTION
#endif

#ifndef CFG_TUSB_MEM_ALIGN
/** @brief Căn chỉnh 4-byte cho DMA/DPSRAM của bộ điều khiển USB trên RP2350 */
#define CFG_TUSB_MEM_ALIGN          __attribute__ ((aligned(4)))
#endif

/*--------------------------------------------------------------------
 * CẤU HÌNH USB DEVICE & CÁC LỚP NGOẠI VI (DEVICE CLASS CONFIGURATION)
 *--------------------------------------------------------------------*/

/** @brief Kích thước gói tối đa của Endpoint 0 (Control Endpoint) là 64 bytes */
#define CFG_TUD_ENDPOINT0_SIZE      (64U)

/** @brief Bật 1 giao diện HID (FIDO2 / CTAPHID Authenticator) */
#define CFG_TUD_HID                 (1U)

/** @brief Bật 1 giao diện CDC ACM (Debug Log & CLI Console) */
#define CFG_TUD_CDC                 (1U)

/** @brief Tắt các lớp USB không sử dụng để tiết kiệm SRAM và Endpoints */
#define CFG_TUD_MSC                 (0U)
#define CFG_TUD_MIDI                (0U)
#define CFG_TUD_VENDOR              (0U)

/*--------------------------------------------------------------------
 * KÍCH THƯỚC BỘ ĐỆM FIFO TĨNH (STATIC BUFFER SIZES - MISRA-C Dir 4.12)
 *--------------------------------------------------------------------*/

/** @brief Mỗi khung CTAPHID có kích thước chính xác 64 bytes (cả chiều IN và OUT) */
#define CFG_TUD_HID_EP_BUFSIZE      (64U)

/** @brief Kích thước FIFO tĩnh cho luồng nhận/phát cổng CDC Serial (256 bytes) */
#define CFG_TUD_CDC_RX_BUFSIZE      (256U)
#define CFG_TUD_CDC_TX_BUFSIZE      (256U)
/** @brief Kích thước gói vật lý tối đa của Endpoint Bulk CDC (Full-Speed = 64 bytes) */
#define CFG_TUD_CDC_EP_BUFSIZE      (64U)

#ifdef __cplusplus
}
#endif

#endif /* TUSB_CONFIG_H */
