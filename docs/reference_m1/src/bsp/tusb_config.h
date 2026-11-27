/**
 * @file tusb_config.h
 * @brief Cấu hình thư viện TinyUSB cho thiết bị USB Composite (HID FIDO2 + CDC Serial).
 *
 * @details
 * File này được thư viện `TinyUSB` tự động `#include` khi biên dịch.
 * Tại sao phải cấu hình USB Composite (2 Interfaces)?
 * - Interface 0 (`CFG_TUD_HID = 1`): Cung cấp kênh truyền FIDO2/CTAP2 chuẩn (`Usage Page 0xF1D0`),
 *   với kích thước gói cố định 64 bytes (`CFG_TUD_HID_EP_BUFSIZE = 64`), cho phép trình duyệt
 *   Chrome/Edge/Firefox giao tiếp trực tiếp không cần cài đặt driver trên Windows/Linux/macOS.
 * - Interface 1 & 2 (`CFG_TUD_CDC = 1`): Cung cấp cổng COM ảo (Virtual Serial Port) để in log
 *   phân tích giao thức thời gian thực và chạy giao diện dòng lệnh CLI kiểm thử phần cứng
 *   trong quá trình bảo vệ đồ án mà không cần gắn thêm mạch chuyển USB-UART rời.
 */

#ifndef TUSB_CONFIG_H
#define TUSB_CONFIG_H

#ifdef __cplusplus
extern "C" {
#endif

/*--------------------------------------------------------------------
 * CẤU HÌNH CHUNG CỦA TINYUSB (COMMON CONFIGURATION)
 *--------------------------------------------------------------------*/

/** @brief Cổng USB vật lý số 0 trên RP2350 hoạt động ở chế độ Device (Tốc độ Full-Speed 12 Mbps) */
#define CFG_TUSB_RHPORT0_MODE       (OPT_MODE_DEVICE | OPT_MODE_FULL_SPEED)

#ifndef CFG_TUSB_OS
/** @brief Chạy Bare-metal (Superloop không dùng RTOS) để đảm bảo tính tất định (Determinism) */
#define CFG_TUSB_OS                 OPT_OS_PICO
#endif

#ifndef CFG_TUSB_MEM_SECTION
#define CFG_TUSB_MEM_SECTION
#endif

#ifndef CFG_TUSB_MEM_ALIGN
#define CFG_TUSB_MEM_ALIGN          __attribute__ ((aligned(4)))
#endif

/*--------------------------------------------------------------------
 * CẤU HÌNH USB DEVICE & CÁC LỚP NGOẠI VI (DEVICE CLASS CONFIGURATION)
 *--------------------------------------------------------------------*/

/** @brief Kích thước gói tối đa của Endpoint 0 (Control Endpoint) là 64 bytes */
#define CFG_TUD_ENDPOINT0_SIZE      (64U)

/** @brief Bật 1 giao diện HID (dành riêng cho FIDO2 / CTAP2 Authenticator) */
#define CFG_TUD_HID                 (1U)

/** @brief Bật 1 giao diện CDC (dành cho Debug Log & CLI kiểm thử) */
#define CFG_TUD_CDC                 (1U)

/** @brief Tắt các lớp USB không sử dụng để tiết kiệm SRAM */
#define CFG_TUD_MSC                 (0U)
#define CFG_TUD_MIDI                (0U)
#define CFG_TUD_VENDOR              (0U)

/*--------------------------------------------------------------------
 * KÍCH THƯỚC BỘ ĐỆM FIFO TĨNH (STATIC BUFFER SIZES - MISRA-C Dir 4.12)
 *--------------------------------------------------------------------*/

/** @brief Mỗi khung CTAPHID có kích thước chính xác 64 bytes (cả chiều IN và OUT) */
#define CFG_TUD_HID_EP_BUFSIZE      (64U)

/** @brief Kích thước bộ đệm thu/phát cho cổng CDC Serial (256 bytes tĩnh) */
#define CFG_TUD_CDC_RX_BUFSIZE      (256U)
#define CFG_TUD_CDC_TX_BUFSIZE      (256U)
#define CFG_TUD_CDC_EP_BUFSIZE      (64U)

#ifdef __cplusplus
}
#endif

#endif /* TUSB_CONFIG_H */
