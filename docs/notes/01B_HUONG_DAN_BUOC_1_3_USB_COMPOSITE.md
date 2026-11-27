# Bài 01B: Hướng Dẫn Tự Code Bước 1.3 — USB Composite (`HID FIDO2 0xF1D0` + `CDC Serial`) Từ Gốc Tới Ngọn

> **Tài liệu tham chiếu chéo trong dự án:**
> - **Phần cứng USB Controller trên `RP2350`:** [RP-008373-DS-4-rp2350-datasheet.pdf](../datasheets/RP-008373-DS-4-rp2350-datasheet.pdf) (§12.7 USB, tr. 1058 / PDF tr. 1059 — tra nhanh trong [docs/datasheets/README.md](../datasheets/README.md))
> - **Kiến thức nền USB & Fast In, Fast Out:** [Bài 01](./01_MILESTONE1_USB_CTAPHID_BOOTSEL.md#L92-L124)
> - **Chuẩn FIDO2 HID Report Descriptor:** [.agents/skills/ctap2-protocol-spec/SKILL.md](../../.agents/skills/ctap2-protocol-spec/SKILL.md#L12-L18)
> - **Nguyên tắc ISR / Callback:** [.agents/skills/embedded-isr-design/SKILL.md](../../.agents/skills/embedded-isr-design/SKILL.md)
> - **Quy tắc `MISRA-C:2012`:** [MISRA_C_2012_CHEATSHEET.md](./MISRA_C_2012_CHEATSHEET.md)

---

## Mục tiêu của Bước 1.3

Sau khi hoàn thành Bước 1.3, bo mạch `Pico 2` của bạn khi cắm 1 sợi cáp Micro-USB duy nhất vào máy tính sẽ hóa thân thành **2 thiết bị chạy song song**:
1. **Khóa bảo mật FIDO2 (`HID`)**: Có cặp kênh thu/phát 64 bytes (`Usage Page 0xF1D0`) để trình duyệt Chrome/Edge/Firefox nhận diện.
2. **Cổng Serial ảo (`CDC`)**: Hiện thành `/dev/ttyACM0` (Linux) hoặc `COMx` (Windows) để bạn in log debug và gõ lệnh kiểm thử ngay trên Terminal.

> **Lộ trình thực hành chia làm 2 chặng nhỏ:**
> - **Chặng 1.3A (Cấu hình & Khai báo USB):** Viết `usb_transport_if.h`, `tusb_config.h`, `usb_descriptors.c` *(phần này dùng khung `___TODO___` để bạn nắm cấu trúc Descriptor mà không bị ngợp bởi macro)*.
> - **Chặng 1.3B (Thuật toán Hàng đợi & Truyền thông):** Tự cài đặt thuật toán **Ring Buffer**, cơ chế **Fast In, Fast Out**, và **Auto-Pump TX** trong `usb_composite.h/.c`, sau đó nối vào `CMakeLists.txt` và test trên `main.c`.

---

## PHẦN 1: NỀN TẢNG USB 2.0 & KIẾN TRÚC COMPOSITE

### 1.1. 4 Khái niệm USB bắt buộc phải hiểu trước khi gõ code
1. **Host vs Device:** Máy tính luôn là **Host** (chủ động hỏi và cấp nguồn), `RP2350` luôn là **Device** (bị động trả lời khi được Host hỏi thăm — gọi là *USB Polling*).
2. **Endpoint (`EP`) — "Các làn xe" vật lý trên 1 dây USB:**
   - Trên cùng 1 sợi cáp USB, `TinyUSB` chia luồng dữ liệu thành các **Endpoint** đánh số từ `0` trở lên:
     - Bit 7 bằng `0` (`0x01`, `0x03`): chiều **OUT** (*Host $\rightarrow$ Pico 2*).
     - Bit 7 bằng `1` (`0x81`, `0x82`, `0x83`): chiều **IN** (*Pico 2 $\rightarrow$ Host*). *(Mẹo nhớ: IN/OUT luôn lấy **Máy tính (Host)** làm gốc!)*
   - Bảng quy hoạch 5 Endpoints (ngoài `EP0` mặc định dùng để cấu hình ban đầu) trong dự án của chúng ta:
     ```text
     EP 0x00 (Control)   : Khai báo thông tin thiết bị lúc mới cắm dây (Enumeration)
     EP 0x01 (HID OUT)   : Máy tính gửi gói CTAPHID 64 bytes xuống Pico 2
     EP 0x81 (HID IN)    : Pico 2 gửi gói CTAPHID 64 bytes lên Máy tính
     EP 0x82 (CDC Notif) : Báo trạng thái đường truyền COM ảo
     EP 0x03 (CDC OUT)   : Chữ bạn gõ trên Terminal gửi xuống Pico 2
     EP 0x83 (CDC IN)    : Log debug từ Pico 2 in lên màn hình Terminal
     ```
3. **Interface (`ITF`) & Tại sao Windows cần `IAD` (`0xEF / 0x02 / 0x01`)?**
   - Một chức năng HID FIDO2 cần **1 Interface** (`ITF 0`).
   - Một cổng Serial CDC cần **2 Interfaces đi cặp với nhau** (`ITF 1`: Control + `ITF 2`: Data).
   - Nếu không khai báo **IAD (Interface Association Descriptor)** bằng bộ ba `bDeviceClass = 0xEF (MISC)`, `bDeviceSubClass = 0x02 (COMMON)`, `bDeviceProtocol = 0x01 (IAD)` trong `Device Descriptor`, Windows sẽ nhìn thấy 3 Interface rời rạc và tưởng lầm `ITF 1` và `ITF 2` không liên quan đến nhau $\rightarrow$ **báo lỗi chấm than vàng trong Device Manager!**
4. **Cách TinyUSB chạy trên Bare-metal (`tud_task`):**
   - Trong khối USB của `RP2350` ([RP-008373-DS-4](file:///home/nekonyann/Workspace/rp2350-ctap2-key/docs/datasheets/RP-008373-DS-4-rp2350-datasheet.pdf) §12.7 tr. 1058), phần cứng bắt sự kiện gói tin vào bộ nhớ đệm DPRAM. Ngắt USB đẩy sự kiện thô vào hàng đợi nội bộ của TinyUSB, rồi hàm **`tud_task()`** (chạy trong `while (true)` ở `main.c`) sẽ đọc sự kiện đó và gọi các **callback** (`tud_hid_set_report_cb`, `tud_mount_cb`, ...).

### 1.2. Giải phẫu 34 bytes "Chứng minh thư FIDO2" (HID Report Descriptor)
Để trình duyệt Chrome/Edge/Firefox nhận ra `Pico 2` là Khóa bảo mật CTAP2 chứ không phải chuột hay bàn phím, hàm `tud_hid_descriptor_report_cb()` BẮT BUỘC phải trả về chính xác **34 bytes** sau theo chuẩn FIDO Alliance:

```c
0x06U, 0xD0U, 0xF1U, /* Usage Page (0xF1D0) - Mã trang riêng của Liên minh FIDO (Little-Endian: D0 trước, F1 sau!) */
0x09U, 0x01U,        /* Usage (0x01)        - Thiết bị U2F/FIDO2 Authenticator */
0xA1U, 0x01U,        /* Collection (Application) - Mở khối khai báo ứng dụng */

/* --- Khai báo gói INPUT (Pico 2 -> PC) --- */
0x09U, 0x20U,        /*   Usage (0x20)      - FIDO Input Report Data */
0x15U, 0x00U,        /*   Logical Min (0)   - Giá trị nhỏ nhất mỗi byte là 0 */
0x26U, 0xFFU, 0x00U, /*   Logical Max (255) - Giá trị lớn nhất mỗi byte là 255 */
0x75U, 0x08U,        /*   Report Size (8)   - Mỗi phần tử dài 8 bits (1 byte) */
0x95U, 0x40U,        /*   Report Count (64) - Có đúng 0x40 = 64 bytes trong 1 gói! */
0x81U, 0x02U,        /*   Input (Data,Var,Abs) - Đây là gói chiều gửi lên Host */

/* --- Khai báo gói OUTPUT (PC -> Pico 2) --- */
0x09U, 0x21U,        /*   Usage (0x21)      - FIDO Output Report Data */
0x15U, 0x00U,        /*   Logical Min (0)   */
0x26U, 0xFFU, 0x00U, /*   Logical Max (255) */
0x75U, 0x08U,        /*   Report Size (8)   */
0x95U, 0x40U,        /*   Report Count (64) - Cũng đúng 64 bytes! */
0x91U, 0x02U,        /*   Output (Data,Var,Abs) - Đây là gói chiều nhận từ Host */

0xC0U                /* End Collection      - Đóng khối khai báo */
```

---

## PHẦN 2: HƯỚNG DẪN CẤU HÌNH (CHẶNG 1.3A — 3 FILE ĐẦU TIÊN)

### File 1: Tự viết `src/interface/usb_transport_if.h`
File này giữ "hợp đồng" giữa tầng `module/ctaphid` (sẽ viết ở Bước 1.4) và tầng `bsp/usb_composite`.
- Include `"app_error.h"`.
- Định nghĩa macro `#define USB_HID_REPORT_SIZE (64U)`.
- Định nghĩa `typedef struct { ... } usb_hid_if_t;` gồm **3 con trỏ hàm**:
  1. `bool (*is_tx_ready)(void);` — kiểm tra hàng đợi phát có còn chỗ trống không.
  2. `app_err_t (*send_report)(const uint8_t report_64b[USB_HID_REPORT_SIZE]);` — đẩy 1 khung 64 bytes lên Host.
  3. `bool (*receive_report)(uint8_t out_report_64b[USB_HID_REPORT_SIZE]);` — rút 1 khung 64 bytes từ hàng đợi nhận (trả `false` nếu hàng đợi rỗng).

### File 2: Khung `___TODO___` cho `src/bsp/tusb_config.h`
File này được `TinyUSB` tự động `#include` lúc biên dịch để biết ta bật lớp USB nào và cấp bao nhiêu RAM tĩnh cho bộ đệm FIFO. Hãy chép khung sau và tự điền 7 chỗ `___TODO___`:

```c
#ifndef TUSB_CONFIG_H
#define TUSB_CONFIG_H

#ifdef __cplusplus
extern "C" {
#endif

/* Cổng USB vật lý 0 trên RP2350 chạy Device Full-Speed (12 Mbps) */
#define CFG_TUSB_RHPORT0_MODE       (OPT_MODE_DEVICE | OPT_MODE_FULL_SPEED)

#ifndef CFG_TUSB_OS
#define CFG_TUSB_OS                 OPT_OS_PICO
#endif

#ifndef CFG_TUSB_MEM_SECTION
#define CFG_TUSB_MEM_SECTION
#endif

#ifndef CFG_TUSB_MEM_ALIGN
#define CFG_TUSB_MEM_ALIGN          __attribute__ ((aligned(4)))
#endif

/* Endpoint 0 có kích thước chuẩn 64 bytes */
#define CFG_TUD_ENDPOINT0_SIZE      (___TODO_EP0_SIZE___)

/* Bật 1 HID + 1 CDC; tắt MSC, MIDI, VENDOR */
#define CFG_TUD_HID                 (___TODO_ENABLE_HID___)
#define CFG_TUD_CDC                 (___TODO_ENABLE_CDC___)
#define CFG_TUD_MSC                 (0U)
#define CFG_TUD_MIDI                (0U)
#define CFG_TUD_VENDOR              (0U)

/* Kích thước FIFO tĩnh theo chuẩn MISRA-C Dir 4.12 */
#define CFG_TUD_HID_EP_BUFSIZE      (___TODO_HID_BUFSIZE___)
#define CFG_TUD_CDC_RX_BUFSIZE      (___TODO_CDC_BUFSIZE___)
#define CFG_TUD_CDC_TX_BUFSIZE      (___TODO_CDC_BUFSIZE___)
#define CFG_TUD_CDC_EP_BUFSIZE      (___TODO_CDC_EP_SIZE___)

#ifdef __cplusplus
}
#endif

#endif /* TUSB_CONFIG_H */
```
- **Gợi ý điền:** `EP0_SIZE = 64U`, `ENABLE_HID = 1U`, `ENABLE_CDC = 1U`, `HID_BUFSIZE = 64U`, `CDC_BUFSIZE = 256U`, `CDC_EP_SIZE = 64U`.

### File 3: Khung `___TODO___` cho `src/bsp/usb_descriptors.c`
Hãy đọc kỹ từng callback trong khung dưới đây để hiểu máy tính đọc những gì khi bạn vừa cắm cáp USB vào `Pico 2`:

```c
#include "tusb.h"
#include "pico/unique_id.h"
#include <string.h>

#define USB_VID                     (0x2E8AU)
#define USB_PID                     (0x4025U)
#define USB_BCD_DEVICE              (0x0100U)

enum {
    ITF_NUM_HID_FIDO = 0,
    ITF_NUM_CDC_CTRL,
    ITF_NUM_CDC_DATA,
    ITF_NUM_TOTAL
};

#define EPNUM_HID_OUT               (0x01U)
#define EPNUM_HID_IN                (0x81U)
#define EPNUM_CDC_NOTIF             (0x82U)
#define EPNUM_CDC_OUT               (0x03U)
#define EPNUM_CDC_IN                (0x83U)
#define HID_FIDO_POLL_INTERVAL_MS   (2U)

/* 1. FIDO2 HID Report Descriptor (34 bytes) */
static const uint8_t s_desc_hid_report_fido[] = {
    /* ___TODO: Điền chính xác 34 bytes từ Mục 1.2 ở trên (nhớ hậu tố U!) ___ */
};

uint8_t const *tud_hid_descriptor_report_cb(uint8_t instance)
{
    (void)instance; /* Tránh cảnh báo -Werror=unused-parameter */
    return s_desc_hid_report_fido;
}

/* 2. Device Descriptor */
static const tusb_desc_device_t s_desc_device = {
    .bLength            = sizeof(tusb_desc_device_t),
    .bDescriptorType    = TUSB_DESC_DEVICE,
    .bcdUSB             = 0x0200U,
    .bDeviceClass       = ___TODO_DEVICE_CLASS___,    /* Gợi ý: TUSB_CLASS_MISC */
    .bDeviceSubClass    = ___TODO_DEVICE_SUBCLASS___, /* Gợi ý: MISC_SUBCLASS_COMMON */
    .bDeviceProtocol    = ___TODO_DEVICE_PROTOCOL___, /* Gợi ý: MISC_PROTOCOL_IAD */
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

/* 3. Configuration Descriptor (Ghép Config Header + HID IN/OUT + CDC) */
#define CONFIG_TOTAL_LEN    (TUD_CONFIG_DESC_LEN + TUD_HID_INOUT_DESC_LEN + TUD_CDC_DESC_LEN)

static const uint8_t s_desc_configuration[] = {
    TUD_CONFIG_DESCRIPTOR(1U, ITF_NUM_TOTAL, 0U, CONFIG_TOTAL_LEN, 0x00U, 100U),
    TUD_HID_INOUT_DESCRIPTOR(ITF_NUM_HID_FIDO, 4U, HID_ITF_PROTOCOL_NONE,
                             sizeof(s_desc_hid_report_fido),
                             EPNUM_HID_OUT, EPNUM_HID_IN,
                             CFG_TUD_HID_EP_BUFSIZE, HID_FIDO_POLL_INTERVAL_MS),
    TUD_CDC_DESCRIPTOR(ITF_NUM_CDC_CTRL, 5U, EPNUM_CDC_NOTIF,
                       8U, EPNUM_CDC_OUT, EPNUM_CDC_IN, CFG_TUD_CDC_EP_BUFSIZE)
};

uint8_t const *tud_descriptor_configuration_cb(uint8_t index)
{
    (void)index;
    return s_desc_configuration;
}

/* 4. String Descriptors (Định dạng UTF-16LE cho USB) */
static const char *const s_string_desc_arr[] = {
    (const char[]){ 0x09, 0x04 },           /* 0: Ngôn ngữ English (0x0409) */
    "RP2350 Embedded Security Lab",         /* 1: Manufacturer */
    "RP2350 CTAP2 FIDO2 Security Key",      /* 2: Product */
    "",                                     /* 3: Serial (đọc động từ Flash Unique ID) */
    "FIDO2 CTAPHID Authenticator",          /* 4: HID Interface name */
    "CTAP2 Debug & CLI Console"             /* 5: CDC Interface name */
};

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
            /* ___TODO: Gọi pico_get_unique_board_id_string(serial_buf, sizeof(serial_buf)); rồi gán str = serial_buf; ___ */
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

    s_desc_str[0] = (uint16_t)(((uint16_t)TUSB_DESC_STRING << 8U) | (2U * (uint16_t)chr_count + 2U));
    return s_desc_str;
}
```

---

## PHẦN 3: GIẢI PHẪU THUẬT TOÁN TRONG `usb_composite.c` (CHẶNG 1.3B)

Phần này là **trái tim thuật toán giao tiếp** của Bước 1.3 — bạn nên tự viết `src/bsp/usb_composite.h` và `src/bsp/usb_composite.c` dựa trên 4 thuật toán sau:

### Thuật toán 1: Hàng đợi vòng tĩnh (`Static Ring Buffer`) 16 × 64 bytes
Tại sao cần Ring Buffer? Vì mảng 16 phần tử (`HID_QUEUE_CAPACITY = 16U`) dùng cố định vùng nhớ (không `malloc`, đạt `MISRA-C Dir 4.12`), nhưng lại xử lý được dòng gói tin đến/đi liên tục kiểu **FIFO (Vào trước — Ra trước)**:

```text
  Chỉ số mảng:    [ 0 ] [ 1 ] [ 2 ] [ 3 ] ... [15 ]
                    ▲           ▲
                   tail        head
               (Nơi ĐỌC ra)  (Nơi GHI vào)

  - Mỗi gói frames[i] chứa đúng 64 bytes (`uint8_t frames[16U][64U]`).
  - Khi PUSH (ghi gói mới vào):
      1. Kiểm tra `q == NULL || frame == NULL` -> trả `false`.
      2. Kiểm tra `q->count >= HID_QUEUE_CAPACITY` -> đầy rồi, trả `false`.
      3. `memcpy(q->frames[q->head], frame, USB_HID_REPORT_SIZE)`
      4. Xoay vòng con trỏ ghi: `q->head = (uint8_t)((q->head + 1U) % HID_QUEUE_CAPACITY);`
      5. Tăng đếm: `q->count = (uint8_t)(q->count + 1U);`
  - Khi POP (lấy gói cũ nhất ra):
      1. Kiểm tra `q == NULL || out_frame == NULL` -> trả `false`.
      2. Kiểm tra `q->count == 0U` -> rỗng, trả `false`.
      3. `memcpy(out_frame, q->frames[q->tail], USB_HID_REPORT_SIZE)`
      4. Xoay vòng con trỏ đọc: `q->tail = (uint8_t)((q->tail + 1U) % HID_QUEUE_CAPACITY);`
      5. Giảm đếm: `q->count = (uint8_t)(q->count - 1U);`
```

> **Câu hỏi phỏng vấn hay gặp:** *"Tại sao trong struct `hid_ring_queue_t` phải có thêm biến `count` mà không chỉ so sánh `head == tail`?"*
> - **Trả lời:** Vì khi hàng đợi **rỗng hoàn toàn** thì `head == tail`, mà khi hàng đợi **đầy 16/16 ô** (con trỏ `head` đi đủ 1 vòng đuổi kịp `tail`) thì cũng `head == tail`! Có biến `count` giúp phân biệt rạch ròi `count == 0U` (rỗng) và `count == 16U` (đầy) mà không bị bỏ phí 1 ô nhớ!

### Thuật toán 2: Nhận dữ liệu kiểu **"Fast In, Fast Out"** (`tud_hid_set_report_cb`)
Khi Host gửi một gói OUT 64B xuống, TinyUSB gọi callback `tud_hid_set_report_cb(..., buffer, bufsize)`:
1. Kiểm tra `if ((buffer == NULL) || (bufsize == 0U)) { return; }`.
2. Tạo mảng tạm `uint8_t frame[USB_HID_REPORT_SIZE];` và xóa sạch bằng `memset(frame, 0, sizeof(frame));` (đảm bảo byte thừa luôn đệm `0x00`).
3. **Chống tràn bộ nhớ (`MISRA-C Rule 18.1`):** Kẹp chiều dài copy `copy_len = (bufsize > USB_HID_REPORT_SIZE) ? USB_HID_REPORT_SIZE : bufsize;`.
4. `memcpy(frame, buffer, copy_len);` rồi gọi `(void)hid_queue_push(&s_hid_rx_queue, frame);` và **thoát ngay trong < 2 µs** (tuyệt đối không giải mã giao thức hay `printf` bên trong callback này!).

### Thuật toán 3: Gửi dữ liệu bất đồng bộ (**Fast-Path + Auto-Pump TX Queue**)
Một phản hồi CTAP2 dài 180 bytes phải cắt thành 4 gói 64B liên tiếp. Nhưng phần cứng USB mỗi lúc chỉ gửi được **1 gói** (khi `tud_hid_ready() == true`):
- **Hàm `usb_hid_send_report(report_64b)`:**
  - *Nhánh Fast-Path (Đường tắt độ trễ thấp):* Nếu `s_hid_tx_queue.count == 0U` **VÀ** `tud_hid_ready()` đang rảnh $\rightarrow$ gọi thẳng `tud_hid_report(0U, report_64b, USB_HID_REPORT_SIZE)` luôn! *(Lưu ý Report ID là `0U` vì 34-byte FIDO descriptor không dùng Report ID).*
  - *Nhánh Queue (Xếp hàng khi phần cứng bận):* Nếu Endpoint IN đang bận gửi gói trước đó $\rightarrow$ đẩy `report_64b` vào `s_hid_tx_queue` bằng `hid_queue_push(...)` (trả `APP_ERR_OVERFLOW` nếu đầy).
- **Hàm nội bộ `static void usb_pump_tx_queue(void)`:**
  - Nếu `(s_hid_tx_queue.count > 0U) && tud_hid_ready()` $\rightarrow$ rút 1 gói từ `s_hid_tx_queue` và gọi `(void)tud_hid_report(0U, frame, USB_HID_REPORT_SIZE)`.
  - Hàm này được gọi tự động ở **2 nơi**: (1) trong callback `tud_hid_report_complete_cb()` ngay khoảnh khắc gói trước vừa bay lên PC xong, và (2) trong `usb_composite_task()` ở vòng lặp chính.

### Thuật toán 4: Cổng USB CDC Serial không nghẽn (`usb_cdc_print`, `usb_cdc_printf`, `usb_cdc_read_char`)
- **Luôn kiểm tra `tud_cdc_connected()`** trước khi ghi/đọc: nếu trên PC chưa ai mở phần mềm Terminal, tuyệt đối không ghi để tránh kẹt bộ đệm TX.
- **Chống tràn chuỗi với `vsnprintf` trong `usb_cdc_printf`:**
  - Dùng `char buf[256];` + `va_start`/`vsnprintf`/`va_end`.
  - **Bẫy C kinh điển của `vsnprintf()`:** Nếu chuỗi cần in dài 300 ký tự vượt quá `buf[256]`, hàm `vsnprintf` chỉ ghi tối đa 255 ký tự + `'\0'` vào `buf`, **NHƯNG giá trị trả về `written` lại là `300`**! Nếu bạn lấy thẳng `written` truyền cho `tud_cdc_write(buf, written)` là sẽ bị đọc tràn ngoài mảng `buf`!
  - **Cách xử lý chuẩn:** Kiểm tra `if (written > 0)`: ép `size_t send_len = (size_t)written;`, nếu `send_len >= sizeof(buf)` thì kẹp lại `send_len = sizeof(buf) - 1U;`, sau đó gọi `(void)tud_cdc_write(buf, (uint32_t)send_len);` và `(void)tud_cdc_write_flush();`.
- **Cờ `-Wformat=2`:** Khai báo trong `usb_composite.h` phải gắn thuộc tính kiểm tra chuỗi định dạng cho GCC:
  `void usb_cdc_printf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));`

#### Tóm tắt API công khai cần có trong `src/bsp/usb_composite.h`
```c
app_err_t usb_composite_init(void);
void usb_composite_task(void);
const usb_hid_if_t *usb_composite_get_hid_interface(void);
bool usb_composite_is_mounted(void);
void usb_cdc_print(const char *str);
void usb_cdc_printf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
bool usb_cdc_read_char(char *out_ch);
```
*(Đừng quên trong `usb_composite.c` cài thêm 4 callback trạng thái của TinyUSB: `tud_mount_cb`, `tud_umount_cb`, `tud_suspend_cb`, `tud_resume_cb` để cập nhật `s_usb_mounted`.)*

---

## PHẦN 4: CẬP NHẬT `CMakeLists.txt`, BẪY `MISRA-C -Werror` & TEST TRÊN `main.c`

### 4.1. Những dòng cần thêm vào `CMakeLists.txt`
1. Thêm `src/bsp/usb_descriptors.c` và `src/bsp/usb_composite.c` vào `APP_SOURCES`.
2. Thêm `pico_unique_id`, `tinyusb_device`, `tinyusb_board` vào `target_link_libraries(${PROJECT_NAME} PRIVATE ...)`.
3. **CỰC KỲ QUAN TRỌNG — Tắt stdio mặc định của `pico-sdk`:**
   ```cmake
   pico_enable_stdio_usb(${PROJECT_NAME} 0)
   pico_enable_stdio_uart(${PROJECT_NAME} 0)
   ```
   *Tại sao?* Nếu bật `pico_enable_stdio_usb(... 1)`, `pico-sdk` sẽ tự chèn bộ USB CDC descriptor mặc định của nó vào project và **đụng độ (redefinition error)** ngay với các hàm `tud_descriptor_*_cb` trong `usb_descriptors.c` của bạn!

### 4.2. 5 lỗi cảnh báo `-Werror` hay gặp nhất ở Bước 1.3 (và cách né)
| Cảnh báo từ trình biên dịch | Nguyên nhân hay gặp | Cách sửa chuẩn `MISRA-C` |
| :--- | :--- | :--- |
| `-Werror=unused-parameter` | Các callback TinyUSB có tham số `instance`, `report_id`, `langid` không dùng tới | Ép `(void)instance;` ở đầu hàm |
| `-Werror=conversion` khi tính `q->head` | Phép cộng `q->head + 1U` trong C tự nâng lên `int`/`unsigned int` | Ép tường minh `(uint8_t)((q->head + 1U) % HID_QUEUE_CAPACITY)` |
| `-Werror=conversion` với `strlen()` | `strlen()` trả về `size_t`, còn `tud_cdc_write()` nhận `uint32_t` | Ép `(uint32_t)len` (sau khi chắc chắn `len <= 255U`) |
| `-Werror=sign-conversion` ở `tud_cdc_read_char()` | `tud_cdc_read_char()` của TinyUSB trả `int32_t` (`-1` nếu lỗi) | Kiểm tra `if (ch >= 0)` trước khi ép `(char)ch` |
| `-Werror=cast-align` / `discarded-qualifiers` | Quên từ khóa `const` ở tham số con trỏ chỉ đọc | Giữ đúng `const uint8_t *` / `const char *` |

### 4.3. Bài test thực hành trên `src/app/main.c` cho Bước 1.3
1. Gọi `usb_composite_init()` ngay sau `bsp->init()`.
2. Trong `while (true)`: gọi `usb_composite_task();` ở đầu vòng lặp (non-blocking).
3. Test CDC Serial:
   - Cách 1: Cứ mỗi khi bấm nút `BOOTSEL` (hoặc mỗi 1 giây khi nhả nút), in 1 dòng ra cổng COM bằng `usb_cdc_printf("Tick %lu ms - Mounted=%s\r\n", ...)` *(nhớ lấy mẫu nút mỗi `10U` ms để không spam cổng Serial)*.
   - Cách 2: Gọi `usb_cdc_read_char(&ch)` — nếu bạn gõ 1 phím trên Terminal thì `Pico 2` dội ngược lại ký tự đó (Echo Test)!

---

## PHẦN 5: CHECKLIST TỰ KIỂM TRA & 3 CÂU HỎI ÔN BÀI

### Checklist trước khi báo Agent review Bước 1.3:
- [ ] Đủ 5 file mới (`usb_transport_if.h`, `tusb_config.h`, `usb_descriptors.c`, `usb_composite.h`, `usb_composite.c`) và đã tắt `pico_enable_stdio_usb(... 0)` trong `CMakeLists.txt`.
- [ ] Không gọi `tud_*` trong `src/app/main.c` (chỉ gọi qua `usb_composite.h`).
- [ ] `tud_hid_set_report_cb()` không chứa vòng lặp chờ hay `printf`, chỉ push vào `s_hid_rx_queue` rồi thoát.
- [ ] Build `cmake --build build` đạt **0 warnings, 0 errors** với `-Werror`.

### 3 câu hỏi tự kiểm tra độ hiểu (trả lời nhẩm trước khi đi tiếp):
1. Trong `usb_descriptors.c`, tại sao `EPNUM_HID_OUT` là `0x01` còn `EPNUM_HID_IN` là `0x81`? Bit `0x80` mang ý nghĩa gì?
2. Nếu không có biến `count` trong `hid_ring_queue_t`, làm sao phân biệt hàng đợi đang rỗng hoàn toàn với đang đầy 16/16 gói?
3. Nếu bạn gõ lệnh `usb_cdc_printf()` khi chưa mở phần mềm Terminal trên máy tính, hàm `tud_cdc_connected()` giúp tránh điều gì?
