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
- **Giai đoạn hiện tại:** `ĐÃ HOÀN THÀNH & HỢP NHẤT Giai đoạn 3 (ClientPIN 0x06 / UV & Passkey rk=true): cả WP-01B (TV1) và WP-03B (TV3) đã merge sạch lên main (0 warnings / 0 errors -Werror); sẵn sàng nạp Pico 2 test thực tế trên webauthn.io (UV=required)`
- **Trạng thái Build & Kiểm thử:** `BUILD_AND_HOST_VERIFIED` (`build/rp2350_ctap2_key.elf` `.text=108.376B / .bss=36.912B`, `.uf2=213 KB`, Stack `16 KB`; Host Unit Tests: `ui_manager 8/8`, `ctaphid 7/7`, `cbor_ctap2 13/13`, `atecc608_crc16 {0x04,0x11}->{0x33,0x43}`; Phần cứng thật Phase 1+2 đã verify: `lsusb 2e8a:4025`, `i2c_scan 0x3C & 0x60`, `se_info Rev 00 00 60 02 / Serial 01 23 5A 13 AE BA 24 9A EE`, `webauthn.io` & `discord.com` PASS; 0 warnings / 0 errors `-Werror`).
- **Cấu hình Cờ CMake mặc định:**
  - `PICO_BOARD = pico2` (`PICO_PLATFORM = rp2350-arm-s`)
  - `USE_HARDWARE_SE = ON` (Tự động quét I2C `0x60`; nếu chưa cắm `ATECC608B` hoặc chip chưa Lock OTP thì tự động fallback sang `RP2350` HW SHA-256/TRNG + `mbedTLS`)
  - `USE_CUSTOM_ATECC_DRIVER = ON`
  - `USE_CUSTOM_OLED_DRIVER = ON`
- **Bước tiếp theo cần làm ngay (`Next Step`):**
  - Nạp `build/rp2350_ctap2_key.uf2` lên `Pico 2`, chạy `status` & `crypto_test` qua CDC Serial (`/dev/ttyACM0`, kỳ vọng `ALL 4/4 PASS`).
  - Test end-to-end Passkey (`rk=true`, `UV=required`, đặt/nhập PIN) trên `https://webauthn.io` để hoàn tất nghiệm thu trước bảo vệ 23/12.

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
- [x] **Bước 1.3:** Cấu hình `src/interface/usb_transport_if.h`, `src/bsp/tusb_config.h`, `src/bsp/usb_descriptors.c`, `src/bsp/usb_composite.c/.h` (Composite: `HID FIDO2 0xF1D0` 64-byte IN/OUT + `CDC Serial` debug). *(Chưa gọi từ `main.c`, ghép ở chặng tích hợp)*
- [x] **Bước 1.4:** Cài đặt `src/module/ui_manager/ui_manager.c/.h` *(WP-02 Kỳ, `8/8 PASS`)* và `src/module/ctaphid/ctaphid.c/.h` *(WP-02 Kỳ, `7/7 PASS`)* (ghép/phân mảnh gói 64 bytes: `INIT`, `PING`, `WINK`, `CBOR`, `CANCEL`, `KEEPALIVE` 100ms).
- [x] Kiểm thử toàn diện Milestone 1 bằng bộ Host Unit Test (`tests/test_ui_manager_host.c`, `tests/test_ctaphid_host.c`) và ghép nối hoàn chỉnh trong `src/app/main.c`.

### Milestone 2 (Phase 1B): Lõi `CBOR`, `CTAP2 State Machine` & Crypto HAL Baseline (`RP2350` HW SHA-256/TRNG + `mbedTLS`)
- [x] Cài đặt `src/module/ctap2/cbor_codec.c/.h` *(đã merge từ WP-03 Tuyên, kèm `tests/test_cbor_ctap2_host.c`)* (Canonical CBOR Encoder/Decoder không đệ quy, sắp xếp khóa theo chuẩn RFC 7049 §3.9).
- [x] Cài đặt `src/interface/crypto_if.h`, `src/bsp/mbedtls_config.h`, `src/bsp/crypto_hal_impl.h/.c` với nhánh Baseline (`RP2350` HW TRNG & SHA-256 + `mbedTLS` ECC P-256 + HMAC-SHA256 Key Wrapping + 2 sector Flash cho 14 Resident Keys & `sign_count`).
- [x] Cài đặt `src/module/ctap2/ctap2.c/.h` *(WP-03 Tuyên, `9/9 PASS`)*:
  - [x] `authenticatorGetInfo (0x04)`
  - [x] `authenticatorMakeCredential (0x01)` (xử lý `excludeList` đúng chuẩn FIDO2 + mã hóa chữ ký `ASN.1 DER`)
  - [x] `authenticatorGetAssertion (0x02)` (hỗ trợ Silent Probing `up=false` của Chrome/Edge) & `authenticatorGetNextAssertion (0x08)`
  - [x] `authenticatorReset (0x07)`
- [x] Nạp `.uf2` lên `Pico 2` kiểm thử trực tiếp trên `https://webauthn.io` và `https://discord.com` thành công.

### Milestone 3 (Phase 2A): Tự viết Bus Driver `I2C0` & Device Driver `OLED SSD1306`
- [x] Tự viết `src/interface/bus_i2c_if.h` và `src/driver/bus/i2c_bus_rp2350.c/.h` (timeout `i2c_*_timeout_us`, `wake_pulse >= 60 us`, phục hồi bus `9-clock SCL + STOP`).
- [x] Tích hợp `src/driver/device/ssd1306_reg.h` và `src/driver/device/ssd1306.c/.h` *(WP-04 Quân, 0 warnings dưới `-Werror`)*.
- [x] Hiển thị trực quan trạng thái khóa lên OLED trong `main.c` (`READY`, `REGISTER: <rp.id>`, `LOGIN: <rp.id>`, `SUCCESS / TIMEOUT`, tự động về `READY` sau 2s).

### Milestone 4 (Phase 2B): Tự viết Device Driver `ATECC608B` Non-blocking & Chống mòn Flash
- [x] Tự viết `src/driver/device/atecc608_reg.h` và `src/driver/device/atecc608.c/.h` từ Datasheet:
  - [x] Xung đánh thức `Wake Pulse` (SDA thấp 80µs + chờ 1500µs có `yield_cb` + kiểm tra `0x04, 0x11, 0x33, 0x43`).
  - [x] Thuật toán `CRC-16 (0x8005, bit-reflected)` cho khung lệnh và phản hồi (đã verify vector `{0x04, 0x11} -> {0x33, 0x43}`).
  - [x] Thực thi lệnh non-blocking (`Info 0x30`, `Read Config`, `Random 0x1B`, `Nonce 0x16`, `GenKey 0x40`, `Sign 0x41`, `Counter 0x24` làm `signCount`) + Auto-Fallback an toàn nếu chip chưa Lock OTP.
- [x] Tích hợp CLI qua cổng USB CDC Serial (`help`, `status`, `i2c_scan`, `se_info`, `se_rng`, `se_counter`, `oled_test`) để demo trực tiếp giao tiếp I2C với thầy giáo.

### Milestone 5: Kiểm thử, Review bằng Skill `embedded-review` & Tài liệu Báo cáo
- [ ] Chạy skill `embedded-review` để rà soát toàn bộ lỗi bộ nhớ, ISR, timeout và bảo mật.
- [ ] Viết `README.md` chi tiết (Sơ đồ nối dây, Kiến trúc 4 tầng, Quy hoạch 16 Slots `ATECC608B`, Hướng dẫn Build & Demo).

---

## 4. Nhật ký Phiên làm việc & Quyết định Kỹ thuật (Session & Decision Log)
- **2026-11-24:** Khởi tạo cấu trúc Rules (`AGENTS.md`, `GEMINI.md`), 9 Skills trong `.agents/skills/` và bộ nhớ tiến độ `docs/PROGRESS.md`. Quyết định áp dụng chiến lược 2 giai đoạn (Working Baseline bằng thư viện trước, Custom I2C Drivers cho OLED + ATECC608B sau) với cơ chế tự động phát hiện phần cứng trên bus `I2C0` (`GPIO 4/5`).
- **2026-11-24 (Datasheet Audit):** Kiểm định chéo 3 file PDF gốc trong `docs/datasheets/` (`RP-008373-DS-4-rp2350-datasheet.pdf`, `ATECC608B-...-DS40002239B.pdf`, `SSD1306.pdf`). Phát hiện và sửa triệt để 4 lỗi thanh ghi/ảo giác RP2350 trong `src/bsp/bsp_rp2350.c` và tài liệu: (1) sửa typo `io_qspi_hw` -> `ioqspi_hw`, (2) loại bỏ các tên thanh ghi không tồn tại (`SIEMP`, `GPIO_N_OE_CLR1`), (3) sửa lỗi ghi nhầm bit `1` của `gpio_hi_oe_clr` (là `GPIO33` chứ không phải `QSPI_CSN` bit `27` theo Table 20 tr. 57), (4) sửa lỗi index nhầm `pads_qspi_hw->io[1]` (`SD0`, vì `GPIO_QSPI_SS` nằm ở `io[5]` theo Table 935 tr. 730 và mặc định đã có `IE=1, OD=0, PUE=1` theo Table 942 tr. 733). Đã lập bảng tra cứu số trang tại `docs/datasheets/README.md`.
- **2026-11-25 (Hands-On Self-Coding Mode):** Người dùng quyết định tự tay code từ con số 0 (bao gồm cả Milestone 1 / Chặng 1). Đã di dời mã nguồn mẫu Milestone 1 (`CMakeLists.txt`, `pico_sdk_import.cmake`, `src/`, `tests/`) vào `docs/reference_m1/`, cập nhật `AGENTS.md` và reset checklist Milestone 1 sang các bước nhỏ 1.1 → 1.4 để người dùng tự triển khai và Agent review từng bước.
- **2026-12-15 (Full Integration & Real Hardware Verification):** Tích hợp đủ 5 tầng (tự code `crypto_hal_impl`, `i2c_bus_rp2350`, `atecc608`, `main.c` + hợp nhất module TV2/TV3/TV4); hoàn thiện 100% Doxygen TV1; sửa 3 lỗi thực nghiệm trên mạch thật: (1) `SSD1306` Write-Only NOP `{0x80, 0xE3}` + reset TX FIFO `DW_apb_i2c` khi `PICO_ERROR_TIMEOUT` trong `i2c_bus_rp2350.c`, (2) sửa `ctaphid_handle_init()` giữ nguyên `request_cid` (`0xFFFFFFFF`) trên header gói phản hồi `CTAPHID_INIT` theo CTAP §11.2.9.1.3, (3) đặt `GetInfo.rk = false` trong `ctap2.c` khi chưa có `ClientPIN/UV` để Edge/Chrome tự động chạy Non-Resident Key Wrapping. Đã verify thành công trên mạch thật (`0x3C` OLED + `0x60` ATECC608B `Rev 00 00 60 02` / `Serial 01 23 5A 13 AE BA 24 9A EE`), `webauthn.io` và `discord.com`.
- **2026-12-17 (ClientPIN Phase 3 Contract Lock):** Mở rộng `src/interface/crypto_if.h` (5 hằng số + 5 con trỏ hàm `ecdh_keygen`, `ecdh_shared_secret`, `aes256_cbc_crypt`, `pin_get_state`, `pin_set_state`), bật `MBEDTLS_ECDH_C` + `MBEDTLS_AES_C` + `MBEDTLS_CIPHER_MODE_CBC` trong `src/bsp/mbedtls_config.h`, bổ sung khung stub chuẩn MISRA-C trong `crypto_hal_impl.c` & `test_cbor_ctap2_host.c`, và cập nhật đặc tả `WP-03B` trong `docs/team/03_PLAN_TV3_TUYEN_CBOR_CTAP2.md` để TV3 làm song song trên nhánh riêng.
- **2026-12-18 (WP-01B ClientPIN Crypto HAL & Adapter Complete):** Hoàn thiện 5 hàm `ClientPIN` trong `src/bsp/crypto_hal_impl.c` (`ecdh_keygen`, `ecdh_shared_secret` có `mbedtls_ecp_check_pubkey()` chống Invalid-Curve, `aes256_cbc_crypt` IV=0x00*16, `pin_get_state`, `pin_set_state` với Flash Store `version=2U` 4636B + rollback 18B), cập nhật `crypto_hal_reset_all_credentials()` xóa PIN, bổ sung `app_cbor_map_has_uint_key()` trong `src/app/main.c` để `MakeCredential` thiếu `pinAuth` trả `0x36 PIN_REQUIRED` ngay không chờ `BOOTSEL`, và thêm lệnh CLI `crypto_test` (tổng hợp tại `docs/notes/03_WP01B_CLIENTPIN_CRYPTO_HAL.md`).
- **2026-12-20 (Merge WP-01B + WP-03B ClientPIN Integration):** Kiểm duyệt & merge nhánh `origin/feat/tv3-tuyen-clientpin` (`18549b4`) vào `main` (0 conflict mã nguồn; xác nhận 2 điểm Tuyên ghi chú đều đúng chuẩn FIDO CTAP 2.0 gốc: `getPINToken 0x05` không đòi `pinAuth` và `GetAssertion 0x02` thiếu `pinAuth` trả `UP=1, UV=0`; `main.c` của TV1 đã xử lý sẵn kiểm tra `PIN_REQUIRED` trước `BOOTSEL`). Build ARM sạch (`0 warnings / 0 errors -Werror`, `.text=108.376B`, `.bss=36.912B`, `.uf2=213 KB`), toàn bộ Host Unit Tests PASS (`ui_manager 8/8`, `ctaphid 7/7`, `cbor_ctap2 13/13`).
