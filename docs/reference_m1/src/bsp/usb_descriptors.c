/**
 * @file usb_descriptors.c
 * @brief Định nghĩa bộ USB Descriptors cho thiết bị Composite (CTAPHID FIDO2 + CDC Serial).
 *
 * @details
 * Giải thích kiến trúc giao tiếp USB cho bảo vệ đồ án:
 * 1. FIDO Alliance HID Report Descriptor (34 bytes chuẩn):
 *    - Khai báo `Usage Page = 0xF1D0` (FIDO Alliance Page) và `Usage = 0x01` (U2F/CTAP2 Authenticator).
 *    - Khi hệ điều hành (Linux `hidraw`, Windows `WebAuthn API`, macOS `IOHIDManager`) đọc thấy
 *      cặp `(0xF1D0, 0x01)` này, nó tự động nhận diện thiết bị là Khóa bảo mật FIDO2 phần cứng!
 *    - Khai báo `Usage 0x20` (Data In - 64 bytes) và `Usage 0x21` (Data Out - 64 bytes).
 * 2. Composite Device với IAD (Interface Association Descriptor):
 *    - Vì giao diện CDC Serial sử dụng 2 USB Interfaces liên tiếp (1 Control + 1 Data) kết hợp
 *      cùng 1 USB Interface của HID FIDO2 trên cùng một thiết bị, chuẩn USB 2.0 yêu cầu Device
 *      Descriptor phải đặt bộ ba `bDeviceClass = 0xEF (Misc)`, `bDeviceSubClass = 0x02`,
 *      `bDeviceProtocol = 0x01 (IAD)`. Nếu thiếu bộ ba này, Windows 10/11 sẽ không nhận đồng thời
 *      cả khóa FIDO2 lẫn cổng COM ảo!
 */

#include "tusb.h"
#include "pico/unique_id.h"
#include <string.h>

/*--------------------------------------------------------------------
 * ĐỊNH NGHĨA MÃ ĐỊNH DANH USB (VID / PID / INTERFACES / ENDPOINTS)
 *--------------------------------------------------------------------*/

/** @brief Vendor ID: Raspberry Pi / TinyUSB Demo VID */
#define USB_VID                     (0x2E8AU)
/** @brief Product ID: Composite HID FIDO2 + CDC */
#define USB_PID                     (0x4025U)
/** @brief Phiên bản thiết bị USB BCD 1.0.0 */
#define USB_BCD_DEVICE              (0x0100U)

/** @brief Thứ tự các giao diện (Interface Numbers) trong Configuration Descriptor */
enum {
    ITF_NUM_HID_FIDO = 0,       /**< Interface 0: HID FIDO2 Authenticator */
    ITF_NUM_CDC_CTRL,           /**< Interface 1: CDC Communication Control */
    ITF_NUM_CDC_DATA,           /**< Interface 2: CDC Data Stream */
    ITF_NUM_TOTAL               /**< Tổng cộng 3 Interfaces */
};

/** @brief Địa chỉ các Endpoints vật lý trên bộ điều khiển USB của RP2350 */
#define EPNUM_HID_OUT               (0x01U)
#define EPNUM_HID_IN                (0x81U)
#define EPNUM_CDC_NOTIF             (0x82U)
#define EPNUM_CDC_OUT               (0x03U)
#define EPNUM_CDC_IN                (0x83U)

/** @brief Khoảng thời gian Host thăm dò (Polling Interval) kênh HID FIDO2: 2 ms */
#define HID_FIDO_POLL_INTERVAL_MS   (2U)

/*--------------------------------------------------------------------
 * 1. FIDO2 / CTAP2 HID REPORT DESCRIPTOR (CHÍNH XÁC 34 BYTES CHUẨN FIDO)
 *--------------------------------------------------------------------*/

/**
 * @brief Bảng mô tả báo cáo HID 34 bytes theo đúng đặc tả FIDO2 CTAP2 §8.1.8.1.
 * @note Từng byte dưới đây được giải thích rõ ràng để phục vụ câu hỏi vấn đáp của giảng viên.
 */
static const uint8_t s_desc_hid_report_fido[] = {
    0x06U, 0xD0U, 0xF1U, /* Usage Page (0xF1D0) - Trang chức năng riêng của Liên minh FIDO */
    0x09U, 0x01U,        /* Usage (0x01)        - Thiết bị xác thực FIDO Authenticator     */
    0xA1U, 0x01U,        /* Collection (Application)                                       */

    /* Định nghĩa gói dữ liệu gửi từ Khóa -> Máy tính (Input Report: 64 bytes) */
    0x09U, 0x20U,        /*   Usage (0x20)      - FIDO Input Report Data                   */
    0x15U, 0x00U,        /*   Logical Minimum (0)                                          */
    0x26U, 0xFFU, 0x00U, /*   Logical Maximum (255)                                        */
    0x75U, 0x08U,        /*   Report Size (8 bits = 1 byte)                                */
    0x95U, 0x40U,        /*   Report Count (0x40 = 64 bytes mỗi khung)                     */
    0x81U, 0x02U,        /*   Input (Data, Variable, Absolute)                             */

    /* Định nghĩa gói dữ liệu gửi từ Máy tính -> Khóa (Output Report: 64 bytes) */
    0x09U, 0x21U,        /*   Usage (0x21)      - FIDO Output Report Data                  */
    0x15U, 0x00U,        /*   Logical Minimum (0)                                          */
    0x26U, 0xFFU, 0x00U, /*   Logical Maximum (255)                                        */
    0x75U, 0x08U,        /*   Report Size (8 bits = 1 byte)                                */
    0x95U, 0x40U,        /*   Report Count (0x40 = 64 bytes mỗi khung)                     */
    0x91U, 0x02U,        /*   Output (Data, Variable, Absolute)                            */

    0xC0U                /* End Collection                                                 */
};

/**
 * @brief Callback của TinyUSB trả về HID Report Descriptor khi Host yêu cầu.
 */
uint8_t const *tud_hid_descriptor_report_cb(uint8_t instance)
{
    (void)instance;
    return s_desc_hid_report_fido;
}

/*--------------------------------------------------------------------
 * 2. USB DEVICE DESCRIPTOR
 *--------------------------------------------------------------------*/

static const tusb_desc_device_t s_desc_device = {
    .bLength            = sizeof(tusb_desc_device_t),
    .bDescriptorType    = TUSB_DESC_DEVICE,
    .bcdUSB             = 0x0200U,          /* Chuẩn USB 2.0 */

    /* Bắt buộc dùng Misc / Common / IAD cho thiết bị USB Composite có CDC */
    .bDeviceClass       = TUSB_CLASS_MISC,
    .bDeviceSubClass    = MISC_SUBCLASS_COMMON,
    .bDeviceProtocol    = MISC_PROTOCOL_IAD,

    .bMaxPacketSize0    = CFG_TUD_ENDPOINT0_SIZE,
    .idVendor           = USB_VID,
    .idProduct          = USB_PID,
    .bcdDevice          = USB_BCD_DEVICE,

    .iManufacturer      = 0x01U,
    .iProduct           = 0x02U,
    .iSerialNumber      = 0x03U,

    .bNumConfigurations = 0x01U
};

uint8_t const *tud_descriptor_device_cb(void)
{
    return (uint8_t const *)&s_desc_device;
}

/*--------------------------------------------------------------------
 * 3. USB CONFIGURATION DESCRIPTOR (HID FIDO2 IN/OUT + CDC)
 *--------------------------------------------------------------------*/

#define CONFIG_TOTAL_LEN    (TUD_CONFIG_DESC_LEN + TUD_HID_INOUT_DESC_LEN + TUD_CDC_DESC_LEN)

static const uint8_t s_desc_configuration[] = {
    /* Header cấu hình tổng: 100 mA, hỗ trợ Remote Wakeup */
    TUD_CONFIG_DESCRIPTOR(1U, ITF_NUM_TOTAL, 0U, CONFIG_TOTAL_LEN, 0x00U, 100U),

    /* Interface 0: HID FIDO2 với cả 2 Endpoint Interrupt IN (0x81) và OUT (0x01) 64-byte */
    TUD_HID_INOUT_DESCRIPTOR(ITF_NUM_HID_FIDO, 4U, HID_ITF_PROTOCOL_NONE,
                             sizeof(s_desc_hid_report_fido),
                             EPNUM_HID_OUT, EPNUM_HID_IN,
                             CFG_TUD_HID_EP_BUFSIZE, HID_FIDO_POLL_INTERVAL_MS),

    /* Interface 1 & 2: Cổng CDC Serial ảo (Debug Log & CLI) */
    TUD_CDC_DESCRIPTOR(ITF_NUM_CDC_CTRL, 5U, EPNUM_CDC_NOTIF,
                       8U, EPNUM_CDC_OUT, EPNUM_CDC_IN, CFG_TUD_CDC_EP_BUFSIZE)
};

uint8_t const *tud_descriptor_configuration_cb(uint8_t index)
{
    (void)index;
    return s_desc_configuration;
}

/*--------------------------------------------------------------------
 * 4. USB STRING DESCRIPTORS
 *--------------------------------------------------------------------*/

static const char *const s_string_desc_arr[] = {
    (const char[]){ 0x09, 0x04 },           /* 0: Ngôn ngữ hỗ trợ: Tiếng Anh (0x0409) */
    "RP2350 Embedded Security Lab",         /* 1: Tên nhà sản xuất (Manufacturer) */
    "RP2350 CTAP2 FIDO2 Security Key",      /* 2: Tên sản phẩm (Product) */
    "",                                     /* 3: Số Serial (Đọc động từ Unique ID của Flash) */
    "FIDO2 CTAPHID Authenticator",          /* 4: Tên giao diện HID */
    "CTAP2 Debug & CLI Console"             /* 5: Tên giao diện CDC */
};

/* Bộ đệm tĩnh chứa chuỗi UTF-16LE trả về cho Host (Tối đa 32 ký tự) */
static uint16_t s_desc_str[33];

uint16_t const *tud_descriptor_string_cb(uint8_t index, uint16_t langid)
{
    (void)langid;

    uint8_t chr_count = 0U;
    char serial_buf[2U * PICO_UNIQUE_BOARD_ID_SIZE_BYTES + 1U];

    if (index == 0U) {
        s_desc_str[1] = 0x0409U;
        chr_count = 1U;
    } else {
        if (index >= (sizeof(s_string_desc_arr) / sizeof(s_string_desc_arr[0]))) {
            return NULL;
        }

        const char *str = s_string_desc_arr[index];
        if (index == 3U) {
            /* Lấy mã định danh duy nhất 64-bit của chip QSPI Flash làm USB Serial Number */
            pico_get_unique_board_id_string(serial_buf, sizeof(serial_buf));
            str = serial_buf;
        }

        size_t max_len = strlen(str);
        if (max_len > 31U) {
            max_len = 31U;
        }

        chr_count = (uint8_t)max_len;
        for (uint8_t i = 0U; i < chr_count; ++i) {
            s_desc_str[1U + i] = (uint16_t)((uint8_t)str[i]);
        }
    }

    /* Byte đầu tiên là tổng chiều dài (2 + 2*chr_count), byte thứ hai là kiểu STRING (0x03) */
    s_desc_str[0] = (uint16_t)(((uint16_t)TUSB_DESC_STRING << 8U) | (2U * (uint16_t)chr_count + 2U));

    return s_desc_str;
}
