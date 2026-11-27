# Kế Hoạch Gói Công Việc `WP-03`: Bộ Mã Hóa `Canonical CBOR` & Máy Trạng Thái Giao Thức `CTAP2`

| Thuộc tính | Thông số chi tiết |
| :--- | :--- |
| **Mã gói công việc** | `WP-03` (Core CBOR Encoding/Decoding & FIDO2 CTAP2 Authenticator Logic) |
| **Thành viên đảm nhiệm** | Thành viên 3 — **Tuyên** |
| **Nhánh Git** | `feat/tv3-tuyen-cbor-ctap2` (tạo từ `main`) |
| **Phụ thuộc giao diện** | `src/interface/app_error.h`, `src/interface/crypto_if.h` (do `WP-01` khóa và cung cấp trên `main`) |
| **Chuẩn & Tài liệu tham chiếu** | `RFC 7049 §3.9` (Canonical CBOR); `FIDO CTAP v2.1` (`MakeCredential`, `GetAssertion`, `GetInfo`, `Reset`); `RFC 8152` (`COSE_Key`); `MISRA-C:2012` |

---

## 1. Phạm vi Bàn giao (Deliverables & File Ownership)

| Đường dẫn | Loại file | Mô tả chức năng kỹ thuật |
| :--- | :--- | :--- |
| `src/module/ctap2/cbor_codec.h` | Module Header | Khai báo `cbor_encoder_t`, `cbor_decoder_t`, Major Types và API mã hóa/giải mã Canonical CBOR |
| `src/module/ctap2/cbor_codec.c` | Module Source | Encoder/Decoder trên bộ đệm tĩnh, không `malloc`, không đệ quy (dùng stack độ sâu tĩnh `MAX_DEPTH = 8U`) |
| `src/module/ctap2/ctap2.h` | Module Header | Mã lệnh/mã lỗi `CTAP2`, struct ngữ cảnh `ctap2_ctx_t` (lưu cache `GetNextAssertion`) và API xử lý bản tin |
| `src/module/ctap2/ctap2.c` | Module Source | Đóng gói `authenticatorData`, `COSE_Key`, chuyển chữ ký sang `ASN.1 DER` và xử lý 5 lệnh CTAP2 |
| `tests/test_cbor_ctap2_host.c` | Host Unit Test | Bộ Mock `crypto_if_t` + test vector kiểm tra CBOR, `ASN.1 DER`, `MakeCredential`, `GetAssertion` trên PC |

> **Ràng buộc cô lập phần cứng:** Tuyệt đối không `#include` header của `pico-sdk`, `TinyUSB`, hoặc `mbedTLS` trực tiếp trong `src/module/ctap2/`. Mọi thao tác băm SHA-256, sinh khóa, ký số và truy vấn bản ghi đều gọi qua con trỏ hàm `const crypto_if_t *crypto`.

---

## 2. Đặc tả Kỹ thuật & Hợp đồng Giao diện (Technical Specification & ICD)

### 2.1. Bộ Mã hóa/Giải mã `Canonical CBOR` (`cbor_codec.h/.c`)
- **Mã hóa chuẩn `RFC 7049 §3.9` (Shortest-form encoding):**
  - Header 1 byte gồm `Major Type` (3 bit cao `[7:5]`: `0` uint, `1` nint, `2` bstr, `3` tstr, `4` array, `5` map, `7` simple/bool) và `Additional Info` (5 bit thấp `[4:0]`).
  - Giá trị `0..23` ghi trực tiếp vào 5 bit thấp; `24..255` dùng tag `24` + 1 byte; `256..65535` dùng tag `25` + 2 bytes Big-Endian; lớn hơn dùng tag `26` + 4 bytes Big-Endian.
- **Yêu cầu an toàn `MISRA-C:2012`:**
  1. Không sử dụng cấp phát động (`Dir 4.12`, `Rule 21.3`); toàn bộ thao tác thực hiện trên buffer do caller cấp với kiểm tra tràn `offset + need <= capacity` (`Rule 18.1`).
  2. Hàm `cbor_skip_value(cbor_decoder_t *dec)` dùng để bỏ qua các key mở rộng không dùng (như `extensions`, `pinAuth`) bắt buộc cài đặt bằng **vòng lặp + mảng stack độ sâu cố định (`CBOR_MAX_NESTING_DEPTH = 8U`)**, cấm gọi đệ quy (`Rule 17.2`).
  3. Tính toán số nguyên âm (`Major Type 1`: `-1 - N`) thực hiện trên `uint64_t` không dấu để tránh hành vi bất định (`Undefined Behavior`).

### 2.2. Cấu trúc Nhị phân `CTAP2` (`ctap2.h/.c`)
1. **Định dạng `authenticatorData` (Big-Endian):**
   - `rpIdHash` (`32B`): `SHA-256(rp.id)`
   - `flags` (`1B`): `0x01U` (`UP`), `0x40U` (`AT` — bật trong `MakeCredential`)
   - `signCount` (`4B Big-Endian`): lấy từ `crypto->next_sign_count()`
   - *(Mở rộng khi bật cờ `AT` trong `MakeCredential`):* `AAGUID (16B)` + `CredIDLen (2B Big-Endian)` + `CredID` + `COSE_Key`.
2. **Thứ tự 5 khóa bắt buộc trong `COSE_Key` (theo thứ tự từ điển byte của Canonical CBOR):**
   1. Key `1` (`0x01`) $\rightarrow$ `2` (`kty = EC2`)
   2. Key `3` (`0x03`) $\rightarrow$ `-7` (`alg = ES256`, `0x26`)
   3. Key `-1` (`0x20`) $\rightarrow$ `1` (`crv = P-256`)
   4. Key `-2` (`0x21`) $\rightarrow$ `bstr` `32B` tọa độ `X` (`pubkey_xy[0..31]`)
   5. Key `-3` (`0x22`) $\rightarrow$ `bstr` `32B` tọa độ `Y` (`pubkey_xy[32..63]`)
3. **Chuyển đổi chữ ký ECDSA P-256 `64B Raw (R || S)` sang `ASN.1 DER`:**
   - Cắt các byte `0x00U` thừa ở đầu `R` và `S` (giữ tối thiểu `1 byte`).
   - Nếu byte đầu sau khi cắt có MSB bật (`>= 0x80U`), chèn thêm `0x00U` phía trước để đảm bảo biểu diễn số nguyên dương trong ASN.1.
   - Đóng gói khung: `[0x30][TotalLen][0x02][LenR][R_der...][0x02][LenS][S_der...]`.
   - Dữ liệu băm trước khi ký: `SHA-256(authenticatorData || clientDataHash)`.

### 2.3. Ma trận Xử lý 5 Lệnh `CTAP2`
Hàm chính `ctap2_handle_cbor(ctap2_ctx_t *ctx, const uint8_t *req, uint16_t req_len, uint8_t *resp, uint16_t *out_resp_len, bool *out_need_up)` khớp trực tiếp với chữ ký `ctaphid_cbor_handler_fn` của `WP-02`:

| Mã lệnh | Tên lệnh | Yêu cầu UP (`out_need_up`) | Quy tắc xử lý bắt buộc theo chuẩn FIDO2 / WebAuthn |
| :---: | :--- | :---: | :--- |
| `0x04U` | `authenticatorGetInfo` | `false` | Trả CBOR Map gồm `1: ["FIDO_2_0"]`, `3: AAGUID (16B)`, `4: {"rk": true, "up": true, "plat": false}`, `5: maxMsgSize (1200)`, `7: maxCredentialCountInList (8)`, `8: maxCredentialIdLength (64)` |
| `0x01U` | `authenticatorMakeCredential` | `true` | Kiểm tra `pubKeyCredParams` có `alg = -7`. Nếu phát hiện khóa trùng trong `excludeList`, **vẫn bật `out_need_up = true`** (chờ xác nhận UP mới trả `0x19 CTAP2_ERR_CREDENTIAL_EXCLUDED`). Nếu hợp lệ, gọi `generate_credential()` và trả `fmt="none"`, `authData`, `attStmt={}` |
| `0x02U` | `authenticatorGetAssertion` | `true` *(hoặc `false`)* | Tìm khóa khớp `allowList` hoặc Resident Key theo `rpIdHash`. Không tìm thấy trả ngay `0x2E` (`NO_CREDENTIALS`, `up=false`). Nếu trình duyệt gửi **`options.up = false` (Silent Pre-flight Probing)**, trả kết quả ngay với `out_need_up = false` và `flags = 0x00U`. Nếu có nhiều RK khớp, lưu cache vào `ctap2_ctx_t` và trả `numberOfCredentials` |
| `0x08U` | `authenticatorGetNextAssertion` | `false` | Duyệt lần lượt các bản ghi khớp còn lại đã lưu từ phiên `GetAssertion` gần nhất; trả `0x2E` nếu hết |
| `0x07U` | `authenticatorReset` | `true` | Chờ xác nhận UP rồi gọi `crypto->reset_all_credentials()`, trả `0x00U` (`CTAP2_OK`) |

---

## 3. Phân rã Công việc & Tiến độ (Work Breakdown Structure - WBS)

| STT | Hạng mục công việc | Đầu ra | Trạng thái |
| :-: | :--- | :--- | :---: |
| 1 | Khởi tạo nhánh `feat/tv3-tuyen-cbor-ctap2`, cài đặt `cbor_codec.h/.c` (độc lập, bắt đầu ngay không cần chờ `crypto_if.h`) | `src/module/ctap2/cbor_codec.*` | `[ ]` |
| 2 | Sau khi `WP-01` đẩy `src/interface/crypto_if.h` lên `main`, cài đặt `ctap2.h/.c` (DER + `authData` + 5 lệnh CTAP2) | `src/module/ctap2/ctap2.*` | `[ ]` |
| 3 | Cài đặt Mock `crypto_if_t` và bộ test vector trong `tests/test_cbor_ctap2_host.c` | `tests/test_cbor_ctap2_host.c` | `[ ]` |
| 4 | Biên dịch & vượt qua 100% test case với cờ `MISRA-C:2012 -Werror`, tạo Pull Request vào `main` | PR đạt chuẩn tích hợp Mốc 2 | `[ ]` |

---

## 4. Tiêu chuẩn Nghiệm thu & Kiểm thử (Acceptance Criteria & Verification)

### 4.1. Danh sách kịch bản kiểm thử bắt buộc trong `tests/test_cbor_ctap2_host.c`
1. **TC-01 (CBOR Round-trip & `skip_value`):** Encode/Decode các giá trị `0`, `23`, `24`, `256`, `-1`, `-7`, `tstr`, `bstr`, Map/Array; kiểm tra `cbor_skip_value` qua cấu trúc Map lồng 3 cấp mà không dùng đệ quy.
2. **TC-02 (`ASN.1 DER` Corner Cases):** Kiểm thử 3 vector mẫu: `R[0] = 0x7F` (không thêm `0x00`), `R[0] = 0x80` (chèn `0x00` đầu), `R` có 2 byte `0x00` dẫn đầu (cắt gọn hợp lệ), tổng chiều dài nằm trong `70..72` bytes và byte đầu `0x30`.
3. **TC-03 (`GetInfo`):** Kiểm tra payload trả về bắt đầu bằng `0x00U` (`CTAP2_OK`), giải mã CBOR chứa đủ khóa `1, 3, 4, 5, 7, 8`.
4. **TC-04 (`MakeCredential` & `COSE_Key`):** Kiểm tra cờ `flags == 0x41U` (`AT | UP`), `signCount` định dạng Big-Endian, và thứ tự 5 khóa `COSE_Key` khớp byte-by-byte (`0x01 -> 0x03 -> 0x20 -> 0x21 -> 0x22`).
5. **TC-05 (`excludeList` & `Silent Probing up=false`):** `MakeCredential` với `cred_id` trùng phải yêu cầu `need_up == true` trước khi trả `0x19U`; `GetAssertion` với `options.up = false` bắt buộc trả `out_need_up == false`.
6. **TC-06 (`GetAssertion` + `GetNextAssertion`):** Khi có 2 Resident Keys cho cùng `rp.id`, `GetAssertion` trả `numberOfCredentials = 2` và `GetNextAssertion` trả tiếp bản ghi thứ 2.

### 4.2. Lệnh biên dịch & chạy kiểm thử bắt buộc trước khi gửi Pull Request
```bash
gcc -std=c11 -Isrc/interface -Isrc/module/ctap2 \
    -Wall -Wextra -Werror -Wconversion -Wsign-conversion -Wshadow \
    -Wstrict-prototypes -Wmissing-prototypes -Wundef -Wvla -Wcast-align \
    src/module/ctap2/cbor_codec.c \
    src/module/ctap2/ctap2.c \
    tests/test_cbor_ctap2_host.c \
    -o test_cbor_ctap2_host && ./test_cbor_ctap2_host
```
**Điều kiện đạt:** Lệnh biên dịch trả về **0 warnings / 0 errors** và toàn bộ `6/6` kịch bản trong `./test_cbor_ctap2_host` đạt `PASS`.
