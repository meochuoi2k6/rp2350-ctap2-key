# Bảng Tra Cứu Nhanh MISRA-C:2012 & Phong Cách Code Nhúng (`rp2350-ctap2-key`)

> **Tài liệu gốc tham chiếu trong dự án:**
> - Chuẩn MISRA-C:2012 của dự án: [misra-c-compliance/SKILL.md](../../.agents/skills/misra-c-compliance/SKILL.md)
> - Chuẩn phong cách C nhúng: [embedded-cstyle/SKILL.md](../../.agents/skills/embedded-cstyle/SKILL.md)
> - Quy tắc kiến trúc & phần cứng: [AGENTS.md](../../AGENTS.md)
> - Mã nguồn tham chiếu Milestone 1: [docs/reference_m1/CMakeLists.txt](../reference_m1/CMakeLists.txt), [app_error.h](../reference_m1/src/interface/app_error.h)

---

## 1. Tổng Quan: MISRA-C:2012 là gì & Tại sao phải dùng trong Firmware bảo mật?

### 1.1. MISRA-C:2012 là gì?
**MISRA-C:2012** (*Motor Industry Software Reliability Association*) là bộ quy tắc lập trình C an toàn được sinh ra cho các hệ thống nhúng quan trọng (ô tô, hàng không, y tế, thiết bị bảo mật).

Ngôn ngữ C rất mạnh và gần phần cứng, nhưng lại quá "tự do" — nó cho phép nhiều **hành vi không xác định (Undefined Behavior)** như:
- Ép kiểu ngầm mất dấu hoặc cắt cụt bit khi trộn `int` với `uint8_t`.
- Ép kiểu con trỏ `uint8_t *` sang `uint32_t *` ở địa chỉ lẻ gây **HardFault** (treo vi điều khiển Cortex-M33).
- Quên `{ ... }` sau `if`, rơi lọt `switch` vì thiếu `break`, hay dùng `malloc()` gây phân mảnh RAM sau vài ngày chạy liên tục.

**MISRA-C:2012 đóng vai trò như "lan can bảo vệ"**: loại bỏ các bẫy ngầm của ngôn ngữ C ngay từ lúc biên dịch, biến những lỗi chết người lúc chạy (runtime crash) thành **lỗi biên dịch (compile error)** để phát hiện sớm.

### 1.2. Tại sao dự án Khóa bảo mật RP2350 + ATECC608B bắt buộc dùng MISRA-C:2012?
1. **Tính tất định (Determinism) cho USB & I2C thời gian thực:** Khóa CTAP2 không được phép sập nguồn, tràn ngăn xếp (stack overflow) hoặc phân mảnh Heap khi đang giao dịch với trình duyệt hay đang ghi bộ đếm trên `ATECC608B`.
2. **Chống lỗ hổng bảo mật ở tầng bộ nhớ:** Khi phân tích gói tin lạ từ USB (`CTAPHID 64-byte` và `CBOR`), một lỗi tràn bộ đệm, đọc quá biên mảng hay đệ quy vô hạn có thể làm treo khóa hoặc rò rỉ dữ liệu nhạy cảm.
3. **Tính di động trên kiến trúc ARM Cortex-M33 (`RP2350`):** Các quy tắc về kích thước kiểu cố định (`<stdint.h>`), căn chỉnh bộ nhớ (alignment) và Endianness giúp code chạy đúng giữa phần cứng thật (`RP2350`) và bộ Mock Test trên PC (x86_64).

### 1.3. Hỏi – Đáp Mẫu Khi Bảo Vệ Đồ Án Trước Giảng Viên

> **Câu hỏi 1:** *"Đây là đồ án sinh viên chạy trên Pico 2, tại sao em lại tự làm khó mình bằng việc ép chuẩn MISRA-C:2012 và bật `-Werror`?"*
>
> **Trả lời mẫu:** *"Thưa thầy/cô, thiết bị em làm là Khóa bảo mật FIDO2/CTAP2 — nhận dữ liệu nhị phân trực tiếp từ máy tính bên ngoài qua USB HID (gói CBOR) và điều khiển chip bảo mật ATECC608B. Chỉ một lỗi nhỏ như ép kiểu con trỏ sai căn chỉnh bộ nhớ (`Rule 11.3`) khi đọc trường độ dài `BCNT` ở byte 5–6 của gói CTAPHID, hoặc xử lý đệ quy sâu khi giải mã CBOR (`Rule 17.2`), đều có thể gây HardFault hoặc tràn stack ngay trên Cortex-M33. Việc áp dụng MISRA-C:2012 kèm bộ cờ `-Wall -Wextra -Werror -Wconversion -Wsign-conversion` giúp trình biên dịch chặn đứng các lỗi này ngay từ lúc build, đảm bảo firmware an toàn và tất định."*

> **Câu hỏi 2:** *"Nếu dùng `pico-sdk` và `TinyUSB` thì code của thư viện hãng đâu có viết theo chuẩn MISRA-C:2012, làm sao em build với `-Werror` được?"*
>
> **Trả lời mẫu:** *"Dạ, bọn em áp dụng mô hình **Cô lập Ngoại vi & Deviation có kiểm soát**: chỉ bật bộ cờ MISRA-C nghiêm ngặt (`MISRA_C_STRICT_FLAGS`) cho các file do bọn em tự viết trong `src/`, còn các header của `pico-sdk` và `TinyUSB` được tách riêng ở tầng `src/bsp/` và `src/driver/bus/` (hoặc nạp dạng `SYSTEM` include). Những chỗ bắt buộc chạm thanh ghi phần cứng như đọc nút `BOOTSEL` qua `ioqspi_hw` đều được bọc gọn trong 1 hàm ở `src/bsp/` và ghi chú rõ ràng `/* MISRA-C:2012 Deviation: ... */`."*

---

## 2. Bảng Tổng Hợp Nhanh Tất Cả Quy Tắc Bắt Buộc

| Nhóm | Mã Quy Tắc | Ý Nghĩa Ngắn Gọn | Cờ Biên Dịch / Công Cụ Kiểm Tra |
| :--- | :--- | :--- | :--- |
| **1. Bộ nhớ & Stack** | `Dir 4.12`, `Rule 21.3` | Cấm `malloc`, `calloc`, `realloc`, `free` | `cppcheck` / Code Review |
| **1. Bộ nhớ & Stack** | `Rule 18.8` | Cấm mảng độ dài biến động (VLA) | `-Wvla` |
| **1. Bộ nhớ & Stack** | `Rule 17.2` | Cấm hàm gọi đệ quy (trực tiếp/gián tiếp) | `cppcheck` / Code Review |
| **2. Kiểu & Ép kiểu** | `Dir 4.6` | Dùng `<stdint.h>`, `<stdbool.h>`, `<stddef.h>` thay `int`/`short`/`long` | Code Review |
| **2. Kiểu & Ép kiểu** | `Rule 7.2` | Hậu tố `U` / `UL` cho mọi hằng số không dấu (`64U`, `0x8005U`) | `-Wsign-conversion` |
| **2. Kiểu & Ép kiểu** | `Rule 10.1` | Chỉ dịch bit (`<<`, `>>`) và bitwise (`&`, `\|`, `^`, `~`) trên kiểu không dấu | `-Wsign-conversion` |
| **2. Kiểu & Ép kiểu** | `Rule 10.3` | Không thu hẹp / đổi dấu ngầm định; phải ép kiểu tường minh | `-Wconversion` |
| **3. Luồng điều khiển** | `Rule 14.4` | Điều kiện `if`/`while` phải là `bool` (`len != 0U`, `ptr != NULL`) | `cppcheck` / Code Review |
| **3. Luồng điều khiển** | `Rule 15.1` | Cấm dùng `goto` | `cppcheck` / Code Review |
| **3. Luồng điều khiển** | `Rule 15.6` | Mọi `if`/`else`/`for`/`while`/`do` bắt buộc có `{ ... }` | `cppcheck` / Code Review |
| **3. Luồng điều khiển** | `Rule 16.4` | Mọi `switch` phải có `default:` và mỗi `case` phải kết thúc bằng `break;`/`return;` | `-Wall -Wextra` |
| **4. Con trỏ & Biên** | `Rule 8.13` | Thêm `const` cho mọi con trỏ không sửa vùng nhớ đích | `cppcheck` / Code Review |
| **4. Con trỏ & Biên** | `Rule 11.3` | Cấm ép `uint8_t *` sang `uint16_t *` / `uint32_t *`; ghép byte bằng dịch bit | `-Wcast-align` |
| **4. Con trỏ & Biên** | `Dir 4.1`, `Rule 18.1` | Kiểm tra `NULL` và kiểm tra biên mảng trước khi truy cập | `cppcheck` / Code Review |
| **5. Hàm & Phạm vi** | `Rule 8.2` | Hàm không tham số phải viết rõ `(void)` ở cả `.h` và `.c` | `-Wstrict-prototypes` |
| **5. Hàm & Phạm vi** | `Rule 8.7` | Hàm/biến chỉ dùng trong 1 file phải khai báo `static` | `-Wmissing-prototypes` |
| **5. Hàm & Phạm vi** | `Rule 17.7` | Luôn kiểm tra giá trị trả về; nếu cố ý bỏ qua phải ép `(void)` | `-Wunused-result` / `cppcheck` |
| **6. Style & Thanh ghi** | `embedded-cstyle` | `typename_t`, `module_action()`, `MACRO_NAME`, `app_err_t`, cấm magic number, `volatile` đúng chỗ | `-Wshadow`, `-Wundef` |
| **7. Ngoại lệ SDK** | `Deviation` | Cô lập SDK trong `bsp/` & `driver/bus/`; ghi `/* MISRA-C:2012 Deviation: ... */` | `-Werror` + `cppcheck` |

---

## 3. Chi Tiết 7 Nhóm Quy Tắc Kèm Ví Dụ Thực Chiến (SAI ❌ vs ĐÚNG ✅)

### Nhóm 1: Memory & Stack Determinism (`Dir 4.12`, `Rule 21.3`, `Rule 18.8`, `Rule 17.2`)
**Nguyên tắc:** Tại thời điểm biên dịch, chúng ta phải biết chính xác firmware tốn bao nhiêu byte RAM. Tuyệt đối không xin RAM động lúc đang chạy và không để stack phình to bất thường.

1. **Cấm cấp phát động (`Dir 4.12`, `Rule 21.3`) & Mảng độ dài biến động VLA (`Rule 18.8`):**
   Khi nhận gói tin `CTAPHID` dài tối đa `7609` bytes (hoặc buffer `2048` bytes của dự án), không được dùng `malloc(bcnt)` hay khai báo `uint8_t buf[bcnt];`.

```c
/* ❌ SAI: Dùng malloc (vi phạm Dir 4.12, Rule 21.3) hoặc VLA (vi phạm Rule 18.8) */
void ctaphid_alloc_bad(uint16_t bcnt) {
    uint8_t *dyn_buf = (uint8_t *)malloc(bcnt); /* Cấm malloc/free! */
    uint8_t vla_buf[bcnt];                      /* Lỗi biên dịch với -Wvla! */
    (void)dyn_buf;
    (void)vla_buf;
}

/* ✅ ĐÚNG: Cấp phát tĩnh bằng kích thước hằng số tại thời điểm biên dịch */
#define CTAPHID_MAX_PAYLOAD_SIZE (2048U)

static uint8_t s_rx_payload[CTAPHID_MAX_PAYLOAD_SIZE];
```

2. **Cấm đệ quy (`Rule 17.2`):**
   Khi giải mã cấu trúc lồng nhau như **CBOR** (ví dụ: map chứa array, array chứa map trong `MakeCredential`), không được viết hàm tự gọi lại chính nó vì kẻ tấn công có thể gửi gói CBOR lồng 500 tầng làm tràn stack của `RP2350`.

```c
/* ❌ SAI: Giải mã CBOR bằng đệ quy (vi phạm Rule 17.2 - nguy cơ tràn Stack) */
app_err_t cbor_skip_item_bad(const uint8_t *buf, size_t *offset) {
    /* ... nếu là CBOR Map/Array thì gọi lại cbor_skip_item_bad(...) ... */
    return cbor_skip_item_bad(buf, offset);
}

/* ✅ ĐÚNG: Dùng vòng lặp giới hạn số phần tử & độ sâu lồng nhau bằng mảng tĩnh */
#define CBOR_MAX_NESTING_DEPTH (8U)

app_err_t cbor_skip_item(const uint8_t *buf, size_t len, size_t *offset) {
    uint32_t stack_remaining[CBOR_MAX_NESTING_DEPTH];
    uint8_t depth = 0U;
    /* Xử lý tuần tự bằng vòng lặp while có kiểm tra depth < CBOR_MAX_NESTING_DEPTH */
    (void)buf;
    (void)len;
    (void)offset;
    (void)stack_remaining;
    (void)depth;
    return APP_ERR_OK;
}
```

---

### Nhóm 2: Data Types, Literals & Conversions (`Dir 4.6`, `Rule 7.2`, `Rule 10.1`, `Rule 10.3`)
**Nguyên tắc:** Mọi biến số phải rõ độ rộng bit và dấu. Không để trình biên dịch tự suy đoán (implicit promotion/conversion).

1. **Chỉ dùng kiểu cố định `<stdint.h>`/`<stdbool.h>`/`<stddef.h>` (`Dir 4.6`):**
   Chỉ dùng `char` cho chuỗi văn bản ASCII (như in log CLI). Mọi số đếm, biến thời gian, byte gói tin đều dùng `uint8_t`, `uint16_t`, `uint32_t`, `int32_t`, `size_t`, `bool`.
2. **Hậu tố `U` / `UL` cho hằng số không dấu (`Rule 7.2`):**
   Trong C, số `64` hay `0x8005` mặc định có kiểu `int` (có dấu!). Phải viết `64U`, `0x8005U`, `500UL`.
3. **Chỉ dịch bit & bitwise trên kiểu không dấu (`Rule 10.1`) & Ép kiểu tường minh (`Rule 10.3`):**
   Trong C chuẩn, các toán tử trên `uint8_t`/`uint16_t` tự động được nâng lên `int` (có dấu) trước khi tính toán (*Integer Promotion*). Vì thế sau khi tính CRC-16 cho `ATECC608B` hoặc dịch bit gói `CTAPHID`, cần ép kiểu tường minh về `uint8_t` / `uint16_t`.

```c
/* ❌ SAI: Dùng int, thiếu hậu tố U, ép kiểu ngầm (lỗi -Wconversion, -Wsign-conversion) */
void atecc_calc_crc_bad(const unsigned char *data, int len, unsigned char crc_out[2]) {
    uint16_t crc = 0;
    for (int i = 0; i < len; i++) {
        crc ^= (data[i] << 8);      /* Cảnh báo: dịch bit trên kiểu nâng lên int có dấu */
        if (crc & 0x8000) {         /* Hằng số 0x8000 thiếu hậu tố U */
            crc = (crc << 1) ^ 0x8005;
        }
    }
    crc_out[0] = crc & 0xFF;        /* Thu hẹp ngầm uint16_t -> uint8_t */
    crc_out[1] = crc >> 8;
}

/* ✅ ĐÚNG: Kiểu cố định, hậu tố U, ép kiểu tường minh, không cảnh báo */
void atecc_crc16(const uint8_t *data, size_t len, uint8_t crc_out[2]) {
    uint16_t crc = 0U;
    size_t idx = 0U;

    for (idx = 0U; idx < len; idx++) {
        uint8_t bit_idx = 0U;
        uint8_t byte_val = data[idx];

        for (bit_idx = 0U; bit_idx < 8U; bit_idx++) {
            uint8_t data_bit = (uint8_t)((byte_val >> bit_idx) & 0x01U);
            uint8_t crc_msb = (uint8_t)((crc >> 15U) & 0x01U);
            crc = (uint16_t)(crc << 1U);
            if (data_bit != crc_msb) {
                crc = (uint16_t)(crc ^ 0x8005U);
            }
        }
    }
    crc_out[0] = (uint8_t)(crc & 0x00FFU);
    crc_out[1] = (uint8_t)((crc >> 8U) & 0x00FFU);
}
```
> *Mẹo nhớ nhanh về `ATECC608B CRC-16`:* Chip `ATECC608B` dùng đa thức `0x8005U` kiểu **bit-reflected (LSB-first)** và **không** tính byte `WordAddr (0x03U)` vào CRC (chi tiết xem [atecc608-datasheet-spec](../../.agents/skills/atecc608-datasheet-spec/SKILL.md)).

---

### Nhóm 3: Conditions & Control Flow (`Rule 14.4`, `Rule 15.1`, `Rule 15.6`, `Rule 16.4`)
**Nguyên tắc:** Luồng điều khiển phải rõ nghĩa khi đọc bằng mắt thường, không có nhánh ẩn hoặc rơi lọt tình cờ.

1. **Biểu thức điều kiện phải là Boolean tường minh (`Rule 14.4`):** Không viết `if (len)` hay `if (!pkt)` — phải so sánh rõ với `0U` hoặc `NULL`.
2. **Mọi `if`/`else`/`for`/`while`/`do` bắt buộc có `{ ... }` (`Rule 15.6`):** Kể cả chỉ có 1 dòng lệnh (tránh bẫy *"Apple goto fail"* nổi tiếng).
3. **Cấm `goto` (`Rule 15.1`):** Tách thành hàm phụ trợ `static` hoặc dùng biến cờ trạng thái thay cho `goto cleanup;`.
4. **Mọi `switch` phải có `default:` và `break;`/`return;` (`Rule 16.4`):** Kể cả khi bạn đã liệt kê đủ các `enum` của máy trạng thái `CTAPHID`.

```c
/* ❌ SAI: Viết tắt if(pkt), thiếu ngoặc nhọn, dùng goto, switch thiếu default */
void ctaphid_handle_bad(const uint8_t *pkt, uint8_t cmd) {
    if (!pkt) return;               /* Vi phạm Rule 14.4 & Rule 15.6 */
    switch (cmd) {
        case 0x86U:                 /* CTAPHID_INIT */
            goto send_reply;        /* Vi phạm Rule 15.1 */
        case 0x81U:                 /* CTAPHID_PING */
            /* Thiếu break; - rơi lọt! */
    }                               /* Thiếu default: - vi phạm Rule 16.4 */
send_reply:
    return;
}

/* ✅ ĐÚNG: Boolean tường minh, đủ ngoặc nhọn, cấu trúc switch an toàn */
app_err_t ctaphid_dispatch_cmd(const uint8_t *pkt, uint8_t cmd) {
    app_err_t status = APP_ERR_OK;

    if (pkt == NULL) {
        return APP_ERR_INVALID_PARAM;
    }

    switch (cmd) {
        case 0x86U: /* CTAPHID_CMD_INIT */
            status = APP_ERR_OK;
            break;

        case 0x81U: /* CTAPHID_CMD_PING */
            status = APP_ERR_OK;
            break;

        default:
            status = APP_ERR_INVALID_PARAM;
            break;
    }

    return status;
}
```

---

### Nhóm 4: Pointer Safety, Endianness & Bounds (`Rule 8.13`, `Rule 11.3`, `Dir 4.1`, `Rule 18.1`)
**Nguyên tắc:** Con trỏ là nguyên nhân số 1 gây lỗi bộ nhớ trong C. Phải khóa quyền ghi nếu chỉ đọc, không ép kiểu sai căn chỉnh, và luôn kiểm tra biên trước khi đụng vào mảng.

1. **`const` cho con trỏ chỉ đọc (`Rule 8.13`):** Hàm nhận mảng byte gói `CTAPHID` chỉ để đọc thì bắt buộc phải là `const uint8_t *pkt`.
2. **Cấm ép kiểu con trỏ sai căn chỉnh (`Rule 11.3`) — Ghép số bằng dịch bit:**
   Trong gói khởi tạo `CTAPHID` 64-byte:
   - Byte `0..3`: `CID` (Channel ID)
   - Byte `4`: `CMD` (bit 7 = 1)
   - Byte `5..6`: `BCNT` (**Big-Endian**, nằm ở **offset lẻ số 5**!)
   Nếu bạn ép `*(const uint16_t *)&pkt[5]`, thứ nhất địa chỉ `pkt + 5` không chia hết cho 2 (vi phạm Alignment -> `-Wcast-align`), thứ hai CPU ARM Cortex-M33 (`RP2350`) dùng **Little-Endian** nên giá trị sẽ bị đảo ngược byte!
3. **Kiểm tra `NULL` và kiểm tra biên mảng (`Dir 4.1`, `Rule 18.1`):** Luôn kiểm tra `ptr != NULL` và `bcnt <= CTAPHID_MAX_PAYLOAD_SIZE` trước khi `memcpy` hay ghi vào mảng.

```c
/* ❌ SAI: Thiếu const, ép kiểu con trỏ sai căn chỉnh & sai Endianness, không kiểm tra biên */
uint16_t read_bcnt_bad(uint8_t *pkt) {
    return *(uint16_t *)&pkt[5];    /* Vi phạm Rule 8.13, Rule 11.3 và sai Big-Endian! */
}

/* ✅ ĐÚNG: const pointer, kiểm tra NULL, ghép Big-Endian bằng phép dịch bit */
app_err_t ctaphid_read_bcnt(const uint8_t *pkt, size_t pkt_len, uint16_t *out_bcnt) {
    if ((pkt == NULL) || (out_bcnt == NULL)) {
        return APP_ERR_INVALID_PARAM;
    }
    if (pkt_len < 7U) {
        return APP_ERR_OVERFLOW;
    }

    /* Ghép 2 byte Big-Endian [MSB ở byte 5, LSB ở byte 6] chuẩn MISRA-C Rule 11.3 */
    *out_bcnt = (uint16_t)(((uint16_t)pkt[5] << 8U) | (uint16_t)pkt[6]);
    return APP_ERR_OK;
}
```
> *Mở rộng:* Với `signCount` 32-bit của `ATECC608B Counter 0` (chip trả về **Little-Endian**, còn `authenticatorData` của CTAP2 yêu cầu **Big-Endian**), bạn cũng tách từng byte bằng dịch bit tương tự thay vì ép kiểu con trỏ `uint32_t *`!

---

### Nhóm 5: Function Design & Linkage (`Rule 8.2`, `Rule 8.7`, `Rule 17.7`)
**Nguyên tắc:** Che giấu tối đa các hàm/biến nội bộ để tránh xung đột tên giữa các file, khai báo nguyên mẫu hàm rõ ràng, và không bao giờ làm ngơ trước một mã lỗi.

1. **Dùng `(void)` cho hàm không tham số (`Rule 8.2`):** Trong C, `void led_init()` nghĩa là *"chưa biết có bao nhiêu tham số"*, còn `void led_init(void)` mới thực sự là *"không nhận tham số nào"*.
2. **Dùng `static` cho hàm và biến nội bộ file (`Rule 8.7`):** Mọi biến trạng thái như `s_led_state`, `s_last_toggle_ms` hoặc hàm phụ chỉ dùng trong file `.c` đó bắt buộc phải có `static` (và cấm `extern` biến toàn cục).
3. **Kiểm tra giá trị trả về (`Rule 17.7`):** Mọi hàm trả về `app_err_t` hoặc `bool` đều phải được kiểm tra. Chỉ khi thực sự cố ý bỏ qua (như một hàm gửi log debug không quan trọng kết quả), mới ép `(void)` ở đầu lời gọi hàm.

```c
/* ❌ SAI: Thiếu (void), thiếu static, biến toàn cục lộ ra ngoài, bỏ qua giá trị trả về */
uint32_t last_blink_ms = 0;         /* Biến toàn cục không có static! */

void led_toggle() {                 /* Thiếu (void) - lỗi -Wstrict-prototypes */
    /* ... */
}

void main_loop_bad() {
    i2c_bus_write(0x3CU, buf, 2U);  /* Bỏ qua mã lỗi trả về - vi phạm Rule 17.7! */
}

/* ✅ ĐÚNG: static nội bộ, (void) tường minh, kiểm tra lỗi trả về */
static uint32_t s_oled_cmd_count = 0U;

static bool cdc_log_write(const char *msg) {
    /* Giả lập gửi log debug qua USB CDC (trả về false nếu buffer đầy) */
    (void)msg;
    return true;
}

app_err_t oled_send_cmd(const bus_i2c_if_t *bus, uint8_t cmd_byte) {
    uint8_t frame[2] = { 0x00U, cmd_byte };
    app_err_t err = APP_ERR_OK;

    if (bus == NULL) {
        return APP_ERR_INVALID_PARAM;
    }

    err = bus->write(0x3CU, frame, sizeof(frame));
    if (err != APP_ERR_OK) {
        return err;
    }

    s_oled_cmd_count++;

    /* Cố ý bỏ qua giá trị trả về của log debug không quan trọng -> ép (void) theo Rule 17.7 */
    (void)cdc_log_write("OLED CMD OK\r\n");

    return APP_ERR_OK;
}
```

---

### Nhóm 6: Naming & Embedded Style (`embedded-cstyle`)
**Nguyên tắc:** Nhìn tên là biết ngay đó là kiểu dữ liệu, hàm, hằng số hay biến trạng thái; tuyệt đối không dùng số "thần bí" (Magic Numbers) và không lạm dụng `volatile`.

| Thành phần | Quy ước bắt buộc | Ví dụ ĐÚNG ✅ trong dự án | Ví dụ SAI ❌ |
| :--- | :--- | :--- | :--- |
| **Kiểu dữ liệu (`typedef`)** | `typename_t` (chữ thường + `_t`) | `app_err_t`, `ctaphid_state_t`, `atecc608_dev_t` | `CTAPHIDState`, `ErrorCode` |
| **Hàm công khai (`.h`)** | `module_action()` | `ctaphid_init()`, `bsp_rp2350_read_bootsel()` | `InitCTAPHID()`, `ReadBootsel()` |
| **Hàm/biến nội bộ (`.c`)** | `static` + tiền tố `s_` cho biến | `static uint8_t s_hid_rx_queue[16][64];` | `uint8_t HidRxQueue[16][64];` |
| **Hằng số / Macro** | `MODULE_DESCRIPTION` + bọc `(...)` | `#define BSP_PIN_LED (25U)` | `#define ledPin 25` |
| **Mã lỗi thống nhất** | Dùng enum `app_err_t` | `return APP_ERR_TIMEOUT;` | `return -1;` |

**Quy tắc dùng `volatile` (Chỉ dùng đúng 3 trường hợp):**
1. Biến chia sẻ giữa **Ngắt (ISR)** và vòng lặp `main()` (ví dụ: cờ `static volatile bool s_usb_mounted = false;`).
2. Biến trạng thái **DMA**.
3. Con trỏ tới **thanh ghi phần cứng** (Memory-mapped peripheral registers, ví dụ `ioqspi_hw->io[1].ctrl`).

```c
/* ❌ SAI: Magic numbers (25, 500, 100), lạm dụng volatile cho biến thường */
void blink_task_bad(uint32_t now_ms) {
    static volatile uint32_t last_ms = 0; /* Không chia sẻ với ISR -> CẤM volatile! */
    if ((now_ms - last_ms) >= 500) {      /* 500 là gì? 25 là gì? */
        gpio_put(25, 1);
        last_ms = now_ms;
    }
}

/* ✅ ĐÚNG: Macro đặt tên rõ nghĩa + bọc ngoặc + hậu tố U, không lạm dụng volatile */
#define BSP_PIN_STATUS_LED      (25U)
#define APP_LED_BLINK_PERIOD_MS (500U)

static void app_led_blink_poll(const board_bsp_if_t *bsp, uint32_t now_ms) {
    static uint32_t s_last_toggle_ms = 0U;
    static bool s_led_on = false;

    if (bsp == NULL) {
        return;
    }

    if ((now_ms - s_last_toggle_ms) >= APP_LED_BLINK_PERIOD_MS) {
        s_led_on = !s_led_on;
        bsp->set_led(s_led_on);
        s_last_toggle_ms = now_ms;
    }
}
```

> **Lưu ý Kiến trúc 5 Tầng (`embedded-cstyle` Interface Boundary Rule):**
> Các file trong `src/app/` và `src/module/` (`ctaphid.c`, `ctap2.c`, `ui_manager.c`) **tuyệt đối không** `#include "pico/stdlib.h"`, `"hardware/i2c.h"` hay `"tusb.h"`. Mọi giao tiếp phần cứng phải đi qua struct con trỏ hàm ở `src/interface/` (`board_bsp_if.h`, `usb_transport_if.h`, `bus_i2c_if.h`, `crypto_if.h`).

---

### Nhóm 7: Vendor SDK Deviation Pattern & Cách Dùng Cờ Trình Biên Dịch + `cppcheck`

#### 7.1. Cách ghi chú ngoại lệ (Deviation) khi buộc phải chạm phần cứng RP2350
Khi viết code ở tầng thấp nhất `src/bsp/` (ví dụ đọc nút `BOOTSEL` từ SRAM trên `RP2350`), thư viện `pico-sdk` hoặc thanh ghi phần cứng đôi khi bắt buộc phải ép kiểu địa chỉ thanh ghi hoặc gọi hàm inline của SDK. Khi đó:
1. Cô lập đoạn code đó hoàn toàn trong `src/bsp/` hoặc `src/driver/bus/`.
2. Ghi rõ comment giải thích lý do theo mẫu chuẩn sau:

```c
/* Trong src/bsp/bsp_rp2350.c - Hàm chạy trong SRAM đọc chân QSPI_CSN (BOOTSEL) */
bool __no_inline_not_in_flash_func(bsp_rp2350_read_bootsel_ram)(void) {
    const uint32_t cs_pin_index = 1U;

    /* MISRA-C:2012 Deviation: Rule 11.4 (Advisory) - Truy cập thanh ghi IO_QSPI
     * (GPIO_QSPI_SS_CTRL, RP2350 DS §9.11.2 Table 858) qua con trỏ ioqspi_hw của pico-sdk
     * để đặt OEOVER = DISABLE khi lấy mẫu nút BOOTSEL từ SRAM. */
    uint32_t irq_flags = save_and_disable_interrupts();

    hw_write_masked(&ioqspi_hw->io[cs_pin_index].ctrl,
                    (uint32_t)IO_QSPI_GPIO_QSPI_SS_CTRL_OEOVER_VALUE_DISABLE << IO_QSPI_GPIO_QSPI_SS_CTRL_OEOVER_LSB,
                    IO_QSPI_GPIO_QSPI_SS_CTRL_OEOVER_BITS);

    /* Chờ tín hiệu ổn định bằng vòng lặp nop trong SRAM (không gọi sleep_us trong Flash) */
    for (volatile uint32_t i = 0U; i < 1000U; ++i) {
        __asm volatile ("nop");
    }

    /* Đọc bit 27 (QSPI_CSN) trong SIO: GPIO_HI_IN (RP2350 DS §3.1.11 Table 20) */
    bool is_pressed = ((sio_hw->gpio_hi_in & SIO_GPIO_HI_IN_QSPI_CSN_BITS) == 0UL);

    hw_write_masked(&ioqspi_hw->io[cs_pin_index].ctrl,
                    (uint32_t)IO_QSPI_GPIO_QSPI_SS_CTRL_OEOVER_VALUE_NORMAL << IO_QSPI_GPIO_QSPI_SS_CTRL_OEOVER_LSB,
                    IO_QSPI_GPIO_QSPI_SS_CTRL_OEOVER_BITS);

    restore_interrupts(irq_flags);
    return is_pressed;
}
```

#### 7.2. Bộ cờ trình biên dịch & Static Analysis trong `CMakeLists.txt`
Trong `CMakeLists.txt`, chỉ gán bộ cờ nghiêm ngặt lên danh sách `${PROJECT_SOURCES}` thuộc `src/` để không bị báo lỗi giả từ mã nguồn của `pico-sdk` hay `TinyUSB`:

```cmake
set(MISRA_C_STRICT_FLAGS
    -Wall               # Bật tất cả cảnh báo cơ bản
    -Wextra             # Bật thêm các cảnh báo phụ (so sánh dấu/không dấu, tham số thừa)
    -Werror             # Biến MỌI cảnh báo thành lỗi biên dịch (không sửa sạch thì không ra file .uf2!)
    -Wconversion        # Bắt lỗi ép kiểu ngầm gây mất dữ liệu hoặc đổi dấu
    -Wsign-conversion   # Bắt lỗi trộn số có dấu (int) và không dấu (uint32_t)
    -Wshadow            # Bắt lỗi biến cục bộ đặt trùng tên với biến bên ngoài
    -Wstrict-prototypes # Bắt lỗi quên (void) ở hàm không tham số (Rule 8.2)
    -Wmissing-prototypes# Bắt lỗi hàm non-static chưa có prototype ở .h (Rule 8.7)
    -Wundef             # Bắt lỗi dùng #if với macro chưa được #define
    -Wvla               # Cấm mảng độ dài biến động VLA (Rule 18.8)
    -Wformat=2          # Kiểm tra chặt chuỗi định dạng snprintf/printf
    -Wcast-align        # Bắt lỗi ép kiểu con trỏ tăng yêu cầu căn chỉnh (Rule 11.3)
    -Wpointer-arith     # Cấm phép toán số học trên void* hoặc con trỏ hàm
)
```

Sau khi build xong, nếu máy đã cài `cppcheck`, chạy thêm lệnh phân tích tĩnh toàn bộ thư mục `src/`:
```bash
cppcheck --enable=warning,style,performance,portability --std=c11 src/
```

---

## 4. Checklist Tự Kiểm Tra Nhanh (Pre-Check) Trước Khi Build Mỗi Milestone

Trước khi gõ lệnh `cmake --build build`, hãy tự rà soát 10 gạch đầu dòng dưới đây cho file `.c`/`.h` bạn vừa viết:

- [ ] **Bộ nhớ tĩnh:** Không có `malloc`/`free`, không có VLA (`buf[n]`), không có hàm tự gọi lại chính nó (đệ quy).
- [ ] **Kiểu cố định:** Đã `#include <stdint.h>`, `<stdbool.h>`, `<stddef.h>`; không còn biến số nào dùng `int`, `short`, `long`, `unsigned`.
- [ ] **Hậu tố `U`:** Mọi hằng số nguyên không dấu và mặt nạ bit (`0U`, `64U`, `0xFFU`, `0x8005U`) đều có hậu tố `U` (hoặc `UL`).
- [ ] **Phép toán bit & Ép kiểu:** Chỉ dịch bit/bitwise trên kiểu không dấu; mọi phép toán trên `uint8_t`/`uint16_t` đã được ép kiểu tường minh về kiểu đích.
- [ ] **Điều kiện & Ngoặc nhọn:** Mọi `if`/`while` viết rõ `!= 0U` hoặc `!= NULL`; mọi `if/else/for/while` đều có `{ ... }`; mọi `switch` đều có `default:` và `break;`/`return;`.
- [ ] **Con trỏ & Biên mảng:** Tham số con trỏ chỉ đọc đã có `const`; đã kiểm tra `ptr != NULL` và kiểm tra độ dài mảng trước khi truy cập; ghép/tách số multi-byte bằng phép dịch bit thay vì ép kiểu con trỏ.
- [ ] **Hàm & Phạm vi:** Hàm không tham số có `(void)`; hàm/biến nội bộ file có `static`; mọi hàm trả về `app_err_t` đều được kiểm tra kết quả (hoặc ép `(void)` nếu cố ý bỏ qua).
- [ ] **Phong cách & Magic Number:** Tên đặt đúng chuẩn `typename_t`, `module_action()`, `MACRO_NAME`; mọi hằng số được đặt tên macro có bọc ngoặc `(...)`; `volatile` chỉ dùng cho ISR/DMA/thanh ghi.
- [ ] **Ranh giới 5 Tầng:** Các file trong `src/app/` và `src/module/` không gọi trực tiếp hàm của `pico-sdk` hay `TinyUSB`.
- [ ] **Biên dịch sạch:** Build bằng `cmake --build build` đạt **0 warnings, 0 errors** dưới cờ `-Werror`!
