# Bài 00: Bức Tranh Toàn Cảnh — Khóa Bảo Mật FIDO2/CTAP2 & Sơ Đồ Phối Hợp 3 Con Chip

> **Tài liệu tham chiếu trong dự án:**
> - Quy tắc kiến trúc & Pinout: [AGENTS.md](../../AGENTS.md)
> - Sổ tay tổng hợp & Phản biện kiến trúc: [docs/LEARNING_NOTES.md](../LEARNING_NOTES.md)
> - Bảng tra cứu Datasheet PDF gốc: [docs/datasheets/README.md](../datasheets/README.md)
>   - `RP2350`: [RP-008373-DS-4-rp2350-datasheet.pdf](../datasheets/RP-008373-DS-4-rp2350-datasheet.pdf) (§1.1, §12.2 I2C tr. 892, §12.7 USB tr. 1058, §12.12 TRNG tr. 1122, §12.13 SHA-256 tr. 1131)
>   - `ATECC608B`: [ATECC608B-CryptoAuthentication-Device-Summary-Data-Sheet-DS40002239B.pdf](../datasheets/ATECC608B-CryptoAuthentication-Device-Summary-Data-Sheet-DS40002239B.pdf) (Table 1 tr. 2, §1.3 tr. 6, Table 2-2 tr. 7–8, Table 2-4 tr. 10, Table 2-5 tr. 11) + [.agents/skills/atecc608-datasheet-spec/SKILL.md](../../.agents/skills/atecc608-datasheet-spec/SKILL.md)
>   - `SSD1306`: [SSD1306.pdf](../datasheets/SSD1306.pdf) (§8.1.5 I2C tr. 19–20, §8.7 GDDRAM tr. 25, §9 Command Table tr. 28–32)
> - Đặc tả giao thức FIDO2 CTAP2: [.agents/skills/ctap2-protocol-spec/SKILL.md](../../.agents/skills/ctap2-protocol-spec/SKILL.md)

---

## 1. Tại sao Thế giới cần Khóa bảo mật phần cứng (FIDO2 / Passkey)?

### 1.1. Điểm yếu chí mạng của Mật khẩu truyền thống (Password)
Khi bạn đăng nhập vào một trang web bằng mật khẩu (ví dụ: `MatKhau123`):
1. Mật khẩu đó là một chuỗi ký tự tĩnh. Bạn phải gửi chính chuỗi đó qua mạng lên Server.
2. **Tấn công giả mạo (Phishing):** Nếu kẻ gian tạo trang web giả `faceb00k.com` có giao diện giống hệt `facebook.com`, khi bạn gõ mật khẩu vào trang giả, kẻ gian lấy được mật khẩu thật ngay lập tức.
3. **Lộ cơ sở dữ liệu (Database Breach):** Nếu Server bị hack lộ bảng mật khẩu, kẻ gian có thể dùng mật khẩu đó đăng nhập vào mọi tài khoản khác của bạn.

### 1.2. Cách Khóa bảo mật CTAP2/FIDO2 giải quyết triệt để bằng Toán học (`ECDSA P-256`)
Thay vì gửi mật khẩu qua mạng, chuẩn **FIDO2 (WebAuthn + CTAP2)** sử dụng **Mật mã Khóa Công Khai trên Đường cong Elliptic (`ECC P-256 / ES256`)**:

```text
+-----------------------------------------------------------------------------------+
| 1. LÚC ĐĂNG KÝ TÀI KHOẢN (MakeCredential - Opcode 0x01)                           |
|                                                                                   |
|   [Trình duyệt Chrome] ──(Yêu cầu tạo khóa cho "webauthn.io")──► [Khóa Pico 2]    |
|                                                                       │           |
|   Khóa sinh ra 1 cặp khóa Toán học (ECDSA P-256):                     ▼           |
|   - Private Key (32 bytes): Cất vĩnh viễn trong két sắt ATECC608B (KHÔNG BAO GIỜ  |
|                             RỜI KHỎI CHIP!)                                       |
|   - Public Key  (64 bytes): Gửi kèm Credential ID trả về cho Server webauthn.io   |
+-----------------------------------------------------------------------------------+

+-----------------------------------------------------------------------------------+
| 2. LÚC ĐĂNG NHẬP (GetAssertion - Opcode 0x02)                                     |
|                                                                                   |
|   [Server webauthn.io] ──(Gửi số ngẫu nhiên Challenge 32B)──► [Trình duyệt Chrome]|
|                                                                       │           |
|   Chrome kiểm tra đúng tên miền "webauthn.io", băm SHA-256 tạo ra     │           |
|   `clientDataHash` (32B) rồi gửi xuống Khóa qua USB                   ▼           |
|                                                                [Khóa Pico 2]      |
|   - Màn hình OLED hiện: "LOGIN: webauthn.io - Bấm BOOTSEL"            │           |
|   - Đèn LED GPIO 25 nháy nhanh chờ ngón tay người thật bấm nút        │           |
|   - Khi bạn bấm BOOTSEL: ATECC608B lấy Private Key ký vào             ▼           |
|     (authenticatorData || clientDataHash) -> Tạo ra Chữ ký số (Signature)         |
|   - Gửi Chữ ký số về Server. Server dùng Public Key kiểm tra -> ĐĂNG NHẬP OK!     |
+-----------------------------------------------------------------------------------+
```

> **Câu hỏi giảng viên hay hỏi:** *"Tại sao FIDO2 chống được lừa đảo Phishing 100%?"*
> - **Trả lời:** Vì trình duyệt tự động lấy tên miền thực tế trên thanh địa chỉ (`rp.id`, ví dụ `faceb00k.com`) gửi xuống khóa. Khóa băm `SHA256("faceb00k.com")` và nhận ra `Credential ID` này được tạo cho `facebook.com` chứ không phải `faceb00k.com`. Khóa sẽ từ chối ký ngay lập tức, kể cả khi người dùng bị lừa và tự tay bấm nút `BOOTSEL`!

---

## 2. Sơ đồ Phối hợp 3 Con Chip trong Hệ thống Nhúng của Chúng ta

Nhiều bạn mới làm đồ án thường thắc mắc: *"Tại sao có `Pico 2` rồi lại còn cần `ATECC608B`? Và tại sao có `ATECC608B` rồi lại vẫn cần `Pico 2`?"*

Hãy nhìn sơ đồ phân công nhiệm vụ vật lý dưới đây:

```text
┌──────────────────────┐                  ┌──────────────────────────────────────────┐
│  MÁY TÍNH (HOST PC)  │                  │        BO MẠCH RASPBERRY PI PICO 2       │
│                      │   Cáp Micro-USB  │     (Vi điều khiển RP2350 @ 150 MHz)     │
│ 1. Trình duyệt Web   │◄────────────────►│                                          │
│    (Chrome / Edge)   │  - Interface 0:  │  VAI TRÒ: "NHẠC TRƯỞNG & THÔNG DỊCH VIÊN"│
│                      │    HID FIDO2 64B │  1. Duy trì giao tiếp USB 2.0 (TinyUSB)  │
│ 2. Cửa sổ Terminal   │  - Interface 1,2:│  2. Ghép/cắt gói 64-byte (CTAPHID)       │
│    (Gõ lệnh CLI)     │    CDC Serial    │  3. Giải mã/mã hóa bản tin nhị phân CBOR │
└──────────────────────┘                  │  4. Đọc nút nhấn BOOTSEL từ RAM & LED    │
                                          └───────────┬──────────────────┬───────────┘
                                                      │                  │
                                Đường dữ liệu I2C SDA │                  │ Đường xung nhịp I2C SCL
                                      (Chân GPIO 4)   │                  │       (Chân GPIO 5)
                                                      ▼                  ▼
                                          ════════════════════════════════════════════ (Bus I2C0 - 400 kHz)
                                                      │                  │
                                      ┌───────────────┘                  └───────────────┐
                                      ▼ (Địa chỉ I2C 7-bit: 0x60)                        ▼ (Địa chỉ I2C 7-bit: 0x3C)
                          ┌───────────────────────────┐                      ┌───────────────────────────┐
                          │ CHIP BẢO MẬT ATECC608B    │                      │ MÀN HÌNH OLED SSD1306     │
                          │ (Két sắt mật mã phần cứng)│                      │ (Giao diện hiển thị 128x64│
                          │                           │                      │                           │
                          │ - Không có USB, chỉ có I2C│                      │ - Hiển thị tên trang web  │
                          │ - Chứa 16 Slots khóa kín  │                      │   đang xin đăng ký/login  │
                          │ - Tạo số ngẫu nhiên TRNG  │                      │ - Nhắc người dùng bấm nút │
                          │ - Sinh khóa & Ký số ECDSA │                      │   BOOTSEL xác nhận        │
                          │ - Bộ đếm Counter0 chống   │                      │                           │
                          │   mòn bộ nhớ Flash        │                      │                           │
                          └───────────────────────────┘                      └───────────────────────────┘
```

### Bảng So sánh Vai trò của 3 Linh kiện (Đối chiếu Datasheet gốc):

| Thành phần | Giao tiếp vật lý | Nếu thiếu nó thì sao? | Nhiệm vụ cốt lõi trong đồ án & Tham chiếu Datasheet |
| :--- | :--- | :--- | :--- |
| **`Raspberry Pi Pico 2` (`RP2350`)** | **USB 2.0 FS** (`§12.7` tr. 1058) & **2× I2C (`DW_apb_i2c`)** (`§12.2` tr. 892, `GPIO 4/5`) | `ATECC608B` và `OLED` không có cổng USB và không hiểu giao thức `CTAPHID` hay `CBOR`, nên không thể nói chuyện với máy tính. | Thu phát gói USB 64-byte, giải mã `CTAPHID` & `CBOR`, đọc nút `BOOTSEL`, điều khiển LED `GPIO 25`, cung cấp **HW TRNG** (`§12.12` tr. 1122) & **HW SHA-256** (`§12.13` tr. 1131) cho Baseline Phase 1, và làm Master bus `I2C0`. |
| **`ATECC608B`** (Secure Element) | **I2C Slave tới 1 MHz** (`DS40002239B` Table 1 tr. 2, Table 2-4 tr. 10; addr `0x60`; `Wake t_WLO >= 60 µs, t_WHI >= 1500 µs` Table 2-2 tr. 7–8) | Nếu chỉ dùng `Pico 2`, khóa `Private Key` phải lưu trong chip nhớ Flash QSPI bên ngoài $\rightarrow$ dễ bị đọc trộm vật lý và mỗi lần đăng nhập tăng `signCount` phải xóa/ghi Flash gây mòn hỏng Flash. | Chứa **16 Slots bảo mật** + **2 Monotonic Counters** + **NIST P-256 ECDSA/ECDH, SHA-256/HMAC, RNG** (`DS40002239B` tr. 1, §1.3 tr. 6; dòng ngủ `ISLEEP <= 150 nA` typ `30 nA`, tối đa `14 mA` khi ký ECC Table 2-5 tr. 11). Tăng bộ đếm phần cứng không tốn 1 lần ghi Flash nào! |
| **`SSD1306 OLED`** + Nút **`BOOTSEL`** | **I2C Slave** (`0x3C`/`0x3D`, Control byte `Co`/`D/C#` `SSD1306.pdf` §8.1.5 tr. 19–20; GDDRAM `PAGE0..7` §8.7 tr. 25) + **`QSPI_CSN`** | Nếu không có nút bấm vật lý và màn hình, mã độc trên máy tính có thể âm thầm gửi lệnh qua USB bắt khóa ký đăng nhập mà chủ nhân không hề hay biết. | Thực thi cơ chế **User Presence (UP)**: Hiển thị rõ tên trang web (`rp.id`) lên màn hình và bắt buộc phải có cú bấm vật lý của con người mới cho phép ký số. |

---

## 3. Tại sao Kiến trúc Phần mềm của chúng ta lại chia làm 5 Tầng?

Theo chuẩn thiết kế hệ thống nhúng công nghiệp ([.agents/skills/embedded-architecture/SKILL.md](../../.agents/skills/embedded-architecture/SKILL.md) và [.agents/skills/embedded-driver-design/SKILL.md](../../.agents/skills/embedded-driver-design/SKILL.md)), một lỗi rất phổ biến của sinh viên là viết tất cả code USB, I2C, thuật toán CTAP2 trộn lẫn vào một file `main.c` hoặc gọi hàm phần cứng `pico-sdk` khắp nơi.

Trong dự án này, chúng ta chia `src/` thành **5 tầng rõ rệt** theo chiều mũi tên chỉ đi từ trên xuống dưới:

```text
┌───────────────────────────────────────────────────────────────────────────┐
│ TẦNG 1: APP (`src/app/main.c`)                                            │
│   - Vòng lặp chính bất đồng bộ (Non-blocking Superloop) & Giao diện CLI.  │
└─────────────────────────────────────┬─────────────────────────────────────┘
                                      ▼
┌───────────────────────────────────────────────────────────────────────────┐
│ TẦNG 2: MODULE NGHIỆP VỤ (`src/module/ctaphid`, `ctap2`, `ui_manager`)    │
│   - Thuần ngôn ngữ C (0% phụ thuộc pico-sdk hay TinyUSB!).                │
│   - Chứa máy trạng thái ghép gói 64B CTAPHID, bộ giải mã CBOR, logic CTAP2│
└─────────────────────────────────────┬─────────────────────────────────────┘
                                      ▼
┌───────────────────────────────────────────────────────────────────────────┐
│ TẦNG 3: INTERFACE - HỢP ĐỒNG TRỪU TƯỢNG (`src/interface/*.h`)             │
│   - Chỉ chứa các file `.h` định nghĩa bảng con trỏ hàm (`board_bsp_if_t`, │
│     `usb_hid_if_t`, `bus_i2c_if_t`, `crypto_if_t`) và mã lỗi `app_err_t`. │
└──────────────────┬─────────────────────────────────────┬──────────────────┘
                   ▼                                     ▼
┌─────────────────────────────────────┐ ┌───────────────────────────────────┐
│ TẦNG 4: DEVICE DRIVER               │ │ TẦNG 5: BUS DRIVER & BSP RP2350   │
│ (`src/driver/device/atecc608`,      │ │ (`src/driver/bus/i2c_bus_rp2350`, │
│  `ssd1306`)                         │ │  `src/bsp/bsp_rp2350`,            │
│ - Điều khiển chip ngoại vi qua hợp  │ │  `src/bsp/usb_composite`)         │
│   đồng `bus_i2c_if_t`, không gọi    │ │ - Nơi duy nhất gọi `pico-sdk` và  │
│   hàm `pico-sdk` trực tiếp!         │ │   `TinyUSB`, đọc thanh ghi RP2350.│
└─────────────────────────────────────┘ └───────────────────────────────────┘
```

### Lợi ích thực tế bạn nhận được từ Kiến trúc 5 Tầng này:
1. **Chạy thử và bắt lỗi ngay trên máy tính Linux (`tests/test_milestone1_host.c`):** Vì Tầng 2 (`ctaphid`, `ctap2`, `ui_manager`) không hề dính líu tới `pico-sdk`, ta có thể biên dịch nó bằng `gcc` trên máy tính, gắn một bộ "USB giả lập" (`mock_usb_hid`) để kiểm tra 100% logic giao thức trước khi nạp xuống mạch thật!
2. **Chuyển đổi linh hoạt giữa Khi chưa cắm mạch phụ và Khi đã cắm đủ mạch phụ:** Nhờ Tầng 3 (`interface/`), nếu bạn chỉ cầm 1 bo `Pico 2` trần đi báo cáo tiến độ giữa kỳ, tầng BSP tự động dùng bộ mật mã nội bộ (`RP2350` + `mbedTLS`) và đèn LED `GPIO 25`. Khi bạn cắm thêm `ATECC608B` và `OLED` vào chân `GPIO 4/5`, hệ thống chuyển sang chạy driver phần cứng mà không phải sửa một dòng code nào ở tầng `CTAP2`!
