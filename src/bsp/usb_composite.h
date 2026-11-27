#ifndef USB_COMPOSITE_H
#define USB_COMPOSITE_H

#include "app_error.h"
#include "usb_transport_if.h"
#include "usb_composite.h"
#include "tusb.h"
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <stdarg.h>
#include <stdio.h>

/**
 * @brief Kích thước hàng đợi vòng cho I/O của USB.
 */
#define HID_QUEUE_CAPACITY (16U)

#ifdef __cplusplus
extern "C" {
#endif

app_err_t usb_composite_init(void);

void usb_composite_task(void);

const usb_hid_if_t *usb_composite_get_hid_interface(void);

bool usb_composite_is_mounted(void);

void usb_cdc_print(const char *str);

void usb_cdc_printf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

bool usb_cdc_read_char(char *out_ch);

#ifdef __cplusplus
}
#endif

#endif /* USB_COMPOSITE_H */