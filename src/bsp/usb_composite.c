/**
 * @file usb_composite.c
 * @brief Trình điều khiển USB Composite (`HID FIDO2 64B` + `CDC Serial`) dùng `TinyUSB`.
 *
 * @details
 * Kiến trúc truyền thông tuân thủ nghiêm ngặt `MISRA-C:2012` và nguyên tắc **Fast In, Fast Out**:
 * - Toàn bộ bộ đệm thu/phát (`s_hid_rx_queue`, `s_hid_tx_queue`) được cấp phát tĩnh hoàn toàn
 *   (Dir 4.12 / Rule 21.3 cấm `malloc`/`free`), tránh phân mảnh RAM trên hệ nhúng.
 * - Callback `tud_hid_set_report_cb()` từ TinyUSB chỉ sao chép nhanh gói 64 bytes vào hàng đợi
 *   vòng và thoát ngay trong < 2 us, không giải mã CTAP2 hay in log làm nghẽn bus USB.
 */

#include "usb_composite.h"
#include "tusb.h"
#include <string.h>
#include <stdarg.h>
#include <stdio.h>

/** @brief Kích thước hàng đợi vòng tĩnh nội bộ (16 gói x 64 bytes) */
#define HID_QUEUE_CAPACITY (16U)

/*--------------------------------------------------------------------
 * CẤU TRÚC & HÀNG ĐỢI VÒNG TĨNH (STATIC RING BUFFER - MISRA-C Dir 4.12)
 *--------------------------------------------------------------------*/

/**
 * @brief Hàng đợi vòng FIFO tĩnh chứa các khung HID 64-byte.
 * @note Phải có thêm trường `count` vì cả trạng thái rỗng (0/16) và đầy (16/16)
 *       đều có `head == tail`; dùng `count` giúp phân biệt rạch ròi mà không bỏ phí 1 ô nhớ.
 */
typedef struct {
    uint8_t frames[HID_QUEUE_CAPACITY][USB_HID_REPORT_SIZE]; /**< Mảng 16 khung 64 bytes tĩnh */
    uint8_t head;                                            /**< Chỉ số ô tiếp theo sẽ GHI vào */
    uint8_t tail;                                            /**< Chỉ số ô tiếp theo sẽ ĐỌC ra */
    uint8_t count;                                           /**< Số khung hiện có trong hàng đợi */
} hid_ring_queue_t;

static hid_ring_queue_t s_hid_rx_queue;
static hid_ring_queue_t s_hid_tx_queue;

/** @brief Cờ theo dõi trạng thái USB đã được Host Enumeration (`Mounted`) hay chưa */
static bool s_usb_mounted = false;

/**
 * @brief Đẩy một khung 64-byte mới vào cuối hàng đợi vòng tĩnh.
 * @param[in,out] q        Con trỏ tới hàng đợi vòng đích.
 * @param[in]     in_frame Con trỏ chỉ đọc tới khung 64 bytes cần nạp (`MISRA-C Rule 8.13`).
 * @return bool `true` nếu nạp thành công, `false` nếu tham số `NULL` hoặc hàng đợi đầy.
 */
static bool hid_queue_push(hid_ring_queue_t *q, const uint8_t *in_frame)
{
    if ((q == NULL) || (in_frame == NULL)) {
        return false;
    }

    if (q->count >= HID_QUEUE_CAPACITY) {
        return false;
    }

    /* Ép (void) theo MISRA-C Rule 17.7 vì giá trị trả về của memcpy không cần dùng */
    (void)memcpy(q->frames[q->head], in_frame, USB_HID_REPORT_SIZE);
    /* Ép tường minh sang (uint8_t) sau phép nâng kiểu nguyên để đạt -Werror=conversion (Rule 10.3) */
    q->head  = (uint8_t)((q->head + 1U) % HID_QUEUE_CAPACITY);
    q->count = (uint8_t)(q->count + 1U);

    return true;
}

/**
 * @brief Lấy một khung 64-byte cũ nhất ra khỏi đầu hàng đợi vòng tĩnh.
 * @param[in,out] q         Con trỏ tới hàng đợi vòng nguồn.
 * @param[out]    out_frame Mảng đích 64 bytes nhận dữ liệu lấy ra.
 * @return bool `true` nếu lấy thành công, `false` nếu tham số `NULL` hoặc hàng đợi rỗng.
 */
static bool hid_queue_pop(hid_ring_queue_t *q, uint8_t *out_frame)
{
    if ((q == NULL) || (out_frame == NULL)) {
        return false;
    }

    if (q->count == 0U) {
        return false;
    }

    (void)memcpy(out_frame, q->frames[q->tail], USB_HID_REPORT_SIZE);
    q->tail  = (uint8_t)((q->tail + 1U) % HID_QUEUE_CAPACITY);
    q->count = (uint8_t)(q->count - 1U);

    return true;
}

/*--------------------------------------------------------------------
 * HÀM BƠM PHÁT TỰ ĐỘNG & CÁC CALLBACK TRẠNG THÁI CỦA TINYUSB
 *--------------------------------------------------------------------*/

/**
 * @brief Rút gói kế tiếp từ hàng đợi phát TX và đẩy lên Endpoint IN khi phần cứng USB rảnh.
 * @note Giúp gửi chuỗi phản hồi CTAP2 nhiều gói 64B liên tục mà không dùng vòng lặp chờ (non-blocking).
 */
static void usb_pump_tx_queue(void)
{
    if ((s_hid_tx_queue.count > 0U) && tud_hid_ready()) {
        uint8_t frame[USB_HID_REPORT_SIZE];

        if (hid_queue_pop(&s_hid_tx_queue, frame)) {
            /* Truyền report_id = 0U vì FIDO2 Report Descriptor 34B không khai báo Report ID */
            (void)tud_hid_report(0U, frame, (uint16_t)USB_HID_REPORT_SIZE);
        }
    }
}

/**
 * @brief Callback được TinyUSB gọi khi Host hoàn tất `SET_CONFIGURATION` (Enumeration xong).
 */
void tud_mount_cb(void)
{
    s_usb_mounted = true;
}

/**
 * @brief Callback được TinyUSB gọi khi rút cáp USB hoặc bus bị ngắt kết nối.
 */
void tud_umount_cb(void)
{
    s_usb_mounted = false;
}

/**
 * @brief Callback được TinyUSB gọi khi Host đưa bus USB vào trạng thái ngủ tiết kiệm điện (Suspend).
 */
void tud_suspend_cb(bool remote_wakeup_en)
{
    (void)remote_wakeup_en; /* Tránh cảnh báo -Werror=unused-parameter */
    s_usb_mounted = false;
}

/**
 * @brief Callback được TinyUSB gọi khi Host đánh thức bus USB hoạt động trở lại (Resume).
 */
void tud_resume_cb(void)
{
    s_usb_mounted = true;
}

/**
 * @brief Callback xử lý yêu cầu Control `GET_REPORT` trên Endpoint 0.
 * @note Giao thức CTAPHID FIDO2 chỉ trao đổi qua Interrupt Endpoint (OUT/IN) nên trả `0U` để STALL hợp lệ.
 */
uint16_t tud_hid_get_report_cb(uint8_t           instance,
                               uint8_t           report_id,
                               hid_report_type_t report_type,
                               uint8_t          *buffer,
                               uint16_t          reqlen)
{
    (void)instance;
    (void)report_id;
    (void)report_type;
    (void)buffer;
    (void)reqlen;
    return 0U;
}

/**
 * @brief Callback nhận gói 64-byte OUT từ Host (`EP 0x01`) theo nguyên tắc **Fast In, Fast Out**.
 * @note Tuyệt đối không giải mã giao thức hay in log bên trong hàm này; chỉ đệm 0x00 phần dư,
 *       chặn tràn chiều dài theo `MISRA-C Rule 18.1` rồi nạp ngay vào `s_hid_rx_queue`.
 */
void tud_hid_set_report_cb(uint8_t           instance,
                           uint8_t           report_id,
                           hid_report_type_t report_type,
                           uint8_t const    *buffer,
                           uint16_t          bufsize)
{
    (void)instance;
    (void)report_id;
    (void)report_type;

    if ((buffer == NULL) || (bufsize == 0U)) {
        return;
    }

    uint8_t frame[USB_HID_REPORT_SIZE];
    /* Xóa sạch mảng tạm để mọi byte dư (nếu Host gửi < 64B) luôn được đệm chuẩn 0x00 */
    (void)memset(frame, 0, sizeof(frame));

    /* Chống tràn bộ đệm (MISRA-C Rule 18.1): kẹp chiều dài sao chép tối đa 64 bytes */
    uint16_t copy_len = (bufsize > USB_HID_REPORT_SIZE) ? (uint16_t)USB_HID_REPORT_SIZE : bufsize;
    (void)memcpy(frame, buffer, copy_len);

    /* Đẩy vào hàng đợi nhận rồi thoát ngay; việc ghép mảnh giao thức để tầng ctaphid xử lý */
    (void)hid_queue_push(&s_hid_rx_queue, frame);
}

/**
 * @brief Callback được TinyUSB gọi ngay khi một gói HID IN (`EP 0x81`) vừa truyền xong lên Host.
 * @note Tự động kích hoạt bơm gói tiếp theo trong hàng đợi phát `s_hid_tx_queue`.
 */
void tud_hid_report_complete_cb(uint8_t        instance,
                                uint8_t const *report,
                                uint16_t       len)
{
    (void)instance;
    (void)report;
    (void)len;

    usb_pump_tx_queue();
}

/*--------------------------------------------------------------------
 * CÀI ĐẶT HỢP ĐỒNG TRỪU TƯỢNG HID (`usb_hid_if_t`)
 *--------------------------------------------------------------------*/

/**
 * @brief Kiểm tra kênh phát HID IN còn sẵn sàng nhận thêm khung 64-byte hay không.
 * @return bool `true` nếu USB đã mount và hàng đợi phát TX còn chỗ trống (hoặc EP đang rảnh).
 */
static bool usb_hid_is_tx_ready(void)
{
    return s_usb_mounted && ((s_hid_tx_queue.count < HID_QUEUE_CAPACITY) || tud_hid_ready());
}

/**
 * @brief Gửi một khung báo cáo 64-byte lên Host theo cơ chế Fast-Path kết hợp hàng đợi TX.
 * @param[in] report_64b Mảng cố định 64 bytes cần truyền.
 * @return app_err_t `APP_ERR_OK` nếu gửi/xếp hàng thành công, hoặc mã lỗi `app_err_t` tương ứng.
 */
static app_err_t usb_hid_send_report(const uint8_t report_64b[USB_HID_REPORT_SIZE])
{
    if (report_64b == NULL) {
        return APP_ERR_INVALID_PARAM;
    }

    if (!s_usb_mounted) {
        return APP_ERR_NOT_READY;
    }

    /* Nhánh Fast-Path: nếu hàng đợi đang trống và phần cứng EP IN rảnh thì gửi thẳng giảm độ trễ */
    if ((s_hid_tx_queue.count == 0U) && tud_hid_ready()) {
        if (tud_hid_report(0U, report_64b, (uint16_t)USB_HID_REPORT_SIZE)) {
            return APP_ERR_OK;
        }
    }

    /* Nhánh Queue-Path: phần cứng đang bận gói trước -> xếp hàng đợi chờ hoàn tất để bơm tiếp */
    if (!hid_queue_push(&s_hid_tx_queue, report_64b)) {
        return APP_ERR_OVERFLOW;
    }

    usb_pump_tx_queue();
    return APP_ERR_OK;
}

/**
 * @brief Rút một khung báo cáo 64-byte từ hàng đợi nhận RX để tầng `ctaphid` xử lý.
 * @param[out] out_report_64b Bộ đệm 64 bytes nhận dữ liệu.
 * @return bool `true` nếu có gói mới, `false` nếu hàng đợi nhận đang rỗng.
 */
static bool usb_hid_receive_report(uint8_t out_report_64b[USB_HID_REPORT_SIZE])
{
    return hid_queue_pop(&s_hid_rx_queue, out_report_64b);
}

static const usb_hid_if_t s_usb_hid_if = {
    .is_tx_ready    = usb_hid_is_tx_ready,
    .send_report    = usb_hid_send_report,
    .receive_report = usb_hid_receive_report
};

app_err_t usb_composite_init(void) {
    (void)memset(&s_hid_rx_queue, 0, sizeof(s_hid_rx_queue));
    (void)memset(&s_hid_tx_queue, 0, sizeof(s_hid_tx_queue));
    s_usb_mounted = false;

    if (!tusb_init()) 
    { 
        return APP_ERR_COMM; 
    } 

    return APP_ERR_OK;
}

void usb_composite_task(void) {
    tud_task();
    usb_pump_tx_queue();
}

const usb_hid_if_t *usb_composite_get_hid_interface(void) {
    return &s_usb_hid_if;
}

bool usb_composite_is_mounted(void) {
    return s_usb_mounted;
}

