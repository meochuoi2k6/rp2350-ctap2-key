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

/**
 * @brief Ghep 4 byte thanh uint32_t Big-Endian.
 * @param[in] data Con tro toi it nhat 4 byte dau vao.
 * @return uint32_t Gia tri 32-bit duoc giai ma.
 * @details
 * Doc tung byte de khong phu thuoc endian CPU va tranh cast uint8_t* sang uint32_t* (Rule 11.3). Caller bao dam mang co it nhat 4 byte (Rule 18.1).
 */
static uint32_t ctaphid_read_u32_be(const uint8_t *data)
{
    uint32_t value;

    value = ((uint32_t)data[0] << 24U) |
            ((uint32_t)data[1] << 16U) |
            ((uint32_t)data[2] << 8U) |
            (uint32_t)data[3];

    return value;
}


/**
 * @brief Ghep 2 byte thanh uint16_t Big-Endian.
 * @param[in] data Con tro toi it nhat 2 byte dau vao.
 * @return uint16_t Gia tri 16-bit duoc giai ma.
 * @details
 * BCNT dung byte cao truoc byte thap; phep dich/OR thuc hien tren kieu unsigned (Rule 10.1). Caller bao dam mang co it nhat 2 byte.
 */
static uint16_t ctaphid_read_u16_be(const uint8_t *data)
{
    uint16_t value;

    value = (uint16_t)(((uint16_t)data[0] << 8U) |
                      (uint16_t)data[1]);

    return value;
}


/**
 * @brief Ghi uint32_t thanh 4 byte Big-Endian.
 * @param[out] data Bo dem dau ra co it nhat 4 byte.
 * @param[in] value Gia tri 32-bit can tach.
 * @details
 * Ghi tung byte bang shift/mask, khong cast con tro khong can chinh (Rule 11.3). Cast ve uint8_t sau mask la narrowing co chu y (Rule 10.3).
 */
static void ctaphid_write_u32_be(uint8_t *data, uint32_t value)
{
    data[0] = (uint8_t)((value >> 24U) & 0xFFU);
    data[1] = (uint8_t)((value >> 16U) & 0xFFU);
    data[2] = (uint8_t)((value >> 8U) & 0xFFU);
    data[3] = (uint8_t)(value & 0xFFU);
}


/**
 * @brief Tra ve gia tri nho hon trong hai uint16_t.
 * @param[in] left Gia tri thu nhat.
 * @param[in] right Gia tri thu hai.
 * @return uint16_t Gia tri nho hon.
 * @details
 * Dung gioi han payload moi report theo kich thuoc initialization/continuation packet; khong thay doi dau vao.
 */
static uint16_t ctaphid_min_u16(uint16_t left, uint16_t right)
{
    return (left < right) ? left : right;
}


/* =========================================================
 * 2. KIEM TRA CONTEXT VA RESET TRANG THAI NHAN
 * ========================================================= */

/**
 * @brief Kiem tra context va dependency CTAPHID.
 * @param[in] ctx Context can kiem tra; NULL la khong hop le.
 * @return bool true neu context va cac callback bat buoc hop le; nguoc lai false.
 * @details
 * Kiem tra pointer va callback bang so sanh NULL truoc khi cac ham khac dereference; bieu thuc dieu kien co kieu bool ro rang (Rule 14.4).
 */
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


/**
 * @brief Reset cac truong RX va dua state ve IDLE.
 * @param[in,out] ctx Context co cac truong RX can reset.
 * @details
 * Xoa CID, command, BCNT, sequence va timestamp de packet cu khong anh huong transaction ke tiep.
 */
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

/**
 * @brief Khoi tao mot response TX non-blocking.
 * @param[in,out] ctx Context co queue TX va USB interface da khoi tao.
 * @param[in] cid Channel ID cua response.
 * @param[in] cmd Ma command CTAPHID.
 * @param[in] payload Con tro doc payload; NULL chi hop le khi payload_len=0.
 * @param[in] payload_len So byte payload, toi da CTAPHID_MAX_MESSAGE_SIZE.
 * @return app_err_t APP_ERR_OK neu TX duoc khoi tao; APP_ERR_BUSY neu TX active; APP_ERR_INVALID_PARAM neu tham so sai.
 * @details
 * Kiem tra length va pointer truoc memcpy (Rule 18.1). payload NULL chi hop le khi length bang 0; payload duoc copy vao buffer tinh cua context.
 */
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


/**
 * @brief Tao response CTAPHID ERROR mot byte.
 * @param[in,out] ctx Context dung tao va gui response.
 * @param[in] cid Channel ID nhan response loi.
 * @param[in] error_code Ma loi CTAPHID dua vao payload.
 * @return app_err_t APP_ERR_OK hoac ma loi tu ctaphid_start_tx.
 * @details
 * Chuyen enum error sang uint8_t bang cast ro rang va uy quyen phan manh cho ctaphid_start_tx.
 */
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


/**
 * @brief Gui status CTAP2 trong response CBOR.
 * @param[in,out] ctx Context dung tao va gui response.
 * @param[in] cid Channel ID nhan status.
 * @param[in] status_code Ma status CTAP2 mot byte.
 * @return app_err_t APP_ERR_OK hoac ma loi tu ctaphid_start_tx.
 * @details
 * Ghi status vao buffer TX roi queue command CBOR; caller xu ly neu TX dang busy.
 */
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
/**
 * @brief Gui toi da mot HID report trong moi lan poll.
 * @param[in,out] ctx Context co TX state va USB interface hop le.
 * @details
 * Initialization mang toi da 57 byte payload; continuation mang toi da 59 byte. Chi cap nhat offset/sequence khi send_report thanh cong, khong cho doi USB ready.
 */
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

/**
 * @brief Cap Channel ID hop le tiep theo.
 * @param[in,out] ctx Context chua next_cid can cap phat.
 * @return uint32_t CID hop le, khac 0 va CTAPHID_BROADCAST_CID.
 * @details
 * Khong cap CID 0 hoac broadcast 0xFFFFFFFF. Khi next_cid wrap hoac cham broadcast, quay ve 1U.
 */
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


/**
 * @brief Xu ly request CTAPHID INIT.
 * @param[in,out] ctx Context CTAPHID dang xu ly INIT.
 * @param[in] request_cid CID trong packet INIT.
 * @param[in] nonce Con tro toi nonce da kiem tra do dai.
 * @param[in] payload_len Do dai payload, phai bang CTAPHID_INIT_NONCE_SIZE.
 * @details
 * Kiem tra nonce 8 byte; echo nonce, ghi CID Big-Endian va tra protocol/device version/capabilities. Broadcast duoc cap CID moi.
 */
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

    (void)ctaphid_start_tx(
        ctx,
        assigned_cid,
        (uint8_t)CTAPHID_CMD_INIT,
        response,
        (uint16_t)sizeof(response));
}


/* =========================================================
 * 5. XU LY CBOR VA USER PRESENCE
 * ========================================================= */

/**
 * @brief Goi CTAP2 lan dau voi UP=false.
 * @param[in,out] ctx Context co callback CTAP2, UI va buffer request.
 * @param[in] cid CID cua request CBOR.
 * @param[in] request Con tro doc toi request CBOR da reassemble.
 * @param[in] request_len Do dai request da duoc gioi han.
 * @details
 * Khoi tao output truoc callback. Neu can UP thi luu request trong buffer co kich thuoc co dinh; neu khong thi gui ket qua ngay de ho tro silent pre-flight.
 */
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


/**
 * @brief Tiep tuc xu ly CBOR sau khi UP duoc cap.
 * @param[in,out] ctx Context chua request va active CID cua session UP.
 * @details
 * Goi callback voi UP=true. Chi queue response khi callback thanh cong va response length hop le; dong session UP sau xu ly.
 */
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


/**
 * @brief Poll UP va duy tri KEEPALIVE.
 * @param[in,out] ctx Context dang quan ly session UP va KEEPALIVE.
 * @param[in] now_ms Timestamp hien tai theo millisecond.
 * @details
 * Xu ly grant, timeout va cancel rieng. Khi dang cho, gui KEEPALIVE theo chu ky neu queue TX ranh; khong block superloop.
 */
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

/**
 * @brief Kiem tra command co duoc ho tro.
 * @param[in] cmd Byte command can kiem tra.
 * @return bool true neu command duoc ho tro; nguoc lai false.
 * @details
 * Loc command truoc reassembly va dispatch de command la khong hop le duoc tu choi som.
 */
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


/**
 * @brief Xu ly CANCEL theo CID va state hien tai.
 * @param[in,out] ctx Context CTAPHID co state UP hien tai.
 * @param[in] cid CID cua packet CANCEL.
 * @param[in] payload_len BCNT cua CANCEL; protocol yeu cau bang 0.
 * @details
 * BCNT phai bang 0. Chi active CID trong WAITING_UP moi huy UI session; CID khac nhan CHANNEL_BUSY.
 */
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


/**
 * @brief Dieu huong message da reassemble.
 * @param[in,out] ctx Context chua payload va cac dependency.
 * @param[in] cid CID cua message hoan tat.
 * @param[in] cmd Command da duoc kiem tra.
 * @param[in] payload_len Do dai payload da gioi han.
 * @details
 * Switch co default de xu ly command khong hop le; tung command duoc tach khoi logic parsing packet.
 */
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

/**
 * @brief Phan tich initialization packet CTAPHID.
 * @param[in,out] ctx Context CTAPHID nhan packet khoi dau.
 * @param[in] report Mang report co CTAPHID_REPORT_SIZE byte.
 * @param[in] now_ms Timestamp nhan packet de quan ly timeout.
 * @details
 * Kiem tra CID, command va BCNT truoc khi copy. Packet dau mang toi da 57 byte payload; message day du duoc dispatch ngay.
 */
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

/**
 * @brief Kiem tra va ghep continuation packet.
 * @param[in,out] ctx Context CTAPHID dang reassemble.
 * @param[in] report Mang report co CTAPHID_REPORT_SIZE byte.
 * @param[in] now_ms Timestamp nhan packet de cap nhat timeout.
 * @details
 * CID va sequence phai khop reassembly. Gioi han chunk 59 byte va kiem tra tong do dai truoc memcpy theo Rule 18.1.
 */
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

/**
 * @brief Huy reassembly khi het timeout.
 * @param[in,out] ctx Context can kiem tra va co the reset RX.
 * @param[in] now_ms Timestamp hien tai theo millisecond.
 * @details
 * Dung elapsed-time subtraction de xu ly timer wrap-around. Clear RX truoc khi tao MSG_TIMEOUT.
 */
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

/**
 * @brief Validate dependency va khoi tao context CTAPHID.
 * @param[out] ctx Bo nho context do caller cap phat.
 * @param[in] usb Giao dien USB HID voi cac callback bat buoc.
 * @param[in] bsp Giao dien BSP co callback get_time_ms.
 * @param[in,out] ui UI Manager da khoi tao.
 * @param[in] cbor_handler Callback xu ly request CTAP2; khong duoc NULL.
 * @param[in] handler_context Context truyen cho callback; co the NULL neu callback cho phep.
 * @return app_err_t APP_ERR_OK neu thanh cong; APP_ERR_INVALID_PARAM neu dependency bat buoc khong hop le.
 * @details
 * Kiem tra cac tham so bat buoc truoc khi gan context. Khoi tao state, CID va KEEPALIVE mac dinh sau khi dependency hop le.
 */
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


/**
 * @brief Poll mot chu ky state machine CTAPHID.
 * @param[in,out] ctx Context CTAPHID da khoi tao; NULL/khong hop le thi task thoat.
 * @details
 * Xu ly timeout, UP, TX, nhan toi da mot report va pump TX lai. Khong cho doi/block de superloop tiep tuc phuc vu USB.
 */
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


/**
 * @brief Reset session CTAPHID va giu dependency.
 * @param[in,out] ctx Context can reset; NULL duoc bo qua.
 * @details
 * Huy UP truoc khi reset. Luu interfaces/callback, clear context va gan lai dependency de co the tiep tuc su dung.
 */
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
