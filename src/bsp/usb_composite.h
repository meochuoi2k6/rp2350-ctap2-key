/**
 * @file usb_composite.h
 * @brief Giao diện điều khiển thiết bị USB Composite (`HID FIDO2 64B` + `CDC Serial`) trên RP2350.
 *
 * @details
 * File này thuộc tầng BSP (`src/bsp/`), đóng vai trò cầu nối giữa thư viện `TinyUSB` và tầng
 * ứng dụng (`src/app/main.c`) / tầng giao vận (`src/module/ctaphid/`):
 * - Tầng `app/` và `module/` chỉ giao tiếp qua các hàm tại đây và hợp đồng `usb_hid_if_t`,
 *   tuyệt đối không `#include "tusb.h"` trực tiếp.
 */

#ifndef USB_COMPOSITE_H
#define USB_COMPOSITE_H

#include <stdint.h>
#include <stdbool.h>
#include "app_error.h"
#include "usb_transport_if.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Khởi tạo các hàng đợi vòng tĩnh và ngăn xếp USB Device (`TinyUSB`).
 * @return app_err_t `APP_ERR_OK` nếu khởi tạo thành công, `APP_ERR_COMM` nếu lỗi phần cứng USB.
 */
app_err_t usb_composite_init(void);

/**
 * @brief Tiến trình xử lý sự kiện USB non-blocking (`tud_task` + bơm hàng đợi phát HID).
 * @note Bắt buộc gọi liên tục trong vòng lặp `while (true)` ở `main.c`, không được làm nghẽn.
 */
void usb_composite_task(void);

/**
 * @brief Lấy con trỏ tới bảng hợp đồng trừu tượng `usb_hid_if_t` để truyền cho module `ctaphid`.
 * @return const usb_hid_if_t* Con trỏ hằng tới giao diện gửi/nhận khung 64-byte HID.
 */
const usb_hid_if_t *usb_composite_get_hid_interface(void);

/**
 * @brief Kiểm tra thiết bị USB đã hoàn tất quá trình Enumeration (`Mounted`) với Host chưa.
 * @return bool `true` nếu đã cấu hình xong và sẵn sàng truyền thông, `false` nếu chưa/ngắt kết nối.
 */
bool usb_composite_is_mounted(void);

/**
 * @brief In chuỗi ký tự thô ra cổng USB CDC Serial ảo (không nghẽn khi chưa mở Terminal).
 * @param[in] str Con trỏ tới chuỗi kết thúc bằng `'\0'` (không truyền `NULL`).
 */
void usb_cdc_print(const char *str);

/**
 * @brief In chuỗi có định dạng (giống `printf`) ra cổng USB CDC Serial ảo, có chống tràn bộ đệm.
 * @param[in] fmt Chuỗi định dạng chuẩn `printf` (kiểm tra biên dịch bởi cờ `-Wformat=2`).
 * @param[in] ... Danh sách đối số biến thiên tương ứng với chuỗi định dạng `fmt`.
 */
void usb_cdc_printf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

/**
 * @brief Đọc 1 ký tự từ cổng USB CDC Serial ảo (non-blocking) phục vụ giao diện CLI.
 * @param[out] out_ch Con trỏ nhận ký tự đọc được (không được `NULL`).
 * @return bool `true` nếu đọc thành công 1 ký tự mới, `false` nếu FIFO nhận đang rỗng.
 */
bool usb_cdc_read_char(char *out_ch);

#ifdef __cplusplus
}
#endif

#endif /* USB_COMPOSITE_H */
