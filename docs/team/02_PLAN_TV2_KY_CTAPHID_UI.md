# Kế Hoạch Gói Công Việc `WP-02`: Tầng Giao Vận `CTAPHID 64-Byte` & Module `UI Manager`

| Thuộc tính | Thông số chi tiết |
| :--- | :--- |
| **Mã gói công việc** | `WP-02` (USB HID Transport Framing & Non-blocking User Presence) |
| **Thành viên đảm nhiệm** | Thành viên 2 — **Kỳ** |
| **Nhánh Git** | `feat/tv2-ky-ctaphid-ui` (tạo từ `main`) |
| **Phụ thuộc giao diện** | `src/interface/app_error.h`, `src/interface/board_bsp_if.h`, `src/interface/usb_transport_if.h` (đã có sẵn trên `main`) |
| **Chuẩn & Tài liệu tham chiếu** | `FIDO Client to Authenticator Protocol (CTAP v2.1)` §11.2 (USB HID Transport - CTAPHID); `MISRA-C:2012` |

---

## 1. Phạm vi Bàn giao (Deliverables & File Ownership)

| Đường dẫn | Loại file | Mô tả chức năng kỹ thuật |
| :--- | :--- | :--- |
| `src/module/ui_manager/ui_manager.h` | Module Header | Khai báo `ui_visual_state_t`, `ui_up_result_t`, struct `ui_manager_t` và API quản lý LED / User Presence |
| `src/module/ui_manager/ui_manager.c` | Module Source | Lọc dội phím phần mềm (`20 ms`), máy trạng thái LED (`IDLE`, `WAIT_UP`, `PROCESSING`, `WINK`) và phiên chờ UP (`15 s`) |
| `src/module/ctaphid/ctaphid.h` | Module Header | Hằng số khung `CTAPHID`, mã lệnh/mã lỗi, struct `ctaphid_ctx_t` và callback `ctaphid_cbor_handler_fn` |
| `src/module/ctaphid/ctaphid.c` | Module Source | Ghép/phân mảnh gói `64 bytes`, quản lý đa kênh `CID`, timeout `500 ms`, tự động phát `KEEPALIVE 100 ms` |
| `tests/test_ctaphid_host.c` | Host Unit Test | Bộ Mock `usb_hid_if_t` + `board_bsp_if_t` và kịch bản kiểm thử chạy độc lập trên PC bằng `gcc` |

> **Ràng buộc cô lập phần cứng:** Toàn bộ mã nguồn trong `src/module/` chỉ sử dụng C11 chuẩn (`<stdint.h>`, `<stdbool.h>`, `<stddef.h>`, `<string.h>`) và các header trong `src/interface/`. Tuyệt đối không `#include` các thư viện của `pico-sdk` hoặc `TinyUSB`.

---

## 2. Đặc tả Kỹ thuật & Hợp đồng Giao diện (Technical Specification & ICD)

### 2.1. Module `UI Manager` (`ui_manager.h/.c`)
- **API công khai bắt buộc:**
  - `app_err_t ui_manager_init(ui_manager_t *ui, const board_bsp_if_t *bsp);`
  - `void ui_manager_task(ui_manager_t *ui);`
  - `void ui_manager_trigger_wink(ui_manager_t *ui);`
  - `void ui_manager_request_up_start(ui_manager_t *ui, uint32_t timeout_ms);`
  - `ui_up_result_t ui_manager_request_up_poll(ui_manager_t *ui);`
  - `void ui_manager_request_up_cancel(ui_manager_t *ui);`
  - `bool ui_manager_is_button_pressed(const ui_manager_t *ui);`
  - `bool ui_manager_consume_button_edge(ui_manager_t *ui);`
- **Yêu cầu định thời & lọc nhiễu (Non-blocking hoàn toàn dựa trên `bsp->get_time_ms()`):**
  1. **Lọc dội phím (Software Debounce 20 ms):** Lấy mẫu `bsp->button_read_raw()` định kỳ mỗi `10U` ms. Chỉ cập nhật trạng thái ổn định `debounced_pressed` khi 2 mẫu liên tiếp trùng khớp (`20U` ms); tạo cờ sườn nhấn mới `press_edge_latched` khi chuyển từ `false` sang `true`.
  2. **Bảo vệ chống giữ phím sẵn (Anti-Pre-Press):** Khi gọi `ui_manager_request_up_start()`, nếu `debounced_pressed == true` thì bật cờ `up_wait_release = true`, yêu cầu nhả phím hoàn toàn trước khi ghi nhận sườn nhấn xác nhận mới.
  3. **Hiệu ứng LED trực quan:** `UI_STATE_IDLE` (chu kỳ đảo `500U` ms / 1 Hz), `UI_STATE_WAIT_UP` (chu kỳ đảo `100U` ms / 5 Hz nháy), `UI_STATE_PROCESSING` (`led_set(true)` liên tục), `UI_STATE_WINK` (6 nhịp đảo nhanh trong `600U` ms rồi tự động trở về `IDLE`).

### 2.2. Module Giao vận `CTAPHID` (`ctaphid.h/.c`)
- **Định dạng khung 64 bytes (`FIDO2 CTAP2 §11.2.4`):**
  - **Initialization Packet:** `[CID: 4B][CMD: 1B (Bit 7 = 1)][BCNT: 2B Big-Endian][Payload: <= 57B]` (đệm `0x00U` phần còn lại).
  - **Continuation Packet:** `[CID: 4B][SEQ: 1B (0x00..0x7F, Bit 7 = 0)][Payload: <= 59B]` (đệm `0x00U` phần còn lại).
- **Xử lý Endianness & Căn chỉnh bộ nhớ (`MISRA-C Rule 11.3`):** Đọc/ghi `CID` (4B) và `BCNT` (2B) bằng phép dịch bit trên kiểu không dấu (`uint16_t` / `uint32_t`), không ép kiểu trực tiếp từ con trỏ `uint8_t *`.
- **Máy trạng thái 3 pha (`ctaphid_state_t`):**
  ```text
  CTAPHID_STATE_IDLE ──(Init có BCNT > 57B)──► CTAPHID_STATE_REASSEMBLING
         ▲                                            │
         │ (Xong / Hủy / Timeout 500ms)               │ (Nhận đủ BCNT bytes)
         └──────────────── CTAPHID_STATE_WAITING_UP ◄─┴─► (Gọi cbor_handler -> gửi phản hồi)
  ```
- **Bảng mã lệnh và tham số chuẩn:**

| Mã lệnh / Hằng số | Giá trị | Yêu cầu xử lý |
| :--- | :---: | :--- |
| `CTAPHID_BROADCAST_CID` | `0xFFFFFFFFUL` | Chỉ hợp lệ cho lệnh `CTAPHID_CMD_INIT` |
| `CTAPHID_CMD_INIT` | `0x86U` | `BCNT == 8U`; phản hồi 17B (`8B Nonce` + `4B CID mới` + `Proto=2` + `Ver=1.0.0` + `Cap=0x05`) |
| `CTAPHID_CMD_PING` | `0x81U` | Dội ngược toàn bộ payload nhận được (`0..2048B`) |
| `CTAPHID_CMD_WINK` | `0x88U` | Kích hoạt `ui_manager_trigger_wink()`, trả phản hồi 0 byte |
| `CTAPHID_CMD_CBOR` | `0x90U` | Gọi `ctx->cbor_handler()`; nếu `out_need_up == true` chuyển sang `WAITING_UP` |
| `CTAPHID_CMD_CANCEL` | `0x91U` | Hủy trạng thái `WAITING_UP` trên `active_cid`, trả mã `0x2D` (`CTAP2_ERR_KEEPALIVE_CANCEL`) |
| `CTAPHID_CMD_KEEPALIVE` | `0xBBU` | Tự động gửi mỗi `100U` ms khi ở `WAITING_UP` (`0x01U` Processing / `0x02U` UP Needed) |
| `CTAPHID_CMD_ERROR` | `0xBFU` | `0x01` Invalid CMD, `0x03` Invalid Len, `0x04` Invalid SEQ, `0x05` Timeout `500 ms`, `0x06` Channel Busy |

---

## 3. Phân rã Công việc & Tiến độ (Work Breakdown Structure - WBS)

| STT | Hạng mục công việc | Đầu ra | Trạng thái |
| :-: | :--- | :--- | :---: |
| 1 | Khởi tạo nhánh `feat/tv2-ky-ctaphid-ui`, cài đặt `ui_manager.h/.c` (Debounce 20 ms, LED FSM, UP poll/cancel) | `src/module/ui_manager/*` | `[ ]` |
| 2 | Cài đặt `ctaphid.h/.c` (Reassembly `<= 2048B`, Fragmentation, Channel Lock, Timeout `500 ms`, Keepalive `100 ms`) | `src/module/ctaphid/*` | `[ ]` |
| 3 | Xây dựng bộ Mock `usb_hid_if_t` + `board_bsp_if_t` và 7 kịch bản test trong `tests/test_ctaphid_host.c` | `tests/test_ctaphid_host.c` | `[ ]` |
| 4 | Biên dịch & vượt qua 100% test case với cờ `MISRA-C:2012 -Werror`, tạo Pull Request vào `main` | PR đạt chuẩn tích hợp Mốc 1 | `[ ]` |

---

## 4. Tiêu chuẩn Nghiệm thu & Kiểm thử (Acceptance Criteria & Verification)

### 4.1. Danh sách kịch bản kiểm thử bắt buộc trong `tests/test_ctaphid_host.c`
1. **TC-01 (Debounce & Anti-Pre-Press):** Tín hiệu nút rung nhiễu `< 20 ms` bị loại bỏ; nút bị giữ sẵn trước khi gọi `request_up_start` phải nhả ra mới nhận lần nhấn hợp lệ.
2. **TC-02 (`CTAPHID_INIT`):** Gửi 8 bytes Nonce trên `0xFFFFFFFFUL`, kiểm tra trả về đúng 17 bytes (`Nonce` khớp, `CID != 0`, `Proto == 2`, `Cap == 0x05`).
3. **TC-03 (`CTAPHID_PING` đa gói `200 bytes`):** Kiểm tra ghép mảnh (`1 Init + 3 Cont`) và phân mảnh phản hồi dội lại khớp toàn bộ 200 bytes.
4. **TC-04 (Channel Locking `ERR_CHANNEL_BUSY`):** Khi `CID 1` đang ghép mảnh dở, gói `PING` từ `CID 2` bị trả ngay lỗi `CTAPHID_ERR_CHANNEL_BUSY (0x06)` và không làm hỏng bộ đệm của `CID 1`.
5. **TC-05 (Reassembly Timeout `500 ms`):** Sau gói Init thiếu Continuation, tăng đồng hồ giả lập `+501 ms` và kiểm tra gói lỗi `CTAPHID_ERR_MSG_TIMEOUT (0x05)` + hồi phục về `IDLE`.
6. **TC-06 (`CTAPHID_KEEPALIVE` chu kỳ `100 ms`):** Với lệnh CBOR giả lập `need_up = true`, tua đồng hồ bước `100 ms` tới `350 ms`, xác nhận phát `>= 3` gói `0xBB` mang trạng thái `0x02U` trước khi xác nhận nút nhấn.
7. **TC-07 (`CTAPHID_CANCEL`):** Gửi `0x91U` trên `active_cid` trong lúc `WAITING_UP`, xác nhận hủy phiên chờ và trả trạng thái `0x2DU`.

### 4.2. Lệnh biên dịch & chạy kiểm thử bắt buộc trước khi gửi Pull Request
```bash
gcc -std=c11 -Isrc/interface -Isrc/module/ui_manager -Isrc/module/ctaphid \
    -Wall -Wextra -Werror -Wconversion -Wsign-conversion -Wshadow \
    -Wstrict-prototypes -Wmissing-prototypes -Wundef -Wvla -Wcast-align \
    src/module/ui_manager/ui_manager.c \
    src/module/ctaphid/ctaphid.c \
    tests/test_ctaphid_host.c \
    -o test_ctaphid_host && ./test_ctaphid_host
```
**Điều kiện đạt:** Lệnh biên dịch trả về **0 warnings / 0 errors** và toàn bộ `7/7` kịch bản trong `./test_ctaphid_host` đạt `PASS`.
