# Kế Hoạch Gói Công Việc `WP-01`: Kiến Trúc Tầng Thấp, USB Composite, Crypto HAL, Bus `I2C0`, Driver `ATECC608B` & Tích Hợp Hệ Thống

| Thuộc tính | Thông số chi tiết |
| :--- | :--- |
| **Mã gói công việc** | `WP-01` (Firmware Lead & System Integration) |
| **Thành viên đảm nhiệm** | Thành viên 1 — Trưởng nhóm Firmware (giữ phần cứng `Pico 2`, `ATECC608B`, `OLED SSD1306`) |
| **Nhánh Git** | `main` (tích hợp) và `feat/tv1-firmware-core` (phát triển) |
| **Phụ thuộc giao diện** | Khóa hợp đồng toàn bộ `src/interface/*.h` (`app_error.h`, `board_bsp_if.h`, `usb_transport_if.h`, `crypto_if.h`, `bus_i2c_if.h`) |
| **Chuẩn & Tài liệu tham chiếu** | `RP2350 Datasheet (RP-008373-DS-4)` §3.1.11, §9.11, §12.2, §12.7, §12.12, §12.13, App. D.5.1; `ATECC608B Summary (DS40002239B)`; `MISRA-C:2012` |

---

## 1. Phạm vi Bàn giao (Deliverables & File Ownership)

| Đường dẫn | Loại file | Trạng thái | Mô tả chức năng kỹ thuật |
| :--- | :--- | :---: | :--- |
| `CMakeLists.txt` | Build Config | Đang phát triển | Quản lý target `pico2`, cờ biên dịch `MISRA-C:2012 -Werror`, công tắc `USE_HARDWARE_SE` / `USE_CUSTOM_*_DRIVER` |
| `src/interface/*.h` | Contract Headers | 5/5 hoàn thành | Chuẩn hóa 5 hợp đồng trừu tượng tách biệt tầng nghiệp vụ khỏi phần cứng `RP2350` |
| `src/bsp/bsp_rp2350.h/.c` | BSP | Đã hoàn thành | Đọc nút `BOOTSEL` từ SRAM (`IO_QSPI` + `SIO_GPIO_HI_IN` bit 27), cấu hình `GPIO 14` pull-up (`RP2350-E9`), LED `GPIO 25`, timer `ms/us` |
| `src/bsp/tusb_config.h` | USB Config | Đã hoàn thành | Cấu hình tĩnh TinyUSB Device (`CFG_TUD_HID = 1U`, `CFG_TUD_CDC = 1U`, không cấp phát động) |
| `src/bsp/usb_descriptors.c` | USB Descriptors | Đã hoàn thành | Descriptor Composite (`IAD 0xEF/0x02/0x01`), Report Descriptor 34B FIDO2 (`0xF1D0`), Serial OTP ID (`UTF-16LE`) |
| `src/bsp/usb_composite.h/.c` | USB BSP Driver | Đã hoàn thành | Hàng đợi vòng tĩnh `16 × 64B`, callback `HID`/`CDC`, cơ chế Fast-Path + Auto-Pump TX Queue, `vsnprintf` giới hạn biên |
| `src/bsp/crypto_hal_impl.h/.c` | Crypto HAL | Hoàn thành Phase 1B | Lớp điều phối mật mã: `RP2350` HW TRNG/SHA-256 + `mbedTLS` + QSPI Flash (Baseline); sẵn sàng mở rộng `ATECC608B` (Phase 2) |
| `src/driver/bus/i2c_bus_rp2350.h/.c` | Bus Driver | Đã hoàn thành | Đóng gói `I2C0` (`GPIO 4/5`, `400 kHz`) dùng timeout cứng, tạo xung `Wake >= 60 us` và cơ chế phục hồi bus `9-clock SCL + STOP` |
| `src/driver/device/atecc608_reg.h` | Register Map | Đã hoàn thành | Địa chỉ `0x60U`, Word Address (`0x00..0x03`), danh sách Opcode và hằng số thời gian thực thi từ datasheet |
| `src/driver/device/atecc608.h/.c` | Device Driver | Đã hoàn thành | Driver `ATECC608B` có `yield_cb` giữ USB sống, `CRC-16 (0x8005)`, Info/Config/Random/Counter/GenKey/Sign |
| `src/app/main.c` | Application | Đã hoàn thành | Superloop điều phối non-blocking: USB HID+CDC, Adapter 2 pha CTAP2, OLED Live UI & Demo CLI (`i2c_scan`, `se_*`) |

---

## 2. Đặc tả Kỹ thuật & Hợp đồng Giao diện (Technical Specification & ICD)

### 2.1. Hợp đồng Bus I2C (`src/interface/bus_i2c_if.h`)
Định nghĩa giao diện trừu tượng cho `WP-04` (`ssd1306`) và `atecc608`:
```c
#ifndef BUS_I2C_IF_H
#define BUS_I2C_IF_H

#include "app_error.h"

#ifdef __cplusplus
extern "C" {
#endif

#define BUS_I2C_DEFAULT_TIMEOUT_US  (10000U)

typedef struct {
    app_err_t (*init)(void);
    app_err_t (*write_timeout)(uint8_t addr_7bit, const uint8_t *data, size_t len,
                               bool nostop, uint32_t timeout_us);
    app_err_t (*read_timeout)(uint8_t addr_7bit, uint8_t *out_data, size_t len,
                              bool nostop, uint32_t timeout_us);
    app_err_t (*wake_pulse)(uint32_t low_duration_us);
    app_err_t (*recover_bus)(void);
} bus_i2c_if_t;

#ifdef __cplusplus
}
#endif

#endif /* BUS_I2C_IF_H */
```

### 2.2. Hợp đồng Mật mã & Lưu trữ Khóa (`src/interface/crypto_if.h`)
Định nghĩa giao diện trừu tượng cho `WP-03` (`ctap2`):
```c
#ifndef CRYPTO_IF_H
#define CRYPTO_IF_H

#include "app_error.h"

#ifdef __cplusplus
extern "C" {
#endif

#define CRYPTO_SHA256_DIGEST_SIZE   (32U)
#define CRYPTO_P256_PUBKEY_SIZE     (64U)   /* X (32B) || Y (32B) */
#define CRYPTO_P256_RAW_SIG_SIZE    (64U)   /* R (32B) || S (32B) */
#define CRYPTO_CRED_ID_MAX_SIZE     (64U)
#define CRYPTO_RP_ID_MAX_LEN        (64U)
#define CRYPTO_USER_ID_MAX_LEN      (64U)
#define CRYPTO_USER_NAME_MAX_LEN    (64U)

typedef struct {
    uint8_t  cred_id[CRYPTO_CRED_ID_MAX_SIZE];
    uint8_t  cred_id_len;
    uint8_t  rp_id_hash[CRYPTO_SHA256_DIGEST_SIZE];
    uint8_t  user_id[CRYPTO_USER_ID_MAX_LEN];
    uint8_t  user_id_len;
    char     user_name[CRYPTO_USER_NAME_MAX_LEN];
    uint8_t  pubkey_xy[CRYPTO_P256_PUBKEY_SIZE];
    uint8_t  slot_or_wrap_idx;
    bool     is_resident;
} crypto_credential_record_t;

typedef struct {
    app_err_t (*init)(void);
    bool      (*is_hardware_se_active)(void);
    app_err_t (*sha256)(const uint8_t *data, size_t len, uint8_t out_digest[CRYPTO_SHA256_DIGEST_SIZE]);
    app_err_t (*hmac_sha256)(const uint8_t *key, size_t key_len, const uint8_t *data, size_t data_len,
                             uint8_t out_mac[CRYPTO_SHA256_DIGEST_SIZE]);
    app_err_t (*random_bytes)(uint8_t *out_buf, size_t len);
    app_err_t (*next_sign_count)(uint32_t *out_count);
    app_err_t (*generate_credential)(const uint8_t rp_id_hash[CRYPTO_SHA256_DIGEST_SIZE],
                                     const uint8_t *user_id, uint8_t user_id_len,
                                     const char *user_name, bool resident_key,
                                     crypto_credential_record_t *out_record);
    app_err_t (*find_credential)(const uint8_t rp_id_hash[CRYPTO_SHA256_DIGEST_SIZE],
                                 const uint8_t *cred_id, uint8_t cred_id_len,
                                 uint16_t start_index, uint16_t *out_next_index,
                                 crypto_credential_record_t *out_record);
    app_err_t (*sign_with_credential)(const crypto_credential_record_t *record,
                                      const uint8_t digest[CRYPTO_SHA256_DIGEST_SIZE],
                                      uint8_t out_raw_sig[CRYPTO_P256_RAW_SIG_SIZE]);
    app_err_t (*reset_all_credentials)(void);
} crypto_if_t;

#ifdef __cplusplus
}
#endif

#endif /* CRYPTO_IF_H */
```

### 2.3. Ràng buộc Phần cứng & Thời gian thực (`RP2350` & `ATECC608B`)
1. **Giao diện `USB Composite`:** Không sử dụng `sleep_ms()` dài hoặc vòng lặp chặn trong `main.c` hay callback TinyUSB; hàm `usb_composite_task()` được gọi liên tục trong superloop để duy trì phản hồi EP0 và `CTAPHID_KEEPALIVE (100 ms)`.
2. **Bus `I2C0` (`GPIO 4 = SDA`, `GPIO 5 = SCL`, `400 kHz`):** Mọi giao dịch đọc/ghi sử dụng API có timeout (`i2c_write_timeout_us` / `i2c_read_timeout_us`). Hỗ trợ `recover_bus()` phát 9 xung clock trên `SCL` ở `100 kHz` + điều kiện `STOP` khi `SDA` bị kẹt mức thấp.
3. **Driver `ATECC608B` (`0x60`):**
   - **Chuỗi Wake:** Kéo `SDA` thấp `t_WLO >= 60 µs` (chọn `80 µs`), chờ `t_WHI >= 1500 µs` không chặn (`RP2350` timer), đọc kiểm tra chuỗi phản hồi `0x04, 0x11, 0x33, 0x43` (`DS40002239B` §2.3 Table 2-2 tr. 8).
   - **Đóng gói & Toàn vẹn dữ liệu:** `[WordAddr=0x03][Count][Opcode][Param1][Param2 LE][Data][CRC16 LE]` với đa thức `0x8005` (bit-reflected); `WordAddr 0x03` nằm ngoài phạm vi tính `Count` và `CRC-16`.
   - **Máy trạng thái Non-blocking:** `ATCA_STATE_WAKE -> WAIT_WHI -> SEND_CMD -> WAIT_EXEC -> READ_RESP`. Trong pha `WAIT_EXEC` (lên tới `115 ms` với `ATCA_GENKEY`, `60 ms` với `ATCA_SIGN`), gọi hàm `atca_yield_fn` để bơm `tud_task()` và phát `CTAPHID_KEEPALIVE (0x01)`.
   - **Quy hoạch 16 Slots & Chống mòn Flash:** `Slot 0` chứa Master Key cho Key Wrapping (`rk = false`); `Slots 1..14` chứa Resident Keys `ECC P-256` (`rk = true`); `Slot 15` chứa Attestation Key; `Counter 0` cung cấp `signCount` 32-bit (chuyển Little-Endian sang Big-Endian).
   - **Bảo vệ OTP:** Tuyệt đối không gọi tự động lệnh `ATCA_LOCK (0x17)` khi khởi động; chỉ cho phép kích hoạt qua lệnh xác nhận thủ công trên Serial CLI.

---

## 3. Phân rã Công việc & Tiến độ (Work Breakdown Structure - WBS)

| Giai đoạn | Hạng mục kỹ thuật | Trạng thái | Phụ thuộc / Đồng bộ |
| :--- | :--- | :---: | :--- |
| **Phase 1A** | Thiết lập `CMakeLists.txt`, BSP `BOOTSEL` SRAM (`RP2350`), `tusb_config.h`, `usb_descriptors.c` | `[x]` | Hoàn thành nền tảng `STEP_1_3A` |
| **Phase 1A** | Hoàn thiện `usb_composite.h/.c` (Ring Buffer, HID/CDC non-blocking; phần ghép `main.c` dời sang Mốc 1) | `[x]` | Cần để tích hợp `WP-02` |
| **Phase 1A** | Chốt và đẩy `src/interface/crypto_if.h` + `src/interface/bus_i2c_if.h` lên nhánh `main` | `[x]` | Mở khóa song song cho `WP-03`, `WP-04` |
| **Mốc 1** | Ghép `WP-01` + `WP-02` (`ctaphid`, `ui_manager`): kiểm thử `INIT`, `PING`, `WINK`, `KEEPALIVE` trên `Pico 2` | `[x]` | Đã ghép `ctaphid` (`7/7 PASS`) & `ui_manager` (`8/8 PASS`) vào `main.c` |
| **Phase 1B** | Cài đặt `src/bsp/mbedtls_config.h` & `src/bsp/crypto_hal_impl.h/.c` (nhánh Baseline: HW TRNG/SHA-256 + `mbedTLS` + 2 sector Flash) | `[x]` | Đã hoàn thành 100%, 0 warnings under `-Werror` |
| **Mốc 2** | Ghép `WP-01` + `WP-02` + `WP-03` (`cbor_codec`, `ctap2`): chạy thử Passkey trên `webauthn.io` | `[x]` | Đã ghép `ctap2` (`9/9 PASS`) + Adapter 2 pha trong `main.c`; build `.uf2` sẵn sàng nạp test mạch thật |
| **Phase 2A** | Cài đặt `src/driver/bus/i2c_bus_rp2350.h/.c` và tích hợp `WP-04` (`OLED SSD1306`) vào `main.c` | `[x]` | Đã hoàn thành 0 warnings under `-Werror`; sẵn sàng test phần cứng OLED |
| **Phase 2B** | Cài đặt `src/driver/device/atecc608_reg.h` & `atecc608.h/.c`; nối Auto-Fallback vào `crypto_hal_impl.c` + CLI | `[x]` | Đã verify CRC-16 `{0x04,0x11}->{0x33,0x43}` và build `.uf2` 190 KB sạch 100% |
| **Phase 3A (`WP-01B`)** | Mở rộng `crypto_if.h` (`ecdh_keygen`, `ecdh_shared_secret`, `aes256_cbc_crypt`, `pin_get/set_state`), bật `MBEDTLS_ECDH_C` + `MBEDTLS_AES_C` | `[x]` | Khóa hợp đồng trên `main` cho `WP-03B` (`feat/tv3-tuyen-clientpin`) làm song song |
| **Phase 3B (`WP-01B`)** | Triển khai ECDH P-256, AES-256-CBC và lưu `pin_set` / `pin_retries` / `pin_hash[16]` trong `crypto_hal_impl.c`; cập nhật `main.c` Adapter cho `ClientPIN (0x06)` & `PIN_REQUIRED` + CLI `crypto_test` | `[x]` | Hoàn thành 100%, 0 warnings under `-Werror` (`docs/notes/03_WP01B_CLIENTPIN_CRYPTO_HAL.md`); sẵn sàng ghép `WP-03B` |

---

## 4. Tiêu chuẩn Nghiệm thu & Quy trình Ghép nhánh (Acceptance Criteria & Integration)

1. **Biên dịch chuẩn `MISRA-C:2012`:** Toàn bộ file trong `src/` phải biên dịch qua `arm-none-eabi-gcc` với bộ cờ `-Wall -Wextra -Werror -Wconversion -Wsign-conversion -Wshadow -Wstrict-prototypes -Wmissing-prototypes -Wundef -Wvla -Wformat=2 -Wcast-align -Wpointer-arith` đạt **0 warnings / 0 errors**:
   ```bash
   cmake -B build -G Ninja && cmake --build build
   ```
2. **Kiểm soát kiến trúc 5 tầng khi duyệt Pull Request từ `WP-02`, `WP-03`, `WP-04`:**
   - Xác nhận không có `#include` từ `pico/` hoặc `tusb.h` trong `src/module/` và `src/driver/device/`.
   - Xác nhận không sử dụng cấp phát động (`malloc`/`free`), không VLA, không đệ quy.
   - Yêu cầu báo cáo kết quả chạy Host Unit Test (`test_*_host`) trước khi merge vào `main`.
