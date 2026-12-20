# Project Context & Progress Tracker (`rp2350-ctap2-key`)

> **Hướng dẫn cho Agent:** File này là "Bộ nhớ dài hạn" (Single Source of Truth) của dự án. Hãy đọc file này đầu tiên ở mỗi phiên làm việc và cập nhật ngay sau khi hoàn thành mỗi hạng mục.

---

## 1. Tóm tắt Ngữ cảnh Dự án (Project Context)
- **Tên đề tài:** Thiết kế và triển khai Khóa bảo mật phần cứng CTAP2/FIDO2 hỗ trợ đăng nhập không mật khẩu (Passkey) trên vi điều khiển `RP2350 (Raspberry Pi Pico 2)` kết hợp phần tử bảo mật `ATECC608B`.
- **Môn học:** Hệ thống nhúng và Thiết kế giao tiếp nhúng.
- **Chiến lược thực hiện (2-Phase Safe Rollout):**
  - **Phase 1 (Ưu tiên số 1 - Working Baseline):** Hoàn thành khóa CTAP2 chạy thật 100% trên trình duyệt (`webauthn.io`) chỉ với board `Pico 2` cắm cáp Micro-USB, dùng thư viện chuẩn (`TinyUSB` + `mbedTLS` + nút `BOOTSEL` có sẵn trên mạch).
  - **Phase 2 (Nâng cấp ăn điểm Giao tiếp nhúng):** Tự viết driver cấp thấp từ Datasheet cho màn hình `SSD1306 OLED (I2C)` và chip bảo mật `ATECC608B (I2C: Wake 60µs, CRC-16 0x8005, GenKey, Sign ECDSA P-256, Hardware Monotonic Counter chống mòn Flash)`, chuyển đổi qua lại an toàn bằng lớp `HAL` và cờ `CMake`.

---

## 2. Trạng thái Hiện tại (Current Status)
- **Giai đoạn hiện tại:** `Hoàn thành Chặng 1.3A (USB Interface + TinyUSB Config + Descriptors), chuyển sang Chặng 1.3B (Người dùng tự code usb_composite.h/.c)`
- **Trạng thái Build & Kiểm thử:** `STEP_1_3A_PASSED_OK` (`build/rp2350_ctap2_key.uf2`, 15 KB, 0 warnings / 0 errors với bộ cờ `MISRA-C:2012 -Werror` trên toàn bộ `APP_SOURCES` gồm `usb_descriptors.c`; đã tắt `pico_enable_stdio_usb/uart` trong `CMakeLists.txt`).
- **Cập nhật tài liệu code (2026-12-20):** Đã bổ sung comment Doxygen chi tiết cho từng hàm nội bộ và hàm public trong [src/module/ctaphid/ctaphid.c](./../src/module/ctaphid/ctaphid.c) và [src/module/ui_manager/ui_manager.c](./../src/module/ui_manager/ui_manager.c), gồm mục đích, invariant của state machine, giới hạn buffer, Big-Endian, non-blocking và liên hệ MISRA-C. Thay đổi chưa commit/push; đã qua `gcc -fsyntax-only` nghiêm ngặt và đang chờ người dùng kiểm tra.
- **Bổ sung comment API (2026-12-20):** Các hàm trong [src/module/ctaphid/ctaphid.c](./../src/module/ctaphid/ctaphid.c) và [src/module/ui_manager/ui_manager.c](./../src/module/ui_manager/ui_manager.c) có Doxygen `@param[in]`, `@param[out]`, `@param[in,out]` và `@return` phù hợp với từng chữ ký. [src/bsp/usb_composite.c](./../src/bsp/usb_composite.c) chỉ được dùng làm mẫu định dạng, không thay đổi.
- **Cấu hình Cờ CMake mặc định:**
  - `PICO_BOARD = pico2` (`PICO_PLATFORM = rp2350-arm-s`)
  - `USE_HARDWARE_SE = ON` (Tự động quét I2C `0x60`; nếu chưa cắm `ATECC608B` thì tự động fallback sang `RP2350` HW SHA-256/TRNG + `mbedTLS`)
  - `USE_CUSTOM_ATECC_DRIVER = ON`
  - `USE_CUSTOM_OLED_DRIVER = ON`
- **Bước tiếp theo cần làm ngay (`Next Step`):**
  - Người dùng tự code **Chặng 1.3B**: viết `src/bsp/usb_composite.h` và `src/bsp/usb_composite.c` (Static Ring Buffer 16×64B, Fast In Fast Out `tud_hid_set_report_cb`, Auto-Pump TX Queue, CDC `usb_cdc_printf` an toàn chống tràn `vsnprintf` + `usb_cdc_read_char`), thêm `src/bsp/usb_composite.c` vào `CMakeLists.txt`, rồi test khởi tạo + in log/echo qua cổng USB CDC Serial trong `src/app/main.c`.

---

## 3. Lộ trình & Checklist Tiến độ (Milestones)

### Milestone 0: Thiết lập Ngữ cảnh, Rules, Skills & Kiểm định Kiến trúc (Architecture Audit)
- [x] Khởi tạo workspace `/home/nekonyann/Workspace/rp2350-ctap2-key`.
- [x] Thiết lập `AGENTS.md` và `GEMINI.md` với quy tắc an toàn phần cứng, chuẩn công nghiệp **MISRA-C:2012**, chế độ vừa học vừa làm (`Interactive Embedded Mentor Mode`) & giao thức ghi nhớ tiến độ.
- [x] Cài đặt và chuẩn hóa 10 Skills chuyên sâu vào `.agents/skills/` (`misra-c-compliance`, `ctap2-protocol-spec`, `atecc608-datasheet-spec`, `rp2350a-weact`, `rp2040-pico`, `embedded-driver-design`, `embedded-architecture`, `embedded-isr-design`, `embedded-cstyle`, `embedded-review`).
- [x] **Hoàn thành Giai đoạn A (Red-Team Architecture Audit):**
  - Chuẩn hóa kiến trúc 5 tầng (`src/app`, `src/module`, `src/interface`, `src/driver/bus`, `src/driver/device`, `src/bsp`) tách biệt 100% logic CTAP2/Device Driver khỏi `pico-sdk`.
  - Thiết kế cơ chế **Non-blocking Polling State Machine** cho `ATECC608B` + `CTAPHID_KEEPALIVE (100ms)` đảm bảo `ATCA_GENKEY (115ms)` và `ATCA_SIGN (60ms)` không bao giờ làm rớt USB.
  - Chuẩn hóa hàm đọc nút `BOOTSEL` trên `RP2350` từ SRAM (`ioqspi_hw->io[1].ctrl` `OEOVER=DISABLE` & `sio_hw->gpio_hi_in` bit 27 `SIO_GPIO_HI_IN_QSPI_CSN_BITS`, đối chiếu `RP2350 DS` Table 20 tr. 57 & Table 858 tr. 686–687 + workaround lỗi silicon `RP2350-E9`).
  - Chuẩn hóa **Hybrid Key Architecture** cho `ATECC608B` (Slot 0: Hardware Master Wrapping Key cho Unlimited Non-Resident Keys; Slots 1..14: 14 Hardware ECC P-256 Resident Keys; Slot 15: Attestation Key; Counter 0: Hardware Monotonic Counter chống mòn Flash) và quy tắc xử lý `up: false` (Silent Pre-flight Probing) trên trình duyệt Chrome/Edge.

### Milestone 1 (Phase 1A): Khung Build `Pico 2`, Kiến trúc 5 Tầng & Giao vận `USB Composite (CTAPHID + CDC)` *(Người dùng tự code từ đầu)*
- [x] **Bước 1.1:** Tạo `CMakeLists.txt` (kèm `pico_sdk_import.cmake`) cho `RP2350 (pico2)` với cờ `MISRA-C:2012` và `src/app/main.c` nháy LED `GPIO 25` non-blocking.
- [x] **Bước 1.2:** Xây dựng tầng hợp đồng `src/interface/` (`app_error.h`, `board_bsp_if.h`) và `src/bsp/bsp_rp2350.c/.h` (đọc nút `BOOTSEL` từ SRAM + `GPIO 14` Pull-up theo erratum `RP2350-E9`), tích hợp vào `src/app/main.c`.
- [ ] **Bước 1.3:** Cấu hình `src/interface/usb_transport_if.h`, `src/bsp/tusb_config.h`, `src/bsp/usb_descriptors.c`, `src/bsp/usb_composite.c/.h` (Composite: `HID FIDO2 0xF1D0` 64-byte IN/OUT + `CDC Serial` debug).
- [ ] **Bước 1.4:** Cài đặt `src/module/ui_manager/ui_manager.c/.h` (lọc dội phím 20ms, nháy LED non-blocking) và `src/module/ctaphid/ctaphid.c/.h` (ghép/phân mảnh gói 64 bytes: `INIT`, `PING`, `WINK`, `CBOR`, `CANCEL`, `KEEPALIVE` 100ms).
- [ ] Kiểm thử toàn diện Milestone 1 bằng bộ Mock Test trên PC (`tests/test_milestone1_host.c`) và chạy CLI trên `Pico 2`. *(Bản mẫu tham khảo ban đầu đã được lưu trữ tại `docs/reference_m1/`)*

### Milestone 2 (Phase 1B): Lõi `CBOR`, `CTAP2 State Machine` & Crypto HAL Baseline (`RP2350` HW SHA-256/TRNG + `mbedTLS`)
- [ ] Cài đặt `src/module/ctap2/cbor_codec.c/.h` (Canonical CBOR Encoder/Decoder không đệ quy, sắp xếp khóa theo chuẩn RFC 7049 §3.9).
- [ ] Cài đặt `src/interface/crypto_if.h` và `src/bsp/crypto_hal_impl.c` với nhánh Baseline (`RP2350` Hardware TRNG & SHA-256 kết hợp `mbedTLS` ECC P-256, HMAC-SHA256 Key Wrapping, Flash storage cho Resident Keys & counter khi chưa gắn `ATECC608B`).
- [ ] Cài đặt `src/module/ctap2/ctap2.c/.h`:
  - [ ] `authenticatorGetInfo (0x04)`
  - [ ] `authenticatorMakeCredential (0x01)` (xử lý `excludeList` đúng chuẩn FIDO2 + mã hóa chữ ký `ASN.1 DER`)
  - [ ] `authenticatorGetAssertion (0x02)` (hỗ trợ Silent Probing `up=false` của Chrome/Edge) & `authenticatorGetNextAssertion (0x08)`
  - [ ] `authenticatorReset (0x07)`
- [ ] Tạo script kiểm thử `tools/test_ctap2.py` trên PC để verify đăng ký & đăng nhập Passkey.

### Milestone 3 (Phase 2A): Tự viết Bus Driver `I2C0` & Device Driver `OLED SSD1306`
- [ ] Tự viết `src/interface/bus_i2c_if.h` và `src/driver/bus/i2c_bus_rp2350.c/.h` (hỗ trợ timeout chống treo + 9-clock bus recovery).
- [ ] Tự viết `src/driver/device/ssd1306_reg.h` và `src/driver/device/ssd1306.c/.h` từ thanh ghi Datasheet (dùng Context Struct `ssd1306_t` + `i2c_if_t`, bộ font ASCII 5x7).
- [ ] Hiển thị trực quan trạng thái khóa: `READY`, `REGISTER: <rp.id>`, `LOGIN: <rp.id>`, `PRESS BOOTSEL`, `SUCCESS / TIMEOUT`.

### Milestone 4 (Phase 2B): Tự viết Device Driver `ATECC608B` Non-blocking & Chống mòn Flash
- [ ] Tự viết `src/driver/device/atecc608_reg.h` và `src/driver/device/atecc608.c/.h` từ Datasheet:
  - [ ] Xung đánh thức `Wake Pulse` (SDA thấp ≥ 60µs + chờ 1500µs non-blocking + kiểm tra `0x04, 0x11, 0x33, 0x43`).
  - [ ] Thuật toán `CRC-16 (0x8005, bit-reflected)` cho khung lệnh và phản hồi.
  - [ ] Máy trạng thái thực thi lệnh non-blocking (`Info 0x30`, `Random 0x1B`, `Nonce 0x16`, `SHA/HMAC 0x47`, `GenKey 0x40`, `Sign 0x41`, `Counter 0x24` làm `signCount`).
- [ ] Tích hợp CLI qua cổng USB CDC Serial (`help`, `status`, `se_info`, `se_rng`, `se_counter`, `se_provision`) để demo trực tiếp giao tiếp I2C với thầy giáo.

### Milestone 5: Kiểm thử, Review bằng Skill `embedded-review` & Tài liệu Báo cáo
- [ ] Chạy skill `embedded-review` để rà soát toàn bộ lỗi bộ nhớ, ISR, timeout và bảo mật.
- [ ] Viết `README.md` chi tiết (Sơ đồ nối dây, Kiến trúc 4 tầng, Quy hoạch 16 Slots `ATECC608B`, Hướng dẫn Build & Demo).

---

## 4. Nhật ký Phiên làm việc & Quyết định Kỹ thuật (Session & Decision Log)
- **2026-11-24:** Khởi tạo cấu trúc Rules (`AGENTS.md`, `GEMINI.md`), 9 Skills trong `.agents/skills/` và bộ nhớ tiến độ `docs/PROGRESS.md`. Quyết định áp dụng chiến lược 2 giai đoạn (Working Baseline bằng thư viện trước, Custom I2C Drivers cho OLED + ATECC608B sau) với cơ chế tự động phát hiện phần cứng trên bus `I2C0` (`GPIO 4/5`).
- **2026-11-24 (Datasheet Audit):** Kiểm định chéo 3 file PDF gốc trong `docs/datasheets/` (`RP-008373-DS-4-rp2350-datasheet.pdf`, `ATECC608B-...-DS40002239B.pdf`, `SSD1306.pdf`). Phát hiện và sửa triệt để 4 lỗi thanh ghi/ảo giác RP2350 trong `src/bsp/bsp_rp2350.c` và tài liệu: (1) sửa typo `io_qspi_hw` -> `ioqspi_hw`, (2) loại bỏ các tên thanh ghi không tồn tại (`SIEMP`, `GPIO_N_OE_CLR1`), (3) sửa lỗi ghi nhầm bit `1` của `gpio_hi_oe_clr` (là `GPIO33` chứ không phải `QSPI_CSN` bit `27` theo Table 20 tr. 57), (4) sửa lỗi index nhầm `pads_qspi_hw->io[1]` (`SD0`, vì `GPIO_QSPI_SS` nằm ở `io[5]` theo Table 935 tr. 730 và mặc định đã có `IE=1, OD=0, PUE=1` theo Table 942 tr. 733). Đã lập bảng tra cứu số trang tại `docs/datasheets/README.md`.
- **2026-11-25 (Hands-On Self-Coding Mode):** Người dùng quyết định tự tay code từ con số 0 (bao gồm cả Milestone 1 / Chặng 1). Đã di dời mã nguồn mẫu Milestone 1 (`CMakeLists.txt`, `pico_sdk_import.cmake`, `src/`, `tests/`) vào `docs/reference_m1/`, cập nhật `AGENTS.md` và reset checklist Milestone 1 sang các bước nhỏ 1.1 → 1.4 để người dùng tự triển khai và Agent review từng bước.
