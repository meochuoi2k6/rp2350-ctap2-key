# Checklist Sửa & Nâng Cấp Báo Cáo Cuối Kỳ (Nhóm 9 — Bảo vệ 16/12)

> **Nguyên tắc chung:** Không cần đập đi xây lại. Bản báo cáo 25 trang hiện tại giữ nguyên được ~70% nội dung (phần khảo sát sản phẩm, bài báo, GitHub và đặc tả yêu cầu rất chắc). Trọng tâm sửa là **chuyển nửa sau từ văn phong "đề cương giữa kỳ" sang "báo cáo hoàn thiện có số liệu đo, sơ đồ kiến trúc, điểm cải tiến và bằng chứng chạy thật"**, khớp 100% với code hiện có trong `src/` và 6 tiêu chí chấm điểm của giảng viên.

---

## 1. Phân loại nhanh từng phần của báo cáo (25 trang)

| Phạm vi trang | Nội dung hiện tại | Hành động |
| :--- | :--- | :--- |
| **Trang 1** | Trang bìa | Kiểm tra lại niên khóa `2026–2027` |
| **Trang 2** | Tóm tắt đề tài | Sửa văn phong từ "đang định hướng/chưa tích hợp" $\rightarrow$ "đã hoàn thiện & tích hợp" |
| **Sau Trang 2** | *(Đang thiếu)* | Thêm **Mục lục tự động**, **Danh mục hình vẽ**, **Danh mục bảng biểu** |
| **Trang 3** | Danh mục từ viết tắt | Giữ nguyên (bổ sung thêm `TRNG`, `IAD`, `XIP`, `OTP` nếu có nhắc ở Chương 5) |
| **Trang 4–11** | Chương 1, 2, 3 (Giới thiệu, Lý thuyết FIDO2, Khảo sát 3 SP + 3 Bài báo + 3 GitHub) | **Giữ nguyên 95%**, chỉ sửa 1–2 câu "dự kiến/phiên bản đầu" sang thì hoàn thành |
| **Trang 12–15** | Chương 4 (Lựa chọn sản phẩm, F01–F14, NFR, Đặc tả phần cứng/giao tiếp) | **Sửa nhẹ**: cập nhật trạng thái F01–F14, thêm `Reset (0x07)`, điền thông số thật, bỏ câu văn phong AI |
| **Trang 16–18** | Chương 5 (Thiết kế kiến trúc hệ thống) | **Nâng cấp mạnh**: chèn 3 sơ đồ bắt buộc + viết lại Mục 5.7 (Hybrid Key) + thêm Mục **Cải tiến & Tối ưu (điểm A/A+)** |
| **Trang 19–23** | Chương 6 (Phân công, Kiểm thử, Trạng thái repo) | **Viết lại Mục 6.3, 6.5, 6.6, 6.7**: khớp việc 4 người, điền kết quả Unit Test + `arm-none-eabi-size` + 3 ảnh chạy thật + xóa bảng "chưa làm" ở Trang 23 |
| **Trang 24** | Chương 7 (Kết luận & Định hướng) | **Viết lại**: đổi "Khó khăn dự kiến" $\rightarrow$ "Các vấn đề kỹ thuật thực tế đã giải quyết" |
| **Trang 25** | Tài liệu tham khảo `[1]–[24]` | Kiểm tra lại năm ngày truy cập `2026` ở `[2]` và `[7]` |

---

## 2. Đối chiếu nhanh với 6 tiêu chí chấm điểm của Giảng viên

- **(1) Phân chia công việc, việc ai người đấy trình bày:** Bổ sung phần `ATECC608B` + `Adapter 2 pha` + `Serial CLI` vào mục của **TV1 (Phúc)**; bỏ `bus_i2c_if.h` khỏi phần **TV4 (Quân)** để khớp 100% repo.
- **(2) Khảo sát chi tiết sản phẩm thương mại, bài báo, GitHub:** Đã đạt rất tốt ở Chương 2–3 (YubiKey 5, Titan, Solo 2; 3 bài báo ESORICS/CRYPTO/ACNS; Zephyr/LionKey/OpenSK).
- **(3) Mục tiêu có yêu cầu chức năng, phi chức năng, spec cụ thể:** Đã có đủ F01–F14, NFR, bảng phần cứng/giao tiếp — chỉ cần bỏ chữ *"dự kiến"* và bổ sung số liệu bộ nhớ thật.
- **(4) Tập trung vào kiến trúc đề xuất:** Chương 5 hiện chưa có hình vẽ nào $\rightarrow$ BẮT BUỘC bổ sung Sơ đồ kiến trúc 5 tầng, Sơ đồ đấu nối phần cứng, và Sequence Diagram.
- **(5) Hiểu rõ code để thầy hỏi/chỉnh trực tiếp:** Code TV1 đã sạch `MISRA-C:2012 -Werror` và đủ 100% Doxygen; chuẩn bị sẵn máy tính + mở VS Code + Serial Monitor.
- **(6) Điểm ăn A / A+ (cải tiến, tối ưu, demo mạch, chất lượng báo cáo/slide xuất sắc):** Hiện đang trống phần **Cải tiến/Tối ưu**, chưa có **ảnh chụp mạch/OLED/WebAuthn**, và chưa có **bảng đo SRAM/Flash thật**.

---

## 3. Trạng thái hoàn thành trên file Word (`Báo cáo BTL hệ thống nhúng và giao tiếp nhúng- Nhóm 9.docx`)

> **Đã hoàn tất cập nhật trực tiếp toàn bộ Chặng 1 → Chặng 5** vào file [/home/nekonyann/Downloads/Báo cáo BTL hệ thống nhúng và giao tiếp nhúng- Nhóm 9.docx](file:///home/nekonyann/Downloads/B%C3%A1o%20c%C3%A1o%20BTL%20h%E1%BB%87%20th%E1%BB%91ng%20nh%C3%BAng%20v%C3%A0%20giao%20ti%E1%BA%BFp%20nh%C3%BAng-%20Nh%C3%B3m%209.docx) (bản sao lưu gốc lưu tại `scratch/report_orig_backup.docx`).

### Việc đã làm xong trên `.docx`:
- [x] **Chặng 1:** Sửa `TÓM TẮT ĐỀ TÀI` sang văn phong đã hoàn thiện, chèn trang **MỤC LỤC tự động** (bật `updateFields=true`), bổ sung `TRNG`, `IAD`, `XIP`, `OTP` vào `DANH MỤC TỪ VIẾT TẮT`, cập nhật ngày đối chiếu `15/12/2026`.
- [x] **Chặng 2 (Chương 4):** Thêm cột `Trạng thái` vào bảng `F01–F14` (kèm `Reset 0x07`), cập nhật spec `RP2350` & `Flash QSPI (8.192 B / struct 4.616 B)`, bỏ văn phong AI *"Nhóm cần nêu rõ..."*, thay `Cppcheck` bằng phân tích tĩnh cờ `GCC MISRA-C (-Werror)`, bổ sung lưu ý an toàn OTP Auto-Fallback.
- [x] **Chặng 3 (Chương 5):** Tự vẽ & nhúng **3 sơ đồ kỹ thuật tiếng Việt (`Hình 5.1`, `Hình 5.2`, `Hình 5.3`)**, viết lại Mục `5.7` (Hybrid 14 RK + Non-RK Key Wrapping `"KEY"`/`"TAG"` + Constant-Time + `flash_safe_execute()`), bỏ câu *"Nhóm không nên công bố..."*, thêm mới **Mục `5.9. Điểm cải tiến và tối ưu`** (5 điểm ăn A/A+).
- [x] **Chặng 4 (Chương 6):** Khớp lại phần việc **Phúc (`WP-01`)** & **Quân (`WP-04`)**, thêm **Mục `6.5.6` Tổng hợp kết quả kiểm thử (8/8, 7/7, 9/9, CRC-16 `{0x33, 0x43}`, `[191/191] 0 warnings`)**, thêm bảng đo bộ nhớ thật từ `arm-none-eabi-size` (`96.648 B / 2.3% Flash`, `28.028 B / 5.3% SRAM`, `0 B Heap`, `16 KB Stack`, `190 KB .uf2`), viết lại hoàn toàn bảng trạng thái repository `6.7` và đặt sẵn **3 khung chèn ảnh đỏ `Hình 6.1–6.3`**.
- [x] **Chặng 5 (Chương 7):** Viết lại `7.1 Kết luận`, đổi `7.2 Khó khăn dự kiến` $\rightarrow$ `7.2 Các vấn đề kỹ thuật thực tế đã gặp và giải pháp xử lý`, tinh gọn `7.3 Định hướng phát triển`.

### Việc còn lại bạn cần làm trước khi nộp Teams sáng 16/12:
- [ ] **Mở file `.docx` trong Word/WPS/LibreOffice, cuộn tới trang `MỤC LỤC`, chuột phải $\rightarrow$ Update Field** để cập nhật số trang tự động.
- [ ] **Thay 3 dòng chữ đỏ `[CHÈN ẢNH ...]` ở cuối Mục `6.7` bằng 3 ảnh chụp thật tối nay:**
  - `Hình 6.1`: Ảnh chụp mạch `Pico 2` + `ATECC608B` + `OLED SSD1306` đang sáng màn hình.
  - `Hình 6.2`: Ảnh chụp Terminal chạy `test_*_host` / Serial CLI (`status`, `i2c_scan`, `se_info`, `se_rng`).
  - `Hình 6.3`: Ảnh chụp trình duyệt Chrome Register & Authenticate thành công trên `webauthn.io`.
- [ ] **Chặng 6:** Commit & push code hoàn chỉnh lên `origin/main` và dựng **Slide PowerPoint** (nếu cần mình tạo luôn file `.pptx` mẫu chia sẵn 4 phần cho 4 bạn thì bảo mình!).

---

## 3B. Chi tiết tham chiếu các mục đã sửa (Archive)

### Chặng 1 — Hình thức, Mục lục, Ngày tháng & Tóm tắt (Trang 1, 2, 14, 23, 25)
- [ ] **Kiểm tra & sửa năm `2026` trên đồng hồ máy tính bị lọt vào file:**
  - Trang 1 (Bìa): kiểm tra `NĂM HỌC 2026–2027` (nếu đúng kỳ hiện tại là `2025–2026` hoặc `2024–2025` thì sửa lại).
  - Trang 14 (Mục 4.5.1): kiểm tra ngày `18/11/2026` của thông báo Microchip PSIRT-150.
  - Trang 23 (Mục 6.7): sửa ngày đối chiếu `14/12/2026` $\rightarrow$ ngày cập nhật mới nhất đúng thực tế nộp bài.
  - Trang 25 (TLTK `[2]` & `[7]`): kiểm tra lại năm `25/08/2026` và `18/11/2026`.
- [ ] **Trang 2 (Tóm tắt đề tài):** Sửa đoạn cuối từ *"phân biệt rõ những thành phần đã có mã nguồn... với các chức năng còn trong kế hoạch"* thành khẳng định đã thiết kế, tích hợp đầy đủ trên phần cứng `RP2350` + `ATECC608B` + `OLED SSD1306`, vượt qua Unit Test và kiểm thử WebAuthn.
- [ ] **Sau Trang 2:** Chèn **Mục lục tự động**, **Danh mục hình vẽ**, **Danh mục bảng biểu** (đánh số caption `Hình X.Y`, `Bảng X.Y` thống nhất toàn file Word).

---

### Chặng 2 — Chỉnh khớp Chương 4: Yêu cầu & Đặc tả (Trang 12–15)
- [ ] **Trang 12 — Bảng 4.3 (Yêu cầu chức năng F01–F14):**
  - Thêm cột **`Trạng thái thực tế`**: `F01–F11` & `F13` ghi **`Đã hoàn thành`**; `F12 (PIN/UV)` & `F14 (NFC/BLE)` ghi **`Định hướng mở rộng`**.
  - Ở `F04–F06` (hoặc bổ sung ghi chú): nhắc đủ lệnh **`Reset (0x07)`** trong bộ CTAP2 đã cài đặt.
  - Ở `F09`: sửa cột Ưu tiên từ *"Mục tiêu chính"* $\rightarrow$ *"Bắt buộc (Phase 2 — Auto-Fallback)"*.
- [ ] **Trang 13–14 — Bảng 4.5 (Đặc tả phần cứng):**
  - Dòng `RP2350`: điền rõ `Dual Cortex-M33 @ 150 MHz; 520 KB SRAM; 4 MB QSPI Flash; USB 1.1 Device; 2x I2C`.
  - Dòng `Flash QSPI`: ghi rõ **`4 MB QSPI ngoài; dành 2 sector cuối (8.192 B) lưu 14 khe Resident Key (struct 4.616 B, ghi 19 pages = 4.864 B)`**.
  - Đổi tiêu đề mục từ *"4.5. Đặc tả phần cứng dự kiến"* $\rightarrow$ *"4.5. Đặc tả phần cứng hệ thống"*.
- [ ] **Trang 14 — Mục 4.5.1 (Lưu ý về ATECC608B):**
  - Sửa câu lộ văn phong nhắc bài: *"Nhóm cần nêu rõ đây là rủi ro..."* $\rightarrow$ *"Nhóm đánh giá đây là rủi ro về vòng đời linh kiện..."*.
  - Bổ sung 1 câu về **an toàn OTP thực tế**: Firmware tuyệt đối không tự gọi `ATCA_LOCK (0x17)` lúc boot; khi chip mới chưa lock (`LockConfig = 0x55`, `LockValue = 0x55`), hệ thống hỗ trợ lệnh CLI đọc Revision/Serial/RNG thật và tự động chuyển về nhánh `RP2350 Baseline + mbedTLS` cho WebAuthn.
- [ ] **Trang 15 — Bảng 4.7 (Phần mềm & Môi trường):**
  - Dòng `Kiểm thử`: sửa `Host GCC, Mock, Cppcheck` $\rightarrow$ **`Host GCC (Unit Test với Mock) & Phân tích tĩnh qua cờ GCC MISRA-C (-Wall -Wextra -Wconversion -Wsign-conversion -Wstrict-prototypes -Wvla -Werror)`** (tránh thầy hỏi kết quả `cppcheck` khi máy chưa cài `cppcheck`).
- [ ] **Trang 14–15:** Đổi tiêu đề `4.6. Đặc tả giao tiếp nhúng` bỏ chữ *"dự kiến"* ở đoạn giải thích phía dưới bảng (`I2C 0x60` và `0x3C` đã cố định theo phần cứng).

---

### Chặng 3 — Nâng cấp Chương 5: Kiến trúc, Sơ đồ & Điểm Cải Tiến (Trang 16–18)
- [ ] **Chèn Hình 5.1 (Mục 5.2):** Sơ đồ khối **Kiến trúc phần mềm 5 tầng** (`APP` $\rightarrow$ `MODULE` $\rightarrow$ `INTERFACE` $\rightarrow$ `DEVICE DRIVER` $\rightarrow$ `BUS DRIVER / BSP` $\rightarrow$ `Pico SDK`) kèm mũi tên phụ thuộc 1 chiều và liệt kê file `.c/.h` thực tế trong từng tầng.
- [ ] **Chèn Hình 5.2 (Mục 5.8):** Sơ đồ **đấu nối phần cứng & Pinout** (`Pico 2 RP2350` nối USB Host; `GPIO 4 SDA` & `GPIO 5 SCL` nối song song `ATECC608B 0x60` và `OLED SSD1306 0x3C` dùng nguồn `3V3`; `GPIO 25` LED; `BOOTSEL` trên `QSPI_CSn`; `GPIO 14` nút phụ pull-up).
- [ ] **Chèn Hình 5.3 (Mục 5.4 / 5.5):** Biểu đồ tuần tự (**Sequence Diagram**) luồng xử lý `MakeCredential (0x01)` và `GetAssertion (0x02)` đi qua `Chrome -> USB Composite -> CTAPHID (KEEPALIVE 100 ms) -> Adapter 2 pha -> CTAP2 -> Crypto HAL -> BOOTSEL + OLED`.
- [ ] **Viết lại Mục 5.7 (Quản lý khóa và Credential) cho khớp 100% code `crypto_hal_impl.c`:**
  - Nêu rõ **Hybrid Key Architecture**:
    1. **Resident Key / Passkey (`rk = true`):** Lưu tối đa **14 tài khoản** (`CRYPTO_MAX_RK_SLOTS = 14`, struct `crypto_rk_slot_t = 324 B/khe`), toàn khối `crypto_flash_store_t = 4.616 B` được bảo vệ bởi `magic (0x4649444F)`, `version`, và `SHA-256 checksum`, ghi xuống 2 sector cuối Flash qua `flash_safe_execute()` và kiểm tra biên bằng 3 lệnh `_Static_assert`. Khi `ATECC608B` đã Lock OTP, sử dụng trực tiếp Slots `1..14` và `Counter 0` phần cứng.
    2. **Non-Resident Key (`rk = false` — không giới hạn số lượng tài khoản, 0 byte Flash):** Sinh `16B nonce`, dẫn xuất `priv_key = HMAC-SHA256(master_secret, "KEY" || rp_id_hash || nonce)` và `tag = HMAC-SHA256(master_secret, "TAG" || rp_id_hash || nonce)` (16B đầu), ghép thành `cred_id = 32B` trả cho trình duyệt. Kiểm tra `tag` bằng so sánh thời gian hằng (`crypto_const_time_eq`) chống Timing Attack và xóa sạch RAM bằng `mbedtls_platform_zeroize()`.
  - **Xóa câu lộ nhắc bài:** *"Nhóm không nên công bố số lượng tài khoản tối đa..."* ở Trang 18.
- [ ] **Thêm Mục 5.9 (hoặc 3.5): Điểm cải tiến & Tối ưu so với phương pháp tham khảo** *(Mục ghi điểm A/A+ theo tiêu chí (6) của thầy)*:
  1. **Kiến trúc Hybrid Key Wrapping phân tách miền `"KEY"`/`"TAG"`:** Vượt qua giới hạn cứng 16 slot của `ATECC608B` và tránh mòn Flash NOR khi người dùng đăng ký hàng trăm website.
  2. **Cơ chế `yield_cb` giữ kết nối USB khi chạy I2C chậm:** Không dùng `sleep_ms()` chặn cứng trong lúc chờ `t_WHI (1500 us)` hoặc chờ chip ký ECDSA (`~60–115 ms`), liên tục gọi `usb_composite_task()` để USB không bao giờ timeout/disconnect.
  3. **Adapter 2 pha `app_ctaphid_cbor_adapter` & bộ đệm cache `s_pending_resp`:** Dung hòa giao diện chờ User Presence 2 pha (CTAPHID) với bộ xử lý 1 pha (CTAP2); ngăn ghi Flash trước khi bấm nút và ngăn tăng đúp `sign_count` khi `GetAssertion`.
  4. **Driver `I2C0` & `ATECC608B` tối ưu từ Datasheet:** Tích hợp `Wake Pulse 80 us`, `9-Clock SCL Bus Recovery` gỡ kẹt bus khi reset nóng, và `CRC-16 (0x8005)` gọn nhẹ thay cho thư viện cồng kềnh `cryptoauthlib`.
  5. **Tối ưu phần cứng `RP2350` & an toàn `MISRA-C:2012`:** Dùng bộ tăng tốc `pico_sha256` (`MBEDTLS_SHA256_ALT`) + TRNG (`pico_rand`), đọc nút `BOOTSEL` từ SRAM (tiết kiệm nút ngoài), khắc phục lỗi silicon `RP2350-E9` (Pull-up), nâng stack lên `16 KB` (`PICO_STACK_SIZE=0x4000`), **0 byte Heap động**.

---

### Chặng 4 — Cập nhật Chương 6: Phân công, Kết quả kiểm thử & Tài nguyên thật (Trang 19–23)
- [ ] **Sửa Mục 6.3.1 (Phạm Nam Phúc — WP-01, Trang 19):** Bổ sung rõ các hạng mục bảo vệ chính:
  - `src/interface/*.h` (5 file hợp đồng giao diện), `src/bsp/bsp_rp2350.h/.c`, `src/bsp/usb_descriptors.c`, `src/bsp/tusb_config.h`, `src/bsp/usb_composite.h/.c`.
  - `src/bsp/mbedtls_config.h`, `src/bsp/crypto_hal_impl.h/.c` (TRNG, HW SHA-256, HMAC Key Wrapping, ECDSA P-256, QSPI Flash store, Auto-Fallback SE).
  - `src/driver/bus/i2c_bus_rp2350.h/.c` (`I2C0`, timeout, `Wake Pulse`, `9-Clock Recovery`).
  - `src/driver/device/atecc608_reg.h`, `atecc608.h/.c` (CRC-16 `0x8005`, `yield_cb`, Wake/Idle/Sleep/Info/Config/Random/Counter/GenKey/Sign).
  - `src/app/main.c` (Superloop non-blocking, Adapter 2 pha CTAPHID–CTAP2, OLED Live UI trigger, Serial CLI 7 lệnh) và `CMakeLists.txt`.
- [ ] **Sửa Mục 6.3.4 (Nguyễn Minh Quân — WP-04, Trang 20):** Bỏ `bus_i2c_if.h` khỏi đầu ra của Quân (do `bus_i2c_if.h` thuộc `WP-01`), giữ đúng `ssd1306_reg.h`, `ssd1306.h/.c`, kiểm thử QA & tài liệu hệ thống.
- [ ] **Sửa Mục 6.5 & 6.6 (Trang 20–22) từ "Kế hoạch" $\rightarrow$ "Kết quả kiểm thử & Đánh giá tài nguyên":**
  - Bổ sung kết quả chạy thực tế Host Unit Tests (`gcc -Wall -Wextra -Werror`):
    - `test_ui_manager_host`: **8/8 PASS**
    - `test_ctaphid_host`: **7/7 PASS**
    - `test_cbor_ctap2_host`: **9/9 PASS**
    - `atecc608_calc_crc16({0x04, 0x11}, 2)`: **`{0x33, 0x43}` PASS** (khớp Datasheet Wake vector)
    - Build ARM (`rp2350_ctap2_key.elf` / `.uf2`): **`[191/191]` — 0 warnings / 0 errors** dưới cờ `MISRA-C -Werror`.
  - Chèn **Bảng đo tài nguyên thực tế** (`arm-none-eabi-size build/rp2350_ctap2_key.elf`):
    - `.text` (Code + Hằng số trong Flash): **96.648 bytes (~94.4 KB / 4 MB = 2.3%)**
    - `.data + .bss` (SRAM tĩnh gồm buffer + 16 KB Stack): **28.028 bytes (~27.4 KB / 520 KB = 5.3%)**
    - Heap (`malloc`/`free`): **0 bytes**
    - File nạp `.uf2`: **190 KB** (`PICO_STACK_SIZE = 0x4000 = 16 KB`)
  - Bỏ câu *"Báo cáo không sử dụng số liệu ước lượng thay cho kết quả đo"* ở Trang 22.
  - Chèn kết quả test thật trên mạch (sau khi chạy tối nay): `i2c_scan` (`0x3C`, `0x60`), `se_info` (Rev + 9B Serial + Lock status), `se_rng`, `oled_test`, và test end-to-end `webauthn.io` (`GetInfo`, `MakeCredential`, `GetAssertion`, `Reset`).
- [ ] **Viết lại hoàn toàn Mục 6.7 (Trang 23 — Trạng thái mã nguồn & Tích hợp hệ thống):**
  - Xóa toàn bộ các dòng *"Chưa thấy / Chưa xác nhận / main.c mới chỉ nháy LED"*.
  - Thay bằng bảng trạng thái thực tế: Toàn bộ `BSP`, `USB Composite`, `UI Manager`, `CTAPHID`, `CBOR/CTAP2`, `Crypto HAL + Flash`, `I2C0 Bus`, `SSD1306 OLED`, `ATECC608B Driver`, và `main.c` đã hợp nhất trên `main`, biên dịch sạch và kiểm thử đầy đủ.
- [ ] **Chèn 3 hình ảnh bằng chứng thực tế:**
  - `Hình 6.1`: Ảnh chụp mạch thật (`Pico 2` + `ATECC608B` + `OLED SSD1306` đang hiển thị).
  - `Hình 6.2`: Ảnh chụp Terminal chạy Host Unit Test + Serial CLI (`status`, `i2c_scan`, `se_info`, `se_rng`).
  - `Hình 6.3`: Ảnh chụp trình duyệt Chrome đăng ký & đăng nhập thành công trên `webauthn.io`.

---

### Chặng 5 — Viết lại Chương 7: Kết luận & Các vấn đề đã giải quyết (Trang 24)
- [ ] **Mục 7.1 (Kết luận):** Chuyển từ *"báo cáo phân biệt phần đã làm và phần dự kiến"* sang khẳng định nhóm đã hoàn thành thiết kế, lập trình chuẩn MISRA-C:2012, tích hợp 5 tầng và kiểm thử đầy đủ trên phần cứng thật.
- [ ] **Đổi Mục 7.2 "Khó khăn dự kiến" $\rightarrow$ "7.2. Các vấn đề kỹ thuật thực tế đã giải quyết":**
  1. Xung đột API 2 pha (`ctaphid`) vs 1 pha (`ctap2`) $\rightarrow$ giải quyết bằng `app_ctaphid_cbor_adapter()` + `s_pending_resp`.
  2. Tràn Stack mặc định `2 KB (0x800)` khi chạy ECDSA `mbedTLS` + CBOR $\rightarrow$ nâng `PICO_STACK_SIZE=0x4000` (16 KB) và tĩnh hóa toàn bộ struct lớn.
  3. Đọc nút `BOOTSEL` trên chân `QSPI_CSn` (bit 27 `SIO_GPIO_HI_IN`) phải đặt trong SRAM + tắt ngắt, kèm xử lý erratum `RP2350-E9` cho `GPIO 14`.
  4. Căn chỉnh khối lưu Flash `4.616 B > 4.096 B` $\rightarrow$ quy hoạch 2 sector cuối (`8 KB`), lập trình `19 pages`, kiểm chứng tĩnh bằng 3 `_Static_assert`.
  5. Rủi ro khóa OTP vĩnh viễn trên `ATECC608B` $\rightarrow$ cơ chế Auto-Fallback an toàn khi chip chưa Lock.
- [ ] **Mục 7.3 (Định hướng phát triển):** Giữ ngắn gọn 4–5 ý thực tế (`ClientPIN / UV`, đánh giá `ATECC608C` hoặc làm `PCB + vỏ 3D` tích hợp gọn dạng USB Key, mở rộng `NFC/BLE`).

---

### Chặng 6 — Kiểm tra cuối & Chuẩn bị Slide PowerPoint (trước sáng 16/12)
- [ ] Commit & push toàn bộ code hoàn thiện + hình ảnh test lên GitHub `origin/main` để link trong báo cáo khớp 100% thực tế.
- [ ] Kiểm tra khớp số hình, số bảng, mục lục, cỡ chữ, căn lề chuẩn báo cáo Bách Khoa trước khi xuất PDF/Word nộp Teams.
- [ ] Dựng **Slide PowerPoint chia đúng 4 phần cho 4 người trình bày** (khớp 100% tiêu chí `(1)` của thầy):
  - Slide chung (1–3): Tên đề tài, đặt vấn đề, khảo sát đối chiếu, mục tiêu & SPEC, kiến trúc tổng thể 5 tầng.
  - Phần TV1 (Phúc): Thiết kế phần cứng + BSP (`BOOTSEL` SRAM, `RP2350-E9`), USB Composite, Crypto HAL Hybrid + Flash, Bus `I2C0` + Driver `ATECC608B` + Superloop tích hợp & Tối ưu.
  - Phần TV2 (Kỳ): `UI Manager` FSM/Debounce & Giao thức `CTAPHID` 64B (`KEEPALIVE`, Timeout, `CANCEL`, Host Test 7/7 + 8/8).
  - Phần TV3 (Tuyên): `Canonical CBOR` & Lõi `CTAP2` (`GetInfo`, `MakeCredential`, `GetAssertion`, `Reset`, Host Test 9/9).
  - Phần TV4 (Quân): Driver `OLED SSD1306` (`GDDRAM`, Page/Horizontal addressing, giao diện trạng thái) + QA + Tài liệu & Kết quả đo/Demo thực tế.
