/**
 * @file usb_transport_if.h
 * @brief Hợp đồng trừu tượng cho tầng truyền thông USB Composite (HID FIDO2 64B + CDC Serial).
 *
 * @details
 * Tại sao phải có file Interface này trong Kiến trúc 5 Tầng?
 * - Theo `embedded-architecture`, tầng nghiệp vụ (`src/module/ctaphid/`) tuyệt đối
 *   không được `#include "tusb.h"` hay gọi trực tiếp hàm của `TinyUSB`.
 * - Nhờ struct con trỏ hàm `usb_hid_if_t`, module `ctaphid` chỉ làm việc với các
 *   khung dữ liệu 64 bytes thuần C (`USB_HID_REPORT_SIZE = 64U`), giúp sau này ta có
 *   thể thay đổi USB stack hoặc chạy Mock Unit Test trực tiếp trên PC (x86_64).
 */

#ifndef USB_TRANSPORT_IF_H
#define USB_TRANSPORT_IF_H

#include "app_error.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Kích thước cố định của một khung báo cáo USB HID FIDO2 (64 bytes theo chuẩn CTAPHID).
 */
#define USB_HID_REPORT_SIZE (64U)

/**
 * @brief Giao diện trừu tượng gửi/nhận báo cáo 64-byte trên kênh USB HID FIDO2.
 */
typedef struct {
    /**
     * @brief Kiểm tra xem kênh phát HID IN (`EP 0x81`) có còn chỗ để nhận gói mới không.
     * @return bool `true` nếu có thể gửi hoặc xếp hàng thêm gói, `false` nếu FIFO đang bận/đầy.
     */
    bool (*is_tx_ready)(void);

    /**
     * @brief Gửi một khung 64-byte (Report) từ khóa bảo mật lên máy tính (Host).
     * @param[in] report_64b Mảng cố định 64 bytes dữ liệu cần gửi (không được NULL).
     * @return app_err_t `APP_ERR_OK` nếu gửi/nạp hàng đợi thành công, hoặc mã lỗi `app_err_t`.
     */
    app_err_t (*send_report)(const uint8_t report_64b[USB_HID_REPORT_SIZE]);

    /**
     * @brief Lấy một khung 64-byte (Report) từ hàng đợi nhận (RX Ring Buffer) nếu có.
     * @param[out] out_report_64b Bộ đệm 64 bytes nhận dữ liệu (không được NULL).
     * @return bool `true` nếu rút được 1 gói mới từ Host, `false` nếu hàng đợi rỗng.
     */
    bool (*receive_report)(uint8_t out_report_64b[USB_HID_REPORT_SIZE]);
} usb_hid_if_t;

#ifdef __cplusplus
}
#endif

#endif /* USB_TRANSPORT_IF_H */
