# Cẩm Nang Tự Học USB 2.0, TinyUSB & FIDO2 HID/CDC Từ Con Số 0 (`USB Fundamentals`)

> **Tài liệu tham chiếu chéo trong dự án:**
> - **Phần cứng USB Controller trên `RP2350`:** [RP-008373-DS-4-rp2350-datasheet.pdf](../datasheets/RP-008373-DS-4-rp2350-datasheet.pdf) (§12.7 USB, tr. 1058–1061 / PDF tr. 1059–1062 — tra nhanh trong [docs/datasheets/README.md](../datasheets/README.md))
> - **Hướng dẫn thực hành Bước 1.3 (áp dụng ngay kiến thức bài này):** [Bài 01B: Hướng dẫn Tự Code Bước 1.3](./01B_HUONG_DAN_BUOC_1_3_USB_COMPOSITE.md)
> - **Bối cảnh Milestone 1 (`CTAPHID` & `BOOTSEL`):** [Bài 01: Giải Phẫu Chi Tiết Milestone 1](./01_MILESTONE1_USB_CTAPHID_BOOTSEL.md#L92-L124)
> - **Đặc tả giao thức FIDO2 / CTAPHID:** [.agents/skills/ctap2-protocol-spec/SKILL.md](../../.agents/skills/ctap2-protocol-spec/SKILL.md#L12-L18)
> - **Định nghĩa macro Descriptor gốc trong `TinyUSB`:** [/home/nekonyann/pico-sdk/lib/tinyusb/src/device/usbd.h](/home/nekonyann/pico-sdk/lib/tinyusb/src/device/usbd.h#L206-L290)

---

## Mục đích của tài liệu này & Lộ trình đọc

Nếu bạn đã quen với `UART`, `I2C`, `SPI` (những giao tiếp chỉ cần khởi tạo tốc độ baud/clock rồi thích lúc nào gửi byte lúc đó) mà lần đầu đọc tới `usb_descriptors.c` thấy hàng loạt từ khóa như `bDeviceClass = 0xEF`, `IAD`, `wTotalLength`, `0x06, 0xD0, 0xF1`, `Endpoint 0x81`, `bInterval = 2`... thì cảm giác **"choáng ngợp"** là hoàn toàn bình thường!

Lý do là vì **USB không phải đường dây nối tiếp đơn giản** — USB là một **giao thức mạng cục bộ có phân tầng, tự cấu hình (Plug-and-Play)** chạy trên 2 sợi dây dữ liệu duy nhất.

**Cách học hiệu quả với tài liệu này:**
1. Đọc tuần tự từ **Phần 1 đến Phần 6** để hiểu bản chất từ tầng vật lý (dây điện) $\rightarrow$ gói tin $\rightarrow$ quá trình máy tính "điểm danh" thiết bị (`Enumeration`) $\rightarrow$ cách `TinyUSB` và chip `RP2350` phối hợp.
2. Ghi nhớ **Phần 7** (6 câu hỏi giảng viên hay hỏi nhất khi bảo vệ đồ án).
3. Quay lại mở [Bài 01B](./01B_HUONG_DAN_BUOC_1_3_USB_COMPOSITE.md) — lúc đó bạn sẽ đọc hiểu từng dòng trong `tusb_config.h`, `usb_descriptors.c` và `usb_transport_if.h` một cách tự nhiên thay vì phải học vẹt!

---

## PHẦN 1: LỚP VẬT LÝ & TÍN HIỆU USB 2.0 FULL-SPEED (`12 Mbps`)

### 1.1. Trên dây cáp USB có gì? (4 sợi dây cốt lõi)
Một sợi cáp USB 2.0 tiêu chuẩn luôn có **4 dây** (với cổng Micro-USB trên `Raspberry Pi Pico 2` còn có chân `ID` thứ 5 dùng cho chế độ OTG, nhưng ở chế độ Device ta chỉ quan tâm 4 đường chính):

| Tên dây | Màu chuẩn | Điện áp | Vai trò | So sánh với I2C / UART / SPI |
| :--- | :--- | :--- | :--- | :--- |
| **VBUS** | Đỏ | `+5V` | Cấp nguồn từ Máy tính cho `Pico 2` | Giống dây VCC nguồn (UART/I2C không bắt buộc mang nguồn trong chuẩn giao tiếp) |
| **GND** | Đen | `0V` | Điểm tham chiếu điện áp chung | Giống GND ở mọi chuẩn |
| **D+** | Xanh lá | `0V ~ 3.3V` | Cặp dây dữ liệu **vi sai** (cực dương) | Không giống TX/RX hay SDA/SCL — cả `D+` và `D-` cùng truyền **1 luồng bit duy nhất**! |
| **D-** | Trắng | `0V ~ 3.3V` | Cặp dây dữ liệu **vi sai** (cực âm) | Luôn ngược pha với `D+` khi truyền bit `0`/`1` |

> **Điểm khác biệt cốt lõi so với UART/I2C/SPI:**
> - **I2C / SPI** có dây giữ nhịp riêng (`SCL` / `SCK`).
> - **USB** truyền **bán song công (Half-Duplex)** trên duy nhất 1 cặp dây `D+/D-` và **KHÔNG có dây Clock**. Cả Máy tính và `Pico 2` phải tự khôi phục xung nhịp từ chính tín hiệu dữ liệu!

### 1.2. Tín hiệu vi sai (`Differential Signaling`) & 3 trạng thái đường dây `J`, `K`, `SE0`
Tại sao USB phải tốn 2 dây `D+` và `D-` để gửi cùng 1 dữ liệu mà không dùng 1 dây như UART?
- Khi truyền dữ liệu bình thường, `D+` và `D-` luôn mang điện áp **ngược chiều nhau** (khi `D+` ở `3.3V` thì `D-` ở `0V`, và ngược lại).
- Bộ thu ở đầu kia lấy hiệu điện thế $V_{diff} = (D+) - (D-)$. Nếu dây cáp đi qua khu vực có nhiễu điện từ (sóng RF, motor, nguồn xung...), nhiễu thường tác động đều lên cả hai dây xoắn sát nhau một lượng $+\Delta V$ giống nhau. Khi lấy hiệu:
  $$((D+) + \Delta V) - ((D-) + \Delta V) = (D+) - (D-)$$
  Nhiễu tự triệt tiêu hoàn toàn! Đây gọi là khả năng khử **nhiễu đồng pha (Common-Mode Noise Rejection)**.

Ở tốc độ **Full-Speed (`12 Mbps`)** mà `RP2350` hỗ trợ ở chế độ USB Device, trên cặp dây `D+/D-` có 3 trạng thái vật lý quan trọng:
1. **Trạng thái `J` (Trạng thái rảnh — Idle):** `D+ = Cao (~3.3V)` và `D- = Thấp (~0V)`.
2. **Trạng thái `K`:** `D+ = Thấp (~0V)` và `D- = Cao (~3.3V)`.
3. **Trạng thái `SE0` (Single-Ended Zero):** Cả `D+` và `D-` **cùng bị kéo xuống `0V`**!
   - Vì vi phạm quy tắc ngược pha thông thường, `SE0` được dùng làm **tín hiệu điều khiển đặc biệt**:
     - Giữ `SE0` trong khoảng **2 bit-time (~167 ns)** $\rightarrow$ báo **Kết thúc gói tin (`EOP` — End of Packet)**.
     - Giữ `SE0` kéo dài **$\ge 10\text{ ms}$** $\rightarrow$ báo lệnh **`USB Reset`** từ Máy tính xuống thiết bị!

### 1.3. Làm sao Máy tính biết bạn vừa cắm `Pico 2` vào cổng USB?
Khi chưa cắm thiết bị nào, trên bo mạch chủ Máy tính (Host), cả hai chân `D+` và `D-` đều có điện trở kéo xuống đất (`15 kΩ` Pull-down), nên cả hai dây đang ở mức `0V` (`SE0`).

Ngay khoảnh khắc bạn cắm cáp Micro-USB vào `Pico 2` và firmware gọi `tusb_init()`:
- Khối **USB 1.1 PHY** tích hợp sẵn bên trong `RP2350` ([RP-008373-DS-4](../datasheets/RP-008373-DS-4-rp2350-datasheet.pdf) §12.7.1, tr. 1058) đóng công tắc bật một điện trở kéo lên **`1.5 kΩ` nối từ `3.3V` vào dây `D+`**.
- Điện áp trên `D+` nhảy vọt lên cao trong khi `D-` vẫn ở `0V` $\rightarrow$ Đường dây chuyển sang trạng thái **`J`**.
- Bộ điều khiển USB trên Máy tính thấy `D+` lên cao $\rightarrow$ nhận ra ngay: *"À! Có một thiết bị **Full-Speed (`12 Mbps`)** vừa cắm vào!"* (Ngược lại, nếu thiết bị kéo `1.5 kΩ` vào `D-` như chuột/bàn phím đời cũ thì Host biết đó là **Low-Speed `1.5 Mbps`**).

> **Mẹo hay:** Đây chính là lý do trong TinyUSB có khái niệm *"Soft Connect / Soft Disconnect"*: phần mềm trên `Pico 2` có thể ngắt/nối lại USB bằng phần mềm mà không cần rút cáp vật lý, chỉ bằng cách tắt/bật điện trở kéo lên `1.5 kΩ` bên trong PHY!

### 1.4. Mã hóa `NRZI` & `Bit Stuffing` (Khôi phục Clock khi không có dây SCL)
Để đầu thu không bị trôi đồng hồ (clock drift) khi truyền dữ liệu mà không có dây clock riêng:
1. **Mã hóa `NRZI` (Non-Return-to-Zero Inverted):**
   - Bit `0` $\rightarrow$ **Đảo trạng thái** dây (`J` $\leftrightarrow$ `K`).
   - Bit `1` $\rightarrow$ **Giữ nguyên** trạng thái dây.
2. **Vấn đề:** Nếu dữ liệu toàn số `1` (ví dụ `0xFF, 0xFF...`), dây cứ đứng yên ở `J` hoặc `K` suốt hàng chục chu kỳ $\rightarrow$ đầu thu mất xung đồng bộ!
3. **Giải pháp `Bit Stuffing` (Chèn bit độn):** Cứ sau đúng **6 bit `1` liên tiếp**, bộ phát phần cứng tự động **nhét thêm 1 bit `0` giả** vào luồng truyền để ép dây đảo trạng thái (`J` $\leftrightarrow$ `K`) tối thiểu 1 lần. Đầu thu thấy 6 bit `1` liên tiếp sẽ tự động vứt bỏ bit `0` kế tiếp đó!
4. **Phần cứng `RP2350` làm gì cho bạn?** Theo [RP-008373-DS-4](../datasheets/RP-008373-DS-4-rp2350-datasheet.pdf) (§12.7.3.3–12.7.3.5, tr. 1061), khối **SIE (Serial Interface Engine)** của `RP2350` chạy clock `48 MHz` để lấy mẫu quá mức **4× (`4x oversampling`)** cho đường dây `12 Mbps`, và tự động lo 100% việc mã hóa/giải mã `NRZI`, thêm/gỡ `Bit Stuffing`, tính/kiểm tra `CRC5/CRC16`! Lập trình viên C không bao giờ phải tự bit-bang những thứ này.

---

## PHẦN 2: MÔ HÌNH TRUYỀN THÔNG USB — HOST-POLLED, PACKET/TRANSACTION/TRANSFER & ENDPOINTS

### 2.1. Quy tắc tối thượng của USB: "Host hỏi thì Device mới được thưa" (`Host-Polled`)
Khác với `UART` (hai bên thích lúc nào gửi lúc đó) hay `CAN` (nhiều nút tự tranh quyền phát), kiến trúc USB là **Master-Slave tuyệt đối theo thời gian (TDMA / Polling)**:
- **Host (Máy tính)** là ông chủ duy nhất điều khiển toàn bộ bus.
- **Device (`Pico 2`)** hoàn toàn **BỊ ĐỘNG**: ngay cả khi bạn vừa bấm nút `BOOTSEL` hay có dữ liệu FIDO2 cực kỳ khẩn cấp cần gửi lên trình duyệt, `Pico 2` **TUYỆT ĐỐI KHÔNG ĐƯỢC** tự phát tín hiệu lên `D+/D-`!
- Thay vào đó, `Pico 2` chỉ được **xếp sẵn gói tin vào bộ đệm TX** rồi ngồi chờ. Mỗi `1 ms` (tạo thành 1 **USB Frame** đánh dấu bằng gói `SOF — Start of Frame`), Host sẽ tuần tự gửi gói `IN` để hỏi thăm từng Endpoint của từng thiết bị: *"Này Endpoint `0x81`, có gì gửi tôi không?"*. Lúc đó phần cứng `RP2350` mới tự động đẩy gói tin trong bộ đệm lên Host!

### 2.2. Từ Bit lên Khái niệm Truyền thông: `Packet` $\rightarrow$ `Transaction` $\rightarrow$ `Transfer`

```text
[ Transfer ]   (1 cuộc trao đổi logic hoàn chỉnh, ví dụ: gửi 1 lệnh CBOR hoặc đọc Descriptor)
     │
     ├──► [ Transaction 1 ]  (1 lượt hỏi-đáp vật lý tối đa 64 bytes)
     │         ├── 1. Token Packet     (Host -> Device:  IN / OUT / SETUP + Addr + EP)
     │         ├── 2. Data Packet      (1 chiều:         DATA0 / DATA1 + Payload + CRC16)
     │         └── 3. Handshake Packet (Bên nhận -> gửi: ACK / NAK / STALL)
     │
     └──► [ Transaction 2 ]  (Nếu dữ liệu > 64B thì chia nhiều Transaction nối tiếp)
```

**Giải thích các gói (`Packet`) quan trọng bạn sẽ nghe rất nhiều khi debug:**
- **Token Packet (luôn do Host phát):**
  - `OUT`: *"Ê Thiết bị X, Endpoint Y, chuẩn bị nhận dữ liệu từ tao (Host) nhé!"*
  - `IN`: *"Ê Thiết bị X, Endpoint Y, có dữ liệu gì thì gửi lên cho tao (Host) đi!"*
  - `SETUP`: Token đặc biệt mở đầu lệnh cấu hình trên Endpoint 0.
- **Data Packet (`DATA0` / `DATA1`):** Chứa dữ liệu thật (0 đến 64 bytes ở Full-Speed) + mã kiểm lỗi `CRC-16`. Hai cờ `DATA0` và `DATA1` luân phiên đổi chiều (`0 -> 1 -> 0 -> 1...`) sau mỗi lần giao dịch thành công để tránh trường hợp bị mất gói `ACK` làm bên gửi truyền lại mà bên nhận tưởng là gói mới (chống lặp gói).
- **Handshake Packet (Trả lời tức thì trong vài micro-giây bằng phần cứng):**
  - `ACK`: *"Tôi đã nhận đủ, CRC đúng 100%!"*
  - `NAK`: *"Tôi chưa có dữ liệu gửi lên (nếu là IN), hoặc bộ đệm nhận của tôi đang bận (nếu là OUT). Lát nữa Host hỏi lại nhé!"* $\rightarrow$ **Cực kỳ bình thường trên USB!** (Ví dụ khi bạn chưa làm gì với khóa FIDO2, `Pico 2` trả `NAK` hàng trăm lần mỗi giây mỗi khi Host poll `EP 0x81`, không hề tốn CPU của `RP2350` vì phần cứng SIE tự trả `NAK`!)
  - `STALL`: *"Lệnh này không hợp lệ / Endpoint đang bị kẹt lỗi!"*

### 2.3. Bốn loại truyền tải (`Transfer Type`) trong USB 2.0
Hãy hình dung dây cáp USB giống như một lịch trình xe buýt chia theo từng lát thời gian đúng **`1 ms`** (gọi là **1 USB Frame**, mở đầu bằng gói **`SOF`** — *Start of Frame*):

```text
|<─────────────────────────── 1 USB Frame (1 ms) ───────────────────────────>|
┌─────┬──────────────────────┬────────────────────┬──────────────────────────┐
│ SOF │  Isochronous +       │  Control           │  Bulk                    │
│     │  Interrupt (đặt chỗ) │  (ưu tiên cấu hình)│  (ăn hết phần rảnh thừa) │
└─────┴──────────────────────┴────────────────────┴──────────────────────────┘
```

USB 2.0 chia mọi giao dịch thành **4 loại Transfer** phục vụ 4 nhu cầu khác nhau. Dự án của chúng ta sử dụng **3 trên 4 loại**:

| Loại Transfer | Gói tin trong 1 lần giao tiếp | Kích thước gói tối đa (Full-Speed) | Đảm bảo độ trễ & Gửi lại? | Ai dùng trong dự án `rp2350-ctap2-key`? |
| :--- | :--- | :--- | :--- | :--- |
| **Control** | 3 pha: `SETUP` $\rightarrow$ (`DATA`) $\rightarrow$ `STATUS` | `8 / 16 / 32 / 64 B` (ta dùng `64 B`) | Ưu tiên cấu hình; **Có** CRC & gửi lại | **`EP 0`** — Dùng lúc cắm dây (`Enumeration`), nhận lệnh `SET_LINE_CODING` của CDC |
| **Interrupt** | 1 pha: `Token` $\rightarrow$ `Data` $\rightarrow$ `Handshake` | `1..64 B` (ta dùng `64 B`) | **Đặt lịch cố định** mỗi `bInterval` ms (`2 ms`); **Có** gửi lại | **`HID FIDO2`** (`EP 0x01`, `0x81`) & **`CDC Notification`** (`EP 0x82`) |
| **Bulk** | 1 pha: `Token` $\rightarrow$ `Data` $\rightarrow$ `Handshake` (bắn liên tiếp nhiều gói) | `8 / 16 / 32 / 64 B` (ta dùng `64 B`) | Dùng băng thông thừa (không cam kết trễ cứng); **Có** gửi lại | **`CDC Data`** (`EP 0x03`, `0x83`) — In log & CLI debug qua Serial ảo |
| **Isochronous** | 1 pha cụt: `Token` $\rightarrow$ `Data` (**không Handshake**) | Tới `1023 B` | Đặt lịch mỗi `1 ms`; **KHÔNG** gửi lại khi lỗi | *(Không dùng — chỉ dành cho Loa/Micro/Webcam USB)* |

#### 1. `Control Transfer` — Giao dịch 3 pha chuẩn mực (`EP 0`)
Dùng để gửi lệnh điều khiển có cấu trúc (`Enumeration`, xin Descriptor, cài thông số CDC). Luôn gồm **3 giai đoạn (Stages)** nối tiếp:
1. **Setup Stage** *(bắt buộc, đúng 8 bytes lệnh)*: Host báo cho `Pico 2` biết mình yêu cầu gì.
2. **Data Stage** *(tùy chọn — 0, 1 hoặc nhiều gói)*: Truyền dữ liệu theo chiều yêu cầu (`IN` hoặc `OUT`), luân phiên `DATA1` $\rightarrow$ `DATA0` $\rightarrow$ `DATA1`...
3. **Status Stage** *(bắt buộc — gói 0 byte `ZLP` đi theo chiều NGƯỢC LẠI)*: Chốt xác nhận toàn bộ lệnh đã hoàn tất.

*Ví dụ thực tế trong dự án — Máy tính đọc `Configuration Descriptor` (107 bytes) từ `Pico 2`:*
```text
[Pha 1 - SETUP]   Host ──(SETUP: Addr, EP0)──► Pico 2
                  Host ──(DATA0: 8B lệnh GET_DESCRIPTOR Config, len=107)──► Pico 2
                  Host ◄──(ACK)── Pico 2

[Pha 2 - DATA]    (Gói 1/2 - 64 bytes đầu)
                  Host ──(IN: Addr, EP0)──► Pico 2
                  Host ◄──(DATA1: 64 bytes đầu của s_desc_configuration)── Pico 2
                  Host ──(ACK)──► Pico 2

                  (Gói 2/2 - 43 bytes còn lại)
                  Host ──(IN: Addr, EP0)──► Pico 2
                  Host ◄──(DATA0: 43 bytes cuối)── Pico 2
                  Host ──(ACK)──► Pico 2

[Pha 3 - STATUS]  (Chiều ngược lại: OUT 0 byte để Host chốt "Tôi nhận đủ rồi!")
                  Host ──(OUT: Addr, EP0)──► Pico 2
                  Host ──(DATA1: 0 bytes)──► Pico 2
                  Host ◄──(ACK)── Pico 2
```

#### 2. `Interrupt Transfer` — 1 pha gọn nhẹ, có lịch hẹn cố định (`HID FIDO2` `EP 0x01 / 0x81`)
Chỉ có **1 Transaction** gồm 3 gói `Token` $\rightarrow$ `Data` $\rightarrow$ `Handshake`. Host cam kết hỏi đều đặn mỗi `bInterval` ms (`2 ms` trong [01B_HUONG_DAN_BUOC_1_3_USB_COMPOSITE.md](./01B_HUONG_DAN_BUOC_1_3_USB_COMPOSITE.md#L162)).

*Ví dụ thực tế trong dự án (2 chiều độc lập):*
```text
--- Chiều OUT (EP 0x01): Trình duyệt gửi 1 gói CTAPHID 64B xuống Pico 2 ---
Host ──(OUT: Addr, EP 1)──► Pico 2
Host ──(DATA0: 64 bytes CTAPHID)──► Pico 2
Host ◄──(ACK)── Pico 2          (Nếu bộ đệm Pico 2 đang bận -> trả NAK, 2ms sau Host gửi lại)

--- Chiều IN (EP 0x81): Host định kỳ 2 ms hỏi thăm Pico 2 ---
[Khi chưa bấm nút / chưa có phản hồi]
Host ──(IN: Addr, EP 1)──► Pico 2
Host ◄──(NAK)── Pico 2          (Không có gói Data! Phần cứng SIE RP2350 tự trả NAK ngay)

[2ms sau, khi Pico 2 đã xếp gói KEEPALIVE hoặc phản hồi 64B vào EP 0x81]
Host ──(IN: Addr, EP 1)──► Pico 2
Host ◄──(DATA1: 64 bytes CTAPHID)── Pico 2
Host ──(ACK)──► Pico 2
```
*(Ghi chú: Một thông điệp CTAP2 > 64B ở tầng USB vẫn chỉ là nhiều lần Interrupt Transfer 64B độc lập; việc cắt/ghép chúng do tầng `CTAPHID` ở Bước 1.4 đảm nhiệm.)*

> **Hiểu lầm phổ biến nhất về "Interrupt Transfer":**
> Cái tên *Interrupt* KHÔNG có nghĩa là Device chủ động ngắt được Host đâu nhé! Device vẫn phải chờ Host poll. Ý nghĩa thực sự của nó là: **Host hứa với Device rằng cứ mỗi `bInterval` ms (ví dụ `2 ms` với FIDO2 của ta), Host sẽ chắc chắn dành 1 slot gọi thăm Endpoint đó**, nên độ trễ phản hồi không bao giờ bị các thiết bị Bulk (như USB Copy file) chiếm hết băng thông làm chậm trễ!

#### 3. `Bulk Transfer` — Cấu trúc giống `Interrupt`, chạy theo băng thông rảnh (`CDC Serial` `EP 0x03 / 0x83`)
Xét từng Transaction trên dây, `Bulk` cũng là `Token` $\rightarrow$ `Data` $\rightarrow$ `Handshake`. Nhưng khác `Interrupt` ở 2 điểm:
1. **Không hẹn lịch `bInterval`:** Chỉ chạy ở phần rảnh cuối mỗi frame `1 ms`, nhưng khi bus rảnh thì được **bắn liên tiếp nhiều gói `64B` trong cùng `1 ms`** (~1 MB/s trên Full-Speed), nhanh hơn nhiều so với `Interrupt` (tối đa 1 gói `64B` mỗi `bInterval` ms).
2. **Kết thúc luồng bằng Short Packet hoặc `ZLP`:**

*Ví dụ thực tế — `usb_cdc_printf()` đẩy 1 dòng log dài **150 bytes** lên Terminal PC qua `EP 0x83 (IN)`:*
```text
(Trong cùng 1ms nếu bus rảnh, Host hỏi liên tiếp 3 lần)
Lần 1: Host ──(IN EP3)──► Pico 2 ──(DATA0: 64 bytes đầu)──► Host ──(ACK)──► Pico 2
Lần 2: Host ──(IN EP3)──► Pico 2 ──(DATA1: 64 bytes tiếp)─► Host ──(ACK)──► Pico 2
Lần 3: Host ──(IN EP3)──► Pico 2 ──(DATA0: 22 bytes cuối)─► Host ──(ACK)──► Pico 2
       ▲ Vì 22 < 64B (Short Packet), Host hiểu ngay: "À, kết thúc 1 đợt truyền rồi!"
```
*(Nếu chuỗi log dài đúng bội số của 64, ví dụ **128 bytes**, `TinyUSB` sẽ tự gửi thêm 1 gói **0 byte (`ZLP` — Zero-Length Packet)** để báo hết dữ liệu.)*

#### 4. `Isochronous Transfer` — Chỉ 2 gói, **KHÔNG Handshake** (Dự án **KHÔNG** dùng)
Cắt bỏ hoàn toàn bước `ACK/NAK` để giữ đúng nhịp thời gian thực cho Audio/Video (sai CRC thì bỏ qua gói đó luôn, không gửi lại):
```text
Host ──(IN hoặc OUT: Addr, EP)──► Device
Host ◄══(DATA0: tối đa 1023 bytes)══► Device   (HẾT! Không có ACK, không có NAK!)
```
*Tuyệt đối không dùng cho FIDO2 hay Serial vì mất 1 bit là hỏng chữ ký số!*

> **Tin vui khi viết code trên `RP2350`:** Toàn bộ các gói `SOF`, `Token`, `DATA0/DATA1`, `CRC16`, `ACK/NAK` ở trên đều do phần cứng **SIE** của `RP2350` ([RP-008373-DS-4](../datasheets/RP-008373-DS-4-rp2350-datasheet.pdf) §12.7.3.5, tr. 1061) và **`TinyUSB`** tự xử lý! Bạn chỉ cần khai báo đúng loại Transfer trong `usb_descriptors.c` (`TUD_HID_INOUT_DESCRIPTOR` chọn Interrupt, `TUD_CDC_DESCRIPTOR` chọn Bulk) và đọc/ghi payload qua API TinyUSB.

### 2.4. `Endpoint (EP)` & Quy ước Bit 7 (`0x00` vs `0x80`)
Nếu sợi cáp USB là một đường cao tốc nối Máy tính và `Pico 2`, thì **Endpoint** là từng **cổng tiếp nhận / xuất hàng riêng biệt** bên trong con chip `RP2350`.

**Quy tắc vàng (LUÔN LẤY MÁY TÍNH / HOST LÀM GỐC):**
- Địa chỉ Endpoint là 1 byte `uint8_t`:
  ```text
  Bit:  [  7  ] [ 6  5  4 ] [ 3  2  1  0 ]
         Chiều   Dự phòng (0)  Số Endpoint (0..15)
  ```
  - **Bit 7 = `0` (`OUT`)** $\rightarrow$ Dữ liệu đi **RA khỏi Host** (*Host $\rightarrow$ Pico 2*). Ví dụ: `0x01`, `0x03`.
  - **Bit 7 = `1` (`IN` = `0x80`)** $\rightarrow$ Dữ liệu đi **VÀO Host** (*Pico 2 $\rightarrow$ Host*). Ví dụ: `0x81 = 0x80 | 1`, `0x82 = 0x80 | 2`, `0x83 = 0x80 | 3`.

**Bảng quy hoạch toàn bộ 6 Endpoints trong dự án của chúng ta (`usb_descriptors.c`):**

| Địa chỉ Hex | Số EP & Chiều | Loại Transfer | Max Packet Size | `bInterval` | Thuộc Interface nào & Vai trò thực tế |
| :--- | :--- | :--- | :--- | :--- | :--- |
| **`0x00` / `0x80`** | `EP 0` (2 chiều) | `Control` | `64 B` | - | Mặc định mọi thiết bị USB: Cấu hình lúc mới cắm dây |
| **`0x01`** | `EP 1 OUT` | `Interrupt` | `64 B` | `2 ms` | **`ITF 0 (HID FIDO2)`**: Nhận lệnh `CTAPHID` 64B từ trình duyệt xuống `Pico 2` |
| **`0x81`** | `EP 1 IN` | `Interrupt` | `64 B` | `2 ms` | **`ITF 0 (HID FIDO2)`**: Gửi phản hồi `CTAPHID` / `KEEPALIVE` 64B lên trình duyệt |
| **`0x82`** | `EP 2 IN` | `Interrupt` | `8 B` | `16 ms` | **`ITF 1 (CDC Control)`**: Báo trạng thái đường dây Serial ảo (DCD/DSR) lên PC |
| **`0x03`** | `EP 3 OUT` | `Bulk` | `64 B` | `0` (Bulk bỏ qua) | **`ITF 2 (CDC Data)`**: Nhận ký tự bạn gõ từ Terminal (`minicom`/`PuTTY`) xuống `Pico 2` |
| **`0x83`** | `EP 3 IN` | `Bulk` | `64 B` | `0` (Bulk bỏ qua) | **`ITF 2 (CDC Data)`**: Đẩy log debug `usb_cdc_printf()` từ `Pico 2` lên Terminal PC |

---

## PHẦN 3: QUÁ TRÌNH "ĐIỂM DANH" (`USB ENUMERATION`) & CÂY 5 LOẠI DESCRIPTOR

Ngay khi bạn cắm `Pico 2` vào máy tính, trước khi bất kỳ byte dữ liệu FIDO2 hay CDC nào được trao đổi, Windows/Linux và `Pico 2` sẽ tự động thực hiện màn hỏi-đáp gọi là **Enumeration (Đánh số & Khai báo cấu hình)**.

### 3.1. Kịch bản 8 bước khi cắm cáp USB (Từ `0V` tới `tud_mount_cb()`)

```text
  HOST (Windows / Linux)                              DEVICE (RP2350 + TinyUSB)
  ──────────────────────                              ─────────────────────────
  1. Thấy D+ kéo lên 3.3V (qua 1.5kΩ) ◄────────────── Bật USB PHY khi gọi tusb_init()
  2. Gửi USB Reset (SE0 >= 10ms)      ──────────────► Về trạng thái mặc định (Địa chỉ = 0)
  3. GET_DESCRIPTOR (Device, 8B đầu)  ──────────────► Trả 8B đầu -> Host biết EP0 = 64B
  4. Reset lại + SET_ADDRESS (addr=N) ──────────────► Từ nay mọi gói phải mang Addr = N
  5. GET_DESCRIPTOR (Device, đủ 18B)  ──────────────► Gọi tud_descriptor_device_cb()
  6. GET_DESCRIPTOR (Config, 9B đầu)  ──────────────► Đọc wTotalLength = 107 bytes
     GET_DESCRIPTOR (Config, đủ 107B) ──────────────► Gọi tud_descriptor_configuration_cb()
  7. GET_DESCRIPTOR (Strings 0..5)    ──────────────► Gọi tud_descriptor_string_cb()
     GET_DESCRIPTOR (HID Report, 34B) ──────────────► Gọi tud_hid_descriptor_report_cb()
  8. SET_CONFIGURATION (config = 1)   ──────────────► TinyUSB gọi tud_mount_cb()!
     ► OS nạp driver: hidraw/FIDO2 + cdc_acm (/dev/ttyACM0 hoặc COMx)
```

*(Lưu ý thú vị ở Bước 6: Vì sao Host phải xin `Configuration Descriptor` tận 2 lần? Bởi vì `Configuration Header` luôn cố định **9 bytes**, nhưng tổng độ dài của cả cây phía sau nó — gồm bao nhiêu Interface, bao nhiêu Endpoint — thì mỗi thiết bị mỗi khác! Nên Host xin 9 bytes đầu trước để đọc trường `wTotalLength` (= 107 bytes), rồi cấp đúng bộ nhớ 107 bytes và xin lại lần thứ 2 để lấy trọn bộ!)*

### 3.2. Sơ đồ cây Descriptor của Thiết bị Composite (`rp2350-ctap2-key`)

Một thiết bị muốn gộp nhiều chức năng trên cùng 1 dây cáp USB gọi là **Composite Device**. Cây cấu hình trong `src/bsp/usb_descriptors.c` được tổ chức theo cấu trúc cha-con như sau:

```text
1. Device Descriptor (18 bytes) — bDeviceClass=0xEF, bDeviceSubClass=0x02, bDeviceProtocol=0x01 (IAD)
   │   ├── iManufacturer = 1 ──► String[1]: "RP2350 Embedded Security Lab"
   │   ├── iProduct      = 2 ──► String[2]: "RP2350 CTAP2 FIDO2 Security Key"
   │   └── iSerialNumber = 3 ──► String[3]: "<16 ký tự Unique ID từ Flash>"
   │
   └── 2. Configuration Descriptor #1 (9 bytes, wTotalLength = 107 bytes, MaxPower = 100 mA)
           │
           ├──► [Chức năng A: FIDO2 Security Key — Tổng 32 bytes]
           │      ├── Interface 0 (9B): Class = 0x03 (HID), Protocol = 0 (None), 2 Endpoints
           │      ├── HID Class Descriptor (9B): USB HID v1.11, Report Desc Length = 34 bytes
           │      │      └──► (Lấy riêng qua EP0): HID Report Descriptor (34 bytes: 0xF1D0)
           │      ├── Endpoint OUT 0x01 (7B): Interrupt, 64B, bInterval = 2 ms
           │      └── Endpoint IN  0x81 (7B): Interrupt, 64B, bInterval = 2 ms
           │
           └──► [Chức năng B: Cổng Serial ảo CDC ACM — Tổng 66 bytes]
                  ├── IAD (8B): "Gom chung ITF 1 và ITF 2 thành 1 thiết bị CDC duy nhất!"
                  ├── Interface 1 (9B): Class = 0x02 (CDC Control), SubClass = 0x02 (ACM), 1 EP
                  ├── CDC Functional Descriptors (5 + 5 + 4 + 5 = 19B): Header, Call, ACM, Union
                  ├── Endpoint IN  0x82 (7B): Interrupt, 8B, bInterval = 16 ms (Notification)
                  ├── Interface 2 (9B): Class = 0x0A (CDC Data), 2 Endpoints
                  ├── Endpoint OUT 0x03 (7B): Bulk, 64B (PC -> Pico 2)
                  └── Endpoint IN  0x83 (7B): Bulk, 64B (Pico 2 -> PC)
```

Kiểm tra phép cộng độ dài (đối chiếu trực tiếp với `/home/nekonyann/pico-sdk/lib/tinyusb/src/device/usbd.h#L206-L290`):
$$9\ (\text{Config}) + 32\ (\text{HID IN/OUT}) + 66\ (\text{CDC}) = 107\text{ bytes}$$

### 3.3. Giải mã từng trường "khó hiểu" trong `usb_descriptors.c`

#### A. Trong `Device Descriptor` (`tusb_desc_device_t`, 18 bytes)
- **`bcdUSB = 0x0200U`**: Chuẩn USB 2.0 viết dưới dạng **BCD (Binary Coded Decimal)** — mỗi 4 bit là một chữ số thập phân: `0x02` = `2`, `0x00` = `.00` $\rightarrow$ USB `2.00`. Tương tự `bcdDevice = 0x0100U` nghĩa là firmware thiết bị phiên bản `1.00`.
- **`idVendor = 0x2E8AU` & `idProduct = 0x4025U`**:
  - `VID 0x2E8A` là Vendor ID chính thức của Raspberry Pi.
  - `PID 0x4025` là mã sản phẩm tự chọn dùng trong phòng lab/học tập cho khóa bảo mật này (khi thương mại hóa thật phải xin PID từ tổ chức USB-IF hoặc Raspberry Pi).
- **Bộ ba "thần thánh" cho Composite + CDC trên Windows (`0xEF / 0x02 / 0x01`):**
  - `bDeviceClass = 0xEF` (`TUSB_CLASS_MISC`)
  - `bDeviceSubClass = 0x02` (`MISC_SUBCLASS_COMMON`)
  - `bDeviceProtocol = 0x01` (`MISC_PROTOCOL_IAD`)
  - **Tại sao bắt buộc phải viết bộ ba này?** Hãy tưởng tượng HID chiếm `ITF 0`, còn cổng Serial CDC lại cần tới **2 Interfaces (`ITF 1` và `ITF 2`)** đi cặp với nhau. Nếu để `bDeviceClass = 0x00` (như thiết bị thông thường), hệ điều hành Windows sẽ nhìn thấy 3 Interface độc lập và **không đọc khối IAD (`Interface Association Descriptor`)** bên dưới! Hậu quả là Windows coi `ITF 1` và `ITF 2` là 2 thiết bị rời rạc bị hỏng $\rightarrow$ **hiện dấu chấm than vàng trong Device Manager** và không tạo được cổng `COM`! Bộ ba `0xEF / 0x02 / 0x01` là mật hiệu báo cho OS: *"Trong Configuration của tôi có dùng IAD để gom nhóm các Interface liên quan với nhau, hãy đọc IAD!"*.
- **`iManufacturer = 1`, `iProduct = 2`, `iSerialNumber = 3`**: Đây **KHÔNG** phải độ dài chuỗi, mà là **chỉ số (index)** trỏ vào mảng `s_string_desc_arr[]`. Nếu điền `0`, thiết bị không có chuỗi đó.

#### B. Trong `Configuration Descriptor` (3 macro của TinyUSB trong `usbd.h`)
1. `TUD_CONFIG_DESCRIPTOR(config_num, _itfcount, _stridx, _total_len, _attribute, _power_ma)` ([usbd.h#L209-L210](/home/nekonyann/pico-sdk/lib/tinyusb/src/device/usbd.h#L209-L210)):
   - TinyUSB tự bật bit 7 (`TU_BIT(7) = 0x80`, bắt buộc theo chuẩn USB 2.0) vào `_attribute` và tự chia `_power_ma / 2` (vì trường `bMaxPower` trong chuẩn USB lưu theo đơn vị **bước `2 mA`** — muốn xin tối đa `100 mA` thì byte ghi ra dây là `50`, tối đa `250 * 2 = 500 mA` cho USB 2.0!).
2. `TUD_HID_INOUT_DESCRIPTOR(_itfnum, _stridx, _boot_protocol, _report_desc_len, _epout, _epin, _epsize, _ep_interval)` ([usbd.h#L282-L290](/home/nekonyann/pico-sdk/lib/tinyusb/src/device/usbd.h#L282-L290)):
   - Truyền `_boot_protocol = HID_ITF_PROTOCOL_NONE` (`0`) vì FIDO2 **không phải** bàn phím (`1`) hay chuột (`2`) dùng trong màn hình BIOS Boot.
   - `_ep_interval = 2U`: Yêu cầu Host poll cứ mỗi **2 ms** (đủ nhanh để phản hồi CTAP2 tức thì mà không làm nghẽn bus USB).
3. `TUD_CDC_DESCRIPTOR(_itfnum, _stridx, _ep_notif, _ep_notif_size, _epout, _epin, _epsize)` ([usbd.h#L221-L241](/home/nekonyann/pico-sdk/lib/tinyusb/src/device/usbd.h#L221-L241)):
   - Macro này tự động chiếm **2 số Interface liên tiếp**: `_itfnum` (`ITF_NUM_CDC_CTRL = 1`) và `_itfnum + 1` (`ITF_NUM_CDC_DATA = 2`), đồng thời tự chèn **8-byte IAD** ở ngay đầu để gắn kết hai Interface này!

#### C. Định dạng `UTF-16LE` trong `String Descriptor`
Trong chuẩn USB, mọi chuỗi chữ (Tên hãng, Tên sản phẩm, Serial Number) **không gửi dạng ASCII 1 byte/ký tự**, mà gửi dạng **UTF-16LE (2 bytes/ký tự)**. Cấu trúc mảng `uint16_t s_desc_str[]` trả về từ `tud_descriptor_string_cb()`:
- `s_desc_str[0]` (2 byte header đầu):
  - Byte thấp = Tổng độ dài cả gói tính theo byte = `2 + 2 * chr_count`.
  - Byte cao = Mã loại Descriptor = `0x03` (`TUSB_DESC_STRING`).
  - Đó là lý do trong code mẫu ở [Bài 01B](./01B_HUONG_DAN_BUOC_1_3_USB_COMPOSITE.md#L259) có biểu thức:
    ```c
    s_desc_str[0] = (uint16_t)(((uint16_t)TUSB_DESC_STRING << 8U) | (2U * (uint16_t)chr_count + 2U));
    ```
- `s_desc_str[1 ... chr_count]`: Mỗi ký tự ASCII `char` được ép lên `uint16_t` (ví dụ `'A' = 0x41` trở thành `0x0041`, gửi ra dây theo thứ tự Little-Endian là `0x41, 0x00`).
- Riêng `index == 0`: Trả về danh sách LangID hỗ trợ — `0x0409` là mã chuẩn của **English (United States)**.

---

## PHẦN 4: GIẢI PHẪU TỪNG BIT & BYTE CỦA `HID REPORT DESCRIPTOR` (34 BYTES FIDO2 `0xF1D0`)

Đây thường là đoạn "đáng sợ" nhất trong `usb_descriptors.c`, bởi vì trông nó giống một đống mã máy vô nghĩa! Thực chất, theo chuẩn **USB HID 1.11 Specification**, nó là một **ngôn ngữ mô tả dữ liệu siêu gọn (Bytecode)** gồm các **Item (Mục)** ghép nối tiếp nhau.

### 4.1. Công thức giải mã 1 byte đầu (`Prefix Byte`) của mỗi Short Item
Mọi mục ngắn (Short Item) đều bắt đầu bằng **1 byte Prefix** chia làm 3 mảnh bit, theo sau là `0`, `1`, `2` hoặc `4` bytes dữ liệu viết theo thứ tự **Little-Endian (byte thấp đứng trước)**:

```text
  Bit:    [ 7   6   5   4 ] [  3   2  ] [  1   0  ]
  Ý nghĩa:      bTag           bType       bSize
           (Tên lệnh gì?)   (Thuộc nhóm?) (Mấy byte data?)
```

- **`bSize` (2 bit thấp `[1:0]`):** Quy định số byte dữ liệu đi theo ngay sau Prefix:
  - `00` (`0`) $\rightarrow$ **0 byte** dữ liệu
  - `01` (`1`) $\rightarrow$ **1 byte** dữ liệu
  - `10` (`2`) $\rightarrow$ **2 bytes** dữ liệu (Little-Endian)
  - `11` (`3`) $\rightarrow$ **4 bytes** dữ liệu (Little-Endian)
- **`bType` (2 bit giữa `[3:2]`):**
  - `00` (`0`) = **Main Item** — Lệnh chính tạo cấu trúc (`Collection`, `End Collection`, `Input`, `Output`, `Feature`).
  - `01` (`1`) = **Global Item** — Thiết lập trạng thái chung, **có hiệu lực xuyên suốt** cho mọi `Main Item` phía sau cho tới khi bị ghi đè (`Usage Page`, `Logical Min/Max`, `Report Size`, `Report Count`).
  - `10` (`2`) = **Local Item** — Thiết lập nhãn cục bộ, **chỉ gắn cho 1 `Main Item` kế tiếp** rồi tự xóa (`Usage`).

> **Thử tự tay giải mã dòng đầu tiên `0x06, 0xD0, 0xF1`:**
> - Tách nhị phân byte Prefix `0x06`: `0000` (`bTag = 0`), `01` (`bType = 1` = Global), `10` (`bSize = 2` = 2 bytes data).
> - Trong bảng Global Item, `bTag = 0` chính là **`Usage Page`**.
> - Đọc 2 bytes dữ liệu Little-Endian phía sau (`0xD0` rồi tới `0xF1`) $\rightarrow$ ghép lại thành **`0xF1D0`** (Mã trang dành riêng cho **FIDO Alliance**!).

### 4.2. Chi tiết cực hay để ăn điểm bảo vệ đồ án: Tại sao `255` phải viết thành `0x26, 0xFF, 0x00` (3 bytes) thay vì `0x25, 0xFF` (2 bytes)?
- Ở dòng `Logical Maximum`: `0x26` (`bTag = 2`, `bType = 1` Global, `bSize = 2`) đi kèm **2 bytes `0xFF, 0x00` (`0x00FF = +255`)**.
- **Tại sao không viết 1 byte là `0x25, 0xFF`?**
  Vì chuẩn USB HID 1.11 quy định dữ liệu của `Logical Minimum` và `Logical Maximum` là **số nguyên CÓ DẤU (Signed Two's Complement)**!
  - Nếu bạn chỉ đưa 1 byte `0xFF`, trình phân tích HID của Windows/Linux sẽ hiểu đó là **`-1`** (nhỏ hơn `Logical Minimum = 0` $\rightarrow$ Descriptor lỗi, thiết bị bị từ chối!).
  - Để biểu diễn số dương **`+255`**, bit dấu (bit cao nhất) phải bằng `0`, nên bắt buộc phải nâng lên **16-bit có dấu `0x00FF`**, viết theo Little-Endian thành `0xFF, 0x00`!

### 4.3. Bảng giải mã trọn vẹn 34 bytes của FIDO2 CTAPHID

| STT | Hex Bytes | Prefix Binary (`bTag \| bType \| bSize`) | Tên HID Item & Giá trị | Giải thích dễ hiểu |
| :-: | :--- | :--- | :--- | :--- |
| 1 | `0x06, 0xD0, 0xF1` | `0000 \| 01 \| 10` | `Usage Page (0xF1D0)` | Thiết bị thuộc nhóm **FIDO Alliance** (không phải Mouse/Keyboard) |
| 2 | `0x09, 0x01` | `0000 \| 10 \| 01` | `Usage (0x01)` | Loại thiết bị cụ thể trong trang FIDO: **CTAPHID Authenticator** |
| 3 | `0xA1, 0x01` | `1010 \| 00 \| 01` | `Collection (Application)` | Mở ngoặc `{` gom nhóm thành 1 thiết bị HID hoàn chỉnh |
| 4 | `0x09, 0x20` | `0000 \| 10 \| 01` | `Usage (0x20)` | Dán nhãn cho trường tiếp theo: **Input Report Data (`IN`)** |
| 5 | `0x15, 0x00` | `0001 \| 01 \| 01` | `Logical Minimum (0)` | Giá trị nhỏ nhất mỗi phần tử là `0` |
| 6 | `0x26, 0xFF, 0x00` | `0010 \| 01 \| 10` | `Logical Maximum (255)` | Giá trị lớn nhất mỗi phần tử là `255` (phải dùng 2 bytes để tránh dấu âm) |
| 7 | `0x75, 0x08` | `0111 \| 01 \| 01` | `Report Size (8)` | Mỗi phần tử rộng **8 bits (1 byte)** |
| 8 | `0x95, 0x40` | `1001 \| 01 \| 01` | `Report Count (64)` | Có tổng cộng **`0x40 = 64` phần tử** $\rightarrow$ Tổng = **64 bytes** |
| 9 | `0x81, 0x02` | `1000 \| 00 \| 01` | `Input (Data, Var, Abs)` | Đóng gói tất cả Global/Local trên thành 1 gói **IN** (`Pico 2 -> PC`) 64B |
| 10 | `0x09, 0x21` | `0000 \| 10 \| 01` | `Usage (0x21)` | Dán nhãn mới cho trường tiếp theo: **Output Report Data (`OUT`)** |
| 11 | `0x15, 0x00` | `0001 \| 01 \| 01` | `Logical Minimum (0)` | *(Lặp lại cho rõ ràng: Min = 0)* |
| 12 | `0x26, 0xFF, 0x00` | `0010 \| 01 \| 10` | `Logical Maximum (255)` | *(Max = 255)* |
| 13 | `0x75, 0x08` | `0111 \| 01 \| 01` | `Report Size (8)` | *(8 bits/phần tử)* |
| 14 | `0x95, 0x40` | `1001 \| 01 \| 01` | `Report Count (64)` | *(64 phần tử = 64 bytes)* |
| 15 | `0x91, 0x02` | `1001 \| 00 \| 01` | `Output (Data, Var, Abs)` | Tạo 1 gói **OUT** (`PC -> Pico 2`) đúng **64 bytes** |
| 16 | `0xC0` | `1100 \| 00 \| 00` | `End Collection` | Đóng ngoặc `}` kết thúc thiết bị |

*(Cộng lại: `3 + 2 + 2 + 2 + 2 + 3 + 2 + 2 + 2 + 2 + 2 + 3 + 2 + 2 + 2 + 1 = 34 bytes`! Vì trong bảng trên KHÔNG có lệnh `Report ID (0x85)`, nên trên đường truyền sẽ không bị chèn thêm byte Report ID ở đầu — toàn bộ 64 bytes đều dành cho khung `CTAPHID`, và trong code TinyUSB ta luôn truyền `report_id = 0U` khi gọi `tud_hid_report(0U, ...)`.)*

---

## PHẦN 5: USB CDC ACM (CỔNG `COM` / `/dev/ttyACM0` ẢO) HOẠT ĐỘNG THẾ NÀO?

1. **Tại sao CDC lại tốn tới 2 Interfaces (`ITF 1` + `ITF 2`)?**
   - **Interface 1 (`CDC Control`, class `0x02`, subclass `0x02 ACM` — Abstract Control Model):** Dùng để giả lập các dây điều khiển của cổng RS-232 ngày xưa như tốc độ Baud, Parity, tín hiệu `DTR` (Data Terminal Ready), `RTS` qua `EP0` Control và báo trạng thái qua `EP 0x82` Interrupt.
   - **Interface 2 (`CDC Data`, class `0x0A`):** Chỉ chứa 2 đường ống Bulk (`EP 0x03` OUT và `EP 0x83` IN) để đẩy dòng ký tự ASCII thô tốc độ cao giữa terminal trên máy tính và `Pico 2`.
2. **Tại sao bạn chọn `115200` hay `9600` baud trong `minicom`/`PuTTY` thì chữ trên USB CDC vẫn chạy nhanh như nhau?**
   - Vì giữa `Pico 2` và Máy tính **không hề có dây UART vật lý nào** — tất cả đều chạy trực tiếp qua đường **USB 12 Mbps Bulk**! Giá trị `115200` mà Terminal gửi xuống qua lệnh `SET_LINE_CODING` chỉ thực sự có ý nghĩa nếu con `RP2350` làm cầu USB-to-UART chuyển tiếp ra chân TX/RX bên ngoài. Trong dự án của ta, `TinyUSB` nhận và lưu thông số đó cho đúng thủ tục, còn dữ liệu truyền ở tốc độ tối đa của USB Bulk!
3. **Tại sao trong code CDC phải kiểm tra `tud_cdc_connected()`?**
   - Khi chưa có phần mềm Terminal nào mở cổng `/dev/ttyACM0` (hoặc `COMx`), đường tín hiệu ảo **`DTR` (Data Terminal Ready)** vẫn bằng `0` $\rightarrow$ `tud_cdc_connected()` trả về `false`.
   - Nếu `Pico 2` cứ cố gọi `tud_cdc_write()` khi chưa mở Terminal, bộ đệm TX FIFO (`256 bytes`) nhanh chóng bị lấp đầy và dữ liệu cũ bị kẹt hoặc mất. Kiểm tra `if (!tud_cdc_connected()) { return; }` giúp bỏ qua việc ghi log một cách an toàn cho tới khi bạn mở Terminal (khi đó OS kéo `DTR = 1` và `tud_cdc_connected()` lập tức trở thành `true`).

---

## PHẦN 6: KIẾN TRÚC PHẦN CỨNG USB TRÊN `RP2350` & CÁCH `TINYUSB` NỐI VỚI CODE C CỦA BẠN

Dựa theo tài liệu chính thức [RP-008373-DS-4-rp2350-datasheet.pdf](../datasheets/RP-008373-DS-4-rp2350-datasheet.pdf) (§12.7 USB, tr. 1058–1061 / PDF tr. 1059–1062), đường đi của 1 gói dữ liệu từ sợi cáp USB vào tới code `CTAPHID` của bạn diễn ra qua 6 trạm sau:

```text
 [Cáp USB D+/D-]
       │  (12 Mbps Full-Speed + điện trở kéo lên 1.5kΩ tích hợp)
       ▼
 [1. USB 1.1 PHY]            (Chuyển đổi điện áp vi sai <-> logic 3.3V)
       │
       ▼
 [2. SIE - Serial Interface Engine]
       │  (Tự động 48MHz 4x oversampling, giải mã NRZI, gỡ Bit Stuffing,
       │   kiểm tra PID/Addr/EP và check CRC5/CRC16 hoàn toàn bằng phần cứng!)
       ▼
 [3. 4 kB Dual-Port SRAM (DPSRAM)]
       │  (3,840 bytes vùng đệm = 60 gói x 64B, hỗ trợ tối đa 32 Endpoints: EP0..15 IN/OUT;
       │   phần cứng ghi thẳng byte vào đây không cần CPU copy từng byte!)
       ▼
 [4. USBCTRL_IRQ (Ngắt USB)]
       │  (DCD driver của TinyUSB chỉ nhặt sự kiện ngắn gọn đẩy vào Event Queue nội bộ rồi thoát ISR)
       ▼
 [5. tud_task() trong Superloop while(true)]
       │  (Hàm của TinyUSB chạy ở nền Main Loop: rút sự kiện từ Event Queue ra xử lý
       │   và gọi các CALLBACK tương ứng mà bạn đã viết!)
       ▼
 [6. Code của bạn trong src/bsp/]
       ├── usb_descriptors.c : trả lời tud_descriptor_device/configuration/string/hid_report_cb()
       └── usb_composite.c   : tud_hid_set_report_cb() nhét gói 64B vào Ring Buffer (Fast In, Fast Out)
                               và đẩy lên tầng module/ctaphid qua hợp đồng usb_transport_if.h
```

### 3 chi tiết phần cứng `RP2350` rất đáng giá khi bảo vệ đồ án
1. **Bộ nhớ đệm Dual-Port SRAM (`4 kB`):** Gọi là *Dual-Port* vì một cổng nối với bộ điều khiển USB, cổng kia nối với bus hệ thống của CPU Cortex-M33 (`RP2350`), giúp USB nhận/gửi dữ liệu vào RAM mà ít tranh chấp bus nhất, đủ chỗ cho 60 bộ đệm 64-byte (`3,840 bytes` vùng data + bảng điều khiển Endpoint ở đầu DPSRAM).
2. **`RP2350` đã sửa sạch các lỗi silicon USB của đời `RP2040` cũ:** Theo §12.7.2 (tr. 1059), `RP2350` đã khắc phục toàn bộ 5 errata USB của `RP2040` (E2, E3, E4, E5, E15). Điểm mới cần nhớ là thanh ghi `MAIN_CTRL.PHY_ISO` (cách ly PHY lúc ngủ sâu) cần được xóa về `0` khi khởi động — việc này `DCD` của `TinyUSB` trong `pico-sdk` đã tự làm khi ta gọi `tusb_init()`.
3. **Tại sao KHÔNG BAO GIỜ được chặn `tud_task()` bằng `sleep_ms()` dài?**
   - Nhìn vào sơ đồ 6 bước trên: Ngắt `USBCTRL_IRQ` chỉ đưa sự kiện vào hàng đợi thô, còn **bộ não xử lý giao thức của `TinyUSB` nằm hoàn toàn trong hàm `tud_task()`** ở vòng lặp `while (true)`!
   - Nếu bạn gọi `sleep_ms(200)` trong `main.c`, `tud_task()` đứng im 200 ms $\rightarrow$ các yêu cầu `Control` của hệ điều hành hoặc chu kỳ `KEEPALIVE 100 ms` của trình duyệt không được trả lời kịp $\rightarrow$ **rớt kết nối USB!** Đây là lý do quy tắc bất di bất dịch trong `AGENTS.md` §6.1 cấm tuyệt đối `sleep_ms()` dài.

### Liên hệ trực tiếp tới 3 file ở Bước 1.3A & `CMakeLists.txt`
- **`src/bsp/tusb_config.h`:** File công tắc biên dịch — bảo `TinyUSB` bật USB Device (`OPT_MODE_DEVICE`), bật lớp `HID` (`CFG_TUD_HID = 1U`) và `CDC` (`CFG_TUD_CDC = 1U`), đồng thời cấp phát tĩnh kích thước FIFO (`64U` cho HID, `256U` cho CDC TX/RX) tuân thủ `MISRA-C Dir 4.12` (không `malloc`).
- **`src/bsp/usb_descriptors.c`:** "Giấy khai sinh" của khóa — cài đặt 4 hàm `tud_descriptor_*_cb` để trả về Device, Configuration (gồm HID + CDC), String UTF-16LE và 34 bytes HID Report `0xF1D0`.
- **`src/interface/usb_transport_if.h`:** "Hợp đồng trừu tượng" của Kiến trúc 5 tầng — chứa struct `usb_hid_if_t` với 3 con trỏ hàm (`is_tx_ready`, `send_report`, `receive_report`) để tầng `src/module/ctaphid/` ở Bước 1.4 giao tiếp qua USB mà **0% phụ thuộc vào `TinyUSB`** (sau này có thể chạy unit test ngay trên PC Linux!).
- **Nhắc lại bẫy `CMakeLists.txt`:** Bắt buộc tắt `pico_enable_stdio_usb(${PROJECT_NAME} 0)` vì nếu bật `1`, `pico-sdk` sẽ tự chèn bộ USB CDC descriptor mặc định của SDK và gây lỗi trùng định nghĩa (`multiple definition of tud_descriptor_device_cb`) với `usb_descriptors.c` của bạn!

---

## PHẦN 7: 6 CÂU HỎI VẤN ĐÁP HAY GẶP VỀ USB & TÀI LIỆU THAM KHẢO CHUẨN

### 7.1. Tự kiểm tra trước khi bảo vệ đồ án (6 câu hỏi kinh điển)
1. **Câu 1:** *"Trong giao tiếp USB HID FIDO2, khi người dùng nhấn nút `BOOTSEL` trên `Pico 2`, vi điều khiển có tự phát ngay gói tin lên máy tính được không?"*
   - **Đáp:** Không. USB là giao thức **Host-Polled**: `Pico 2` chỉ xếp sẵn gói 64 bytes vào bộ đệm TX của Endpoint `0x81`, rồi chờ Máy tính gửi Token `IN` xuống hỏi định kỳ (mỗi `bInterval = 2 ms`) mới được đẩy lên.
2. **Câu 2:** *"Tại sao FIDO2 dùng **Interrupt Transfer** còn cổng log CDC Serial lại dùng **Bulk Transfer**?"*
   - **Đáp:** Cả hai đều đảm bảo toàn vẹn dữ liệu 100% (có CRC + gửi lại nếu lỗi). Nhưng `FIDO2` cần độ trễ ổn định, chắc chắn được Host hỏi thăm mỗi `2 ms` nên dùng **Interrupt**; còn log Debug `CDC` có thể truyền nhiều byte linh hoạt bằng băng thông rảnh của bus nên dùng **Bulk**.
3. **Câu 3:** *"Số hiệu Endpoint `0x01` và `0x81` khác nhau chỗ nào?"*
   - **Đáp:** Cả hai đều là Endpoint số 1, nhưng chiều truyền tính theo **Host**: Bit 7 bằng `0` (`0x01`) là **`OUT`** (*Host $\rightarrow$ Device*), còn Bit 7 bằng `1` (`0x81 = 0x80 | 1`) là **`IN`** (*Device $\rightarrow$ Host*).
4. **Câu 4:** *"Nếu không khai báo `bDeviceClass = 0xEF / 0x02 / 0x01` (IAD) trong `Device Descriptor` thì hiện tượng gì xảy ra khi cắm vào Windows?"*
   - **Đáp:** Một cổng CDC ACM gồm 2 Interface đi cặp (`Control` + `Data`). Không có bộ ba IAD báo trước, Windows không nhận ra 2 Interface này thuộc cùng một thiết bị CDC khi chạy chung với HID $\rightarrow$ Device Manager báo lỗi chấm than vàng và không nhận cổng `COM`.
5. **Câu 5:** *"Trong HID Report Descriptor của FIDO2, tại sao giá trị `Logical Maximum = 255` phải mã hóa bằng 2 bytes data (`0x26, 0xFF, 0x00`) chứ không viết 1 byte (`0x25, 0xFF`)?"*
   - **Đáp:** Vì chuẩn USB HID 1.11 coi giá trị `Logical Min/Max` là số nguyên **có dấu (Two's Complement)**. 1 byte `0xFF` sẽ bị hiểu là `-1` (vô lý vì nhỏ hơn `Min = 0`), nên phải dùng 2 bytes `0x00FF` (Little-Endian là `0xFF, 0x00`) để giữ bit dấu bằng `0`.
6. **Câu 6:** *"Điều gì xảy ra nếu ta gọi `sleep_ms(500)` trong `main.c` khi vừa cắm USB?"*
   - **Đáp:** Hàm `tud_task()` không được gọi trong 500 ms nên `TinyUSB` không xử lý được các gói Enumeration trên `EP0` hoặc gói `KEEPALIVE` trên `EP 0x81` $\rightarrow$ Máy tính tưởng thiết bị bị treo/rút cáp, dẫn đến lỗi Enumeration hoặc timeout trình duyệt.

### 7.2. Nguồn tài liệu chính thống để đào sâu thêm
Nếu bạn muốn đọc tài liệu tiếng Anh gốc (đặc biệt cuốn đầu tiên do chính Raspberry Pi gợi ý trong `RP2350 Datasheet` tr. 1058):
1. **USB Made Simple** *(Craig Peacock / chính RP2350 Datasheet khuyên đọc)* — `https://www.usbmadesimple.co.uk/` (Giải thích cực dễ hiểu từ tầng vật lý `NRZI` đến `Enumeration` và `Descriptors`).
2. **USB in a NutShell** *(Beyond Logic)* — `https://www.beyondlogic.org/usbnutshell/usb1.shtml` (Kinh thánh gối đầu giường của dân Embedded khi tự học USB 2.0 từ đầu).
3. **USB HID 1.11 Device Class Definition** *(USB-IF)* — Phần §6.2.2 giải thích đầy đủ bảng mã `Main/Global/Local Items` của HID Report Descriptor.
4. **FIDO CTAP2 & CTAPHID Specification** *(FIDO Alliance)* — §11.2.9.1 định nghĩa chính xác 34 bytes Report Descriptor `Usage Page 0xF1D0`.

---

> **Bước tiếp theo:** Sau khi đọc xong cẩm nang này, hãy mở lại [Bài 01B: Hướng Dẫn Tự Code Bước 1.3](./01B_HUONG_DAN_BUOC_1_3_USB_COMPOSITE.md) và thử điền 3 file của **Chặng 1.3A** (`usb_transport_if.h`, `tusb_config.h`, `usb_descriptors.c`), hoặc nhắn Mentor nếu bạn muốn đối chiếu lại bất kỳ byte/trường nào nhé!
