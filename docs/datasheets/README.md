# Thư mục Tài liệu Phần cứng Gốc (Datasheets & Reference Manuals)

Thư mục này lưu trữ **3 bộ tài liệu kỹ thuật gốc chính hãng** dùng làm nguồn tham chiếu chuẩn xác cho toàn bộ đồ án `rp2350-ctap2-key`. Mọi tên thanh ghi, bit điều khiển, địa chỉ I2C và thông số thời gian trong `src/` và `docs/notes/` đều được đối chiếu trực tiếp từ các file PDF dưới đây:

1. **[RP-008373-DS-4-rp2350-datasheet.pdf](./RP-008373-DS-4-rp2350-datasheet.pdf)** *(1.371 trang PDF — Raspberry Pi RP2350 Reference Manual)*
   - *Lưu ý số trang:* Trong tài liệu này, `Số trang in = Số trang PDF - 1` (ví dụ: trang in `57` tương ứng với trang `58` khi mở bằng trình đọc PDF).
2. **[ATECC608B-CryptoAuthentication-Device-Summary-Data-Sheet-DS40002239B.pdf](./ATECC608B-CryptoAuthentication-Device-Summary-Data-Sheet-DS40002239B.pdf)** *(30 trang — Microchip Summary Data Sheet)*
   - *Lưu ý quan trọng về tài liệu Microchip:* Microchip chỉ phát hành công khai bản **Summary Data Sheet (30 trang)** này (chứa đầy đủ sơ đồ chân, đặc tính điện DC/AC, thời gian đánh thức `Wake Pulse t_WLO/t_WHI`, tốc độ I2C và dòng tiêu thụ), còn bản **Complete Data Sheet** chứa chi tiết bảng mã lệnh Opcode từng byte nằm dưới thỏa thuận NDA. Vì vậy, chúng ta kết hợp **bản Summary PDF này** (cho thông số vật lý, chân cắm, Wake & I2C AC/DC) với tài liệu đặc tả byte-level tại **[.agents/skills/atecc608-datasheet-spec/SKILL.md](../../.agents/skills/atecc608-datasheet-spec/SKILL.md)** (cho bảng Opcode, khung gói `0x03`, và thuật toán `CRC-16 0x8005`).
3. **[SSD1306.pdf](./SSD1306.pdf)** *(65 trang — Solomon Systech Rev 1.1 Apr 2008 + Application Note)*
   - Gồm 59 trang Datasheet chính (`P 1/59`..`P 59/59`) và 6 trang `SSD1306 App Note` ở cuối file (trang PDF `60`..`65`).

---

## Bảng Tra Cứu Nhanh Theo Milestone (Quick-Reference Navigation Index)

| Chủ đề / Milestone | Tài liệu PDF | Mục & Bảng chính xác | Trang in (Trang PDF) |
| :--- | :--- | :--- | :--- |
| **Bản đồ bộ nhớ RP2350 (ROM/SRAM/XIP/APB)** | `RP-008373-DS-4` | §2.2 Address map | tr. 27 (PDF tr. 28) |
| **Đọc nút `BOOTSEL` — `SIO: GPIO_HI_IN` bit 27 (`QSPI_CSN`)** | `RP-008373-DS-4` | §3.1.11 Table 17 & Table 20 | tr. 49–50, 57 (PDF tr. 50–51, 58) |
| **Bộ nhớ Flash ngoài, XIP Cache 16 kB & QMI** | `RP-008373-DS-4` | §4.4 & §4.4.2, Fig. 16 | tr. 314–319 (PDF tr. 315–320) |
| **Khóa cách ly Pad (`ISO` bit) & Pad Control** | `RP-008373-DS-4` | §9.7 Pad isolation latches | tr. 544–545 (PDF tr. 545–546) |
| **`IO_QSPI` & Thanh ghi `GPIO_QSPI_SS_CTRL` (`OEOVER`)** | `RP-008373-DS-4` | §9.11.2 Table 850 & Table 858 | tr. 681–687 (PDF tr. 682–688) |
| **`PADS_QSPI` (`GPIO_QSPI_SS` ở `io[5]` `0x018`, `IE=1`, `PUE=1`)** | `RP-008373-DS-4` | §9.11.4 Table 935 & Table 942 | tr. 730–733 (PDF tr. 731–734) |
| **Lỗi phần cứng `RP2350-E9` (rò ~120 µA, giữ ~2.2 V trên A2)** | `RP-008373-DS-4` | Appendix D.5.1, Fig. 157 | tr. 1358–1359 (PDF tr. 1359–1360) |
| **Bộ điều khiển `I2C` (`DW_apb_i2c` — Milestone 3 & 4)** | `RP-008373-DS-4` | §12.2 I2C | tr. 892 (PDF tr. 893) |
| **Bộ điều khiển `USB 2.0 FS` (Milestone 1)** | `RP-008373-DS-4` | §12.7 USB | tr. 1058 (PDF tr. 1059) |
| **Bộ tạo số ngẫu nhiên phần cứng `TRNG` (Milestone 2)** | `RP-008373-DS-4` | §12.12 TRNG | tr. 1122–1123 (PDF tr. 1123–1124) |
| **Bộ tăng tốc phần cứng `SHA-256` (Milestone 2)** | `RP-008373-DS-4` | §12.13 SHA-256 accelerator | tr. 1131 (PDF tr. 1132) |
| **Sơ đồ chân & Kiến trúc mật mã `ATECC608B` (16 Slots, 2 Counters)** | `DS40002239B` | Table 1, Fig. 1, §1.3 | tr. 1–2, 6 |
| **Xung đánh thức `Wake` (`tWLO >= 60µs`, `tWHI >= 1500µs`, Watchdog)** | `DS40002239B` | §2.3 Fig. 2-1 & Table 2-2 | tr. 7–8 |
| **Thông số I2C (`fSCL <= 1 MHz`, `tTIMEOUT 25..35 ms`) & Dòng điện** | `DS40002239B` | §2.3.2 Table 2-4 & §2.4 Table 2-5 | tr. 10–11 |
| **Giao tiếp I2C `SSD1306` (`0x3C`/`0x3D`, Control byte `Co` & `D/C#`)** | `SSD1306.pdf` | §8.1.5 (`8.1.5.1`, `8.1.5.2`, Fig. 8-7) | tr. 19–20 |
| **Bộ nhớ hiển thị `GDDRAM` (`PAGE0..PAGE7` x 128 cột)** | `SSD1306.pdf` | §8.7 GDDRAM | tr. 25 |
| **Bảng tập lệnh OLED & Bật bơm điện áp `Charge Pump (0x8D)`** | `SSD1306.pdf` | §9 Command Table & App Note | tr. 28–32 & PDF tr. 62, 64 |
