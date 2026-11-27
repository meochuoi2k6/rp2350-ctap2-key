# Kế Hoạch Gói Công Việc `WP-04`: Device Driver `OLED SSD1306`, Công Cụ Kiểm Thử Host QA & Tài Liệu Hệ Thống

| Thuộc tính | Thông số chi tiết |
| :--- | :--- |
| **Mã gói công việc** | `WP-04` (I2C Display Device Driver, Automated Host Verification & System Documentation) |
| **Thành viên đảm nhiệm** | Thành viên 4 — **Quân** |
| **Nhánh Git** | `feat/tv4-quan-oled-qa` (tạo từ `main`) |
| **Phụ thuộc giao diện** | `src/interface/app_error.h`, `src/interface/bus_i2c_if.h` (do `WP-01` khóa và cung cấp trên `main`) |
| **Chuẩn & Tài liệu tham chiếu** | `Solomon Systech SSD1306 Rev 1.1` (§8.1.5 tr. 19–20, §8.7 tr. 25, §9 tr. 28–32, App Note PDF tr. 62, 64); `MISRA-C:2012` |

---

## 1. Phạm vi Bàn giao (Deliverables & File Ownership)

| Đường dẫn | Loại file | Mô tả chức năng kỹ thuật |
| :--- | :--- | :--- |
| `src/driver/device/ssd1306_reg.h` | Register Header | Định nghĩa địa chỉ I2C `0x3CU`, Control Byte `0x00U/0x40U`, bảng lệnh điều khiển `SSD1306` |
| `src/driver/device/ssd1306.h` | Driver Header | Khai báo `ssd1306_t`, các hàm vẽ pixel/font/screen và trạng thái giao diện FIDO2 |
| `src/driver/device/ssd1306.c` | Driver Source | Chuỗi khởi tạo `SSD1306`, framebuffer tĩnh `1024 B`, font ASCII `5×7` (`475 B`), phân đoạn ghi GDDRAM qua `bus_i2c_if_t` |
| `tests/test_ssd1306_host.c` | Host Unit Test | Mock `bus_i2c_if_t` + bộ giả lập GDDRAM in khung `128×64` ra terminal PC để kiểm tra tọa độ và font |
| `tools/test_ctap2.py` | Host QA Tool | Script Python trên PC gửi và kiểm tra từng byte gói `CTAPHID` / `CTAP2` qua USB HID (`hidapi`/`fido2`) |
| `README.md` / Báo cáo | System Docs | Sơ đồ nối dây phần cứng, sơ đồ khối Kiến trúc 5 Tầng, bảng quy hoạch Slot & tài liệu tổng hợp đồ án |

> **Ràng buộc kiến trúc driver:** File `ssd1306.c` thuộc tầng Device Driver nên **chỉ được giao tiếp với bus thông qua con trỏ `const bus_i2c_if_t *bus`** trong `ssd1306_t`. Tuyệt đối không `#include "hardware/i2c.h"` hay dùng biến toàn cục chia sẻ trạng thái driver.

---

## 2. Đặc tả Kỹ thuật & Hợp đồng Giao diện (Technical Specification & ICD)

### 2.1. Bản đồ Thanh ghi & Tập lệnh `SSD1306` (`src/driver/device/ssd1306_reg.h`)
Đối chiếu trực tiếp tài liệu [SSD1306.pdf](../datasheets/SSD1306.pdf):
- **Địa chỉ I2C 7-bit (`§8.1.5.1` tr. 19):** `SSD1306_I2C_ADDR = 0x3CU`.
- **Control Byte (`§8.1.5.2 Fig. 8-7` tr. 20):**
  - `SSD1306_CTRL_CMD_STREAM  = 0x00U` (`Co = 0, D/C# = 0`: luồng byte lệnh cấu hình).
  - `SSD1306_CTRL_DATA_STREAM = 0x40U` (`Co = 0, D/C# = 1`: luồng byte dữ liệu ghi vào `GDDRAM`).
- **Thông số hình học & GDDRAM (`§8.7` tr. 25):**
  - `SSD1306_WIDTH = 128U`, `SSD1306_HEIGHT = 64U`, `SSD1306_NUM_PAGES = 8U`, `SSD1306_FB_SIZE = 1024U`.
- **Chuỗi lệnh khởi tạo chuẩn (`§9` tr. 28–32 & App Note PDF tr. 62, 64):**
  ```text
  0xAE (Display OFF)       -> 0xD5, 0x80 (Clock Div)      -> 0xA8, 0x3F (MUX 64)
  0xD3, 0x00 (Offset 0)    -> 0x40 (Start Line 0)        -> 0x8D, 0x14 (Enable Charge Pump)
  0x20, 0x00 (Horiz. Mode) -> 0xA1 (Seg Remap)           -> 0xC8 (COM Scan Dec)
  0xDA, 0x12 (COM Pins)    -> 0x81, 0xCF (Contrast)      -> 0xD9, 0xF1 (Pre-charge)
  0xDB, 0x40 (VCOMH)       -> 0xA4 (Resume RAM)          -> 0xA6 (Normal) -> 0xAF (Display ON)
  ```

### 2.2. Thiết kế Device Driver `SSD1306` (`src/driver/device/ssd1306.h/.c`)
- **Context Struct `ssd1306_t`:**
  ```c
  typedef struct {
      const bus_i2c_if_t *bus;
      uint8_t             i2c_addr;
      uint8_t             framebuffer[SSD1306_FB_SIZE];
      bool                initialized;
  } ssd1306_t;
  ```
- **API công khai chuẩn hóa (`MISRA-C:2012`):**
  - `app_err_t ssd1306_init(ssd1306_t *dev, const bus_i2c_if_t *bus, uint8_t i2c_addr);`
  - `void ssd1306_clear(ssd1306_t *dev);`
  - `void ssd1306_draw_pixel(ssd1306_t *dev, uint8_t x, uint8_t y, bool on);`
  - `void ssd1306_draw_char(ssd1306_t *dev, uint8_t x, uint8_t y, char ch);`
  - `void ssd1306_draw_string(ssd1306_t *dev, uint8_t x, uint8_t y, const char *str);`
  - `app_err_t ssd1306_flush(ssd1306_t *dev);`
- **Ánh xạ tọa độ `(x, y)` vào `GDDRAM`:** Mỗi byte quản lý 1 cột dọc 8 bit trong Page tương ứng (`byte_idx = ((uint16_t)(y / 8U) * 128U) + x`, `bit_mask = (uint8_t)(1U << (y & 7U))`).
- **Truyền dữ liệu I2C tiết kiệm Stack trong `ssd1306_flush()`:** Thiết lập cửa sổ ghi toàn màn hình (`0x21, 0, 127` và `0x22, 0, 7`), sau đó truyền `framebuffer` theo 32 khối nhỏ kích thước `32 bytes/lần` thông qua buffer cục bộ `uint8_t tx_chunk[33]` (`tx_chunk[0] = SSD1306_CTRL_DATA_STREAM`).
- **5 giao diện trạng thái cho khóa FIDO2 (`ssd1306_show_status_*`):**
  1. `READY`: Trạng thái sẵn sàng (`HW SE Active` / `SW Baseline`).
  2. `REGISTER`: Hiển thị `rp.id` đang đăng ký + nhắc nhấn `BOOTSEL`.
  3. `LOGIN`: Hiển thị `rp.id` đang xác thực + nhắc nhấn `BOOTSEL`.
  4. `RESULT`: Hiển thị `SUCCESS` / `TIMEOUT` / `CANCELED`.
  5. `INFO`: Hiển thị `signCount` hiện tại.

### 2.3. Công cụ Kiểm thử Tự động trên PC (`tools/test_ctap2.py`) & Tài liệu Hệ thống
- **`tools/test_ctap2.py`:** Chạy trên máy host (không chạy trên `RP2350`), sử dụng `hidapi` / `fido2` kết nối tới thiết bị `VID=0x2E8A, PID=0x4025` (`Usage Page 0xF1D0`) để thực thi kiểm thử hồi quy: `CTAPHID_INIT`, `PING (200B)`, `WINK`, `GetInfo`, `MakeCredential`, `GetAssertion` (bao gồm `up=false`), `CANCEL`, và đo độ trễ phản hồi.
- **Tài liệu báo cáo:** Sơ đồ đấu nối `RP2350` (`GPIO 4/5` $\leftrightarrow$ `SSD1306` + `ATECC608B`, nút `GPIO 14`), sơ đồ Kiến trúc 5 Tầng, và tổng hợp kết quả đo đạc.

---

## 3. Phân rã Công việc & Tiến độ (Work Breakdown Structure - WBS)

| STT | Hạng mục công việc | Đầu ra | Trạng thái |
| :-: | :--- | :--- | :---: |
| 1 | Khởi tạo nhánh `feat/tv4-quan-oled-qa`, hoàn thành bảng thanh ghi `ssd1306_reg.h` theo `SSD1306.pdf` | `src/driver/device/ssd1306_reg.h` | `[ ]` |
| 2 | Cài đặt `ssd1306.h/.c` (Init, Framebuffer `1024 B`, Font `5×7`, `flush` phân đoạn `32 B`, 5 màn hình FIDO2) | `src/driver/device/ssd1306.*` | `[ ]` |
| 3 | Cài đặt `tests/test_ssd1306_host.c` giả lập `GDDRAM` & in ASCII `128×64`, pass cờ `MISRA-C:2012 -Werror`, tạo PR vào `main` | PR đạt chuẩn tích hợp Mốc 3 | `[ ]` |
| 4 | Xây dựng `tools/test_ctap2.py` kiểm thử USB HID/CTAP2 khi tích hợp Mốc 1–2 và hoàn thiện sơ đồ/báo cáo | `tools/test_ctap2.py` + `README.md` | `[ ]` |

---

## 4. Tiêu chuẩn Nghiệm thu & Kiểm thử (Acceptance Criteria & Verification)

### 4.1. Danh sách kịch bản kiểm thử bắt buộc trong `tests/test_ssd1306_host.c`
1. **TC-01 (Init Sequence Verification):** Ghi lại mảng các gói I2C nhận bởi Mock `bus_i2c_if_t`; xác nhận bắt đầu bằng `0x00U`, chứa đủ cặp lệnh bật Charge Pump (`0x8DU, 0x14U`), chế độ Horizontal (`0x20U, 0x00U`) và kết thúc bằng `0xAFU` (`DISPLAY_ON`).
2. **TC-02 (Pixel & Page Boundary):** Vẽ các điểm biên `(0, 0)`, `(127, 0)`, `(0, 63)`, `(127, 63)` và pixel ngoài biên `(128, 64)` (phải bị từ chối an toàn không tràn mảng); kiểm tra đúng bit trong `GDDRAM` ảo (`Page 0` và `Page 7`).
3. **TC-03 (GDDRAM Flush & ASCII Render):** Vẽ chuỗi `"FIDO2 KEY READY"` và `"webauthn.io"`, gọi `ssd1306_flush()`, kiểm tra Mock nhận đủ `1024 bytes` pixel qua control byte `0x40U` và kết xuất khung `128×64` ASCII ra terminal đọc rõ chữ, không bị lật/cắt chữ.
4. **TC-04 (Null Pointer Guard):** Truyền `NULL` cho `dev`, `bus` hoặc `str` phải trả `APP_ERR_INVALID_PARAM` hoặc thoát an toàn không crash.

### 4.2. Lệnh biên dịch & chạy kiểm thử bắt buộc trước khi gửi Pull Request
```bash
gcc -std=c11 -Isrc/interface -Isrc/driver/device \
    -Wall -Wextra -Werror -Wconversion -Wsign-conversion -Wshadow \
    -Wstrict-prototypes -Wmissing-prototypes -Wundef -Wvla -Wcast-align \
    src/driver/device/ssd1306.c \
    tests/test_ssd1306_host.c \
    -o test_ssd1306_host && ./test_ssd1306_host
```
**Điều kiện đạt:** Lệnh biên dịch trả về **0 warnings / 0 errors**, toàn bộ `4/4` kịch bản trong `./test_ssd1306_host` đạt `PASS`, và khung màn hình OLED mô phỏng hiển thị chính xác trên terminal.
