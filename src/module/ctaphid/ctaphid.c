/**
 * @file ctaphid.c
 * @brief Cai dat giao van CTAPHID tren USB HID report 64 byte.
 *
 * Module khong phu thuoc TinyUSB/Pico SDK. Moi thao tac USB va thoi gian
 * deu duoc thuc hien thong qua usb_hid_if_t va board_bsp_if_t.
 */

#include "ctaphid.h"

#include <string.h>

/* CTAP2 status code dung cho mot so ket qua UI cua CTAPHID. */
#define CTAPHID_CTAP2_ERR_KEEPALIVE_CANCEL   (0x2DU)
#define CTAPHID_CTAP2_ERR_USER_ACTION_TIMEOUT (0x2FU)
#define CTAPHID_CTAP2_ERR_OTHER               (0x7FU)

/* Gia tri noi bo: tx_next_seq == 0xFF nghia la chua gui Initialization Packet. */
#define CTAPHID_TX_INIT_PENDING               (0xFFU)

#define CTAPHID_PROTOCOL_VERSION              (2U)
#define CTAPHID_FIRMWARE_MAJOR                 (1U)
#define CTAPHID_FIRMWARE_MINOR                 (0U)
#define CTAPHID_FIRMWARE_BUILD                 (0U)
#define CTAPHID_CAPABILITIES                   (0x05U)


/* =========================================================
 * 1. CAC HAM HO TRO BIG-ENDIAN VA KICH THUOC
 * ========================================================= */

static uint32_t ctaphid_read_u32_be(const uint8_t *data)
{
    uint32_t value;

    value = ((uint32_t)data[0] << 24U) |
            ((uint32_t)data[1] << 16U) |
            ((uint32_t)data[2] << 8U) |
            (uint32_t)data[3];

    return value;
}


static uint16_t ctaphid_read_u16_be(const uint8_t *data)
{
    uint16_t value;

    value = (uint16_t)(((uint16_t)data[0] << 8U) |
                      (uint16_t)data[1]);

    return value;
}


static void ctaphid_write_u32_be(uint8_t *data, uint32_t value)
{
    data[0] = (uint8_t)((value >> 24U) & 0xFFU);
    data[1] = (uint8_t)((value >> 16U) & 0xFFU);
    data[2] = (uint8_t)((value >> 8U) & 0xFFU);
    data[3] = (uint8_t)(value & 0xFFU);
}


static uint16_t ctaphid_min_u16(uint16_t left, uint16_t right)
{
    return (left < right) ? left : right;
}


/* =========================================================
 * 2. KIEM TRA CONTEXT VA RESET TRANG THAI NHAN
 * ========================================================= */

static bool ctaphid_context_is_valid(const ctaphid_ctx_t *ctx)
{
    bool valid;

    valid = ((ctx != NULL) &&
             (ctx->usb != NULL) &&
             (ctx->usb->is_tx_ready != NULL) &&
             (ctx->usb->send_report != NULL) &&
             (ctx->usb->receive_report != NULL) &&
             (ctx->bsp != NULL) &&
             (ctx->bsp->get_time_ms != NULL) &&
             (ctx->ui != NULL) &&
             (ctx->cbor_handler != NULL));

    return valid;
}


static void ctaphid_clear_rx_state(ctaphid_ctx_t *ctx)
{
    ctx->state = CTAPHID_STATE_IDLE;
    ctx->rx_cid = 0U;
    ctx->rx_cmd = 0U;
    ctx->rx_expected_len = 0U;
    ctx->rx_received_len = 0U;
    ctx->rx_next_seq = 0U;
    ctx->rx_last_packet_ms = 0U;
}


/* =========================================================
 * 3. TAO VA GUI THONG DIEP CTAPHID
 * ========================================================= */

static app_err_t ctaphid_start_tx(
    ctaphid_ctx_t *ctx,
    uint32_t cid,
    uint8_t cmd,
    const uint8_t *payload,
    uint16_t payload_len)
{
    app_err_t result;

    result = APP_ERR_OK;

    if (!ctaphid_context_is_valid(ctx))
    {
        result = APP_ERR_INVALID_PARAM;
    }
    else if (ctx->tx_active)
    {
        result = APP_ERR_BUSY;
    }
    else if ((payload_len > CTAPHID_MAX_MESSAGE_SIZE) ||
             ((payload_len > 0U) && (payload == NULL)))
    {
        result = APP_ERR_INVALID_PARAM;
    }
    else
    {
        /* Khong copy neu payload da nam trong tx_payload. */
        if ((payload_len > 0U) && (payload != ctx->tx_payload))
        {
            (void)memcpy(ctx->tx_payload, payload, (size_t)payload_len);
        }

        ctx->tx_cid = cid;
        ctx->tx_cmd = cmd;
        ctx->tx_length = payload_len;
        ctx->tx_offset = 0U;
        ctx->tx_next_seq = CTAPHID_TX_INIT_PENDING;
        ctx->tx_active = true;
    }

    return result;
}


static app_err_t ctaphid_send_error(
    ctaphid_ctx_t *ctx,
    uint32_t cid,
    ctaphid_error_t error_code)
{
    uint8_t payload[1];

    payload[0] = (uint8_t)error_code;

    return ctaphid_start_tx(
        ctx,
        cid,
        (uint8_t)CTAPHID_CMD_ERROR,
        payload,
        (uint16_t)sizeof(payload));
}


static app_err_t ctaphid_send_ctap2_error(
    ctaphid_ctx_t *ctx,
    uint32_t cid,
    uint8_t status_code)
{
    ctx->tx_payload[0] = status_code;

    return ctaphid_start_tx(
        ctx,
        cid,
        (uint8_t)CTAPHID_CMD_CBOR,
        ctx->tx_payload,
        1U);
}


/* Gui toi da mot HID report moi lan goi; khong cho doi USB ready. */
static void ctaphid_pump_tx(ctaphid_ctx_t *ctx)
{
    uint8_t report[CTAPHID_REPORT_SIZE];
    uint16_t remaining;
    uint16_t chunk_len;
    app_err_t send_result;

    if ((!ctx->tx_active) || (!ctx->usb->is_tx_ready()))
    {
        return;
    }

    (void)memset(report, 0, sizeof(report));
    ctaphid_write_u32_be(&report[0], ctx->tx_cid);

    if (ctx->tx_next_seq == CTAPHID_TX_INIT_PENDING)
    {
        report[4] = ctx->tx_cmd;
        report[5] = (uint8_t)((ctx->tx_length >> 8U) & 0xFFU);
        report[6] = (uint8_t)(ctx->tx_length & 0xFFU);

        chunk_len = ctaphid_min_u16(
            ctx->tx_length,
            (uint16_t)CTAPHID_INIT_DATA_SIZE);

        if (chunk_len > 0U)
        {
            (void)memcpy(
                &report[CTAPHID_INIT_HEADER_SIZE],
                ctx->tx_payload,
                (size_t)chunk_len);
        }

        send_result = ctx->usb->send_report(report);

        if (send_result == APP_ERR_OK)
        {
            ctx->tx_offset = chunk_len;
            ctx->tx_next_seq = 0U;

            if (ctx->tx_offset >= ctx->tx_length)
            {
                ctx->tx_active = false;
            }
        }
    }
    else
    {
        report[4] = ctx->tx_next_seq;
        remaining = (uint16_t)(ctx->tx_length - ctx->tx_offset);
        chunk_len = ctaphid_min_u16(
            remaining,
            (uint16_t)CTAPHID_CONT_DATA_SIZE);

        if (chunk_len > 0U)
        {
            (void)memcpy(
                &report[CTAPHID_CONT_HEADER_SIZE],
                &ctx->tx_payload[ctx->tx_offset],
                (size_t)chunk_len);
        }

        send_result = ctx->usb->send_report(report);

        if (send_result == APP_ERR_OK)
        {
            ctx->tx_offset = (uint16_t)(ctx->tx_offset + chunk_len);
            ctx->tx_next_seq = (uint8_t)(ctx->tx_next_seq + 1U);

            if (ctx->tx_offset >= ctx->tx_length)
            {
                ctx->tx_active = false;
            }
        }
    }
}


/* =========================================================
 * 4. CAP CHANNEL ID VA XU LY INIT
 * ========================================================= */

static uint32_t ctaphid_allocate_cid(ctaphid_ctx_t *ctx)
{
    uint32_t allocated_cid;

    allocated_cid = ctx->next_cid;

    if ((allocated_cid == 0U) ||
        (allocated_cid == (uint32_t)CTAPHID_BROADCAST_CID))
    {
        allocated_cid = 1U;
    }

    ctx->next_cid = allocated_cid + 1U;

    if ((ctx->next_cid == 0U) ||
        (ctx->next_cid == (uint32_t)CTAPHID_BROADCAST_CID))
    {
        ctx->next_cid = 1U;
    }

    return allocated_cid;
}


static void ctaphid_handle_init(
    ctaphid_ctx_t *ctx,
    uint32_t request_cid,
    const uint8_t *nonce,
    uint16_t payload_len)
{
    uint8_t response[CTAPHID_INIT_RESPONSE_SIZE];
    uint32_t assigned_cid;

    if (payload_len != CTAPHID_INIT_NONCE_SIZE)
    {
        (void)ctaphid_send_error(
            ctx,
            request_cid,
            CTAPHID_ERR_INVALID_LEN);
        return;
    }

    if (request_cid == (uint32_t)CTAPHID_BROADCAST_CID)
    {
        assigned_cid = ctaphid_allocate_cid(ctx);
    }
    else
    {
        assigned_cid = request_cid;
    }

    (void)memcpy(response, nonce, CTAPHID_INIT_NONCE_SIZE);
    ctaphid_write_u32_be(&response[8], assigned_cid);
    response[12] = CTAPHID_PROTOCOL_VERSION;
    response[13] = CTAPHID_FIRMWARE_MAJOR;
    response[14] = CTAPHID_FIRMWARE_MINOR;
    response[15] = CTAPHID_FIRMWARE_BUILD;
    response[16] = CTAPHID_CAPABILITIES;

    /* Chuan CTAPHID §11.2.9.1.3: header goi tra loi INIT phai giu nguyen request_cid (0xFFFFFFFF khi broadcast) */
    (void)ctaphid_start_tx(
        ctx,
        request_cid,
        (uint8_t)CTAPHID_CMD_INIT,
        response,
        (uint16_t)sizeof(response));
}


/* =========================================================
 * 5. XU LY CBOR VA USER PRESENCE
 * ========================================================= */

static void ctaphid_begin_cbor(
    ctaphid_ctx_t *ctx,
    uint32_t cid,
    const uint8_t *request,
    uint16_t request_len)
{
    uint16_t response_len;
    bool need_up;
    app_err_t handler_result;

    response_len = 0U;
    need_up = false;

    handler_result = ctx->cbor_handler(
        ctx->handler_context,
        request,
        request_len,
        false,
        ctx->tx_payload,
        &response_len,
        &need_up);

    if (handler_result != APP_ERR_OK)
    {
        (void)ctaphid_send_ctap2_error(
            ctx,
            cid,
            CTAPHID_CTAP2_ERR_OTHER);
    }
    else if (need_up)
    {
        (void)memcpy(ctx->active_request, request, (size_t)request_len);
        ctx->active_request_len = request_len;
        ctx->active_cid = cid;
        ctx->up_active = true;
        ctx->keepalive_status = (uint8_t)CTAPHID_KEEPALIVE_UP_NEEDED;
        ctx->keepalive_pending = false;
        ctx->last_keepalive_ms = ctx->bsp->get_time_ms();
        ctx->state = CTAPHID_STATE_WAITING_UP;

        ui_manager_request_up_start(ctx->ui, UI_UP_DEFAULT_TIMEOUT_MS);
    }
    else if (response_len > CTAPHID_MAX_MESSAGE_SIZE)
    {
        (void)ctaphid_send_ctap2_error(
            ctx,
            cid,
            CTAPHID_CTAP2_ERR_OTHER);
    }
    else
    {
        (void)ctaphid_start_tx(
            ctx,
            cid,
            (uint8_t)CTAPHID_CMD_CBOR,
            ctx->tx_payload,
            response_len);
    }
}


static void ctaphid_finish_cbor_after_up(ctaphid_ctx_t *ctx)
{
    uint16_t response_len;
    bool need_up;
    app_err_t handler_result;
    uint32_t response_cid;

    response_len = 0U;
    need_up = false;
    response_cid = ctx->active_cid;

    handler_result = ctx->cbor_handler(
        ctx->handler_context,
        ctx->active_request,
        ctx->active_request_len,
        true,
        ctx->tx_payload,
        &response_len,
        &need_up);

    ctx->up_active = false;
    ctx->state = CTAPHID_STATE_IDLE;
    ctx->keepalive_pending = false;
    ctx->active_request_len = 0U;

    if ((handler_result != APP_ERR_OK) || need_up ||
        (response_len > CTAPHID_MAX_MESSAGE_SIZE))
    {
        (void)ctaphid_send_ctap2_error(
            ctx,
            response_cid,
            CTAPHID_CTAP2_ERR_OTHER);
    }
    else
    {
        (void)ctaphid_start_tx(
            ctx,
            response_cid,
            (uint8_t)CTAPHID_CMD_CBOR,
            ctx->tx_payload,
            response_len);
    }
}


static void ctaphid_update_waiting_up(
    ctaphid_ctx_t *ctx,
    uint32_t now_ms)
{
    ui_up_result_t up_result;
    uint8_t keepalive_payload[1];
    app_err_t tx_result;

    if ((!ctx->up_active) || (ctx->state != CTAPHID_STATE_WAITING_UP))
    {
        return;
    }

    up_result = ui_manager_request_up_poll(ctx->ui);

    if (up_result == UI_UP_RESULT_GRANTED)
    {
        /* Khong ghi de TX dang gui; xu ly tiep o vong task ke tiep. */
        if (!ctx->tx_active)
        {
            ctaphid_finish_cbor_after_up(ctx);
        }
        return;
    }

    if (up_result == UI_UP_RESULT_TIMEOUT)
    {
        if (!ctx->tx_active)
        {
            ctx->up_active = false;
            ctx->state = CTAPHID_STATE_IDLE;
            ctx->keepalive_pending = false;
            ctx->active_request_len = 0U;

            (void)ctaphid_send_ctap2_error(
                ctx,
                ctx->active_cid,
                CTAPHID_CTAP2_ERR_USER_ACTION_TIMEOUT);
        }
        return;
    }

    if (up_result == UI_UP_RESULT_CANCELED)
    {
        ctx->up_active = false;
        ctx->state = CTAPHID_STATE_IDLE;
        ctx->keepalive_pending = false;
        ctx->active_request_len = 0U;
        return;
    }

    if ((now_ms - ctx->last_keepalive_ms) >= CTAPHID_KEEPALIVE_PERIOD_MS)
    {
        ctx->keepalive_pending = true;
    }

    if (ctx->keepalive_pending && (!ctx->tx_active))
    {
        keepalive_payload[0] = ctx->keepalive_status;

        tx_result = ctaphid_start_tx(
            ctx,
            ctx->active_cid,
            (uint8_t)CTAPHID_CMD_KEEPALIVE,
            keepalive_payload,
            (uint16_t)sizeof(keepalive_payload));

        if (tx_result == APP_ERR_OK)
        {
            ctx->last_keepalive_ms = now_ms;
            ctx->keepalive_pending = false;
        }
    }
}


/* =========================================================
 * 6. XU LY CAC THONG DIEP DA GHEP DU
 * ========================================================= */

static bool ctaphid_is_supported_request_cmd(uint8_t cmd)
{
    bool supported;

    supported = ((cmd == (uint8_t)CTAPHID_CMD_INIT) ||
                 (cmd == (uint8_t)CTAPHID_CMD_PING) ||
                 (cmd == (uint8_t)CTAPHID_CMD_WINK) ||
                 (cmd == (uint8_t)CTAPHID_CMD_CBOR) ||
                 (cmd == (uint8_t)CTAPHID_CMD_CANCEL));

    return supported;
}


static void ctaphid_handle_cancel(
    ctaphid_ctx_t *ctx,
    uint32_t cid,
    uint16_t payload_len)
{
    if (payload_len != 0U)
    {
        (void)ctaphid_send_error(ctx, cid, CTAPHID_ERR_INVALID_LEN);
    }
    else if ((ctx->state == CTAPHID_STATE_WAITING_UP) &&
             ctx->up_active && (cid == ctx->active_cid))
    {
        ui_manager_request_up_cancel(ctx->ui);

        ctx->up_active = false;
        ctx->state = CTAPHID_STATE_IDLE;
        ctx->keepalive_pending = false;
        ctx->active_request_len = 0U;

        (void)ctaphid_send_ctap2_error(
            ctx,
            cid,
            CTAPHID_CTAP2_ERR_KEEPALIVE_CANCEL);
    }
    else if ((ctx->state == CTAPHID_STATE_WAITING_UP) &&
             (cid != ctx->active_cid))
    {
        (void)ctaphid_send_error(ctx, cid, CTAPHID_ERR_CHANNEL_BUSY);
    }
    else
    {
        (void)ctaphid_send_error(ctx, cid, CTAPHID_ERR_INVALID_CMD);
    }
}


static void ctaphid_dispatch_message(
    ctaphid_ctx_t *ctx,
    uint32_t cid,
    uint8_t cmd,
    uint16_t payload_len)
{
    switch (cmd)
    {
        case (uint8_t)CTAPHID_CMD_INIT:
            ctaphid_handle_init(ctx, cid, ctx->rx_payload, payload_len);
            break;

        case (uint8_t)CTAPHID_CMD_PING:
            (void)ctaphid_start_tx(
                ctx,
                cid,
                (uint8_t)CTAPHID_CMD_PING,
                ctx->rx_payload,
                payload_len);
            break;

        case (uint8_t)CTAPHID_CMD_WINK:
            if (payload_len != 0U)
            {
                (void)ctaphid_send_error(ctx, cid, CTAPHID_ERR_INVALID_LEN);
            }
            else
            {
                ui_manager_trigger_wink(ctx->ui);
                (void)ctaphid_start_tx(
                    ctx,
                    cid,
                    (uint8_t)CTAPHID_CMD_WINK,
                    NULL,
                    0U);
            }
            break;

        case (uint8_t)CTAPHID_CMD_CBOR:
            ctaphid_begin_cbor(ctx, cid, ctx->rx_payload, payload_len);
            break;

        case (uint8_t)CTAPHID_CMD_CANCEL:
            ctaphid_handle_cancel(ctx, cid, payload_len);
            break;

        default:
            (void)ctaphid_send_error(ctx, cid, CTAPHID_ERR_INVALID_CMD);
            break;
    }
}


/* =========================================================
 * 7. TIEP NHAN INITIALIZATION PACKET
 * ========================================================= */

static void ctaphid_handle_init_packet(
    ctaphid_ctx_t *ctx,
    const uint8_t report[CTAPHID_REPORT_SIZE],
    uint32_t now_ms)
{
    uint32_t cid;
    uint8_t cmd;
    uint16_t byte_count;
    uint16_t first_chunk_len;

    cid = ctaphid_read_u32_be(&report[0]);
    cmd = report[4];
    byte_count = ctaphid_read_u16_be(&report[5]);

    if (cid == 0U)
    {
        (void)ctaphid_send_error(ctx, cid, CTAPHID_ERR_INVALID_PAR);
        return;
    }

    if (!ctaphid_is_supported_request_cmd(cmd))
    {
        (void)ctaphid_send_error(ctx, cid, CTAPHID_ERR_INVALID_CMD);
        return;
    }

    if ((cid == (uint32_t)CTAPHID_BROADCAST_CID) &&
        (cmd != (uint8_t)CTAPHID_CMD_INIT))
    {
        (void)ctaphid_send_error(ctx, cid, CTAPHID_ERR_INVALID_CMD);
        return;
    }

    if (byte_count > CTAPHID_MAX_MESSAGE_SIZE)
    {
        (void)ctaphid_send_error(ctx, cid, CTAPHID_ERR_INVALID_LEN);
        return;
    }

    if (((cmd == (uint8_t)CTAPHID_CMD_INIT) &&
         (byte_count != CTAPHID_INIT_NONCE_SIZE)) ||
        ((cmd == (uint8_t)CTAPHID_CMD_WINK) && (byte_count != 0U)) ||
        ((cmd == (uint8_t)CTAPHID_CMD_CANCEL) && (byte_count != 0U)) ||
        ((cmd == (uint8_t)CTAPHID_CMD_CBOR) && (byte_count == 0U)))
    {
        (void)ctaphid_send_error(ctx, cid, CTAPHID_ERR_INVALID_LEN);
        return;
    }

    if (ctx->state == CTAPHID_STATE_REASSEMBLING)
    {
        if (cid != ctx->rx_cid)
        {
            (void)ctaphid_send_error(ctx, cid, CTAPHID_ERR_CHANNEL_BUSY);
        }
        else
        {
            (void)ctaphid_send_error(ctx, cid, CTAPHID_ERR_INVALID_SEQ);
        }
        return;
    }

    if (ctx->state == CTAPHID_STATE_WAITING_UP)
    {
        if (cmd == (uint8_t)CTAPHID_CMD_CANCEL)
        {
            ctaphid_handle_cancel(ctx, cid, byte_count);
        }
        else if (cid != ctx->active_cid)
        {
            (void)ctaphid_send_error(ctx, cid, CTAPHID_ERR_CHANNEL_BUSY);
        }
        else
        {
            (void)ctaphid_send_error(ctx, cid, CTAPHID_ERR_CHANNEL_BUSY);
        }
        return;
    }

    first_chunk_len = ctaphid_min_u16(
        byte_count,
        (uint16_t)CTAPHID_INIT_DATA_SIZE);

    if (first_chunk_len > 0U)
    {
        (void)memcpy(
            ctx->rx_payload,
            &report[CTAPHID_INIT_HEADER_SIZE],
            (size_t)first_chunk_len);
    }

    ctx->rx_cid = cid;
    ctx->rx_cmd = cmd;
    ctx->rx_expected_len = byte_count;
    ctx->rx_received_len = first_chunk_len;
    ctx->rx_next_seq = 0U;
    ctx->rx_last_packet_ms = now_ms;

    if (ctx->rx_received_len >= ctx->rx_expected_len)
    {
        uint32_t completed_cid;
        uint8_t completed_cmd;
        uint16_t completed_len;

        completed_cid = ctx->rx_cid;
        completed_cmd = ctx->rx_cmd;
        completed_len = ctx->rx_expected_len;

        /* Xoa trang thai reassembly truoc dispatch de khong ghi de WAITING_UP. */
        ctaphid_clear_rx_state(ctx);

        ctaphid_dispatch_message(
            ctx,
            completed_cid,
            completed_cmd,
            completed_len);
    }
    else
    {
        ctx->state = CTAPHID_STATE_REASSEMBLING;
    }
}


/* =========================================================
 * 8. TIEP NHAN CONTINUATION PACKET
 * ========================================================= */

static void ctaphid_handle_cont_packet(
    ctaphid_ctx_t *ctx,
    const uint8_t report[CTAPHID_REPORT_SIZE],
    uint32_t now_ms)
{
    uint32_t cid;
    uint8_t sequence;
    uint16_t remaining;
    uint16_t chunk_len;

    cid = ctaphid_read_u32_be(&report[0]);
    sequence = report[4];

    if (ctx->state != CTAPHID_STATE_REASSEMBLING)
    {
        if (ctx->state == CTAPHID_STATE_WAITING_UP)
        {
            (void)ctaphid_send_error(
                ctx,
                cid,
                (cid == ctx->active_cid) ?
                    CTAPHID_ERR_INVALID_SEQ : CTAPHID_ERR_CHANNEL_BUSY);
        }
        else
        {
            (void)ctaphid_send_error(ctx, cid, CTAPHID_ERR_INVALID_SEQ);
        }
        return;
    }

    if (cid != ctx->rx_cid)
    {
        (void)ctaphid_send_error(ctx, cid, CTAPHID_ERR_CHANNEL_BUSY);
        return;
    }

    if (sequence != ctx->rx_next_seq)
    {
        ctaphid_clear_rx_state(ctx);
        (void)ctaphid_send_error(ctx, cid, CTAPHID_ERR_INVALID_SEQ);
        return;
    }

    remaining = (uint16_t)(ctx->rx_expected_len - ctx->rx_received_len);
    chunk_len = ctaphid_min_u16(
        remaining,
        (uint16_t)CTAPHID_CONT_DATA_SIZE);

    if ((uint32_t)ctx->rx_received_len + (uint32_t)chunk_len >
        (uint32_t)CTAPHID_MAX_MESSAGE_SIZE)
    {
        ctaphid_clear_rx_state(ctx);
        (void)ctaphid_send_error(ctx, cid, CTAPHID_ERR_INVALID_LEN);
        return;
    }

    if (chunk_len > 0U)
    {
        (void)memcpy(
            &ctx->rx_payload[ctx->rx_received_len],
            &report[CTAPHID_CONT_HEADER_SIZE],
            (size_t)chunk_len);
    }

    ctx->rx_received_len = (uint16_t)(ctx->rx_received_len + chunk_len);
    ctx->rx_next_seq = (uint8_t)(ctx->rx_next_seq + 1U);
    ctx->rx_last_packet_ms = now_ms;

    if (ctx->rx_received_len >= ctx->rx_expected_len)
    {
        uint32_t completed_cid;
        uint8_t completed_cmd;
        uint16_t completed_len;

        completed_cid = ctx->rx_cid;
        completed_cmd = ctx->rx_cmd;
        completed_len = ctx->rx_expected_len;

        /* Xoa cac truong RX truoc dispatch de giu nguyen state moi do handler dat. */
        ctaphid_clear_rx_state(ctx);

        ctaphid_dispatch_message(
            ctx,
            completed_cid,
            completed_cmd,
            completed_len);
    }
}


/* =========================================================
 * 9. TIMEOUT REASSEMBLY
 * ========================================================= */

static void ctaphid_update_reassembly_timeout(
    ctaphid_ctx_t *ctx,
    uint32_t now_ms)
{
    if ((ctx->state == CTAPHID_STATE_REASSEMBLING) &&
        (!ctx->tx_active) &&
        ((now_ms - ctx->rx_last_packet_ms) >=
         CTAPHID_REASSEMBLY_TIMEOUT_MS))
    {
        uint32_t timed_out_cid;

        timed_out_cid = ctx->rx_cid;
        ctaphid_clear_rx_state(ctx);

        (void)ctaphid_send_error(
            ctx,
            timed_out_cid,
            CTAPHID_ERR_MSG_TIMEOUT);
    }
}


/* =========================================================
 * 10. API CONG KHAI
 * ========================================================= */

app_err_t ctaphid_init(
    ctaphid_ctx_t *ctx,
    const usb_hid_if_t *usb,
    const board_bsp_if_t *bsp,
    ui_manager_t *ui,
    ctaphid_cbor_handler_fn cbor_handler,
    void *handler_context)
{
    app_err_t result;

    if ((ctx == NULL) ||
        (usb == NULL) ||
        (usb->is_tx_ready == NULL) ||
        (usb->send_report == NULL) ||
        (usb->receive_report == NULL) ||
        (bsp == NULL) ||
        (bsp->get_time_ms == NULL) ||
        (ui == NULL) ||
        (cbor_handler == NULL))
    {
        result = APP_ERR_INVALID_PARAM;
    }
    else
    {
        (void)memset(ctx, 0, sizeof(*ctx));

        ctx->usb = usb;
        ctx->bsp = bsp;
        ctx->ui = ui;
        ctx->cbor_handler = cbor_handler;
        ctx->handler_context = handler_context;

        ctx->state = CTAPHID_STATE_IDLE;
        ctx->next_cid = 1U;
        ctx->keepalive_status =
            (uint8_t)CTAPHID_KEEPALIVE_UP_NEEDED;

        result = APP_ERR_OK;
    }

    return result;
}


void ctaphid_task(ctaphid_ctx_t *ctx)
{
    uint8_t report[CTAPHID_REPORT_SIZE];
    uint32_t now_ms;

    if (!ctaphid_context_is_valid(ctx))
    {
        return;
    }

    now_ms = ctx->bsp->get_time_ms();

    ctaphid_update_reassembly_timeout(ctx, now_ms);
    ctaphid_update_waiting_up(ctx, now_ms);

    ctaphid_pump_tx(ctx);

    /* Chi doc report moi khi TX truoc do da gui xong. */
    if (ctx->tx_active)
    {
        return;
    }

    if (ctx->usb->receive_report(report))
    {
        if ((report[4] & 0x80U) != 0U)
        {
            ctaphid_handle_init_packet(ctx, report, now_ms);
        }
        else
        {
            ctaphid_handle_cont_packet(ctx, report, now_ms);
        }
    }

    /* Thu gui report dau tien cua response vua tao. */
    ctaphid_pump_tx(ctx);
}


void ctaphid_reset(ctaphid_ctx_t *ctx)
{
    const usb_hid_if_t *usb;
    const board_bsp_if_t *bsp;
    ui_manager_t *ui;
    ctaphid_cbor_handler_fn cbor_handler;
    void *handler_context;

    if (ctx == NULL)
    {
        return;
    }

    usb = ctx->usb;
    bsp = ctx->bsp;
    ui = ctx->ui;
    cbor_handler = ctx->cbor_handler;
    handler_context = ctx->handler_context;

    if (ctx->up_active && (ui != NULL))
    {
        ui_manager_request_up_cancel(ui);
    }

    (void)memset(ctx, 0, sizeof(*ctx));

    ctx->usb = usb;
    ctx->bsp = bsp;
    ctx->ui = ui;
    ctx->cbor_handler = cbor_handler;
    ctx->handler_context = handler_context;

    ctx->state = CTAPHID_STATE_IDLE;
    ctx->next_cid = 1U;
    ctx->keepalive_status =
        (uint8_t)CTAPHID_KEEPALIVE_UP_NEEDED;
}