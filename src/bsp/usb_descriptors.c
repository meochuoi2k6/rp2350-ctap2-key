/**
 * @file usb_descriptors.c
 * @brief Định nghĩa bộ USB Descriptors cho thiết bị Composite (`CTAPHID FIDO2` + `CDC Serial`).
 *
 * @details
 * Giải thích 2 điểm cốt lõi cho bảo vệ đồ án:
 * 1. FIDO Alliance HID Report Descriptor (chính xác 34 bytes):
 *    - Khai báo `Usage Page = 0xF1D0` (FIDO Alliance) và `Usage = 0x01` (FIDO Authenticator).
 *    - Khai báo cặp `Input Report (0x20)` và `Output Report (0x21)`, mỗi gói đúng 64 bytes
 *      (8 bits * 64 = 512 bits) và KHÔNG dùng Report ID.
 *    - Lưu ý: `Logical Maximum (255)` bắt buộc mã hóa bằng 2 bytes Little-Endian (`0xFFU, 0x00U`)
 *      vì chuẩn USB HID 1.11 quy định Logical Min/Max là số nguyên có dấu (nếu viết 1 byte
 *      `0xFFU`, OS sẽ hiểu nhầm là `-1` < `Logical Min = 0` và từ chối thiết bị!).
 * 2. Thiết bị Composite với IAD (Interface Association Descriptor):
 *    - Cổng CDC ACM chiếm 2 USB Interfaces liên tiếp (`ITF 1: Control` + `ITF 2: Data`), đi
 *      cùng `ITF 0: HID FIDO2`. Do đó Device Descriptor BẮT BUỘC đặt bộ ba
 *      `bDeviceClass = 0xEF (Misc)`, `bDeviceSubClass = 0x02 (Common)`, `bDeviceProtocol = 0x01 (IAD)`
 *      để Windows 10/11 gom đúng cặp CDC và nhận song song cả FIDO2 lẫn cổng COM ảo.
 */

#include "tusb.h"
#include "pico/unique_id.h"
#include <stdint.h>
#include <string.h>

/*--------------------------------------------------------------------
 * ĐỊNH DANH USB, INTERFACES & ENDPOINTS
 *--------------------------------------------------------------------*/

/** @brief Vendor ID: Raspberry Pi VID */
#define USB_VID                     (0x2E8AU)
/** @brief Product ID: Composite HID FIDO2 + CDC (dùng trong phòng lab) */
#define USB_PID                     (0x4025U)
/** @brief Phiên bản firmware thiết bị dạng BCD (1.0.0) */
#define USB_BCD_DEVICE              (0x0100U)

/** @brief Chỉ số các USB Interface trong Configuration Descriptor */
enum {
    ITF_NUM_HID_FIDO = 0,   /**< Interface 0: HID FIDO2 Authenticator */
    ITF_NUM_CDC_CTRL,       /**< Interface 1: CDC Communication Control (ACM) */
    ITF_NUM_CDC_DATA,       /**< Interface 2: CDC Data Bulk Stream */
    ITF_NUM_TOTAL           /**< Tổng cộng 3 Interfaces */
};

/**
 * @brief Địa chỉ Endpoint vật lý (Bit 7 = 0: OUT Host->Dev, Bit 7 = 1: IN Dev->Host).
 */
#define EPNUM_HID_OUT               (0x01U)
#define EPNUM_HID_IN                (0x81U)
#define EPNUM_CDC_NOTIF             (0x82U)
#define EPNUM_CDC_OUT               (0x03U)
#define EPNUM_CDC_IN                (0x83U)

/** @brief Chu kỳ Host thăm dò kênh Interrupt HID FIDO2: 2 ms */
#define HID_FIDO_POLL_INTERVAL_MS   (2U)

/*--------------------------------------------------------------------
 * 1. FIDO2 / CTAP2 HID REPORT DESCRIPTOR (34 BYTES CHUẨN FIDO)
 *--------------------------------------------------------------------*/

static const uint8_t s_desc_hid_report_fido[] = {
    0x06U, 0xD0U, 0xF1U, /* Usage Page (0xF1D0) - Trang riêng của FIDO Alliance (Little-Endian) */
    0x09U, 0x01U,        /* Usage (0x01)        - Thiết bị U2F/FIDO2 Authenticator             */
    0xA1U, 0x01U,        /* Collection (Application)                                           */

    /* Khai báo gói INPUT (Pico 2 -> PC: 64 bytes) */
    0x09U, 0x20U,        /*   Usage (0x20)      - FIDO Input Report Data                       */
    0x15U, 0x00U,        /*   Logical Minimum (0)                                              */
    0x26U, 0xFFU, 0x00U, /*   Logical Maximum (+255, dùng 2 bytes để tránh dấu âm)             */
    0x75U, 0x08U,        /*   Report Size (8 bits = 1 byte)                                    */
    0x95U, 0x40U,        /*   Report Count (0x40 = 64 bytes)                                   */
    0x81U, 0x02U,        /*   Input (Data, Variable, Absolute)                                 */

    /* Khai báo gói OUTPUT (PC -> Pico 2: 64 bytes) */
    0x09U, 0x21U,        /*   Usage (0x21)      - FIDO Output Report Data                      */
    0x15U, 0x00U,        /*   Logical Minimum (0)                                              */
    0x26U, 0xFFU, 0x00U, /*   Logical Maximum (+255)                                           */
    0x75U, 0x08U,        /*   Report Size (8 bits)                                             */
    0x95U, 0x40U,        /*   Report Count (0x40 = 64 bytes)                                   */
    0x91U, 0x02U,        /*   Output (Data, Variable, Absolute)                                */

    0xC0U                /* End Collection                                                     */
};

/**
 * @brief Callback TinyUSB trả về HID Report Descriptor cho giao diện FIDO2.
 *
 * @param[in] instance Chỉ số HID interface instance (không dùng, luôn là `0U`).
 * @return uint8_t const* Con trỏ tới mảng hằng `s_desc_hid_report_fido` (34 bytes).
 */
uint8_t const *tud_hid_descriptor_report_cb(uint8_t instance)
{
    (void)instance; /* Chỉ có 1 HID instance duy nhất (instance 0) */
    return s_desc_hid_report_fido;
}

/*--------------------------------------------------------------------
 * 2. USB DEVICE DESCRIPTOR (18 BYTES)
 *--------------------------------------------------------------------*/

static const tusb_desc_device_t s_desc_device = {
    .bLength            = (uint8_t)sizeof(tusb_desc_device_t),
    .bDescriptorType    = (uint8_t)TUSB_DESC_DEVICE,
    .bcdUSB             = 0x0200U,              /* Chuẩn USB 2.0 (BCD) */

    /* Bộ ba bắt buộc để hệ điều hành nhận diện Composite Device dùng IAD (HID + CDC) */
    .bDeviceClass       = (uint8_t)TUSB_CLASS_MISC,
    .bDeviceSubClass    = (uint8_t)MISC_SUBCLASS_COMMON,
    .bDeviceProtocol    = (uint8_t)MISC_PROTOCOL_IAD,

    .bMaxPacketSize0    = (uint8_t)CFG_TUD_ENDPOINT0_SIZE,
    .idVendor           = USB_VID,
    .idProduct          = USB_PID,
    .bcdDevice          = USB_BCD_DEVICE,

    .iManufacturer      = 0x01U,
    .iProduct           = 0x02U,
    .iSerialNumber      = 0x03U,

    .bNumConfigurations = 0x01U
};

/**
 * @brief Callback TinyUSB trả về USB Device Descriptor (18 bytes) khi Host enumerate.
 *
 * @return uint8_t const* Con trỏ tới cấu trúc hằng `s_desc_device`.
 */
uint8_t const *tud_descriptor_device_cb(void)
{
    /* MISRA-C:2012 Deviation: Rule 11.3 - TinyUSB yêu cầu trả về con trỏ byte tới struct Descriptor tĩnh */
    return (uint8_t const *)&s_desc_device;
}

/*--------------------------------------------------------------------
 * 3. USB CONFIGURATION DESCRIPTOR (9 + 32 + 66 = 107 BYTES)
 *--------------------------------------------------------------------*/

#define CONFIG_TOTAL_LEN    (TUD_CONFIG_DESC_LEN + TUD_HID_INOUT_DESC_LEN + TUD_CDC_DESC_LEN)

static const uint8_t s_desc_configuration[] = {
    /* Header cấu hình tổng: Bus-powered (0x00U), dòng tối đa 100 mA */
    TUD_CONFIG_DESCRIPTOR(1U, ITF_NUM_TOTAL, 0U, CONFIG_TOTAL_LEN, 0x00U, 100U),

    /* Interface 0: HID FIDO2 với cặp Interrupt OUT (0x01) & IN (0x81) 64-byte */
    TUD_HID_INOUT_DESCRIPTOR(ITF_NUM_HID_FIDO, 4U, HID_ITF_PROTOCOL_NONE,
                             sizeof(s_desc_hid_report_fido),
                             EPNUM_HID_OUT, EPNUM_HID_IN,
                             CFG_TUD_HID_EP_BUFSIZE, HID_FIDO_POLL_INTERVAL_MS),

    /* Interface 1 & 2: Cổng CDC Serial ảo (IAD + Control + Data Bulk) */
    TUD_CDC_DESCRIPTOR(ITF_NUM_CDC_CTRL, 5U, EPNUM_CDC_NOTIF,
                       8U, EPNUM_CDC_OUT, EPNUM_CDC_IN, CFG_TUD_CDC_EP_BUFSIZE)
};

/**
 * @brief Callback TinyUSB trả về USB Configuration Descriptor gộp HID + CDC (107 bytes).
 *
 * @param[in] index Chỉ số cấu hình USB (không dùng, thiết bị chỉ có 1 configuration).
 * @return uint8_t const* Con trỏ tới mảng hằng `s_desc_configuration`.
 */
uint8_t const *tud_descriptor_configuration_cb(uint8_t index)
{
    (void)index; /* Chỉ có 1 Configuration duy nhất (index 0) */
    return s_desc_configuration;
}

/*--------------------------------------------------------------------
 * 4. USB STRING DESCRIPTORS (ĐỊNH DẠNG UTF-16LE)
 *--------------------------------------------------------------------*/

static const char *const s_string_desc_arr[] = {
    "\x09\x04",                             /* 0: Ngôn ngữ English US (0x0409, Little-Endian) */
    "RP2350 Embedded Security Lab",         /* 1: Manufacturer */
    "RP2350 CTAP2 FIDO2 Security Key",      /* 2: Product */
    "",                                     /* 3: Serial (đọc động từ OTP Unique ID của RP2350) */
    "FIDO2 CTAPHID Authenticator",          /* 4: HID Interface name */
    "CTAP2 Debug & CLI Console"             /* 5: CDC Interface name */
};

/* Bộ đệm tĩnh UTF-16LE trả về cho Host (1 phần tử header + tối đa 31 ký tự) */
static uint16_t s_desc_str[33];

/**
 * @brief Callback TinyUSB trả về USB String Descriptor mã hóa UTF-16LE theo chỉ số chuỗi.
 *
 * @param[in] index  Chỉ số chuỗi cần đọc (`0`: LangID, `1`: Manufacturer, `2`: Product, `3`: OTP Serial, `4..5`: Interface names).
 * @param[in] langid Mã ngôn ngữ USB Host yêu cầu (không dùng, mặc định English US `0x0409`).
 * @return uint16_t const* Con trỏ tới bộ đệm tĩnh `s_desc_str` (UTF-16LE), hoặc `NULL` nếu `index` ngoài phạm vi.
 */
uint16_t const *tud_descriptor_string_cb(uint8_t index, uint16_t langid)
{
    (void)langid;

    uint16_t const *result = NULL;
    uint8_t chr_count = 0U;
    char serial_buf[(2U * PICO_UNIQUE_BOARD_ID_SIZE_BYTES) + 1U];

    if (index == 0U) {
        s_desc_str[1] = 0x0409U;
        chr_count = 1U;
        s_desc_str[0] = (uint16_t)(((uint32_t)TUSB_DESC_STRING << 8U) |
                                   ((2U * (uint32_t)chr_count) + 2U));
        result = s_desc_str;
    } else {
        const size_t str_arr_count = sizeof(s_string_desc_arr) / sizeof(s_string_desc_arr[0]);

        if ((size_t)index < str_arr_count) {
            const char *str = s_string_desc_arr[index];

            if (index == 3U) {
                /* Trên RP2350, pico_unique_id lấy 64-bit Unique ID đọc từ bộ nhớ OTP lúc boot */
                pico_get_unique_board_id_string(serial_buf, (unsigned int)sizeof(serial_buf));
                str = serial_buf;
            }

            size_t max_len = strlen(str);
            if (max_len > 31U) {
                max_len = 31U;
            }

            chr_count = (uint8_t)max_len;
            for (uint8_t i = 0U; i < chr_count; ++i) {
                /* Chuyển từng ký tự ASCII 8-bit sang UTF-16LE 16-bit */
                s_desc_str[1U + i] = (uint16_t)((uint8_t)str[i]);
            }

            /* Byte thấp: tổng số byte = 2 + 2*chr_count; Byte cao: TUSB_DESC_STRING (0x03) */
            s_desc_str[0] = (uint16_t)(((uint32_t)TUSB_DESC_STRING << 8U) |
                                       ((2U * (uint32_t)chr_count) + 2U));
            result = s_desc_str;
        }
    }

    return result;
}
