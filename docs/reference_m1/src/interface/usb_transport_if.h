/**
 * @file usb_transport_if.h
 * @brief Hợp đồng trừu tượng cho tầng truyền thông USB Composite (HID FIDO2 64B + CDC Serial).
 *
 * @details
 * Tách biệt hoàn toàn thư viện `TinyUSB` khỏi máy trạng thái giao thức `CTAPHID` và `CTAP2`.
 * Module `ctaphid` chỉ làm việc với các gói 64-byte thông qua con trỏ giao diện `usb_hid_if_t`.
 */

#ifndef USB_TRANSPORT_IF_H
#define USB_TRANSPORT_IF_H

#include "app_error.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Kích thước cố định của một khung báo cáo USB HID FIDO2 (64 bytes theo chuẩn CTAP2).
 */
#define USB_HID_REPORT_SIZE (64U)

/**
 * @brief Giao diện trừu tượng gửi/nhận báo cáo 64-byte trên kênh USB HID FIDO2.
 */
typedef struct {
    /**
     * @brief Kiểm tra xem Endpoint IN của USB HID đã sẵn sàng gửi gói 64-byte mới chưa.
     * @return bool `true` nếu có thể gửi ngay, `false` nếu FIFO USB đang bận.
     */
    bool (*is_tx_ready)(void);

    /**
     * @brief Gửi một khung 64-byte (Report) từ khóa bảo mật lên máy tính (Host).
     * @param[in] report_64b Con trỏ tới mảng 64 bytes dữ liệu cần gửi (không được NULL).
     * @return app_err_t APP_ERR_OK nếu đã nạp vào bộ đệm USB thành công.
     */
    app_err_t (*send_report)(const uint8_t report_64b[USB_HID_REPORT_SIZE]);

    /**
     * @brief Đọc một khung 64-byte (Report) từ hàng đợi nhận (RX Ring Buffer) nếu có.
     * @param[out] out_report_64b Bộ đệm 64 bytes nhận dữ liệu.
     * @return bool `true` nếu lấy được 1 gói mới từ Host, `false` nếu hàng đợi rỗng.
     */
    bool (*receive_report)(uint8_t out_report_64b[USB_HID_REPORT_SIZE]);
} usb_hid_if_t;

#ifdef __cplusplus
}
#endif

#endif /* USB_TRANSPORT_IF_H */
