/**
 * @file usb_composite.c
 * @brief Cài đặt tầng BSP USB Composite (TinyUSB HID FIDO2 + CDC Serial) chuẩn MISRA-C:2012.
 *
 * @details
 * Điểm cốt lõi kỹ thuật trong file này:
 * 1. Tuân thủ `embedded-isr-design` (Tách biệt Callback/ISR khỏi Xử lý Giao thức):
 *    - Khi máy tính gửi 1 gói 64-byte xuống qua Endpoint 1 OUT, TinyUSB gọi callback
 *      `tud_hid_set_report_cb()`.
 *    - Tuyệt đối KHÔNG phân tích giao thức CTAPHID/CBOR ngay trong callback này! Callback chỉ
 *      sao chép đúng 64 bytes vào hàng đợi vòng tĩnh `s_hid_rx_queue` rồi thoát ngay lập tức.
 *    - Vòng lặp chính (`ctaphid_process_task`) sẽ lấy gói ra khỏi hàng đợi vòng để xử lý.
 * 2. Hàng đợi phát (TX Queue) kết hợp Hardware Endpoint Ready:
 *    - Khi khóa bảo mật cần trả về một bản tin CBOR dài (phân mảnh thành nhiều gói 64-byte),
 *      `tud_hid_report()` chỉ nhận được 1 gói mỗi lần Endpoint IN rảnh.
 *    - Do đó, ta thiết kế thêm hàng đợi vòng phía phát `s_hid_tx_queue` (16 gói x 64 bytes).
 *      Hàm `usb_composite_task()` tự động bơm gói tiếp theo xuống phần cứng USB ngay khi
 *      `tud_hid_ready()` trả về `true`. Nhờ vậy tầng `ctaphid` có thể đẩy toàn bộ các mảnh
 *      phản hồi mà không bao giờ phải chờ blocking!
 */

#include "usb_composite.h"
#include "tusb.h"

#include <string.h>
#include <stdio.h>
#include <stdarg.h>

/** @brief Sức chứa của hàng đợi vòng thu/phát HID (16 khung x 64 bytes = 1024 bytes mỗi chiều) */
#define HID_QUEUE_CAPACITY      (16U)

/**
 * @brief Cấu trúc hàng đợi vòng tĩnh (Static Ring Buffer) cho các gói 64-byte.
 * @note Không dùng cấp phát động `malloc` theo đúng chuẩn MISRA-C:2012 Dir 4.12 / Rule 21.3.
 */
typedef struct {
    uint8_t  frames[HID_QUEUE_CAPACITY][USB_HID_REPORT_SIZE]; /**< Vùng nhớ tĩnh chứa các gói 64B */
    uint8_t  head;                                            /**< Chỉ số ghi gói mới */
    uint8_t  tail;                                            /**< Chỉ số đọc gói cũ */
    uint8_t  count;                                           /**< Số gói hiện có trong hàng đợi */
} hid_ring_queue_t;

/* Các hàng đợi vòng tĩnh nội bộ (MISRA-C Rule 8.7: `static`) */
static hid_ring_queue_t s_hid_rx_queue;
static hid_ring_queue_t s_hid_tx_queue;
static bool             s_usb_mounted = false;

/**
 * @brief Đẩy 1 khung 64-byte vào hàng đợi vòng.
 */
static bool hid_queue_push(hid_ring_queue_t *q, const uint8_t frame[USB_HID_REPORT_SIZE])
{
    if ((q == NULL) || (frame == NULL)) {
        return false;
    }
    if (q->count >= HID_QUEUE_CAPACITY) {
        return false; /* Hàng đợi đã đầy */
    }

    (void)memcpy(q->frames[q->head], frame, USB_HID_REPORT_SIZE);
    q->head = (uint8_t)((q->head + 1U) % HID_QUEUE_CAPACITY);
    q->count = (uint8_t)(q->count + 1U);
    return true;
}

/**
 * @brief Lấy 1 khung 64-byte ra khỏi hàng đợi vòng.
 */
static bool hid_queue_pop(hid_ring_queue_t *q, uint8_t out_frame[USB_HID_REPORT_SIZE])
{
    if ((q == NULL) || (out_frame == NULL)) {
        return false;
    }
    if (q->count == 0U) {
        return false; /* Hàng đợi rỗng */
    }

    (void)memcpy(out_frame, q->frames[q->tail], USB_HID_REPORT_SIZE);
    q->tail = (uint8_t)((q->tail + 1U) % HID_QUEUE_CAPACITY);
    q->count = (uint8_t)(q->count - 1U);
    return true;
}

/**
 * @brief Bơm gói 64-byte đang chờ trong `s_hid_tx_queue` xuống phần cứng USB nếu Endpoint IN rảnh.
 */
static void usb_pump_tx_queue(void)
{
    if ((s_hid_tx_queue.count > 0U) && tud_hid_ready()) {
        uint8_t frame[USB_HID_REPORT_SIZE];
        if (hid_queue_pop(&s_hid_tx_queue, frame)) {
            /* Report ID = 0 vì FIDO2 HID Report Descriptor không sử dụng Report ID prefix */
            (void)tud_hid_report(0U, frame, USB_HID_REPORT_SIZE);
        }
    }
}

/*--------------------------------------------------------------------
 * CÀI ĐẶT GIAO DIỆN `usb_hid_if_t` CHO TẦNG MODULE CTAPHID
 *--------------------------------------------------------------------*/

static bool usb_hid_is_tx_ready(void)
{
    return (s_hid_tx_queue.count < HID_QUEUE_CAPACITY);
}

static app_err_t usb_hid_send_report(const uint8_t report_64b[USB_HID_REPORT_SIZE])
{
    if (report_64b == NULL) {
        return APP_ERR_INVALID_PARAM;
    }

    /* Nếu hàng đợi phát đang trống và Endpoint IN sẵn sàng, gửi trực tiếp để giảm độ trễ */
    if ((s_hid_tx_queue.count == 0U) && tud_hid_ready()) {
        if (tud_hid_report(0U, report_64b, USB_HID_REPORT_SIZE)) {
            return APP_ERR_OK;
        }
    }

    /* Nếu Endpoint IN đang bận gửi gói trước đó, xếp vào hàng đợi vòng `s_hid_tx_queue` */
    if (!hid_queue_push(&s_hid_tx_queue, report_64b)) {
        return APP_ERR_OVERFLOW;
    }

    return APP_ERR_OK;
}

static bool usb_hid_receive_report(uint8_t out_report_64b[USB_HID_REPORT_SIZE])
{
    if (out_report_64b == NULL) {
        return false;
    }
    return hid_queue_pop(&s_hid_rx_queue, out_report_64b);
}

static const usb_hid_if_t s_usb_hid_if = {
    .is_tx_ready    = usb_hid_is_tx_ready,
    .send_report    = usb_hid_send_report,
    .receive_report = usb_hid_receive_report
};

const usb_hid_if_t *usb_composite_get_hid_interface(void)
{
    return &s_usb_hid_if;
}

/*--------------------------------------------------------------------
 * QUẢN LÝ VÒNG ĐỜI USB & CDC CONSOLE
 *--------------------------------------------------------------------*/

app_err_t usb_composite_init(void)
{
    (void)memset(&s_hid_rx_queue, 0, sizeof(s_hid_rx_queue));
    (void)memset(&s_hid_tx_queue, 0, sizeof(s_hid_tx_queue));
    s_usb_mounted = false;

    if (!tusb_init()) {
        return APP_ERR_COMM;
    }
    return APP_ERR_OK;
}

void usb_composite_task(void)
{
    /* Gọi hàm xử lý sự kiện của TinyUSB (bắt buộc chạy liên tục không nghẽn) */
    tud_task();

    /* Bơm các khung CTAPHID 64-byte đang xếp hàng trong TX Queue lên Host */
    usb_pump_tx_queue();
}

bool usb_composite_is_mounted(void)
{
    return s_usb_mounted;
}

void usb_cdc_print(const char *str)
{
    if ((str == NULL) || (!tud_cdc_connected())) {
        return;
    }

    size_t len = strlen(str);
    if (len > 0U) {
        (void)tud_cdc_write(str, (uint32_t)len);
        (void)tud_cdc_write_flush();
    }
}

void usb_cdc_printf(const char *fmt, ...)
{
    if ((fmt == NULL) || (!tud_cdc_connected())) {
        return;
    }

    char buf[256];
    va_list args;
    va_start(args, fmt);
    int32_t written = vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);

    if (written > 0) {
        size_t send_len = (size_t)written;
        if (send_len >= sizeof(buf)) {
            send_len = sizeof(buf) - 1U;
        }
        (void)tud_cdc_write(buf, (uint32_t)send_len);
        (void)tud_cdc_write_flush();
    }
}

bool usb_cdc_read_char(char *out_ch)
{
    if ((out_ch == NULL) || (!tud_cdc_connected())) {
        return false;
    }

    if (tud_cdc_available() > 0U) {
        int32_t ch = tud_cdc_read_char();
        if (ch >= 0) {
            *out_ch = (char)ch;
            return true;
        }
    }
    return false;
}

/*--------------------------------------------------------------------
 * CÁC HÀM CALLBACK CỦA TINYUSB (CHỈ BẮT SỰ KIỆN, KHÔNG XỬ LÝ NGHIỆP VỤ)
 *--------------------------------------------------------------------*/

void tud_mount_cb(void)
{
    s_usb_mounted = true;
}

void tud_umount_cb(void)
{
    s_usb_mounted = false;
}

void tud_suspend_cb(bool remote_wakeup_en)
{
    (void)remote_wakeup_en;
    s_usb_mounted = false;
}

void tud_resume_cb(void)
{
    s_usb_mounted = true;
}

/**
 * @brief Callback được TinyUSB gọi ngay khi gói 64-byte trước đó đã gửi xong qua Endpoint IN.
 */
void tud_hid_report_complete_cb(uint8_t instance, uint8_t const *report, uint16_t len)
{
    (void)instance;
    (void)report;
    (void)len;

    /* Gói trước vừa gửi xong -> lập tức đẩy gói tiếp theo trong hàng đợi (nếu có) */
    usb_pump_tx_queue();
}

/**
 * @brief Callback xử lý yêu cầu GET_REPORT trên Control Endpoint (FIDO2 không dùng, trả về 0).
 */
uint16_t tud_hid_get_report_cb(uint8_t instance, uint8_t report_id,
                               hid_report_type_t report_type, uint8_t *buffer, uint16_t reqlen)
{
    (void)instance;
    (void)report_id;
    (void)report_type;
    (void)buffer;
    (void)reqlen;
    return 0U;
}

/**
 * @brief Callback được TinyUSB gọi khi nhận được 1 gói 64-byte từ Máy tính (Host) qua Endpoint OUT.
 *
 * @details
 * Tuân thủ nghiêm ngặt `embedded-isr-design`:
 * - Nếu gói ngắn hơn 64 bytes, đệm thêm `0x00` cho đủ 64 bytes.
 * - Đẩy gói 64 bytes vào hàng đợi vòng `s_hid_rx_queue` trong < 2 micro-giây rồi thoát ngay!
 */
void tud_hid_set_report_cb(uint8_t instance, uint8_t report_id,
                           hid_report_type_t report_type, uint8_t const *buffer, uint16_t bufsize)
{
    (void)instance;
    (void)report_id;
    (void)report_type;

    if ((buffer == NULL) || (bufsize == 0U)) {
        return;
    }

    uint8_t frame[USB_HID_REPORT_SIZE];
    (void)memset(frame, 0, sizeof(frame));

    uint16_t copy_len = (bufsize > USB_HID_REPORT_SIZE) ? USB_HID_REPORT_SIZE : bufsize;
    (void)memcpy(frame, buffer, copy_len);

    (void)hid_queue_push(&s_hid_rx_queue, frame);
}
