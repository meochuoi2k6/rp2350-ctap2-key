# Project Rules: RP2350 (Raspberry Pi Pico 2) + ATECC608B CTAP2 Security Key

## 1. Chế độ "Vừa Học Vừa Làm" (Interactive Embedded Mentor Mode) — QUAN TRỌNG NHẤT
Dự án này không chỉ để lấy code chạy được mà là dự án để người dùng **học sâu bản chất Hệ thống nhúng & Thiết kế giao tiếp nhúng** và tự tin bảo vệ trước giảng viên. Vì vậy Agent BẮT BUỘC tuân thủ phương pháp sư phạm sau:
1. **Đi từng Milestone một (One Milestone at a Time — Không xả code ồ ạt):**
   - Mỗi lượt chỉ triển khai **1 Milestone** (hoặc 1 module con theo yêu cầu của người dùng), sau đó **DỪNG LẠI** để giải thích và chờ người dùng xác nhận/kiểm thử xong mới làm Milestone tiếp theo.
2. **Comment & Giải thích Bản chất Kỹ thuật + Quy tắc MISRA-C (Tiếng Việt rõ ràng):**
   - Trong code C (`.c`/`.h`), viết comment tiếng Việt giải thích **"Tại sao lại làm thế này"** (ví dụ: tại sao phải tắt ngắt khi đọc chân CS của QSPI cho nút `BOOTSEL`, tại sao `WordAddr 0x03` của `ATECC608B` không tính vào CRC-16, tại sao ghép byte bằng phép dịch bit thay vì ép kiểu con trỏ theo chuẩn `MISRA-C Rule 11.3`).
3. **Cập nhật Sổ tay Kiến thức & Thư mục Bài giảng Chi tiết ([docs/LEARNING_NOTES.md](./docs/LEARNING_NOTES.md) & [docs/notes/](./docs/notes/)):**
   - Sau khi hoàn thành mỗi Milestone, ngoài việc cập nhật [docs/PROGRESS.md](./docs/PROGRESS.md), Agent BẮT BUỘC phải:
     - Ghi tóm tắt và câu hỏi phản biện đồ án vào [docs/LEARNING_NOTES.md](./docs/LEARNING_NOTES.md).
     - Viết một bài giảng chuyên sâu, giải thích từ gốc tới ngọn (kèm sơ đồ ASCII, giải phẫu từng byte/thanh ghi và liên kết trực tiếp tới dòng code trong `src/`) vào thư mục **`docs/notes/`** (ví dụ: `00_TONG_QUAN_HE_THONG.md`, `01_MILESTONE1_USB_CTAPHID_BOOTSEL.md`, ...).
     - Mỗi khi người dùng hỏi hoặc trao đổi bất kỳ vấn đề gì, Agent BẮT BUỘC phải đọc và tham chiếu chéo (cross-reference) trực tiếp tới các file tài liệu trong `docs/PROGRESS.md`, `docs/LEARNING_NOTES.md`, `docs/notes/`, các file PDF Datasheet trong **`docs/datasheets/`** và các dòng code cụ thể trong `src/`.
4. **Hướng dẫn Kiểm thử Thực hành (Hands-on Verification):**
   - Cuối mỗi Milestone, chỉ dẫn cụ thể cho người dùng cách tự tay kiểm tra (xem dòng nào trong code, chạy lệnh gì để test, quan sát log gì) trước khi qua bước mới.
5. **Chế độ Người dùng Tự Code (Hands-On Self-Coding Mode):**
   - Người dùng trực tiếp tự viết toàn bộ mã nguồn từ Bước 1 (kể cả Chặng 1 dùng thư viện); Agent đóng vai Mentor chỉ dẫn từng bước nhỏ, cung cấp khung kiến trúc/API/Datasheet tham chiếu và review code người dùng viết theo chuẩn `MISRA-C:2012`, **không tự ý viết hộ trọn bộ code** trừ khi người dùng yêu cầu.

---

## 2. Tuân thủ Chuẩn Công nghiệp `MISRA-C:2012` — BẮT BUỘC
Toàn bộ mã nguồn trong `src/` BẮT BUỘC phải viết theo chuẩn **MISRA-C:2012** (đọc chi tiết trong skill `.agents/skills/misra-c-compliance/SKILL.md`):
- **Cấm cấp phát động (`Dir 4.12`, `Rule 21.3`):** Không dùng `malloc`/`free`, không dùng mảng độ dài biến động VLA (`Rule 18.8`), không dùng đệ quy (`Rule 17.2`).
- **Kiểu dữ liệu & Hậu tố tường minh (`Dir 4.6`, `Rule 7.2`, `Rule 10.x`):** Chỉ dùng kiểu cố định `<stdint.h>` (`uint8_t`, `uint16_t`, `uint32_t`, `size_t`, `bool`). Mọi hằng số không dấu phải có hậu tố `U` (`0x8005U`, `64U`). Chỉ dịch bit/bitwise trên kiểu không dấu và ép kiểu tường minh, không để cảnh báo `-Wconversion` / `-Wsign-conversion`.
- **Biểu thức điều kiện & Cấu trúc lệnh (`Rule 14.4`, `Rule 15.6`, `Rule 16.4`):** Biểu thức trong `if (...)` / `while (...)` phải là kiểu logic rõ ràng (`if (len != 0U)`, `if (ptr != NULL)`). Mọi `if/else/for/while` đều phải có `{ ... }`. Mọi `switch` đều phải có `default:`.
- **An toàn Con trỏ & Phạm vi hàm (`Rule 8.2`, `Rule 8.7`, `Rule 8.13`, `Rule 11.3`, `Rule 17.7`):** Dùng `const` cho mọi con trỏ chỉ đọc; dùng `static` cho mọi hàm/biến nội bộ file; dùng `(void)` cho hàm không tham số; không ép kiểu con trỏ sai căn chỉnh bộ nhớ (`uint8_t *` sang `uint32_t *`); luôn kiểm tra giới hạn mảng và giá trị trả về của hàm.

---

## 3. Giao thức Ghi nhớ Ngữ cảnh & Tiến độ (Context & Progress Memory Protocol) — BẮT BUỘC
Để không bao giờ mất ngữ cảnh giữa các phiên làm việc (sessions):
1. **Đầu mỗi phiên / Trước khi làm bất kỳ yêu cầu nào:**
   - BẮT BUỘC đọc file [docs/PROGRESS.md](./docs/PROGRESS.md) và [docs/LEARNING_NOTES.md](./docs/LEARNING_NOTES.md) để nắm rõ ngữ cảnh đồ án, kiến trúc hiện tại, các hạng mục đã hoàn thành (`[x]`), trạng thái build và bước tiếp theo (`Next Step`).
2. **Khi đang code một module cụ thể:**
   - BẮT BUỘC kích hoạt và đọc các skill tương ứng trong `.agents/skills/`:
     - Mọi file C (`.c`/`.h`) $\rightarrow$ đọc `misra-c-compliance` và `embedded-cstyle`.
     - Làm USB HID / CBOR / CTAP2 $\rightarrow$ đọc `ctap2-protocol-spec`.
     - Làm I2C Secure Element `ATECC608B` $\rightarrow$ đọc `atecc608-datasheet-spec`.
     - Làm cấu hình chân / phần cứng `Pico 2` $\rightarrow$ đọc `rp2350a-weact` và `rp2040-pico`.
     - Thiết kế cấu trúc driver / HAL / ISR $\rightarrow$ đọc `embedded-driver-design`, `embedded-architecture`, `embedded-isr-design`.
     - Kiểm tra lỗi sau khi code xong 1 milestone $\rightarrow$ đọc `embedded-review` và `misra-c-compliance`.
3. **Cuối mỗi bước / Sau khi sửa code hoặc hoàn thành 1 task:**
   - BẮT BUỘC cập nhật lại file [docs/PROGRESS.md](./docs/PROGRESS.md) và bổ sung kiến thức mới vào [docs/LEARNING_NOTES.md](./docs/LEARNING_NOTES.md).

---

## 4. Mục tiêu, Kiến trúc 5 Tầng & Chiến lược 2 Giai đoạn (Dual-Mode Safety Strategy)
- **Bối cảnh:** Đồ án môn *"Hệ thống nhúng và Thiết kế giao tiếp nhúng"*.
- **Kiến trúc 5 Tầng Chuẩn Hóa (`embedded-architecture` & `embedded-driver-design`):**
  Toàn bộ mã nguồn trong `src/` BẮT BUỘC tuân thủ chiều phụ thuộc 1 chiều từ trên xuống (`APP -> MODULE -> INTERFACE -> DEVICE DRIVER -> BUS DRIVER / BSP -> PLATFORM`):
  ```text
  src/
  ├── app/                  # Tầng Ứng dụng: main.c (Superloop điều phối non-blocking), cli_app.c
  ├── module/               # Tầng Nghiệp vụ (Thuần C, 0% phụ thuộc pico-sdk/TinyUSB):
  │   ├── ctaphid/          #   ctaphid.c/.h (Máy trạng thái ghép/phân mảnh gói 64B, KEEPALIVE 100ms)
  │   ├── ctap2/            #   ctap2.c/.h, cbor_codec.c/.h (GetInfo, MakeCredential, GetAssertion, Reset)
  │   └── ui_manager/       #   ui_manager.c/.h (Quản lý trạng thái hiển thị & xin quyền User Presence)
  ├── interface/            # Tầng Hợp đồng Trừu tượng (Chỉ chứa header .h, kiểu lỗi chuẩn error_t):
  │   ├── app_error.h       #   Mã lỗi thống nhất (ERR_OK, ERR_TIMEOUT, ERR_BUSY, ERR_COMM...)
  │   ├── bus_i2c_if.h      #   Hợp đồng giao tiếp bus I2C (write, read, wake_pulse, recover)
  │   ├── usb_transport_if.h#   Hợp đồng gửi/nhận khung 64B HID & luồng CDC
  │   ├── crypto_if.h       #   Hợp đồng mật mã & lưu trữ khóa (SHA256, ECDSA P-256, Counter, RK)
  │   └── board_bsp_if.h    #   Hợp đồng thời gian (get_time_ms/us), LED, nút nhấn User Presence
  ├── driver/               # Tầng Driver Ngoại vi (Phân tách rõ Bus Driver và Device Driver):
  │   ├── bus/              #   i2c_bus_rp2350.c/.h (Bọc I2C0 pico-sdk có timeout & 9-clock recovery)
  │   └── device/           #   atecc608.c/.h + atecc608_reg.h, ssd1306.c/.h + ssd1306_reg.h
  │                         #   (Dùng Context Struct + i2c_if_t, tuyệt đối không gọi pico-sdk trực tiếp!)
  └── bsp/                  # Tầng Board Support Package cho Raspberry Pi Pico 2 (RP2350):
      ├── bsp_rp2350.c/.h   #   Đọc BOOTSEL từ SRAM (IO_QSPI OEOVER + SIO_GPIO_HI_IN bit 27 QSPI_CSN, RP2350 DS §3.1.11 & §9.11.2), GPIO 14 Pull-up (E9), LED
      ├── usb_composite.c/.h#   TinyUSB callbacks, tusb_config.h, usb_descriptors.c
      └── crypto_hal_impl.c #   Điều phối giữa ATECC608B (Hardware SE) và RP2350 TRNG/SHA256 + mbedTLS
  ```
- **Chiến lược an toàn 100%:**
  - **Phase 1 (Working Baseline — Ưu tiên chạy thông trước):** Xây dựng toàn bộ luồng `USB Composite (CTAPHID + CDC)` $\rightarrow$ `CBOR` $\rightarrow$ `CTAP2 (GetInfo, MakeCredential, GetAssertion, Reset)` chạy mượt 100% trên `webauthn.io` chỉ với 1 board `Raspberry Pi Pico 2` trần (dùng `TinyUSB` + `RP2350 Hardware TRNG/SHA-256` + `mbedTLS` + nút `BOOTSEL` trên board).
  - **Phase 2 (Custom Embedded Interface Drivers — Ăn điểm giao tiếp nhúng):** Tự viết driver cấp thấp chuẩn MISRA-C:2012 từ Datasheet cho màn hình `SSD1306 OLED (I2C)` và chip bảo mật `ATECC608B (I2C non-blocking state machine: Wake pulse, CRC-16 0x8005, GenKey, Sign, Hybrid Key Wrapping & Monotonic Counter chống mòn Flash)`.
  - **Cơ chế chuyển đổi an toàn:** Mọi giao tiếp ngoại vi phải đi qua lớp trừu tượng trong `src/interface/` và điều khiển được bằng cờ trong `CMakeLists.txt` (`USE_CUSTOM_ATECC_DRIVER`, `USE_CUSTOM_OLED_DRIVER`, `USE_HARDWARE_SE`).

---

## 5. Cấu hình Phần cứng & Pinout Cố định (Không tự ý thay đổi)
- **Board & MCU:** `Raspberry Pi Pico 2` (`RP2350`, CMake target `PICO_BOARD=pico2`).
- **USB:** Cổng Micro-USB Native chạy `TinyUSB` Composite:
  - Interface 0: `HID FIDO2` (Usage Page `0xF1D0`, Usage `0x01`, 64-byte IN/OUT reports).
  - Interface 1: `CDC Serial` (Log debug thời gian thực + CLI kiểm thử, 115200 baud).
- **Bus `I2C0` (400 kHz):**
  - `SDA` = `GPIO 4`
  - `SCL` = `GPIO 5`
  - `ATECC608A/B` 7-bit I2C Address = `0x60`
  - `SSD1306 OLED (128x64)` 7-bit I2C Address = `0x3C`
- **User Presence (UP) & LED:**
  - Nút chính: Nút `BOOTSEL` trên board Pico 2 (đọc qua QSPI CS trong RAM với `__no_inline_not_in_flash_func`).
  - Nút phụ (tùy chọn): `GPIO 14` (Active-Low, Internal Pull-up — lưu ý erratum `RP2350-E9` chỉ dùng Pull-up, tránh dùng Internal Pull-down).
  - Status LED: `GPIO 25`.

---

## 6. Các Ràng buộc Kỹ thuật Nhúng Bắt buộc (Strict Embedded Invariants)
1. **Không bao giờ làm nghẽn USB (`tud_task`):**
   - Tuyệt đối không dùng `sleep_ms()` dài hoặc vòng lặp `while` chặn cứng khi chờ người dùng bấm nút hoặc chờ I2C.
   - Trong khi chờ User Presence (bấm nút) hoặc chờ `ATECC608B` ký số, phải gọi `tud_task()` liên tục và gửi gói `CTAPHID_KEEPALIVE (0xBB)` mỗi **100 ms**.
2. **Chống treo bus I2C:**
   - Luôn dùng hàm I2C có timeout (`i2c_write_timeout_us` / `i2c_read_timeout_us`), không dùng `i2c_write_blocking` vô thời hạn.
3. **An toàn OTP cho chip `ATECC608B`:**
   - **CẤM** tự động gọi lệnh `ATCA_LOCK (0x17)` trong hàm `main()` lúc khởi động! Lệnh Lock chỉ được phép kích hoạt thủ công qua cổng Serial CLI khi người dùng xác nhận.
4. **Kiểm tra biên dịch & Cờ cảnh báo MISRA-C:**
   - Bật các cờ cảnh báo nghiêm ngặt (`-Wall -Wextra -Wconversion -Wsign-conversion -Wstrict-prototypes -Wvla`) cho code trong `src/` và luôn kiểm tra build sau mỗi thay đổi.
