/**
 * @file ctaphid.c
 * @brief Cài đặt Tầng Giao vận CTAPHID 64-Byte Framing & Non-blocking State Machine chuẩn MISRA-C:2012.
 *
 * @details
 * Giải thích sâu bản chất kỹ thuật & Quy tắc MISRA-C:2012 cho bảo vệ đồ án:
 * 1. Tại sao không ép kiểu con trỏ `(uint32_t *)&pkt[0]` hoặc `(uint16_t *)&pkt[5]`?
 *    - Theo **MISRA-C:2012 Rule 11.3**, cấm ép kiểu con trỏ giữa các kiểu dữ liệu có kích thước
 *      và yêu cầu căn chỉnh bộ nhớ (Alignment) khác nhau. Ví dụ: `pkt[5]` nằm ở địa chỉ lẻ (`offset 5`),
 *      nếu ép kiểu sang `(uint16_t *)` sẽ gây truy cập bộ nhớ lệch căn chỉnh (Unaligned Memory Access)
 *      và còn bị phụ thuộc vào thứ tự byte (Endianness) của kiến trúc CPU (ARM là Little-Endian,
 *      trong khi trường `BCNT` của CTAPHID là **Big-Endian**!).
 *    - Giải pháp chuẩn MISRA-C: Luôn lắp ráp và tách số nguyên đa byte bằng các phép dịch bit (`<<`, `>>`)
 *      trên kiểu không dấu có ép kiểu tường minh (`read_be16`, `read_be32`, `write_be32`).
 * 2. Cơ chế chống kẹt kênh khi Host gọi `CTAPHID_INIT (0x86)` trên kênh đang bận:
 *    - Theo đặc tả FIDO2 CTAP2 §8.1.9.1.3, nếu Host gửi lệnh `CTAPHID_INIT` lên đúng `active_cid`
 *      đang bị kẹt giữa chừng, thiết bị BẮT BUỘC phải hủy ngay giao dịch đang dở trên kênh đó
 *      (Abort/Resync) và trả về phản hồi `INIT` hợp lệ để trình duyệt đồng bộ lại kênh!
 * 3. Cơ chế `CTAPHID_KEEPALIVE (0xBB)` mỗi 100 ms:
 *    - Khi ở trạng thái `CTAPHID_STATE_WAITING_UP` (chờ người dùng bấm nút `BOOTSEL`), cứ mỗi 100 ms
 *      hàm `ctaphid_process_task()` tự động đóng gói 1 khung 64-byte có `CMD = 0xBB`, `BCNT = 1`,
 *      `Payload[0] = 0x02 (STATUS_UPNEEDED)` gửi lên trình duyệt, giữ cho giao dịch WebAuthn sống
 *      mượt mà cho tới khi người dùng nhấn nút hoặc nhấn "Cancel" trên màn hình.
 */

#include "ctaphid.h"
#include <string.h>

/* Phiên bản giao thức và thiết bị báo cáo trong gói CTAPHID_INIT (17 bytes) */
#define CTAPHID_PROTOCOL_VERSION        (2U)
#define CTAPHID_DEVICE_VERSION_MAJOR    (1U)
#define CTAPHID_DEVICE_VERSION_MINOR    (0U)
#define CTAPHID_DEVICE_VERSION_BUILD    (0U)

/* Thời gian chờ tối đa khi xin quyền User Presence (bấm nút BOOTSEL): 15.000 ms (15 giây) */
#define CTAPHID_UP_TIMEOUT_MS           (15000U)

/* Một số mã trạng thái CTAP2 cơ bản dùng cho bộ xử lý CBOR mặc định ở Milestone 1 */
#define CTAP2_STATUS_OK                 (0x00U)
#define CTAP2_ERR_INVALID_COMMAND       (0x01U)
#define CTAP2_ERR_KEEPALIVE_CANCEL      (0x2DU)
#define CTAP2_ERR_USER_ACTION_TIMEOUT   (0x2FU)

/*--------------------------------------------------------------------
 * CÁC HÀM TIỆN ÍCH ĐỌC/GHI SỐ NGUYÊN BIG-ENDIAN (MISRA-C Rule 11.3)
 *--------------------------------------------------------------------*/

/**
 * @brief Đọc số nguyên 32-bit Big-Endian từ mảng 4 byte mà không ép kiểu con trỏ.
 */
static uint32_t read_be32(const uint8_t buf[4])
{
    return ((uint32_t)buf[0] << 24U) |
           ((uint32_t)buf[1] << 16U) |
           ((uint32_t)buf[2] << 8U)  |
           ((uint32_t)buf[3]);
}

/**
 * @brief Ghi số nguyên 32-bit ra mảng 4 byte theo thứ tự Big-Endian.
 */
static void write_be32(uint8_t buf[4], uint32_t val)
{
    buf[0] = (uint8_t)((val >> 24U) & 0xFFU);
    buf[1] = (uint8_t)((val >> 16U) & 0xFFU);
    buf[2] = (uint8_t)((val >> 8U)  & 0xFFU);
    buf[3] = (uint8_t)(val & 0xFFU);
}

/**
 * @brief Đọc số nguyên 16-bit Big-Endian (trường BCNT) từ mảng 2 byte.
 */
static uint16_t read_be16(const uint8_t buf[2])
{
    return (uint16_t)(((uint16_t)buf[0] << 8U) | (uint16_t)buf[1]);
}

/**
 * @brief Ghi số nguyên 16-bit (trường BCNT) ra mảng 2 byte theo thứ tự Big-Endian.
 */
static void write_be16(uint8_t buf[2], uint16_t val)
{
    buf[0] = (uint8_t)((val >> 8U) & 0xFFU);
    buf[1] = (uint8_t)(val & 0xFFU);
}

/*--------------------------------------------------------------------
 * HÀM PHÂN MẢNH & GỬI BẢN TIN PHẢN HỒI CTAPHID (FRAGMENTATION)
 *--------------------------------------------------------------------*/

/**
 * @brief Phân mảnh một bản tin CTAPHID bất kỳ thành chuỗi các khung 64-byte và đẩy xuống USB.
 *
 * @param[in,out] ctx     Con trỏ ngữ cảnh CTAPHID.
 * @param[in]     cid     Mã kênh Channel ID (4 bytes Big-Endian trên đường truyền).
 * @param[in]     cmd     Mã lệnh phản hồi (Bit 7 = 1, ví dụ `0x86`, `0x90`, `0xBB`, `0xBF`).
 * @param[in]     payload Con trỏ tới dữ liệu payload (có thể NULL nếu `len == 0U`).
 * @param[in]     len     Tổng độ dài payload (`BCNT`).
 */
static void ctaphid_send_message(ctaphid_ctx_t *ctx,
                                 uint32_t       cid,
                                 uint8_t        cmd,
                                 const uint8_t *payload,
                                 uint16_t       len)
{
    uint8_t frame[USB_HID_REPORT_SIZE];
    (void)memset(frame, 0, sizeof(frame));

    /* 1. Tạo gói Initialization Packet đầu tiên (64 bytes) */
    write_be32(&frame[0], cid);
    frame[4] = cmd;
    write_be16(&frame[5], len);

    uint16_t offset = 0U;
    uint16_t chunk_len = (len > CTAPHID_INIT_PAYLOAD_SIZE) ? CTAPHID_INIT_PAYLOAD_SIZE : len;

    if ((chunk_len > 0U) && (payload != NULL)) {
        (void)memcpy(&frame[7], &payload[0], chunk_len);
        offset = chunk_len;
    }

    (void)ctx->usb_hid->send_report(frame);
    ctx->stat_tx_frames = ctx->stat_tx_frames + 1U;

    /* 2. Nếu vẫn còn dữ liệu dư (> 57 bytes), gửi tiếp chuỗi gói Continuation Packets */
    uint8_t seq = 0U;
    while ((offset < len) && (payload != NULL)) {
        (void)memset(frame, 0, sizeof(frame));
        write_be32(&frame[0], cid);
        frame[4] = (uint8_t)(seq & 0x7FU); /* Bit 7 của gói Continuation bắt buộc bằng 0 */

        uint16_t remain = (uint16_t)(len - offset);
        chunk_len = (remain > CTAPHID_CONT_PAYLOAD_SIZE) ? CTAPHID_CONT_PAYLOAD_SIZE : remain;

        (void)memcpy(&frame[5], &payload[offset], chunk_len);
        offset = (uint16_t)(offset + chunk_len);
        seq    = (uint8_t)(seq + 1U);

        (void)ctx->usb_hid->send_report(frame);
        ctx->stat_tx_frames = ctx->stat_tx_frames + 1U;
    }
}

/**
 * @brief Gửi gói báo lỗi tầng giao vận `CTAPHID_ERROR (0xBF)` (1 byte mã lỗi).
 */
static void ctaphid_send_error(ctaphid_ctx_t *ctx, uint32_t cid, uint8_t err_code)
{
    uint8_t err_payload[1];
    err_payload[0] = err_code;
    ctaphid_send_message(ctx, cid, CTAPHID_CMD_ERROR, err_payload, 1U);
}

/**
 * @brief Đưa máy trạng thái giao dịch CTAPHID về trạng thái rảnh (`CTAPHID_STATE_IDLE`).
 */
static void ctaphid_reset_transaction(ctaphid_ctx_t *ctx)
{
    ctx->state          = CTAPHID_STATE_IDLE;
    ctx->active_cid     = 0UL;
    ctx->active_cmd     = 0U;
    ctx->expected_bcnt  = 0U;
    ctx->received_bytes = 0U;
    ctx->expected_seq   = 0U;
    ctx->pending_tx_len = 0U;
}

/*--------------------------------------------------------------------
 * BỘ XỬ LÝ CÁC LỆNH CTAPHID ĐÃ GHÉP ĐỦ MẢNH (COMPLETE MESSAGE DISPATCHER)
 *--------------------------------------------------------------------*/

/**
 * @brief Bộ xử lý CBOR mặc định cho Milestone 1 (khi chưa gắn tầng CTAP2 đầy đủ ở Milestone 2).
 *
 * @details
 * Để người dùng có thể kiểm thử thực hành toàn bộ luồng `USB HID -> CTAPHID -> User Presence
 * (BOOTSEL) -> KEEPALIVE (0xBB)` ngay tại Milestone 1:
 * - Nếu nhận mã lệnh giả lập `0xFE` (Test UP Command): Yêu cầu người dùng bấm nút `BOOTSEL`
 *   trong vòng 15 giây (trong lúc chờ sẽ bắn `CTAPHID_KEEPALIVE` mỗi 100 ms!).
 * - Với các lệnh CTAP2 khác: Trả về `CTAP2_ERR_INVALID_COMMAND (0x01)` cho tới khi Milestone 2
 *   đăng ký hàm `ctap2_handle_cbor()`.
 */
static void ctaphid_default_cbor_handler(const uint8_t *req_payload,
                                         uint16_t       req_len,
                                         uint8_t       *resp_payload,
                                         uint16_t      *out_resp_len,
                                         bool          *out_need_up)
{
    *out_need_up = false;

    if ((req_payload == NULL) || (req_len == 0U)) {
        resp_payload[0] = CTAP2_ERR_INVALID_COMMAND;
        *out_resp_len   = 1U;
        return;
    }

    uint8_t ctap2_cmd = req_payload[0];
    if (ctap2_cmd == 0xFEU) {
        /* Lệnh kiểm thử User Presence + KEEPALIVE dành riêng cho Milestone 1 */
        *out_need_up    = true;
        resp_payload[0] = CTAP2_STATUS_OK;
        resp_payload[1] = 0xA5U; /* Byte đánh dấu đã bấm nút BOOTSEL thành công */
        *out_resp_len   = 2U;
    } else {
        resp_payload[0] = CTAP2_ERR_INVALID_COMMAND;
        *out_resp_len   = 1U;
    }
}

/**
 * @brief Xử lý lệnh `CTAPHID_INIT (0x86)`: Cấp phát hoặc đồng bộ lại Channel ID (CID).
 *
 * @details
 * Theo đặc tả FIDO2 CTAP2 §8.1.9.1.3:
 * - Yêu cầu `INIT` phải có `BCNT == 8` (8 bytes Nonce ngẫu nhiên từ trình duyệt/OS).
 * - Phản hồi `INIT` phải dài chính xác **17 bytes**:
 *   + Bytes `0..7` (8B): Echo lại đúng 8 bytes Nonce của Host.
 *   + Bytes `8..11` (4B): Channel ID (`CID`) được cấp phát (nếu gửi trên `0xFFFFFFFF`) hoặc
 *     giữ nguyên `CID` hiện tại (nếu gửi trên kênh đã tồn tại để resync).
 *   + Byte `12` (1B): Phiên bản giao thức CTAPHID (`2`).
 *   + Bytes `13..15` (3B): Phiên bản thiết bị Major, Minor, Build (`1, 0, 0`).
 *   + Byte `16` (1B): Cờ năng lực `CAP_WINK (0x01) | CAP_CBOR (0x04) | CAP_NMSG (0x08) = 0x0D`.
 */
static void ctaphid_handle_init_cmd(ctaphid_ctx_t *ctx, uint32_t req_cid, const uint8_t *nonce_8b, uint16_t bcnt)
{
    if (bcnt != 8U) {
        ctaphid_send_error(ctx, req_cid, CTAPHID_ERR_INVALID_LEN);
        return;
    }

    uint32_t assigned_cid = req_cid;
    if (req_cid == CTAPHID_BROADCAST_CID) {
        assigned_cid = ctx->next_alloc_cid;
        ctx->next_alloc_cid = ctx->next_alloc_cid + 1UL;
        if ((ctx->next_alloc_cid == 0UL) || (ctx->next_alloc_cid == CTAPHID_BROADCAST_CID)) {
            ctx->next_alloc_cid = 1UL;
        }
    }

    uint8_t resp[17];
    (void)memcpy(&resp[0], nonce_8b, 8U);
    write_be32(&resp[8], assigned_cid);
    resp[12] = CTAPHID_PROTOCOL_VERSION;
    resp[13] = CTAPHID_DEVICE_VERSION_MAJOR;
    resp[14] = CTAPHID_DEVICE_VERSION_MINOR;
    resp[15] = CTAPHID_DEVICE_VERSION_BUILD;
    resp[16] = (uint8_t)(CTAPHID_CAP_WINK | CTAPHID_CAP_CBOR | CTAPHID_CAP_NMSG);

    ctaphid_send_message(ctx, req_cid, CTAPHID_CMD_INIT, resp, (uint16_t)sizeof(resp));
}

/**
 * @brief Thực thi một thông điệp CTAPHID sau khi đã ghép đủ `expected_bcnt` bytes.
 */
static void ctaphid_execute_complete_message(ctaphid_ctx_t *ctx)
{
    uint32_t cid  = ctx->active_cid;
    uint8_t  cmd  = ctx->active_cmd;
    uint16_t bcnt = ctx->expected_bcnt;

    switch (cmd) {
        case CTAPHID_CMD_INIT:
            ctaphid_handle_init_cmd(ctx, cid, ctx->rx_payload, bcnt);
            ctaphid_reset_transaction(ctx);
            break;

        case CTAPHID_CMD_PING:
            /* Lệnh PING (0x81): Dội ngược toàn bộ payload (kể cả payload > 57 bytes đa gói) về Host */
            ctaphid_send_message(ctx, cid, CTAPHID_CMD_PING, ctx->rx_payload, bcnt);
            ctaphid_reset_transaction(ctx);
            break;

        case CTAPHID_CMD_WINK:
            /* Lệnh WINK (0x88): Yêu cầu BCNT == 0, kích hoạt nháy đèn LED và trả gói WINK rỗng */
            if (bcnt != 0U) {
                ctaphid_send_error(ctx, cid, CTAPHID_ERR_INVALID_LEN);
            } else {
                ui_manager_trigger_wink(ctx->ui);
                ctaphid_send_message(ctx, cid, CTAPHID_CMD_WINK, NULL, 0U);
            }
            ctaphid_reset_transaction(ctx);
            break;

        case CTAPHID_CMD_CANCEL:
            /* Lệnh CANCEL (0x91) khi không ở trạng thái chờ thì chỉ cần xóa giao dịch */
            ctaphid_reset_transaction(ctx);
            break;

        case CTAPHID_CMD_CBOR:
            if (bcnt == 0U) {
                ctaphid_send_error(ctx, cid, CTAPHID_ERR_INVALID_LEN);
                ctaphid_reset_transaction(ctx);
            } else {
                uint16_t resp_len = 0U;
                bool     need_up  = false;

                ctx->cbor_handler(ctx->rx_payload, bcnt, ctx->tx_payload, &resp_len, &need_up);

                if (need_up) {
                    /*
                     * Chuyển sang trạng thái chờ người dùng nhấn nút BOOTSEL (Non-blocking):
                     * Bắt đầu bộ đếm thời gian UP và gửi gói KEEPALIVE (0xBB) mỗi 100 ms.
                     */
                    ctx->pending_tx_len    = resp_len;
                    ctx->state             = CTAPHID_STATE_WAITING_UP;
                    ctx->last_keepalive_ms = ctx->bsp->get_time_ms();
                    ui_manager_request_up_start(ctx->ui, CTAPHID_UP_TIMEOUT_MS);
                } else {
                    ctaphid_send_message(ctx, cid, CTAPHID_CMD_CBOR, ctx->tx_payload, resp_len);
                    ctaphid_reset_transaction(ctx);
                }
            }
            break;

        default:
            ctaphid_send_error(ctx, cid, CTAPHID_ERR_INVALID_CMD);
            ctaphid_reset_transaction(ctx);
            break;
    }
}

/*--------------------------------------------------------------------
 * XỬ LÝ KHUNG 64-BYTE ĐẾN TỪ USB HID (PACKET FRAMING & REASSEMBLY)
 *--------------------------------------------------------------------*/

/**
 * @brief Xử lý 1 khung 64-byte vừa lấy ra từ hàng đợi thu USB HID.
 */
static void ctaphid_handle_incoming_frame(ctaphid_ctx_t *ctx, const uint8_t pkt[USB_HID_REPORT_SIZE])
{
    uint32_t cid      = read_be32(&pkt[0]);
    uint8_t  cmd_seq  = pkt[4];
    bool     is_init  = ((cmd_seq & 0x80U) != 0U);
    uint32_t now_ms   = ctx->bsp->get_time_ms();

    ctx->stat_rx_frames = ctx->stat_rx_frames + 1U;

    /* 1. Kiểm tra tính hợp lệ của Channel ID (CID == 0 luôn bị cấm theo đặc tả) */
    if (cid == 0UL) {
        ctaphid_send_error(ctx, cid, CTAPHID_ERR_INVALID_CHANNEL);
        return;
    }

    /* 2. Xử lý trường hợp kênh đang bận phục vụ một CID khác */
    if ((ctx->state != CTAPHID_STATE_IDLE) && (cid != ctx->active_cid)) {
        /*
         * Nếu một kênh khác gửi gói đến khi thiết bị đang bận ghép mảnh hoặc chờ bấm nút,
         * phải trả về ngay `ERR_CHANNEL_BUSY (0x06)` trên CID của kẻ chen ngang mà KHÔNG
         * làm hỏng giao dịch của `active_cid` hiện tại!
         */
        ctaphid_send_error(ctx, cid, CTAPHID_ERR_CHANNEL_BUSY);
        return;
    }

    /* 3. Xử lý các gói gửi trên cùng `active_cid` khi đang chờ người dùng bấm nút BOOTSEL */
    if (ctx->state == CTAPHID_STATE_WAITING_UP) {
        if (is_init && (cmd_seq == CTAPHID_CMD_CANCEL)) {
            /* Trình duyệt gửi lệnh CTAPHID_CANCEL (0x91) -> Hủy chờ nút và trả lỗi 0x2D */
            ui_manager_request_up_cancel(ctx->ui);
            uint8_t cancel_resp[1] = { CTAP2_ERR_KEEPALIVE_CANCEL };
            ctaphid_send_message(ctx, cid, CTAPHID_CMD_CBOR, cancel_resp, 1U);
            ctaphid_reset_transaction(ctx);
            return;
        }
        if (is_init && (cmd_seq == CTAPHID_CMD_INIT)) {
            /* Cho phép lệnh INIT đồng bộ lại kênh ngay cả khi đang chờ */
            ui_manager_request_up_cancel(ctx->ui);
            ctaphid_reset_transaction(ctx);
        } else {
            ctaphid_send_error(ctx, cid, CTAPHID_ERR_CHANNEL_BUSY);
            return;
        }
    }

    /* 4. Phân nhánh xử lý gói Initialization (Bit 7 = 1) và Continuation (Bit 7 = 0) */
    if (is_init) {
        uint8_t  cmd  = cmd_seq;
        uint16_t bcnt = read_be16(&pkt[5]);

        /* Trên kênh Broadcast (0xFFFFFFFF), chỉ duy nhất lệnh CTAPHID_INIT (0x86) được phép chạy */
        if ((cid == CTAPHID_BROADCAST_CID) && (cmd != CTAPHID_CMD_INIT)) {
            ctaphid_send_error(ctx, cid, CTAPHID_ERR_INVALID_CHANNEL);
            return;
        }

        /* Nếu đang ghép mảnh dở trên cùng CID mà Host gửi lệnh INIT, hủy giao dịch cũ để resync */
        if (ctx->state == CTAPHID_STATE_REASSEMBLING) {
            if (cmd == CTAPHID_CMD_INIT) {
                ctaphid_reset_transaction(ctx);
            } else {
                /* Nhận một gói Init khác khi chưa kết thúc gói trước -> lỗi thứ tự SEQ */
                ctaphid_send_error(ctx, cid, CTAPHID_ERR_INVALID_SEQ);
                ctaphid_reset_transaction(ctx);
                return;
            }
        }

        /* Kiểm tra giới hạn bộ đệm tĩnh (Chống tràn bộ nhớ theo MISRA-C Dir 4.1 / Rule 18.1) */
        if (bcnt > CTAPHID_MAX_PAYLOAD_SIZE) {
            ctaphid_send_error(ctx, cid, CTAPHID_ERR_INVALID_LEN);
            ctaphid_reset_transaction(ctx);
            return;
        }

        /* Khởi tạo phiên ghép mảnh mới */
        ctx->active_cid       = cid;
        ctx->active_cmd       = cmd;
        ctx->expected_bcnt    = bcnt;
        ctx->expected_seq     = 0U;
        ctx->last_pkt_time_ms = now_ms;

        uint16_t copy_len = (bcnt > CTAPHID_INIT_PAYLOAD_SIZE) ? CTAPHID_INIT_PAYLOAD_SIZE : bcnt;
        if (copy_len > 0U) {
            (void)memcpy(&ctx->rx_payload[0], &pkt[7], copy_len);
        }
        ctx->received_bytes = copy_len;

        if (ctx->received_bytes >= ctx->expected_bcnt) {
            /* Gói đơn (Single-packet message <= 57 bytes) đã đủ dữ liệu -> Thực thi ngay! */
            ctaphid_execute_complete_message(ctx);
        } else {
            /* Gói đa mảnh (> 57 bytes) -> Chuyển sang trạng thái chờ các gói Continuation */
            ctx->state = CTAPHID_STATE_REASSEMBLING;
        }
    } else {
        /* Gói Continuation (Bit 7 = 0): Chỉ hợp lệ khi đang ở trạng thái CTAPHID_STATE_REASSEMBLING */
        if (ctx->state != CTAPHID_STATE_REASSEMBLING) {
            /* Bỏ qua gói Continuation mồ côi theo chuẩn CTAP2 */
            return;
        }

        uint8_t seq = cmd_seq;
        if (seq != ctx->expected_seq) {
            /* Sai thứ tự gói Continuation -> Báo lỗi ERR_INVALID_SEQ (0x04) và hủy phiên */
            ctaphid_send_error(ctx, cid, CTAPHID_ERR_INVALID_SEQ);
            ctaphid_reset_transaction(ctx);
            return;
        }

        uint16_t remain   = (uint16_t)(ctx->expected_bcnt - ctx->received_bytes);
        uint16_t copy_len = (remain > CTAPHID_CONT_PAYLOAD_SIZE) ? CTAPHID_CONT_PAYLOAD_SIZE : remain;

        (void)memcpy(&ctx->rx_payload[ctx->received_bytes], &pkt[5], copy_len);
        ctx->received_bytes   = (uint16_t)(ctx->received_bytes + copy_len);
        ctx->expected_seq     = (uint8_t)(ctx->expected_seq + 1U);
        ctx->last_pkt_time_ms = now_ms;

        if (ctx->received_bytes >= ctx->expected_bcnt) {
            /* Đã ghép đủ toàn bộ `expected_bcnt` bytes -> Thực thi thông điệp! */
            ctaphid_execute_complete_message(ctx);
        }
    }
}

/*--------------------------------------------------------------------
 * CÁC HÀM PUBLIC API CỦA MODULE CTAPHID
 *--------------------------------------------------------------------*/

app_err_t ctaphid_init(ctaphid_ctx_t        *ctx,
                       const usb_hid_if_t   *usb_hid,
                       const board_bsp_if_t *bsp,
                       ui_manager_t         *ui)
{
    if ((ctx == NULL) || (usb_hid == NULL) || (bsp == NULL) || (ui == NULL)) {
        return APP_ERR_INVALID_PARAM;
    }

    (void)memset(ctx, 0, sizeof(ctaphid_ctx_t));
    ctx->usb_hid        = usb_hid;
    ctx->bsp            = bsp;
    ctx->ui             = ui;
    ctx->cbor_handler   = ctaphid_default_cbor_handler;
    ctx->state          = CTAPHID_STATE_IDLE;
    ctx->next_alloc_cid = 0x00010001UL; /* CID khởi đầu hợp lệ khác 0 và khác 0xFFFFFFFF */

    return APP_ERR_OK;
}

void ctaphid_set_cbor_handler(ctaphid_ctx_t *ctx, ctaphid_cbor_handler_fn handler)
{
    if ((ctx != NULL) && (handler != NULL)) {
        ctx->cbor_handler = handler;
    }
}

void ctaphid_check_and_send_keepalive(ctaphid_ctx_t *ctx, uint8_t status_code)
{
    if ((ctx == NULL) || (ctx->bsp == NULL) || (ctx->active_cid == 0UL)) {
        return;
    }

    uint32_t now_ms = ctx->bsp->get_time_ms();
    if ((now_ms - ctx->last_keepalive_ms) >= CTAPHID_KEEPALIVE_INTERVAL_MS) {
        ctx->last_keepalive_ms = now_ms;
        uint8_t ka_payload[1];
        ka_payload[0] = status_code;
        ctaphid_send_message(ctx, ctx->active_cid, CTAPHID_CMD_KEEPALIVE, ka_payload, 1U);
        ctx->stat_keepalives = ctx->stat_keepalives + 1U;
    }
}

void ctaphid_process_task(ctaphid_ctx_t *ctx)
{
    if ((ctx == NULL) || (ctx->usb_hid == NULL) || (ctx->bsp == NULL)) {
        return;
    }

    /* 1. Rút các gói 64-byte từ hàng đợi USB HID ra xử lý */
    uint8_t rx_frame[USB_HID_REPORT_SIZE];
    while (ctx->usb_hid->receive_report(rx_frame)) {
        ctaphid_handle_incoming_frame(ctx, rx_frame);
    }

    uint32_t now_ms = ctx->bsp->get_time_ms();

    /* 2. Kiểm tra Timeout 500 ms khi đang ghép mảnh dở dang các gói Continuation */
    if (ctx->state == CTAPHID_STATE_REASSEMBLING) {
        if ((now_ms - ctx->last_pkt_time_ms) >= CTAPHID_FRAME_TIMEOUT_MS) {
            ctaphid_send_error(ctx, ctx->active_cid, CTAPHID_ERR_MSG_TIMEOUT);
            ctaphid_reset_transaction(ctx);
        }
    }

    /* 3. Xử lý trạng thái non-blocking chờ người dùng bấm nút BOOTSEL + phát KEEPALIVE 100 ms */
    if (ctx->state == CTAPHID_STATE_WAITING_UP) {
        ctaphid_check_and_send_keepalive(ctx, CTAPHID_STATUS_UPNEEDED);

        ui_up_result_t up_res = ui_manager_request_up_poll(ctx->ui);
        if (up_res == UI_UP_APPROVED) {
            /* Người dùng đã nhấn nút BOOTSEL! Gửi phản hồi CBOR đã chuẩn bị sẵn */
            ctaphid_send_message(ctx, ctx->active_cid, CTAPHID_CMD_CBOR,
                                 ctx->tx_payload, ctx->pending_tx_len);
            ctaphid_reset_transaction(ctx);
        } else if (up_res == UI_UP_TIMEOUT) {
            /* Quá 15 giây người dùng không bấm nút -> Trả mã lỗi CTAP2_ERR_USER_ACTION_TIMEOUT (0x2F) */
            uint8_t timeout_resp[1] = { CTAP2_ERR_USER_ACTION_TIMEOUT };
            ctaphid_send_message(ctx, ctx->active_cid, CTAPHID_CMD_CBOR, timeout_resp, 1U);
            ctaphid_reset_transaction(ctx);
        } else {
            /* Vẫn đang chờ (UI_UP_PENDING), vòng lặp tiếp tục chạy non-blocking */
        }
    }
}
