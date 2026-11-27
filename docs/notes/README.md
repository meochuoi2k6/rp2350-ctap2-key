# Danh Mục Bài Giảng Chi Tiết Từ Đầu (`docs/notes/`)

Thư mục này chứa bộ **Giáo trình Tự học & Bảo vệ Đồ án Hệ thống nhúng** được biên soạn chi tiết từ con số 0 dành riêng cho dự án `rp2350-ctap2-key`. Mọi bài giảng đều tham chiếu trực tiếp tới từng dòng code trong `src/`, các đặc tả trong `.agents/skills/` và sổ tay tóm tắt [docs/LEARNING_NOTES.md](../LEARNING_NOTES.md).

---

## Tài liệu Tra cứu Nền tảng (Reference Cheatsheets)

- **[Bảng Tra Cứu Nhanh MISRA-C:2012 & Phong Cách Code Nhúng (`rp2350-ctap2-key`)](./MISRA_C_2012_CHEATSHEET.md)** — Tổng hợp 7 nhóm quy tắc `MISRA-C:2012` bắt buộc, ví dụ `SAI ❌ vs ĐÚNG ✅` gắn với `CTAPHID 64-byte` / `ATECC608B CRC-16` / `GPIO 25` / `BOOTSEL`, cờ biên dịch `-Werror`, mẫu `Deviation`, và Checklist tự kiểm tra trước khi build mỗi Milestone.
- **[Cẩm Nang Tự Học USB 2.0, TinyUSB & FIDO2 HID/CDC Từ Con Số 0](./USB_FUNDAMENTALS_FOR_FIDO2.md)** — Tổng hợp toàn bộ kiến thức USB cần thiết trước khi làm Bước 1.3: Lớp vật lý (`D+/D-`, `1.5 kΩ`, `NRZI`), `Host-Polled` & 4 loại Transfer (`Control`, `Interrupt`, `Bulk`), quy ước `Endpoint` (`0x01`/`0x81`), 8 bước `Enumeration`, cây Descriptor & `IAD (0xEF/0x02/0x01)`, giải mã từng bit/byte của `HID Report Descriptor` 34 bytes (`0xF1D0`), `CDC ACM` ảo và kiến trúc `USB PHY/SIE/4 kB DPSRAM` trên `RP2350`.

---

## Danh sách các Bài học theo Lộ trình Đồ án

1. **[Bài 00: Bức Tranh Toàn Cảnh — Khóa Bảo Mật FIDO2/CTAP2 & Sơ Đồ Phối Hợp 3 Con Chip](./00_TONG_QUAN_HE_THONG.md)**
   - Tại sao mật khẩu truyền thống dễ bị lừa đảo (Phishing) và cách Mật mã Khóa Công Khai (`ECDSA P-256`) giải quyết triệt để.
   - Phân tích vai trò vật lý của 3 phần cứng: `Raspberry Pi Pico 2 (RP2350)` vs `ATECC608B (Secure Element)` vs `OLED SSD1306 + Nút BOOTSEL`.
   - Tại sao phải chia phần mềm thành **Kiến trúc 5 Tầng** chuẩn công nghiệp.
2. **[Bài 01: Giải Phẫu Chi Tiết Milestone 1 — USB Composite, Giao Vận CTAPHID 64-Byte & Tuyệt Kỹ Đọc Nút BOOTSEL Từ SRAM Trên RP2350](./01_MILESTONE1_USB_CTAPHID_BOOTSEL.md)**
   - Sơ đồ mạch điện chân `QSPI_SS_N` của nút `BOOTSEL` và 6 bước đọc nút từ `SRAM` (`__no_inline_not_in_flash_func`) trên `RP2350` + lỗi silicon `Erratum RP2350-E9`.
   - Cách hoạt động của `USB Composite (HID FIDO2 0xF1D0 + CDC Serial)` và nguyên tắc **Fast In, Fast Out** với hàng đợi vòng `Ring Buffer`.
   - Giải phẫu từng byte của gói 64-byte `CTAPHID` (`Initialization Packet` 57B vs `Continuation Packet` 59B) và cơ chế bắn `CTAPHID_KEEPALIVE (0xBB)` mỗi 100 ms.
   - Giải thích thực tế các quy tắc `MISRA-C:2012` đã áp dụng trong Milestone 1.
   - **[Bài 01B (Hướng dẫn Tự Code Bước 1.3): USB Composite `HID FIDO2 0xF1D0` + `CDC Serial` — Cấu hình & Thuật toán Ring Buffer](./01B_HUONG_DAN_BUOC_1_3_USB_COMPOSITE.md)** — Hướng dẫn từng bước Chặng 1.3A (`usb_transport_if.h`, `tusb_config.h`, `usb_descriptors.c`) và giải phẫu 4 thuật toán Chặng 1.3B (`Static Ring Buffer`, `Fast In Fast Out`, `Auto-Pump TX Queue`, `vsnprintf` an toàn trên `CDC Serial`).
3. **Bài 02: Giải Phẫu Chi Tiết Milestone 2 — Ngôn Ngữ Nhị Phân `Canonical CBOR`, Máy Trạng Thái `CTAP2`, Cấu Trúc `authenticatorData` & Chữ Ký Số `ASN.1 DER`** *(Sẽ được biên soạn khi triển khai Milestone 2)*
4. **Bài 03: Giải Phẫu Chi Tiết Milestone 3 — Thiết Kế Bus Driver `I2C0` Chống Treo & Tự Viết Device Driver Màn Hình `OLED SSD1306` Từ Datasheet** *(Sẽ được biên soạn khi triển khai Milestone 3)*
5. **Bài 04: Giải Phẫu Chi Tiết Milestone 4 — Giao Thức `I2C` Đặc Biệt Của Chip Bảo Mật `ATECC608B` (`Wake 60µs`, `CRC-16 0x8005`, `Hybrid Key Wrapping` & `Monotonic Counter` Chống Mòn Flash)** *(Sẽ được biên soạn khi triển khai Milestone 4)*
