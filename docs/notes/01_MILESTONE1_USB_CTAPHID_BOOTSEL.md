# Bài 01: Giải Phẫu Chi Tiết Milestone 1 — USB Composite, Giao Vận CTAPHID 64-Byte & Tuyệt Kỹ Đọc Nút BOOTSEL Từ SRAM Trên RP2350

> **Tài liệu & Mã nguồn tham chiếu trực tiếp:**
> - **Datasheet gốc `RP2350`:** [RP-008373-DS-4-rp2350-datasheet.pdf](../datasheets/RP-008373-DS-4-rp2350-datasheet.pdf) *(Tra cứu chi tiết trong [docs/datasheets/README.md](../datasheets/README.md): §3.1.11 Table 20 tr. 57; §4.4 Fig. 16 tr. 315; §9.7 tr. 544–545; §9.11.2 Table 850 & 858 tr. 682, 686–687; §9.11.4 Table 935 & 942 tr. 730, 733; §12.7 USB tr. 1058; Appendix D.5.1 tr. 1358–1359)*
> - Cấu hình biên dịch & cờ MISRA-C: [CMakeLists.txt](../../CMakeLists.txt)
> - Hợp đồng trừu tượng: [src/interface/app_error.h](../../src/interface/app_error.h), [src/interface/board_bsp_if.h](../../src/interface/board_bsp_if.h), [src/interface/usb_transport_if.h](../../src/interface/usb_transport_if.h)
> - Tầng BSP RP2350 (Đọc BOOTSEL trong RAM): [src/bsp/bsp_rp2350.c](../../src/bsp/bsp_rp2350.c)
> - Tầng BSP USB Composite (HID FIDO2 + CDC): [src/bsp/usb_descriptors.c](../../src/bsp/usb_descriptors.c), [src/bsp/usb_composite.c](../../src/bsp/usb_composite.c)
> - Tầng Module UI Manager (Debounce & LED): [src/module/ui_manager/ui_manager.c](../../src/module/ui_manager/ui_manager.c)
> - Tầng Module Giao vận CTAPHID: [src/module/ctaphid/ctaphid.c](../../src/module/ctaphid/ctaphid.c)
> - Vòng lặp chính Superloop & CLI: [src/app/main.c](../../src/app/main.c)
> - Bộ kiểm thử tự động trên PC: [tests/test_milestone1_host.c](../../tests/test_milestone1_host.c)

---

## 1. Phần Cứng Vi Điều Khiển `RP2350 (Pico 2)` & Tại Sao Đọc Nút `BOOTSEL` Lại Phải Chạy Trong RAM?

*(Tham chiếu code: hàm `bsp_rp2350_read_bootsel_ram()` tại [src/bsp/bsp_rp2350.c](../../src/bsp/bsp_rp2350.c#L55-L119) và skill [.agents/skills/rp2350a-weact/SKILL.md](../../.agents/skills/rp2350a-weact/SKILL.md))*

### 1.1. Sơ đồ mạch điện thực tế của nút `BOOTSEL` trên Pico 2
Trên bo mạch `Raspberry Pi Pico 2`, bạn thấy có một nút bấm màu trắng ghi chữ `BOOTSEL`. Khác với các nút bấm thông thường được nối vào một chân GPIO rảnh rỗi, nút `BOOTSEL` được nối trực tiếp vào **đường dây chọn chip nhớ Flash (`QSPI_SS_N` / Chip Select)**:

```text
                                 +3.3V
                                   │
                                  [R1] (Điện trở kéo lên 10 kΩ)
                                   │
[Vi điều khiển RP2350]             ├───► Chân CS_N của Chip nhớ QSPI Flash (4MB)
 Chân QSPI_SS_N ───────────────────┘     (Nơi chứa toàn bộ code chương trình!)
                                   │
                                  [R2] (Điện trở hạn dòng 1 kΩ)
                                   │
                                   /  Nút nhấn BOOTSEL
                                  /   (Bình thường hở, khi nhấn thì nối xuống GND)
                                   │
                                  GND (0V)
```

- **Trạng thái bình thường (khi chương trình đang chạy):**
  - Vi điều khiển `RP2350` không nạp toàn bộ chương trình từ Flash vào RAM (vì Flash rộng 4 MB trong khi RAM chỉ có 520 KB). Thay vào đó, CPU đọc từng lệnh qua bộ nhớ đệm 16 kB (`XIP Cache`) nối với khối giao tiếp QSPI (`QMI`) — xem sơ đồ khối tại **`RP-008373-DS-4` §4.4 Figure 16 (tr. 315 / PDF tr. 316)**.
  - Để đọc lệnh khi miss cache, khối **QMI** kéo chân `QSPI_SS_N` xuống thấp ở tốc độ hàng chục MHz.
- **Điều gì xảy ra nếu ta muốn kiểm tra xem người dùng có đang ấn nút `BOOTSEL` hay không?**
  - Muốn biết nút `BOOTSEL` đang hở (`3.3V` nhờ điện trở kéo lên) hay đang đóng (`~0.3V` do nối qua điện trở `1 kΩ` xuống `GND`), vi điều khiển `RP2350` phải **tạm thời buông tay** (ngắt bộ điều khiển Output của chân `QSPI_SS_N`, chuyển chân này sang trạng thái trở kháng cao **High-Z / Input**).
  - **Cạm bẫy chết người:** Ngay khoảnh khắc `RP2350` thả nổi chân `QSPI_SS_N` lên mức cao (`3.3V`), con chip nhớ Flash thấy chân `CS_N = 1` nên nó **ngừng hoạt động ngay lập tức**! Nếu lúc đó dòng lệnh tiếp theo của hàm đọc nút lại nằm ở trong chip Flash, CPU sẽ đọc về toàn dữ liệu rác và bị **treo cứng (HardFault)** tức khắc!

### 1.2. Giải phẫu 6 bước đọc `BOOTSEL` an toàn tuyệt đối trên `RP2350` *(Đối chiếu thanh ghi trong `RP-008373-DS-4`)*
Hãy mở file [src/bsp/bsp_rp2350.c](../../src/bsp/bsp_rp2350.c#L55-L119) và đối chiếu từng bước với Reference Manual của `RP2350`:

1. **Đặt toàn bộ hàm vào bộ nhớ `SRAM`:**
   ```c
   bool __no_inline_not_in_flash_func(bsp_rp2350_read_bootsel_ram)(void)
   ```
   Macro `__no_inline_not_in_flash_func` ra lệnh cho trình biên dịch đặt toàn bộ mã máy của hàm này vào vùng bộ nhớ **SRAM nội bộ** (`0x20000000`, §2.2 tr. 27) và cấm gộp (no-inline) vào các hàm khác nằm trong Flash. Nhờ vậy, khi CPU chạy bên trong hàm này, nó chỉ đọc lệnh từ SRAM, không hề đụng tới chip Flash!
2. **Tắt toàn bộ ngắt tạm thời (`save_and_disable_interrupts()`):**
   - Tại sao hàm đã nằm trong SRAM rồi mà vẫn phải tắt ngắt?
   - Vì nếu đúng lúc chân `QSPI_SS_N` đang bị thả nổi (trong 2 micro-giây) mà máy tính gửi một gói USB xuống, phần cứng USB sẽ kích hoạt **Ngắt USB (USB ISR)**. Mà hàm phục vụ ngắt USB của thư viện `TinyUSB` lại nằm ở trong **Flash**! CPU nhảy vào ISR trong Flash khi Flash đang bị ngắt `CS_N` $\rightarrow$ Treo mạch! Do đó bắt buộc phải tắt ngắt trong 2 micro-giây này.
3. **Thả nổi chân `QSPI_SS_N` qua khối `IO_QSPI` (`OEOVER = DISABLE`):**
   - Trong **`RP-008373-DS-4` §9.11.2 Table 850 (tr. 682 / PDF tr. 683)**, khối `IO_QSPI` (`0x40030000`) đặt `USBPHY_DP` (`0x000`) và `USBPHY_DM` (`0x008`) trước 6 chân QSPI (`SCLK` ở `0x010`, `SS` ở `0x018`...). Vì vậy trong SDK struct `ioqspi_hw`, **`ioqspi_hw->io[1].ctrl`** chính là thanh ghi `GPIO_QSPI_SS_CTRL` (`offset 0x01c`).
   - Theo **Table 858 (tr. 686–687 / PDF tr. 687–688)**, ghi giá trị `2 (DISABLE)` vào trường **`OEOVER` (bits `15:14`)** sẽ ngắt bộ đệm ngõ ra khỏi chân `QSPI_SS`, đưa chân về trạng thái High-Z ngay lập tức.
   - *Lưu ý tại sao KHÔNG cần chạm tới `PADS_QSPI` trên `RP2350`:* Sau khi Bootrom khởi động hệ thống và gỡ khóa cách ly Pad (`ISO` bit, **§9.7 tr. 544–545**), thanh ghi **`PADS_QSPI: GPIO_QSPI_SS`** (nằm ở **`io[5]`** `offset 0x018` trong **Table 935 tr. 730**, đừng nhầm với `io[1]` là chân `SD0`!) mặc định đã có `IE = 1` (bật Input), `OD = 0` và `PUE = 1` (**Table 942 tr. 733**).
4. **Chờ tụ ký sinh ổn định điện áp (~1–2 micro-giây) bằng vòng lặp `nop` trong thanh ghi CPU:**
   ```c
   for (volatile uint32_t i = 0U; i < 1000U; ++i) {
       __asm volatile ("nop");
   }
   ```
   - Tuyệt đối không được gọi hàm `sleep_us(1)` của SDK vì hàm `sleep_us` nằm trong Flash! Vòng lặp lệnh hợp ngữ `nop` (No Operation) chỉ đếm thanh ghi bên trong lõi Cortex-M33 từ SRAM.
5. **Đọc mức logic của `QSPI_CSN` tại bit `27` trong thanh ghi `sio_hw->gpio_hi_in`:**
   - Theo **`RP-008373-DS-4` §3.1.11 Table 20 (tr. 57 / PDF tr. 58)**, thanh ghi `SIO: GPIO_HI_IN` (`offset 0x008`) trên `RP2350` có bố trí khác hoàn toàn `RP2040`:
     - Bits `15:0`: `GPIO32..47` (trên `RP2350B`)
     - Bits `24`, `25`, `26`: `USB_DP`, `USB_DM`, `QSPI_SCK`
     - **Bit `27`**: **`QSPI_CSN`** (SDK định nghĩa macro **`SIO_GPIO_HI_IN_QSPI_CSN_BITS`**)
     - Bits `31:28`: `QSPI_SD[3:0]`
   - Nếu bit `27` bằng `0` (`LOW`) $\rightarrow$ Người dùng **đang nhấn nút `BOOTSEL`** (`is_pressed = true`). Nếu bằng `1` (`HIGH`) $\rightarrow$ Đang nhả nút.
6. **Khôi phục `OEOVER = 0 (NORMAL)` trên `ioqspi_hw->io[1].ctrl` trả lại cho khối Flash XIP, rồi mới bật lại ngắt (`restore_interrupts`)!**

> [!IMPORTANT]
> **Bài học thực chiến: Tại sao Kỹ sư Nhúng PHẢI đối chiếu Datasheet gốc?**
> Ngay trong quá trình đối chiếu bản nháp Milestone 1 với tài liệu gốc **`RP-008373-DS-4`** mà bạn vừa tải về, chúng ta đã **bắt sống và sửa triệt để 4 lỗi phần cứng nguy hiểm** nếu chỉ viết code theo trí nhớ mà không tra Datasheet:
> 1. **Sai tên con trỏ SDK (`io_qspi_hw` vs `ioqspi_hw`):** Trong `pico-sdk`, tên struct thực tế là `ioqspi_hw` (không có dấu gạch dưới giữa `io` và `qspi`), sai chữ này sẽ gây lỗi biên dịch ngay khi build với `pico-sdk`.
> 2. **Tên bit/thanh ghi không tồn tại (`SIEMP`, `GPIO_N_OE_CLR1`):** Các tài liệu tóm tắt ngoài mạng hay nhầm tên thanh ghi, nhưng tra toàn bộ 1.371 trang `RP-008373-DS-4` cho thấy hoàn toàn không có các thanh ghi mang tên này trên `RP2350`.
> 3. **Ghi nhầm bit `1` vào `sio_hw->gpio_hi_oe_clr`:** Theo **Table 20 & Table 26 (tr. 57–59)**, bit `1` của các thanh ghi `GPIO_HI_*` trên `RP2350` thuộc về chân `GPIO33` chứ không phải `QSPI_CSN` (nằm ở **bit `27`**)!
> 4. **Bẫy chỉ số mảng `io[1]` vs `io[5]` giữa `IO_QSPI` và `PADS_QSPI`:** Trong `IO_QSPI` (**Table 850 tr. 682**), `GPIO_QSPI_SS` nằm ở vị trí `io[1]` sau 2 thanh ghi USBPHY. Nhưng trong `PADS_QSPI` (**Table 935 tr. 730**), `GPIO_QSPI_SCLK` là `io[0]`, `SD0..SD3` là `io[1..4]`, còn **`GPIO_QSPI_SS` nằm ở `io[5]` (`0x018`)**! Việc đọc `pads_qspi_hw->io[1]` thực chất là đang can thiệp nhầm vào chân dữ liệu `QSPI_SD0` của chip Flash!

### 1.3. Lỗi phần cứng Silicon `Erratum RP2350-E9` trên chân nút nhấn phụ (`GPIO 14`)
*(Tham chiếu trực tiếp: [src/bsp/bsp_rp2350.c](../../src/bsp/bsp_rp2350.c#L124-L141), `RP-008373-DS-4` **Appendix D.5.1 & Figure 157** tr. 1358–1359 / PDF tr. 1359–1360, và [.agents/skills/rp2350a-weact/reference/board-hardware.md](../../.agents/skills/rp2350a-weact/reference/board-hardware.md#L336-L349))*
- Trong tài liệu Errata chính thức của Raspberry Pi cho chip `RP2350` (**Appendix D.5.1, tr. 1358–1359**), lỗi mã số **RP2350-E9** (ảnh hưởng phiên bản silicon `RP2350 A2`, đã được khắc phục trên `RP2350 A3`) chỉ ra rằng: khi một chân Bank 0 GPIO (`GPIO 0..47`) được cấu hình làm Input (`IE = 1`, Output tắt) và dùng **điện trở kéo xuống nội (`gpio_pull_down`)**, mạch đệm ngõ vào bị rò dòng khoảng `~120 µA` khi điện áp chân nằm giữa vùng `VIL` và `VIH`, giữ điện áp chân treo ở mức **`~2.2 V`** (luôn đọc về mức `HIGH` mãi mãi!). *(Lưu ý trong Datasheet: lỗi E9 **không** ảnh hưởng tới các pad `QSPI` và `USB PHY`.)*
- **Cách khắc phục chuẩn kỹ sư trong code của chúng ta:** Với nút nhấn phụ `GPIO 14`, ta luôn mắc nút nhấn nối xuống `GND` (Active-Low) và bật **điện trở kéo lên nội (`gpio_pull_up(BSP_PIN_EXT_BUTTON)`)** — vì Erratum xác nhận khi bật pull-up, bất kỳ chân thả nổi nào đều được kéo lên `3.3 V` và thoát khỏi vùng rò dòng!

---

## 2. Giải Phẫu Tầng USB Composite (`HID FIDO2` + `CDC Serial`)

*(Tham chiếu code: [src/bsp/tusb_config.h](../../src/bsp/tusb_config.h), [src/bsp/usb_descriptors.c](../../src/bsp/usb_descriptors.c), [src/bsp/usb_composite.c](../../src/bsp/usb_composite.c) và phần cứng USB Controller trong `RP-008373-DS-4` **§12.7 USB** tr. 1058 / PDF tr. 1059)*

### 2.1. Cấu trúc "1 Cáp USB — 2 Thiết bị Logic"
Khi bạn cắm khóa vào máy tính, máy tính sẽ hỏi khóa: *"Bạn là thiết bị gì?"* thông qua quá trình **USB Enumeration** (Đọc các bảng Descriptor trong [src/bsp/usb_descriptors.c](../../src/bsp/usb_descriptors.c)):

```text
[USB Device Descriptor: VID=0x2E8A, PID=0x4025, Class=MISC (0xEF), Protocol=IAD (0x01)]
   │
   ├──► Interface 0: USB HID FIDO2 Authenticator
   │      - Report Descriptor 34 bytes chuẩn Liên minh FIDO:
   │        + Usage Page = 0xF1D0 (FIDO Alliance Page)
   │        + Usage      = 0x01   (CTAP2 Authenticator)
   │        + Input Report (EP 0x81)  = 64 bytes
   │        + Output Report (EP 0x01) = 64 bytes
   │
   └──► Interface 1 & Interface 2 (Gom nhóm bởi IAD): USB CDC Serial (Cổng COM ảo)
          - Endpoint Notification (EP 0x82)
          - Endpoint Data OUT (EP 0x03) & Data IN (EP 0x83)
          - Dùng để in log debug và gõ lệnh CLI (`help`, `status`, `wink`, `up_test`)
```

### 2.2. Nguyên tắc "Fast In, Fast Out" với Hàng đợi vòng (Ring Buffer) trong `usb_composite.c`
*(Tham chiếu skill [.agents/skills/embedded-isr-design/SKILL.md](../../.agents/skills/embedded-isr-design/SKILL.md) và file [src/bsp/usb_composite.c](../../src/bsp/usb_composite.c#L32-L128))*

Khi trình duyệt gửi 1 gói 64 bytes xuống khóa, thư viện `TinyUSB` sẽ gọi hàm callback `tud_hid_set_report_cb()` ([src/bsp/usb_composite.c](../../src/bsp/usb_composite.c#L261-L279)).
- **Nếu viết code kém:** Giải mã gói tin, tính toán mật mã, chờ bấm nút ngay bên trong `tud_hid_set_report_cb()`. Điều này làm treo trình điều khiển USB!
- **Cách chúng ta thiết kế:**
  - Chúng ta tạo 2 **Hàng đợi vòng tĩnh (Static Ring Queues)** `s_hid_rx_queue` và `s_hid_tx_queue`, mỗi hàng đợi chứa được **16 gói x 64 bytes = 1024 bytes**.
  - Khi `tud_hid_set_report_cb()` được gọi, nó chỉ làm đúng 1 việc: chép 64 bytes đó vào ô tiếp theo(`head`) của `s_hid_rx_queue` trong chưa đầy **2 micro-giây**, rồi thoát ra ngay!
  - Tương tự ở chiều gửi đi (`usb_hid_send_report`): khi khóa cần trả về một bản tin dài gồm nhiều gói 64 bytes liên tiếp, nó đẩy toàn bộ các gói 64 bytes vào `s_hid_tx_queue`. Ngay khi phần cứng USB báo đã gửi xong gói trước (`tud_hid_report_complete_cb`), hàm `usb_pump_tx_queue()` tự động rút gói tiếp theo ra gửi đi mà không bao giờ bắt CPU phải đứng chờ!

---

## 3. Giải Phẫu Tầng Giao Vận `CTAPHID 64-Byte Framing`

*(Tham chiếu code: [src/module/ctaphid/ctaphid.h](../../src/module/ctaphid/ctaphid.h), [src/module/ctaphid/ctaphid.c](../../src/module/ctaphid/ctaphid.c) và skill [.agents/skills/ctap2-protocol-spec/SKILL.md](../../.agents/skills/ctap2-protocol-spec/SKILL.md))*

### 3.1. Cấu trúc từng Byte của Gói Khởi tạo (`Initialization Packet`) và Gói Tiếp nối (`Continuation Packet`)
Mọi giao tiếp giữa Trình duyệt và Khóa trên kênh HID FIDO2 đều đi theo từng khung **đúng 64 bytes** (nếu dữ liệu ngắn hơn thì các byte thừa ở cuối phải điền số `0x00`):

```text
1. GÓI KHỞI TẠO (INITIALIZATION PACKET - 64 BYTES) -> Dùng cho gói đầu tiên của mọi thông điệp:
┌──────────────────────┬────────────────────┬──────────────────────┬───────────────────────────┐
│ Bytes 0..3 (4 Bytes) │ Byte 4 (1 Byte)    │ Bytes 5..6 (2 Bytes) │ Bytes 7..63 (57 Bytes)    │
│   Channel ID (CID)   │  CMD (Bit 7 == 1)  │ BCNT (Big-Endian)    │ 57 bytes Payload đầu tiên │
│  Ví dụ: 0x00010001   │  Ví dụ: 0x90 (CBOR)│ Tổng số byte dữ liệu │ (Đệm 0x00 nếu < 57 bytes) │
└──────────────────────┴────────────────────┴──────────────────────┴───────────────────────────┘

2. GÓI TIẾP NỐI (CONTINUATION PACKET - 64 BYTES) -> Chỉ xuất hiện khi BCNT > 57 bytes:
┌──────────────────────┬────────────────────┬──────────────────────────────────────────────────┐
│ Bytes 0..3 (4 Bytes) │ Byte 4 (1 Byte)    │ Bytes 5..63 (59 Bytes)                           │
│   Channel ID (CID)   │  SEQ (Bit 7 == 0)  │ 59 bytes Payload tiếp theo                       │
│  Ví dụ: 0x00010001   │  Số thứ tự 0..127  │ (Đệm 0x00 ở gói cuối cùng nếu dư chỗ)            │
└──────────────────────┴────────────────────┴──────────────────────────────────────────────────┘
```

**Ví dụ tính toán thực tế (Đã kiểm chứng trong [tests/test_milestone1_host.c](../../tests/test_milestone1_host.c#L123-L169)):**
Giả sử trình duyệt gửi lệnh `CTAPHID_PING (0x81)` với khối dữ liệu dài **`150 bytes`** trên kênh `CID = 0x00010001`:
- **Khung 1 (Init Packet - 64B):**
  - `Bytes 0..3`: `0x00, 0x01, 0x00, 0x01` (`CID`)
  - `Byte 4`: `0x81` (`CMD = PING`, có Bit 7 bằng 1)
  - `Bytes 5..6`: `0x00, 0x96` (`BCNT = 150` viết theo Big-Endian: byte cao `0x00` đứng trước, byte thấp `0x96 = 150` đứng sau)
  - `Bytes 7..63`: Chứa **57 bytes** dữ liệu đầu tiên (`data[0..56]`). (Còn lại: `150 - 57 = 93 bytes`).
- **Khung 2 (Cont Packet #0 - 64B):**
  - `Bytes 0..3`: `0x00, 0x01, 0x00, 0x01` (`CID`)
  - `Byte 4`: `0x00` (`SEQ = 0`, có Bit 7 bằng 0)
  - `Bytes 5..63`: Chứa **59 bytes** dữ liệu tiếp theo (`data[57..115]`). (Còn lại: `93 - 59 = 34 bytes`).
- **Khung 3 (Cont Packet #1 - 64B):**
  - `Bytes 0..3`: `0x00, 0x01, 0x00, 0x01` (`CID`)
  - `Byte 4`: `0x01` (`SEQ = 1`, có Bit 7 bằng 0)
  - `Bytes 5..38`: Chứa **34 bytes** dữ liệu cuối cùng (`data[116..149]`).
  - `Bytes 39..63`: Điền toàn số `0x00` (Padding) cho đủ khung 64 bytes.

### 3.2. Máy trạng thái 3 bước của `ctaphid.c`
Hãy nhìn vào `enum ctaphid_state_t` trong [src/module/ctaphid/ctaphid.h](../../src/module/ctaphid/ctaphid.h#L97-L101):

```text
                    Nhận gói Init có BCNT <= 57B
                     (Đủ dữ liệu trong 1 gói!)
                  ┌─────────────────────────────┐
                  │                             ▼
┌────────────────────────┐              ┌───────────────────────────────┐
│   CTAPHID_STATE_IDLE   │              │ Thực thi lệnh:                │
│ (Đang rảnh, đợi gói)   │◄─────────────┤ - INIT (0x86): Cấp CID 17B    │
└───────────┬────────────┘  Hoàn tất    │ - PING (0x81): Dội lại dữ liệu│
            │               phản hồi    │ - WINK (0x88): Nháy đèn LED   │
            │ Nhận gói Init             └───────────────┬───────────────┘
            │ có BCNT > 57B                             │
            ▼                                           │ Nếu lệnh CBOR (0x90)
┌────────────────────────┐   Nhận đủ BCNT bytes         │ cần bấm nút BOOTSEL
│CTAPHID_STATE_REASSEMBL.├──────────────────────────────┤ (`need_up == true`)
│ (Đang gom các gói SEQ) │                              ▼
└───────────┬────────────┘              ┌───────────────────────────────┐
            │ Quá 500ms không thấy      │   CTAPHID_STATE_WAITING_UP    │
            │ gói Cont tiếp theo        │ - Mỗi 100ms bắn gói KEEPALIVE │
            ▼                           │   (0xBB, STATUS_UPNEEDED=0x02)│
   Trả lỗi `ERR_MSG_TIMEOUT (0x05)`     │ - Khi bấm BOOTSEL -> Trả CBOR!│
   rồi quay về `IDLE`                   └───────────────────────────────┘
```

---

## 4. Tại Sao Chuẩn Công Nghiệp `MISRA-C:2012` Lại Cực Kỳ Quan Trọng Trong Code Của Chúng Ta?

*(Tham chiếu skill [.agents/skills/misra-c-compliance/SKILL.md](../../.agents/skills/misra-c-compliance/SKILL.md))*

Khi đi bảo vệ đồ án hoặc phỏng vấn kỹ sư nhúng, nếu bạn chỉ cho giảng viên thấy code của bạn tuân thủ **MISRA-C:2012** (tiêu chuẩn viết code C an toàn bắt buộc trong ô tô, hàng không và thiết bị bảo mật), điểm số của bạn sẽ vượt trội hoàn toàn. Dưới đây là 3 ví dụ thực tế ngay trong code Milestone 1 của bạn:

1. **MISRA-C Rule 11.3 — Tại sao phải viết hàm `read_be16(&pkt[5])` mà không ép kiểu `*(uint16_t *)&pkt[5]`?**
   - Xem dòng [src/module/ctaphid/ctaphid.c](../../src/module/ctaphid/ctaphid.c#L66-L70):
     ```c
     static uint16_t read_be16(const uint8_t buf[2])
     {
         return (uint16_t)(((uint16_t)buf[0] << 8U) | (uint16_t)buf[1]);
     }
     ```
   - **Giải thích:** Trong gói CTAPHID, trường độ dài `BCNT` nằm ở byte số 5 và số 6 (`pkt[5]`, `pkt[6]`). Địa chỉ `pkt + 5` là một **địa chỉ lẻ** (không chia hết cho 2). Trên nhiều vi điều khiển ARM, việc ép kiểu một địa chỉ lẻ sang con trỏ 16-bit `(uint16_t *)` sẽ gây lỗi phần cứng **Alignment Fault**. Hơn nữa, CPU ARM Cortex-M33 lưu số theo thứ tự **Little-Endian** (byte thấp đứng trước), trong khi giao thức mạng/USB CTAPHID lại truyền theo **Big-Endian** (byte cao đứng trước). Phép dịch bit `((uint16_t)buf[0] << 8U) | (uint16_t)buf[1]` trong hàm `read_be16` vừa an toàn tuyệt đối ở mọi địa chỉ bộ nhớ, vừa chuyển đổi đúng Big-Endian trên mọi dòng chip!
2. **MISRA-C Dir 4.12 & Rule 21.3 — Không bao giờ dùng `malloc()` / `free()`:**
   - Trên vi điều khiển chỉ có vài trăm KB RAM và phải chạy liên tục nhiều năm, việc cấp phát động `malloc()` làm phân mảnh vùng nhớ Heap (Heap Fragmentation) và có thể trả về `NULL` bất ngờ giữa lúc đang ký số.
   - Toàn bộ bộ nhớ trong dự án của chúng ta (`s_hid_rx_queue`, `rx_payload[2048]`, `tx_payload[2048]`) đều được cấp phát tĩnh ngay từ lúc biên dịch. Bạn biết chính xác 100% chương trình tốn bao nhiêu byte RAM trước cả khi nạp vào mạch!
3. **MISRA-C Rule 7.2 & Rule 10.x — Hậu tố `U` và Không trộn lẫn kiểu có dấu (`int`) với không dấu (`uint32_t`):**
   - Mọi hằng số không dấu trong code của chúng ta đều có chữ `U` ở cuối (`64U`, `0x80U`, `0xFFFFFFFFUL`), giúp các phép dịch bit `<<`, `>>` và trộn bit `&`, `|` không bao giờ bị lỗi tràn bit dấu (Sign Extension Undefined Behavior).
