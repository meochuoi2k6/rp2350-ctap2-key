/**
 * @file usb_composite.h
 * @brief Tầng BSP quản lý giao tiếp USB Composite (TinyUSB HID FIDO2 Ring Buffer + CDC Console).
 *
 * @details
 * File này đóng vai trò cầu nối giữa thư viện `TinyUSB` và tầng nghiệp vụ `src/module/ctaphid/`:
 * - Cung cấp hàng đợi vòng tĩnh (Ring Buffer 16 khung x 64 bytes) lưu các gói HID OUT từ Host
 *   để callback `tud_hid_set_report_cb()` thoát ra tức thời theo nguyên tắc "Fast In, Fast Out"
 *   của skill `embedded-isr-design`.
 * - Cung cấp thể hiện `usb_hid_if_t` cho tầng `ctaphid`.
 * - Cung cấp các hàm đọc/ghi non-blocking trên cổng CDC Serial phục vụ Debug Log và CLI.
 */

#ifndef USB_COMPOSITE_H
#define USB_COMPOSITE_H

#include "usb_transport_if.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Khởi tạo ngăn xếp TinyUSB Device và hàng đợi vòng HID FIDO2.
 * @return app_err_t APP_ERR_OK khi khởi tạo thành công.
 */
app_err_t usb_composite_init(void);

/**
 * @brief Hàm tiến trình USB non-blocking; BẮT BUỘC được gọi liên tục trong vòng lặp `main()`.
 */
void usb_composite_task(void);

/**
 * @brief Lấy con trỏ tới giao diện truyền thông USB HID 64-byte (`usb_hid_if_t`).
 * @return const usb_hid_if_t* Con trỏ hằng trỏ tới giao diện USB HID.
 */
const usb_hid_if_t *usb_composite_get_hid_interface(void);

/**
 * @brief Kiểm tra xem thiết bị USB đã được máy tính cấu hình (Mounted) chưa.
 * @return bool `true` nếu USB đã kết nối và sẵn sàng.
 */
bool usb_composite_is_mounted(void);

/**
 * @brief In một chuỗi ký tự kết thúc bằng NULL ra cổng USB CDC Serial (Non-blocking).
 * @param[in] str Chuỗi ký tự ASCII cần in.
 */
void usb_cdc_print(const char *str);

/**
 * @brief In thông điệp định dạng (tương tự printf) ra cổng USB CDC Serial (Non-blocking).
 * @param[in] fmt Chuỗi định dạng.
 */
void usb_cdc_printf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

/**
 * @brief Đọc 1 ký tự từ cổng USB CDC Serial nếu có (Non-blocking).
 * @param[out] out_ch Con trỏ nhận ký tự đọc được.
 * @return bool `true` nếu đọc được 1 ký tự, `false` nếu bộ đệm thu CDC đang rỗng.
 */
bool usb_cdc_read_char(char *out_ch);

#ifdef __cplusplus
}
#endif

#endif /* USB_COMPOSITE_H */
