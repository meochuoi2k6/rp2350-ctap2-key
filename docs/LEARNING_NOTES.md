# Sổ tay Kiến thức Nhúng & Hỏi-Đáp Bảo vệ Đồ án (`LEARNING_NOTES.md`)

> **Mục đích:** File này được Agent tự động cập nhật sau mỗi Milestone để giải thích cặn kẽ bản chất kỹ thuật (phần cứng `RP2350`, giao tiếp `USB HID`, `I2C`, `ATECC608B`, `OLED`, và giao thức `CTAP2/CBOR`), đồng thời tổng hợp các **câu hỏi phản biện giảng viên hay hỏi nhất kèm câu trả lời chuẩn**.

---

## Mục lục Kiến thức & Liên kết Bài giảng Chi tiết (`docs/notes/`)
> **Thư mục bài giảng chuyên sâu từng bước:** Toàn bộ kiến thức nền tảng từ con số 0 đã được tách thành các bài học chi tiết trong thư mục **[docs/notes/README.md](./notes/README.md)**:
> - **[Bài 00: Bức Tranh Toàn Cảnh — Khóa Bảo Mật FIDO2/CTAP2 & Sơ Đồ Phối Hợp 3 Con Chip](./notes/00_TONG_QUAN_HE_THONG.md)**
> - **[Bài 01: Giải Phẫu Chi Tiết Milestone 1 — USB Composite, Giao Vận CTAPHID 64-Byte & Tuyệt Kỹ Đọc Nút BOOTSEL Từ SRAM Trên RP2350](./notes/01_MILESTONE1_USB_CTAPHID_BOOTSEL.md)**

0. **Giai đoạn A (Architecture Audit):** Biên bản Phản biện Kiến trúc (Red-Team Critique) & Chuẩn hóa 5 Tầng theo MISRA-C:2012.
1. **Milestone 1:** Kiến trúc `RP2350`, đọc nút `BOOTSEL` từ RAM, `USB Composite (HID + CDC)` & Giao thức phân mảnh gói 64-byte `CTAPHID`. *(Xem bài giảng chi tiết tại [docs/notes/01_MILESTONE1_USB_CTAPHID_BOOTSEL.md](./notes/01_MILESTONE1_USB_CTAPHID_BOOTSEL.md))*
2. **Milestone 2:** Mã hóa nhị phân `Canonical CBOR`, Máy trạng thái `CTAP2`, Cấu trúc `authenticatorData`, Mật mã `ECDSA P-256` & Định dạng chữ ký `ASN.1 DER`. *(Sẽ cập nhật sau khi hoàn thành Milestone 2)*
3. **Milestone 3:** Giao tiếp `I2C` với màn hình `OLED SSD1306` ở mức thanh ghi & cơ chế chống treo bus. *(Sẽ cập nhật sau khi hoàn thành Milestone 3)*
4. **Milestone 4:** Giao thức `I2C` đặc biệt của chip bảo mật `ATECC608B` (`Wake Pulse 60µs`, `CRC-16 0x8005`, `Monotonic Counter` chống mòn Flash & `Key Wrapping`). *(Sẽ cập nhật sau khi hoàn thành Milestone 4)*

---

## 0. Giai đoạn A: Biên bản Phản biện Kiến trúc (Red-Team Architecture Audit)

Trước khi viết dòng code đầu tiên, toàn bộ bản thiết kế ban đầu đã được rà soát chéo với 10 chuẩn kỹ thuật trong `.agents/skills/`. Dưới đây là 5 phát hiện quan trọng và giải pháp kiến trúc đã được chuẩn hóa:

### 0.1. Phân tách 5 Tầng & Chống rò rỉ Vendor SDK (`embedded-architecture` & `embedded-driver-design`)
- **Điểm chưa chuẩn ở bản nháp cũ:** Bản nháp cũ gộp chung `src/usb/ctaphid.c`, `src/hal/ui/ssd1306_i2c.c` và `src/hal/crypto/atecc608_i2c.c`. Nếu `ctaphid.c` gọi trực tiếp `tud_hid_report()` hoặc `atecc608_i2c.c` gọi trực tiếp `i2c_write_timeout_us(i2c0, ...)` của `pico-sdk`, nó sẽ vi phạm nguyên tắc **Dependency Rule** (`MODULE -> INTERFACE -> DEVICE DRIVER -> BUS DRIVER -> BSP`) và không thể Mock Test độc lập trên PC.
- **Giải pháp chuẩn hóa:**
  - Tách `src/interface/` chỉ chứa các hợp đồng trừu tượng (`app_error.h`, `bus_i2c_if.h`, `usb_transport_if.h`, `board_bsp_if.h`, `crypto_if.h`).
  - Tách `src/driver/bus/i2c_bus_rp2350.c` (Bus Driver bọc `pico-sdk` I2C0) khỏi `src/driver/device/atecc608.c` và `ssd1306.c` (Device Drivers chỉ nhận con trỏ `const bus_i2c_if_t *bus` trong Context Struct và sử dụng file `_reg.h` riêng).
  - Tầng `src/module/ctaphid/` và `src/module/ctap2/` hoàn toàn không `#include` bất kỳ header nào của `pico-sdk` hay `TinyUSB`.

### 0.2. Bài toán Thời gian thực: `ATCA_GENKEY (115 ms)` vs `CTAPHID_KEEPALIVE (100 ms)` (`embedded-isr-design` & `ctap2-protocol-spec`)
- **Rủi ro nghiêm trọng:** Lệnh `ATCA_GENKEY (0x40)` của `ATECC608B` có thời gian thực thi tối đa lên tới **115 ms** và `ATCA_SIGN (0x41)` mất **60 ms**. Nếu dùng `sleep_ms(115)` chặn cứng (blocking), vòng lặp `tud_task()` bị đứng hình quá 100 ms và khóa không thể gửi gói `CTAPHID_KEEPALIVE (0xBB)` mỗi 100 ms theo yêu cầu của chuẩn FIDO2, dẫn đến nguy cơ trình duyệt hủy giao dịch hoặc rớt USB.
- **Giải pháp chuẩn hóa:**
  - Thiết kế **Non-Blocking Polling State Machine** cho `ATECC608B` (`WAKE -> WAIT_WHI -> SEND_CMD -> POLL_EXEC -> READ_RESP`), hoặc cho phép truyền callback `yield_cb()` trong lúc chờ chip xử lý để liên tục bơm `tud_task()` và phát gói `CTAPHID_KEEPALIVE (STATUS_PROCESSING = 0x01)` đúng chu kỳ 100 ms.

### 0.3. Đặc thù Silicon `RP2350 (Pico 2)` so với `RP2040` (`rp2350a-weact`, `rp2040-pico` & `RP-008373-DS-4`)
- **Khác biệt 1 — Đọc nút `BOOTSEL` từ SRAM trên `RP2350`:**
  - Theo `RP2350 Datasheet (RP-008373-DS-4)` **§3.1.11 Table 20** (tr. 57 / PDF tr. 58), thanh ghi `SIO: GPIO_HI_IN` (`offset 0x008`) bố trí bits `15:0` cho `GPIO32..47`, còn `QSPI_CSN` nằm ở **bit 27 (`SIO_GPIO_HI_IN_QSPI_CSN_BITS`)** — khác hoàn toàn so với bit `1` trên `RP2040`.
  - Theo **§9.11.2 Table 850 & Table 858** (tr. 682, 686–687), khối `IO_QSPI` (`0x40030000`) đặt `USBPHY_DP/DM` ở đầu (`0x000..0x00c`) trước mảng 6 chân QSPI nên trong SDK struct `ioqspi_hw->io[1].ctrl` chính xác là thanh ghi `GPIO_QSPI_SS_CTRL` (`0x01c`, nơi đặt `OEOVER = 2 DISABLE`). Ngược lại, khối `PADS_QSPI` (**§9.11.4 Table 935 & Table 942**, tr. 730, 733) có `VOLTAGE_SELECT` ở `0x000`, `SCLK/SD0..SD3` ở `io[0..4]`, nên `GPIO_QSPI_SS` nằm ở **`io[5]` (`0x018`)** chứ không phải `io[1]`; và tại trạng thái mặc định sau khi Bootrom giải phóng Pad isolation latch `ISO` (**§9.7**, tr. 544–545), `GPIO_QSPI_SS` đã có sẵn `IE=1`, `OD=0`, `PUE=1`.
- **Khác biệt 2 — Lỗi phần cứng `Erratum RP2350-E9` (`Appendix D.5.1`, tr. 1358–1359):** Trên silicon `RP2350 A2` (đã sửa ở `A3`), đệm ngõ vào GPIO Bank 0 (GPIO 0–47) bị rò dòng ~120 µA giữ mức áp ~2.2 V nếu thả nổi hoặc dùng `INPUT_PULLDOWN` (lưu ý: Erratum ghi rõ các pad `QSPI` và `USB PHY` không bị ảnh hưởng). Do đó nút nhấn ngoài (như `GPIO 14`) bắt buộc cấu hình **Active-Low + `INPUT_PULLUP`**.
- **Khác biệt 3 — Bộ tăng tốc phần cứng `RP2350`:** `RP2350` tích hợp sẵn **Hardware TRNG** (**§12.12**, tr. 1122–1123) và **Hardware SHA-256 Accelerator** (**§12.13**, tr. 1131) trong silicon.

### 0.4. Đặc tả `CTAP2`, Thứ tự khóa `Canonical CBOR` & Quy hoạch `16 Slots ATECC608B` (`ctap2-protocol-spec` & `atecc608-datasheet-spec`)
- **Thứ tự khóa `COSE_Key` theo Canonical CBOR (`RFC 7049 §3.9`):** Sắp xếp theo thứ tự từ điển của byte đã mã hóa CBOR (khóa dương Major Type 0 đứng trước khóa âm Major Type 1): `1 (0x01) -> 3 (0x03) -> -1 (0x20) -> -2 (0x21) -> -3 (0x22)`.
- **Silent Pre-flight Probing (`up: false`) của Chrome/Edge:** Trình duyệt thường gửi `GetAssertion` ngầm với `options.up = false` để kiểm tra khóa đã tồn tại chưa. Firmware phải trả kết quả ngay lập tức mà **không được nháy đèn chờ bấm nút `BOOTSEL`**.
- **Kiến trúc Lai (Hybrid Hardware Key Architecture) trên `ATECC608B`:**
  - **Slot 0:** Khóa bí mật `Hardware Master Secret` khóa cứng trong `ATECC608B` để tính `HMAC-SHA256 / Key Wrapping` phần cứng cho **không giới hạn (Unlimited)** tài khoản Non-Resident (`rk=false`).
  - **Slots 1..14:** 14 khe khóa `ECC P-256 Private Key` phần cứng thuần túy (`ATCA_GENKEY` + `ATCA_SIGN` nội bộ, khóa riêng không bao giờ rời khỏi chip) dành cho tài khoản **Passkey / Resident Key (`rk=true`)**.
  - **Slot 15:** Khóa chứng thực thiết bị (`Attestation Private Key`).
  - **Counter 0:** Bộ đếm đơn điệu phần cứng (`ATCA_COUNTER`, tối đa 2.097.151 lần tăng) làm `signCount`, chuyển từ Little-Endian sang Big-Endian, giúp **chống mòn QSPI Flash 100%** khi đăng nhập.

### 0.5. Cô lập Thư viện Ngoài để Đạt `MISRA-C:2012` Sạch 100% (`misra-c-compliance`)
- Các header của `pico-sdk`, `TinyUSB`, `mbedTLS` được nạp qua cờ `SYSTEM` trong `CMakeLists.txt` và chỉ được gọi bên trong tầng `src/bsp/` và `src/driver/bus/`.
- Toàn bộ các file trong `src/` được biên dịch với bộ cờ nghiêm ngặt (`-Wall -Wextra -Werror -Wconversion -Wsign-conversion -Wshadow -Wstrict-prototypes -Wmissing-prototypes -Wundef -Wvla -Wformat=2 -Wcast-align -Wpointer-arith`). Mọi thao tác ép kiểu thanh ghi phần cứng ở tầng BSP đều có chú thích `/* MISRA-C:2012 Deviation: ... */` tường minh.

---

## 1. Milestone 1: Kiến trúc 5 Tầng, Đọc nút `BOOTSEL` từ SRAM trên `RP2350`, `USB Composite (HID + CDC)` & Giao vận `CTAPHID 64-byte Framing`

### 1.1. Sơ đồ Luồng Hoạt động (Architecture & Dataflow Diagram)

```text
[ Máy tính (Host PC: Chrome / Edge / CLI Terminal) ]
        │                                       │
        │ (USB Endpoint 1 IN/OUT: 64-byte HID)  │ (USB Endpoint 2/3: CDC Serial)
        ▼                                       ▼
┌─────────────────────────────────────────────────────────────────────────┐
│ TẦNG BSP (`src/bsp/usb_composite.c` & `usb_descriptors.c`)              │
│  - Callback `tud_hid_set_report_cb()` (Fast In, Fast Out < 2 µs)        │
│  - Đẩy gói 64B vào hàng đợi vòng tĩnh `s_hid_rx_queue[16][64]`          │
│  - Bơm gói phản hồi từ `s_hid_tx_queue[16][64]` ngay khi EP IN rảnh     │
└───────────────────────┬─────────────────────────────────────────────────┘
                        │ (Qua hợp đồng trừu tượng `usb_hid_if_t`)
                        ▼
┌─────────────────────────────────────────────────────────────────────────┐
│ TẦNG MODULE (`src/module/ctaphid/ctaphid.c` - 0% phụ thuộc pico-sdk)    │
│  - Ghép mảnh (Reassembly):                                              │
│    + Gói Init (Bit 7 của byte 4 = 1): `[CID 4B][CMD 1B][BCNT 2B][57B]`  │
│    + Gói Cont (Bit 7 của byte 4 = 0): `[CID 4B][SEQ 1B (0..127)][59B]`  │
│  - Kiểm tra khóa kênh (`ERR_CHANNEL_BUSY 0x06`) & Timeout (`500 ms`)    │
│  - Khi ở trạng thái `CTAPHID_STATE_WAITING_UP`:                         │
│    + Tự động phát `CTAPHID_KEEPALIVE (0xBB, STATUS_UPNEEDED=0x02)`      │
│      đúng mỗi 100 ms để trình duyệt không bao giờ hủy giao dịch!        │
└───────────────────────┬─────────────────────────────────────────────────┘
                        │ (Thăm dò non-blocking `ui_manager_request_up_poll()`)
                        ▼
┌─────────────────────────────────────────────────────────────────────────┐
│ TẦNG MODULE UI (`src/module/ui_manager/ui_manager.c`)                   │
│  - Lấy mẫu nút nhấn mỗi 10 ms (100 Hz), lọc dội phím 2 mẫu (20 ms)      │
│  - Chống gian lận giữ sẵn nút (`up_wait_release`)                       │
└───────────────────────┬─────────────────────────────────────────────────┘
                        │ (Qua hợp đồng trừu tượng `board_bsp_if_t`)
                        ▼
┌─────────────────────────────────────────────────────────────────────────┐
│ TẦNG BSP (`src/bsp/bsp_rp2350.c`)                                       │
│  - Hàm `__no_inline_not_in_flash_func(bsp_rp2350_read_bootsel_ram)`     │
│    chạy hoàn toàn trong SRAM để đọc chân `QSPI_SS_N` an toàn tuyệt đối  │
└─────────────────────────────────────────────────────────────────────────┘
```

### 1.2. Giải thích Bản chất Phần cứng & Giao thức trong Milestone 1
1. **Tại sao hàm đọc nút `BOOTSEL` bắt buộc phải nằm trong SRAM và tắt ngắt?**
   - Trên bo mạch `Raspberry Pi Pico 2`, nút `BOOTSEL` nối trực tiếp vào chân `QSPI_SS_N` (chân chọn chip nhớ Flash QSPI chứa chương trình).
   - Vi điều khiển `RP2350` chạy chương trình trực tiếp từ Flash qua cơ chế **XIP (Execute-In-Place)**. Để đọc được nút `BOOTSEL`, ta phải tạm thời ngắt quyền điều khiển chân `QSPI_SS_N` của khối QMI và thả nổi (High-Z) chân này. Nếu ngay lúc đó CPU cần nạp lệnh tiếp theo từ Flash (hoặc một ngắt USB nổ ra gọi hàm nằm trong Flash), chip Flash không được chọn sẽ không trả dữ liệu, khiến CPU đọc phải lệnh rác và **treo cứng (HardFault)** ngay lập tức.
   - Điểm khác biệt sống còn của **`RP2350`** so với `RP2040` *(đã đối chiếu `RP-008373-DS-4`)*:
     1. Trong thanh ghi đọc ngõ vào `SIO: GPIO_HI_IN` (`offset 0x008`, **Table 20 tr. 57**), `RP2040` đặt `QSPI_SS` ở bit `1`, còn `RP2350` dành bits `15:0` cho `GPIO32..47` và dời `QSPI_CSN` lên **bit 27 (`SIO_GPIO_HI_IN_QSPI_CSN_BITS`)**.
     2. Trong `IO_QSPI` (**Table 850 & 858 tr. 682, 686–687**), `ioqspi_hw->io[1].ctrl` trỏ tới `GPIO_QSPI_SS_CTRL` để đặt `OEOVER = 2 (DISABLE)`. Trong khi đó ở `PADS_QSPI` (**Table 935 & 942 tr. 730, 733**), `GPIO_QSPI_SS` nằm ở chỉ số `io[5]` (`0x018`) chứ không phải `io[1]` (`SD0`), và mặc định đã bật sẵn `IE=1`, `OD=0`, `PUE=1`.
2. **Tại sao USB Descriptor phải dùng `TUSB_CLASS_MISC` + `MISC_PROTOCOL_IAD` và đúng 34 bytes FIDO Report Descriptor?**
   - Thiết bị của chúng ta ghép 2 chức năng trên 1 cáp USB: `Interface 0` là **HID FIDO2** (`Usage Page 0xF1D0`, `Usage 0x01`, 64-byte IN/OUT) và `Interface 1 + 2` là **CDC Serial** (cổng COM ảo). Nhờ khai báo **IAD (Interface Association Descriptor)**, hệ điều hành Windows/Linux/macOS biết cách gom Interface 1 & 2 thành 1 cổng COM và tách riêng Interface 0 cho trình duyệt WebAuthn truy cập.

### 1.3. Các Quy tắc `MISRA-C:2012` Đã Áp dụng Thực tế trong Milestone 1
- **Rule 11.3 (Cấm ép kiểu con trỏ sai căn chỉnh bộ nhớ):** Trong `ctaphid.c`, trường `BCNT` (2 bytes Big-Endian) nằm ở vị trí `pkt[5..6]` (địa chỉ lẻ `offset 5`). Thay vì ép kiểu `*(uint16_t *)&pkt[5]` (vừa sai căn chỉnh bộ nhớ vừa sai thứ tự byte Little/Big-Endian), ta dùng hàm `read_be16(&pkt[5])` dịch bit tường minh: `(uint16_t)(((uint16_t)buf[0] << 8U) | (uint16_t)buf[1])`.
- **Dir 4.12 & Rule 21.3 (Cấm cấp phát động `malloc`/`free`):** Toàn bộ hàng đợi vòng USB HID (`s_hid_rx_queue`, `s_hid_tx_queue`) và bộ đệm ghép mảnh CTAPHID (`rx_payload[2048]`, `tx_payload[2048]`) đều được cấp phát tĩnh, đảm bảo thời gian thực thi tất định 100% và không bao giờ phân mảnh bộ nhớ.
- **Rule 8.7 & Rule 8.13 (`static` và `const`):** Mọi biến/hàm nội bộ trong từng file `.c` đều là `static`; mọi con trỏ giao diện (`const board_bsp_if_t *`, `const usb_hid_if_t *`) và buffer chỉ đọc đều có từ khóa `const`.

---

### 1.4. Bộ Câu hỏi Giảng viên Hay Hỏi Xoáy Khi Bảo vệ Đồ án (Milestone 1 Q&A)

#### Câu hỏi 1: *"Tại sao trong callback `tud_hid_set_report_cb()` của TinyUSB, em không giải mã luôn gói CTAPHID và xử lý lệnh mà phải đẩy vào hàng đợi vòng `s_hid_rx_queue` rồi mới xử lý ở `main()`?"*
- **Câu trả lời chuẩn kỹ sư:**
  > *"Thưa thầy, đây là nguyên tắc **Fast In, Fast Out** trong thiết kế ngắt và callback truyền thông nhúng. Nếu em giải mã giao thức CTAPHID hoặc chạy thuật toán mật mã / chờ người dùng bấm nút ngay bên trong callback của USB stack, trình phục vụ USB sẽ bị giữ chân hàng chục mili-giây, làm nghẽn Endpoint 0 (Control Endpoint) và khiến máy tính báo lỗi USB Device Not Responding. Việc chỉ copy đúng 64 bytes vào hàng đợi vòng tĩnh `s_hid_rx_queue` giúp callback kết thúc trong chưa tới 2 micro-giây, tách biệt hoàn toàn tốc độ thu phát vật lý của bus USB khỏi tốc độ xử lý nghiệp vụ của máy trạng thái CTAPHID."*

#### Câu hỏi 2: *"Một bản tin CTAP2 `MakeCredential` dài tới vài trăm bytes, trong khi gói USB HID FIDO2 chỉ dài tối đa 64 bytes. Giao thức CTAPHID làm thế nào để ghép mảnh mà không bị nhầm lẫn khi có 2 tab trình duyệt cùng truy cập khóa một lúc?"*
- **Câu trả lời chuẩn kỹ sư:**
  > *"Thưa thầy, giao thức CTAPHID giải quyết bài toán này bằng **4 bytes Channel ID (CID)** ở đầu mỗi gói 64-byte và **Bit 7 của byte thứ 5 (`pkt[4]`)**:*
  > *1. Mỗi ứng dụng/tab sẽ gọi lệnh `CTAPHID_INIT (0x86)` trên kênh quảng bá `0xFFFFFFFF` kèm 8 bytes Nonce để được khóa cấp một mã `CID` 32-bit riêng biệt.*
  > *2. Gói đầu tiên (Initialization Packet) có Bit 7 của `pkt[4]` bằng `1` (chứa mã lệnh `CMD`), theo sau là 2 bytes `BCNT` (Big-Endian) cho biết tổng độ dài payload và **57 bytes** dữ liệu đầu tiên.*
  > *3. Các gói tiếp theo (Continuation Packets) có Bit 7 của `pkt[4]` bằng `0` (chứa số thứ tự `SEQ` tăng dần từ `0x00` đến `0x7F`), mỗi gói mang tiếp **59 bytes** dữ liệu.*
  > *4. Khi khóa đang ở trạng thái `CTAPHID_STATE_REASSEMBLING` hoặc `CTAPHID_STATE_WAITING_UP` cho một `active_cid`, bất kỳ gói tin nào từ một `CID` khác gửi chen ngang đều bị từ chối ngay lập tức bằng gói `CTAPHID_ERROR (0xBF)` với mã lỗi `ERR_CHANNEL_BUSY (0x06)` mà không làm hỏng bộ đệm ghép mảnh của kênh đang chạy."*

#### Câu hỏi 3: *"Trên vi điều khiển `RP2350 (Pico 2)`, nếu em dùng hàm `sleep_us(2)` của `pico-sdk` bên trong hàm đọc nút `BOOTSEL`, hoặc giữ nguyên cách đọc bit 1 của `RP2040` / nhầm chỉ số `io[1]` giữa `IO_QSPI` và `PADS_QSPI` thì chuyện gì sẽ xảy ra?"*
- **Câu trả lời chuẩn kỹ sư:**
  > *"Thưa thầy, sẽ xảy ra 2 lỗi nghiêm trọng:*
  > *Thứ nhất, hàm `sleep_us()` của SDK nằm trong bộ nhớ QSPI Flash (hoặc truy cập qua XIP). Nếu gọi `sleep_us()` ngay lúc `ioqspi_hw->io[1].ctrl` đang thả nổi chân `QSPI_SS` (`OEOVER = DISABLE`, Table 858 tr. 686–687), CPU sẽ cố đọc lệnh từ Flash khi chip Flash đang bị ngắt Chip Select, dẫn đến **HardFault treo mạch ngay lập tức**. Vì vậy trong `bsp_rp2350_read_bootsel_ram()`, bọn em bắt buộc tạo trễ bằng vòng lặp lệnh `nop` chạy trực tiếp từ SRAM.*
  > *Thứ hai, theo RP2350 Datasheet Table 20 (tr. 57), thanh ghi `SIO: GPIO_HI_IN` trên `RP2350` dành 16 bit thấp cho `GPIO32..47` và đặt `QSPI_CSN` ở **bit 27 (`SIO_GPIO_HI_IN_QSPI_CSN_BITS`)**, chứ không phải bit 1 như `RP2040` (nếu đọc nhầm bit 1 là đang đọc nhầm chân `GPIO33` chưa gắn!). Ngoài ra, nếu nhìn nhầm chỉ số mảng giữa `IO_QSPI` (nơi `GPIO_QSPI_SS` là `io[1]` sau 2 thanh ghi `USBPHY`, Table 850 tr. 682) và `PADS_QSPI` (nơi `GPIO_QSPI_SS` là `io[5]` ở offset `0x018`, Table 935 tr. 730), việc ghi bừa vào `pads_qspi_hw->io[1]` sẽ làm sai lệch cấu hình điện của chân dữ liệu `QSPI_SD0`!"*
